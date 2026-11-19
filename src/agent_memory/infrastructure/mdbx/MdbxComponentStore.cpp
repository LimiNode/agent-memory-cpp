#include "MdbxComponentStore.hpp"

#if AGENT_MEMORY_HAS_MDBX

#include <agent_memory/storage/CompositeKey.hpp>

#include <mdbx_containers/KeyValueTable.hpp>

#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace agent_memory {

#include "MdbxStorageEnvironment.ipp"

    namespace {

        constexpr std::string_view COMPONENT_PAYLOAD_VERSION = "agent_memory.component.v1";

        std::string as_storage_string(const std::vector<std::uint8_t>& bytes) {
            return std::string(bytes.begin(), bytes.end());
        }

        std::vector<std::uint8_t> as_bytes(const std::string& value) {
            return std::vector<std::uint8_t>(value.begin(), value.end());
        }

        void append_uint32(std::string& output, std::uint32_t value) {
            for(int shift = 24; shift >= 0; shift -= 8) {
                output.push_back(static_cast<char>(value >> shift));
            }
        }

        std::uint32_t read_uint32(std::string_view input, std::size_t& offset) {
            if(input.size() - offset < 4) {
                throw std::runtime_error("Component payload is truncated before a length");
            }
            std::uint32_t value = 0;
            for(std::size_t index = 0; index < 4; ++index) {
                value = static_cast<std::uint32_t>(value << 8)
                    | static_cast<unsigned char>(input[offset++]);
            }
            return value;
        }

        void append_string(std::string& output, std::string_view value) {
            if(value.size() > std::numeric_limits<std::uint32_t>::max()) {
                throw std::length_error("Component payload field exceeds the size limit");
            }
            append_uint32(output, static_cast<std::uint32_t>(value.size()));
            output.append(value.data(), value.size());
        }

        std::string read_string(std::string_view input, std::size_t& offset) {
            const auto size = static_cast<std::size_t>(read_uint32(input, offset));
            if(size > input.size() - offset) {
                throw std::runtime_error("Component payload field exceeds available data");
            }
            std::string value{input.data() + offset, size};
            offset += size;
            return value;
        }

        std::string encode_component_value(const TypedComponentValue& value) {
            if(!is_valid_typed_component_value(value)) {
                throw std::invalid_argument("Typed component value is invalid");
            }

            std::string encoded;
            append_string(encoded, COMPONENT_PAYLOAD_VERSION);
            append_string(encoded, value.type_id);
            append_string(encoded, value.codec_id);
            append_uint32(encoded, value.schema_version);
            append_string(
                encoded,
                std::string_view{
                    reinterpret_cast<const char*>(value.payload.data()), value.payload.size()
                }
            );
            return encoded;
        }

        TypedComponentValue decode_component_value(const std::string& encoded) {
            const std::string_view input{encoded};
            std::size_t offset = 0;
            if(read_string(input, offset) != COMPONENT_PAYLOAD_VERSION) {
                throw std::runtime_error("Unsupported component payload version");
            }

            TypedComponentValue value;
            value.type_id = read_string(input, offset);
            value.codec_id = read_string(input, offset);
            value.schema_version = read_uint32(input, offset);
            const auto payload = read_string(input, offset);
            if(offset != input.size()) {
                throw std::runtime_error("Unexpected trailing component payload data");
            }
            value.payload.assign(payload.begin(), payload.end());
            if(!is_valid_typed_component_value(value)) {
                throw std::runtime_error("Decoded component payload is invalid");
            }
            return value;
        }

        std::string encode_component_key(ComponentKind kind, KnowledgeUnitId unit_id) {
            if(!is_valid_component_kind(kind) || unit_id.empty()) {
                throw std::invalid_argument("Component storage key is invalid");
            }
            return as_storage_string(encode_composite_key({
                CompositeKeyPart::unsigned_integer(static_cast<std::uint16_t>(kind)),
                CompositeKeyPart::unsigned_integer(unit_id.value())
            }));
        }

        std::pair<ComponentKind, KnowledgeUnitId> decode_component_key(const std::string& encoded) {
            const auto key = decode_composite_key(as_bytes(encoded));
            if(key.size() != 2) {
                throw std::runtime_error("Component storage key has an invalid number of parts");
            }
            const auto kind_value = composite_key_unsigned_value(key[0]);
            const auto unit_value = composite_key_unsigned_value(key[1]);
            if(
                kind_value > std::numeric_limits<std::uint16_t>::max()
                || !is_valid_component_kind(static_cast<ComponentKind>(kind_value))
                || unit_value == 0
            ) {
                throw std::runtime_error("Component storage key contains an invalid value");
            }
            return {
                static_cast<ComponentKind>(kind_value), KnowledgeUnitId{unit_value}
            };
        }

    } // namespace

    class MdbxComponentStore::Impl final {
    public:
        Impl(
            MdbxStorageEnvironment& environment,
            ComponentTypeRegistry registry_value,
            std::string table_name
        )
            : environment(&environment)
            , registry(std::move(registry_value))
            , table(environment.m_impl->connection, std::move(table_name)) {}

        MdbxStorageEnvironment* environment;
        ComponentTypeRegistry registry;
        mdbxc::KeyValueTable<std::string, std::string> table;
    };

    MdbxComponentStore::MdbxComponentStore(
        MdbxStorageEnvironment& environment,
        ComponentTypeRegistry registry,
        std::string table_name
    )
        : m_impl(std::make_unique<Impl>(
            environment, std::move(registry), std::move(table_name)
        )) {}

    MdbxComponentStore::~MdbxComponentStore() = default;

    std::optional<TypedComponentValue> MdbxComponentStore::find(
        ComponentKind kind,
        const KnowledgeUnitId& unit_id
    ) const {
        if(m_impl->registry.find(kind) == nullptr) {
            throw std::invalid_argument("Component kind is not registered for this store");
        }
        const auto encoded = m_impl->table.find(encode_component_key(kind, unit_id));
        if(!encoded) {
            return std::nullopt;
        }
        const auto value = decode_component_value(*encoded);
        if(!m_impl->registry.accepts(kind, value)) {
            throw std::runtime_error("Stored component type is not accepted by this registry");
        }
        return value;
    }

    void MdbxComponentStore::set(
        ComponentKind kind,
        const KnowledgeUnitId& unit_id,
        TypedComponentValue value
    ) {
        MdbxMultiTableWriter writer(*m_impl->environment);
        set(kind, unit_id, std::move(value), writer);
        writer.commit();
    }

    bool MdbxComponentStore::erase(ComponentKind kind, const KnowledgeUnitId& unit_id) {
        MdbxMultiTableWriter writer(*m_impl->environment);
        const bool removed = erase(kind, unit_id, writer);
        writer.commit();
        return removed;
    }

    std::vector<KnowledgeUnitId> MdbxComponentStore::list_unit_ids(ComponentKind kind) const {
        if(m_impl->registry.find(kind) == nullptr) {
            throw std::invalid_argument("Component kind is not registered for this store");
        }

        const auto prefix = as_storage_string(encode_composite_key({
            CompositeKeyPart::unsigned_integer(static_cast<std::uint16_t>(kind))
        }));
        const std::string lower_bound = prefix + '\0';
        const std::string upper_bound = prefix + static_cast<char>(0xff);
        const auto entries = m_impl->table.template range<std::vector>(
            lower_bound, upper_bound
        );

        std::vector<KnowledgeUnitId> unit_ids;
        unit_ids.reserve(entries.size());
        for(const auto& entry : entries) {
            const auto decoded_key = decode_component_key(entry.first);
            if(decoded_key.first != kind) {
                continue;
            }
            const auto value = decode_component_value(entry.second);
            if(!m_impl->registry.accepts(kind, value)) {
                throw std::runtime_error("Stored component type is not accepted by this registry");
            }
            unit_ids.push_back(decoded_key.second);
        }
        return unit_ids;
    }

    void MdbxComponentStore::set(
        ComponentKind kind,
        const KnowledgeUnitId& unit_id,
        TypedComponentValue value,
        MdbxMultiTableWriter& writer
    ) {
        if(writer.finished()) {
            throw std::logic_error("Cannot write through a finished MDBX transaction");
        }
        if(writer.m_impl->environment != m_impl->environment) {
            throw std::invalid_argument("MDBX writer belongs to a different storage environment");
        }
        if(!m_impl->registry.accepts(kind, value)) {
            throw std::invalid_argument("Component value is not accepted by this registry");
        }
        m_impl->table.insert_or_assign(
            encode_component_key(kind, unit_id), encode_component_value(value),
            writer.m_impl->transaction
        );
    }

    bool MdbxComponentStore::erase(
        ComponentKind kind,
        const KnowledgeUnitId& unit_id,
        MdbxMultiTableWriter& writer
    ) {
        if(writer.finished()) {
            throw std::logic_error("Cannot write through a finished MDBX transaction");
        }
        if(writer.m_impl->environment != m_impl->environment) {
            throw std::invalid_argument("MDBX writer belongs to a different storage environment");
        }
        if(m_impl->registry.find(kind) == nullptr) {
            throw std::invalid_argument("Component kind is not registered for this store");
        }
        return m_impl->table.erase(encode_component_key(kind, unit_id), writer.m_impl->transaction);
    }

} // namespace agent_memory

#endif // AGENT_MEMORY_HAS_MDBX
