#include "MdbxReverseIndex.hpp"

#if AGENT_MEMORY_HAS_MDBX

#include <mdbx_containers/KeyMultiValueTable.hpp>

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace agent_memory {

#include "MdbxStorageEnvironment.ipp"

    namespace {

        std::string as_storage_string(const std::vector<std::uint8_t>& bytes) {
            return std::string(bytes.begin(), bytes.end());
        }

        std::string encode_unit_id(KnowledgeUnitId unit_id) {
            if(unit_id.empty()) {
                throw std::invalid_argument("Reverse-index unit id must not be empty");
            }
            std::string encoded;
            encoded.reserve(8);
            for(int shift = 56; shift >= 0; shift -= 8) {
                encoded.push_back(static_cast<char>(unit_id.value() >> shift));
            }
            return encoded;
        }

        KnowledgeUnitId decode_unit_id(const std::string& encoded) {
            if(encoded.size() != 8) {
                throw std::runtime_error("Reverse-index posting has an invalid identifier size");
            }
            std::uint64_t value = 0;
            for(const auto character : encoded) {
                value = (value << 8) | static_cast<unsigned char>(character);
            }
            if(value == 0) {
                throw std::runtime_error("Reverse-index posting contains the invalid zero identifier");
            }
            return KnowledgeUnitId{value};
        }

    } // namespace

    class MdbxReverseIndex::Impl final {
    public:
        Impl(MdbxStorageEnvironment& environment, std::string table_name)
            : environment(&environment)
            , table(environment.m_impl->connection, std::move(table_name)) {}

        MdbxStorageEnvironment* environment;
        mdbxc::KeyMultiValueTable<std::string, std::string> table;
    };

    MdbxReverseIndex::MdbxReverseIndex(
        MdbxStorageEnvironment& environment,
        std::string table_name
    )
        : m_impl(std::make_unique<Impl>(environment, std::move(table_name))) {}

    MdbxReverseIndex::~MdbxReverseIndex() = default;

    bool MdbxReverseIndex::add(
        const std::vector<std::uint8_t>& inverted_key,
        KnowledgeUnitId unit_id,
        MdbxMultiTableWriter& writer
    ) {
        if(writer.finished()) {
            throw std::logic_error("Cannot write through a finished MDBX transaction");
        }
        if(writer.m_impl->environment != m_impl->environment) {
            throw std::invalid_argument("MDBX writer belongs to a different storage environment");
        }
        const auto key = as_storage_string(inverted_key);
        const auto value = encode_unit_id(unit_id);
        if(m_impl->table.contains(key, value, writer.m_impl->transaction)) {
            return false;
        }
        m_impl->table.insert(key, value, writer.m_impl->transaction);
        return true;
    }

    bool MdbxReverseIndex::remove(
        const std::vector<std::uint8_t>& inverted_key,
        KnowledgeUnitId unit_id,
        MdbxMultiTableWriter& writer
    ) {
        if(writer.finished()) {
            throw std::logic_error("Cannot write through a finished MDBX transaction");
        }
        if(writer.m_impl->environment != m_impl->environment) {
            throw std::invalid_argument("MDBX writer belongs to a different storage environment");
        }
        return m_impl->table.erase(
            as_storage_string(inverted_key), encode_unit_id(unit_id), writer.m_impl->transaction
        ) != 0;
    }

    std::vector<KnowledgeUnitId> MdbxReverseIndex::find(
        const std::vector<std::uint8_t>& inverted_key
    ) const {
        const auto values = m_impl->table.find(as_storage_string(inverted_key));
        std::vector<KnowledgeUnitId> result;
        result.reserve(values.size());
        for(const auto& value : values) {
            result.push_back(decode_unit_id(value));
        }
        return result;
    }

    std::size_t MdbxReverseIndex::remove_all_for(
        KnowledgeUnitId unit_id,
        MdbxMultiTableWriter& writer
    ) {
        if(writer.finished()) {
            throw std::logic_error("Cannot write through a finished MDBX transaction");
        }
        if(writer.m_impl->environment != m_impl->environment) {
            throw std::invalid_argument("MDBX writer belongs to a different storage environment");
        }

        const auto posting = encode_unit_id(unit_id);
        std::vector<std::pair<std::string, std::string>> entries;
        m_impl->table.load(entries, writer.m_impl->transaction);
        std::size_t removed = 0;
        for(const auto& entry : entries) {
            if(entry.second == posting) {
                removed += m_impl->table.erase(entry.first, posting, writer.m_impl->transaction);
            }
        }
        return removed;
    }

} // namespace agent_memory

#endif // AGENT_MEMORY_HAS_MDBX
