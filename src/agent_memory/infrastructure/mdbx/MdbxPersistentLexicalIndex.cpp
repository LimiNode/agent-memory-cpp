#include "MdbxPersistentLexicalIndex.hpp"

#if AGENT_MEMORY_HAS_MDBX

#include "MdbxPersistentLexicalReadInternal.hpp"

#include <agent_memory/lexical/FlatLexicalReplayInternal.hpp>
#include <mdbx_containers/KeyValueTable.hpp>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace agent_memory {
namespace {

constexpr std::string_view kPayloadVersion =
    "agent_memory.mdbx_flat_lexical.v2";
constexpr std::string_view kTableSuffix = "lexical_posting_segments";
constexpr char kKeySeparator = '\x1f';

void append_string(std::string& payload, std::string_view value) {
    payload += std::to_string(value.size());
    payload.push_back(':');
    payload.append(value.data(), value.size());
}

void append_u64(std::string& payload, std::uint64_t value) {
    append_string(payload, std::to_string(value));
}

void append_u32(std::string& payload, std::uint32_t value) {
    append_u64(payload, value);
}

class PayloadReader final {
public:
    explicit PayloadReader(std::string_view payload) : m_payload(payload) {}

    [[nodiscard]] std::string read_string(
        const std::size_t max_size = std::numeric_limits<std::size_t>::max()
    ) {
        if(m_position >= m_payload.size()) {
            throw std::runtime_error("persistent lexical payload ended before a field");
        }
        std::size_t size = 0;
        bool digit = false;
        while(m_position < m_payload.size() && m_payload[m_position] != ':') {
            const auto character = static_cast<unsigned char>(m_payload[m_position]);
            if(character < '0' || character > '9') {
                throw std::runtime_error("persistent lexical payload has an invalid size");
            }
            const auto value = static_cast<std::size_t>(character - '0');
            if(size > (std::numeric_limits<std::size_t>::max() - value) / 10U) {
                throw std::runtime_error("persistent lexical payload size overflow");
            }
            size = size * 10U + value;
            digit = true;
            ++m_position;
        }
        if(!digit || m_position >= m_payload.size()) {
            throw std::runtime_error("persistent lexical payload is missing a delimiter");
        }
        ++m_position;
        if(size > max_size || size > m_payload.size() - m_position) {
            throw std::runtime_error("persistent lexical payload field exceeds value");
        }
        std::string result{m_payload.data() + m_position, size};
        m_position += size;
        return result;
    }

    [[nodiscard]] std::size_t remaining() const noexcept {
        return m_payload.size() - m_position;
    }

    [[nodiscard]] std::uint64_t read_u64() {
        const auto text = read_string();
        if(text.empty()) {
            throw std::runtime_error("persistent lexical payload has an empty integer");
        }
        std::uint64_t result = 0;
        for(const auto character : text) {
            if(character < '0' || character > '9') {
                throw std::runtime_error("persistent lexical payload has an invalid integer");
            }
            const auto digit = static_cast<std::uint64_t>(character - '0');
            if(result > (std::numeric_limits<std::uint64_t>::max() - digit) / 10U) {
                throw std::runtime_error("persistent lexical payload integer overflow");
            }
            result = result * 10U + digit;
        }
        return result;
    }

    [[nodiscard]] std::uint32_t read_u32() {
        const auto value = read_u64();
        if(value > std::numeric_limits<std::uint32_t>::max()) {
            throw std::runtime_error("persistent lexical payload uint32 overflow");
        }
        return static_cast<std::uint32_t>(value);
    }

    void require_end() const {
        if(m_position != m_payload.size()) {
            throw std::runtime_error("persistent lexical payload has trailing bytes");
        }
    }

private:
    std::string_view m_payload;
    std::size_t m_position = 0;
};

std::string sanitize_table_part(std::string value) {
    if(value.empty()) {
        return "agent_memory";
    }
    for(char& character : value) {
        if(!std::isalnum(static_cast<unsigned char>(character))) {
            character = '_';
        }
    }
    return value;
}

std::string table_name(const std::string& prefix) {
    return sanitize_table_part(prefix) + '_' + std::string{kTableSuffix};
}

std::string hex_component(std::string_view value) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string encoded;
    encoded.reserve(value.size() * 2U);
    for(const auto character : value) {
        const auto byte = static_cast<unsigned char>(character);
        encoded.push_back(digits[byte >> 4U]);
        encoded.push_back(digits[byte & 0x0fU]);
    }
    return encoded;
}

std::string state_key(const LexicalIndexDescriptor& descriptor) {
    return "flat-v2" + std::string(1, kKeySeparator)
        + hex_component(descriptor.ref.scope_id.value())
        + std::string(1, kKeySeparator)
        + std::to_string(static_cast<std::uint16_t>(descriptor.ref.projection_kind));
}

std::string legacy_state_key(const LexicalIndexDescriptor& descriptor) {
    return "flat-v1" + std::string(1, kKeySeparator)
        + hex_component(descriptor.ref.scope_id.value())
        + std::string(1, kKeySeparator)
        + std::to_string(static_cast<std::uint16_t>(descriptor.ref.projection_kind));
}

struct PayloadDecodeLimits final {
    std::size_t max_active_units = 100'000U;
    std::size_t max_total_tokens = 4'000'000U;
    std::size_t max_dictionary_entries = 4'000'000U;
    std::size_t max_token_bytes = 4'096U;
    std::size_t max_layout_versions = 256U;
};

void append_epoch(std::string& payload, const LexicalStatisticsEpoch& epoch) {
    const auto& bytes = epoch.bytes();
    payload.append(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

LexicalStatisticsEpoch read_epoch(PayloadReader& reader) {
    const auto text = reader.read_string();
    if(text.size() != 16U) {
        throw std::runtime_error("persistent lexical payload has an invalid epoch");
    }
    std::array<std::uint8_t, 16> bytes{};
    std::memcpy(bytes.data(), text.data(), bytes.size());
    return LexicalStatisticsEpoch{bytes};
}

void append_descriptor(std::string& payload, const LexicalIndexDescriptor& descriptor) {
    append_string(payload, descriptor.ref.scope_id.value());
    append_u32(payload, static_cast<std::uint16_t>(descriptor.ref.projection_kind));
    std::string epoch;
    epoch.reserve(16U);
    append_epoch(epoch, descriptor.ref.statistics_epoch);
    append_string(payload, epoch);
    append_string(payload, descriptor.projection_schema_id);
    append_u32(payload, descriptor.projection_schema_version);
    append_string(payload, descriptor.tokenizer_fingerprint);
    append_string(payload, descriptor.normalization_fingerprint);
    append_u32(payload, static_cast<std::uint32_t>(descriptor.supported_posting_layout_versions.size()));
    for(const auto version : descriptor.supported_posting_layout_versions) {
        append_u32(payload, version);
    }
}

LexicalIndexDescriptor read_descriptor(
    PayloadReader& reader,
    const PayloadDecodeLimits& limits
) {
    LexicalIndexDescriptor descriptor;
    descriptor.ref.scope_id = ScopeId{reader.read_string()};
    descriptor.ref.projection_kind = static_cast<ProjectionKind>(reader.read_u32());
    descriptor.ref.statistics_epoch = read_epoch(reader);
    descriptor.projection_schema_id = reader.read_string();
    descriptor.projection_schema_version = reader.read_u32();
    descriptor.tokenizer_fingerprint = reader.read_string();
    descriptor.normalization_fingerprint = reader.read_string();
    const auto count = reader.read_u32();
    if(count > limits.max_layout_versions || count > reader.remaining() / 3U) {
        throw std::runtime_error("persistent lexical descriptor layout count exceeds limits");
    }
    descriptor.supported_posting_layout_versions.reserve(count);
    for(std::uint32_t index = 0; index < count; ++index) {
        descriptor.supported_posting_layout_versions.push_back(reader.read_u32());
    }
    return descriptor;
}

void append_unit(std::string& payload, const FlatLexicalUnitInput& input) {
    append_string(payload, input.scope_id.value());
    append_u64(payload, input.unit_id.value());
    append_u32(payload, static_cast<std::uint16_t>(input.projection_kind));
    append_string(payload, input.resource_id.value());
    append_u64(payload, input.resource_generation);
    append_u64(payload, input.unit_revision);
    append_u64(payload, input.projection_version.unit_revision_at_build);
    append_u64(payload, input.projection_version.projection_revision);
    append_u64(payload, input.projection_version.derivation_generation);
    append_string(payload, input.projection_version.derivation_fingerprint);
    append_u32(payload, static_cast<std::uint32_t>(input.normalized_tokens.size()));
    for(const auto& token : input.normalized_tokens) {
        append_string(payload, token);
    }
}

FlatLexicalUnitInput read_unit(
    PayloadReader& reader,
    const PayloadDecodeLimits& limits,
    std::size_t& total_tokens
) {
    FlatLexicalUnitInput input;
    input.scope_id = ScopeId{reader.read_string()};
    input.unit_id = KnowledgeUnitId{reader.read_u64()};
    input.projection_kind = static_cast<ProjectionKind>(reader.read_u32());
    input.resource_id = ResourceId{reader.read_string()};
    input.resource_generation = reader.read_u64();
    input.unit_revision = reader.read_u64();
    input.projection_version.unit_revision_at_build = reader.read_u64();
    input.projection_version.projection_revision = reader.read_u64();
    input.projection_version.derivation_generation = reader.read_u64();
    input.projection_version.derivation_fingerprint = reader.read_string();
    const auto token_count = reader.read_u32();
    if(token_count > limits.max_total_tokens - total_tokens
        || token_count > reader.remaining() / 3U) {
        throw std::runtime_error("persistent lexical unit token count exceeds limits");
    }
    input.normalized_tokens.reserve(token_count);
    for(std::uint32_t index = 0; index < token_count; ++index) {
        input.normalized_tokens.push_back(reader.read_string(limits.max_token_bytes));
    }
    total_tokens += token_count;
    return input;
}

struct StoredState final {
    LexicalIndexDescriptor descriptor;
    LexicalActiveSnapshot snapshot;
    LexicalPublicationSequence publication_sequence;
    std::vector<std::pair<std::string, TokenId>> token_dictionary;
    TokenId next_token_id{1};
    std::vector<FlatLexicalUnitInput> units;
};

std::string serialize_state(const StoredState& state) {
    std::string payload;
    append_string(payload, kPayloadVersion);
    append_descriptor(payload, state.descriptor);
    std::string epoch;
    epoch.reserve(16U);
    append_epoch(epoch, state.snapshot.statistics_epoch);
    append_string(payload, epoch);
    append_u64(payload, state.snapshot.statistics_generation);
    append_u32(payload, state.snapshot.posting_layout_version);
    append_u64(payload, state.publication_sequence.value());
    append_u32(payload, static_cast<std::uint32_t>(state.token_dictionary.size()));
    for(const auto& entry : state.token_dictionary) {
        append_string(payload, entry.first);
        append_u64(payload, entry.second.value());
    }
    append_u64(payload, state.next_token_id.value());
    append_u32(payload, static_cast<std::uint32_t>(state.units.size()));
    for(const auto& unit : state.units) {
        append_unit(payload, unit);
    }
    return payload;
}

StoredState deserialize_state(
    std::string_view payload,
    const PayloadDecodeLimits& limits
) {
    PayloadReader reader{payload};
    if(reader.read_string() != kPayloadVersion) {
        throw std::runtime_error("unsupported persistent lexical payload version");
    }
    StoredState state;
    state.descriptor = read_descriptor(reader, limits);
    state.snapshot.statistics_epoch = read_epoch(reader);
    state.snapshot.statistics_generation = reader.read_u64();
    state.snapshot.posting_layout_version = reader.read_u32();
    state.publication_sequence = LexicalPublicationSequence{reader.read_u64()};
    const auto dictionary_count = reader.read_u32();
    if(dictionary_count > limits.max_dictionary_entries
        || dictionary_count > reader.remaining() / 6U) {
        throw std::runtime_error("persistent lexical dictionary count exceeds limits");
    }
    state.token_dictionary.reserve(dictionary_count);
    for(std::uint32_t remaining = dictionary_count; remaining != 0; --remaining) {
        const auto text = reader.read_string(limits.max_token_bytes);
        state.token_dictionary.emplace_back(text, TokenId{reader.read_u64()});
    }
    state.next_token_id = TokenId{reader.read_u64()};
    const auto unit_count = reader.read_u32();
    if(unit_count > limits.max_active_units || unit_count > reader.remaining() / 3U) {
        throw std::runtime_error("persistent lexical unit count exceeds limits");
    }
    state.units.reserve(unit_count);
    std::size_t total_tokens = 0;
    for(std::uint32_t index = 0; index < unit_count; ++index) {
        state.units.push_back(read_unit(reader, limits, total_tokens));
    }
    reader.require_end();
    if(!is_valid_lexical_index_descriptor(state.descriptor)
        || !is_valid_lexical_active_snapshot(state.snapshot)
        || state.publication_sequence.empty()
        || state.next_token_id.empty()
        || state.snapshot.statistics_epoch != state.descriptor.ref.statistics_epoch) {
        throw std::runtime_error("persistent lexical payload failed admission");
    }
    std::map<std::string, TokenId> texts;
    std::map<TokenId, std::string> ids;
    for(const auto& entry : state.token_dictionary) {
        if(entry.first.empty() || entry.second.empty()
            || entry.second.value() >= state.next_token_id.value()
            || !texts.emplace(entry.first, entry.second).second
            || !ids.emplace(entry.second, entry.first).second) {
            throw std::runtime_error("persistent lexical token dictionary failed admission");
        }
    }
    for(const auto& unit : state.units) {
        if(!is_valid_flat_lexical_unit_input(unit)
            || unit.scope_id != state.descriptor.ref.scope_id
            || unit.projection_kind != state.descriptor.ref.projection_kind) {
            throw std::runtime_error("persistent lexical unit failed admission");
        }
        for(const auto& token : unit.normalized_tokens) {
            if(texts.find(token) == texts.end()) {
                throw std::runtime_error("persistent lexical active token is absent from dictionary");
            }
        }
    }
    return state;
}

StoredState empty_state(const LexicalIndexDescriptor& descriptor) {
    if(!is_valid_lexical_index_descriptor(descriptor)) {
        throw std::invalid_argument("invalid persistent lexical index descriptor");
    }
    if(descriptor.ref.projection_kind != ProjectionKind::Original) {
        throw std::invalid_argument("persistent flat lexical index supports Original only");
    }
    StoredState state;
    state.descriptor = descriptor;
    state.snapshot.statistics_epoch = descriptor.ref.statistics_epoch;
    state.snapshot.statistics_generation = 1;
    state.snapshot.posting_layout_version = descriptor.supported_posting_layout_versions.front();
    state.publication_sequence = LexicalPublicationSequence{1};
    state.next_token_id = TokenId{1};
    return state;
}

void validate_descriptor_match(
    const LexicalIndexDescriptor& expected,
    const LexicalIndexDescriptor& actual
) {
    if(expected.ref != actual.ref
        || expected.projection_schema_id != actual.projection_schema_id
        || expected.projection_schema_version != actual.projection_schema_version
        || expected.tokenizer_fingerprint != actual.tokenizer_fingerprint
        || expected.normalization_fingerprint != actual.normalization_fingerprint
        || expected.supported_posting_layout_versions != actual.supported_posting_layout_versions) {
        throw std::runtime_error("persistent lexical descriptor mismatch");
    }
}

void validate_replay_header(const StoredState& state) {
    // Decode has admitted row shape, limits, membership and dictionary
    // bijection/high-water. Both replay paths require an Original, supported
    // layout and the text order of the writer's exported dictionary.
    if(state.descriptor.ref.projection_kind != ProjectionKind::Original) {
        throw std::invalid_argument("flat lexical index supports only the Original projection");
    }
    const auto& layouts = state.descriptor.supported_posting_layout_versions;
    if(std::find(layouts.begin(), layouts.end(), state.snapshot.posting_layout_version)
            == layouts.end()) {
        throw std::invalid_argument("unsupported lexical posting layout");
    }
    const auto& dictionary = state.token_dictionary;
    if(!std::is_sorted(dictionary.begin(), dictionary.end(),
            [](const auto& a, const auto& b) { return a.first < b.first; })) {
        throw std::runtime_error("persistent lexical token dictionary failed replay validation");
    }
}

FlatLexicalIndex rebuild_index(const StoredState& state) {
    validate_replay_header(state);
    FlatLexicalIndex index{state.descriptor, state.snapshot.posting_layout_version};
    index.restore_token_dictionary_for_storage(
        state.token_dictionary, state.next_token_id);
    for(const auto& unit : state.units) {
        index.upsert(unit);
    }
    index.restore_active_snapshot_for_storage(state.snapshot);
    if(index.next_token_id_for_storage() != state.next_token_id
        || index.token_dictionary_for_storage() != state.token_dictionary) {
        throw std::runtime_error("persistent lexical token dictionary failed replay validation");
    }
    return index;
}

LexicalReadFrontier make_frontier(const StoredState& state) {
    LexicalReadFrontier frontier;
    frontier.publication_sequence = state.publication_sequence;
    frontier.active_snapshot = state.snapshot;
    frontier.index_descriptor = state.descriptor;
    // The lexical DBI does not own canonical units, projections, or manifests.
    // Keep the captured lexical rows pinned, but fail closed for an Exact route
    // until a coordinator supplies those additional observations in the same
    // transaction.
    frontier.consistency = LexicalReadConsistency::NonLinearizable;
    if(!is_valid_lexical_read_frontier(frontier)) {
        throw std::runtime_error("persistent lexical frontier failed admission");
    }
    return frontier;
}

mdbx_detail::SelectedPersistentLexicalView materialize_selected(
    const StoredState& state,
    const std::vector<Token>& query_terms,
    std::size_t payload_bytes,
    std::uint64_t max_postings_constructed = std::numeric_limits<std::uint64_t>::max()
) {
    validate_replay_header(state);
    const auto& dictionary = state.token_dictionary;

    mdbx_detail::SelectedPersistentLexicalView view;
    view.frontier = make_frontier(state);
    view.work.payload_bytes = payload_bytes;
    view.work.decoded_rows = state.units.size();
    std::map<std::string_view, std::size_t> slots;
    std::vector<TokenId> ids;
    for(const auto& term : query_terms) {
        const auto found = std::lower_bound(dictionary.begin(), dictionary.end(),
            std::string_view{term.text}, [](const auto& entry, std::string_view text) {
                return std::string_view{entry.first} < text;
            });
        if(found != dictionary.end() && found->first == term.text &&
                slots.emplace(found->first, ids.size()).second) {
            ids.push_back(found->second);
            view.token_ids.emplace(found->first, found->second);
            view.terms.try_emplace(found->second);
        }
    }

    std::map<KnowledgeUnitId, const FlatLexicalUnitInput*> seen;
    std::vector<std::uint32_t> frequencies(ids.size());
    std::vector<std::size_t> touched;
    touched.reserve(ids.size());
    for(const auto& unit : state.units) {
        const auto length = static_cast<std::uint32_t>(unit.normalized_tokens.size());
        view.work.decoded_tokens += length;
        const auto inserted = seen.emplace(unit.unit_id, &unit);
        if(!inserted.second) {
            flat_lexical_detail::require_replay_noop(*inserted.first->second, unit);
            continue;
        }
        // uint32 framing bounds per-unit TF by length and DF by row count.
        // Total length and any CF (also off-query) are at most
        // (2^32-1)^2 < UINT64_MAX, before the tighter configured limits.
        // Replay starts generation at one and advances only on a new unit.
        view.collection.total_token_count += length;
        for(const auto& token : unit.normalized_tokens) {
            const auto term = slots.find(token);
            if(term == slots.end()) continue;
            const auto slot = term->second;
            if(frequencies[slot]++ == 0) touched.push_back(slot);
        }
        if(touched.size() > max_postings_constructed - view.work.postings_constructed) {
            throw ProjectionAwareLexicalRetrievalBudgetExceeded(
                "selective lexical posting construction exceeds operation budget");
        }
        if(!touched.empty()) {
            view.units.emplace(unit.unit_id, mdbx_detail::SelectedPersistentLexicalView::Unit{
                unit.resource_id, unit.resource_generation, unit.unit_revision,
                unit.projection_version, length});
        }
        for(const auto slot : touched) {
            const auto id = ids[slot];
            auto& term = view.terms.at(id);
            const auto frequency = frequencies[slot];
            if(!term.statistics) term.statistics = FlatLexicalTokenStats{id, 0, 0};
            ++term.statistics->document_frequency;
            term.statistics->collection_frequency += frequency;
            term.postings.push_back({id, unit.unit_id, unit.resource_id,
                unit.resource_generation, unit.projection_version, frequency});
            ++view.work.postings_constructed;
            frequencies[slot] = 0;
        }
        touched.clear();
    }

    view.collection.unit_count = seen.size();
    for(auto& entry : view.terms) {
        auto& postings = entry.second.postings;
        std::sort(postings.begin(), postings.end(), [](const auto& a, const auto& b) {
            return a.unit_id < b.unit_id;
        });
    }
    return view;
}

bool matches_reference_publication(
    const StoredState& state,
    const std::map<KnowledgeUnitId, FlatLexicalUnitInput>& expected
) {
    if(state.units.size() != expected.size()) return false;
    std::set<KnowledgeUnitId> seen;
    for(const auto& row : state.units) {
        const auto it = expected.find(row.unit_id);
        if(it == expected.end() || !seen.insert(row.unit_id).second) return false;
        const auto& canonical = it->second;
        if(row.scope_id != canonical.scope_id || row.unit_id != canonical.unit_id ||
           row.projection_kind != canonical.projection_kind ||
           row.resource_id != canonical.resource_id ||
           row.resource_generation != canonical.resource_generation ||
           row.unit_revision != canonical.unit_revision ||
           !mdbx_detail::same_projection_version(row.projection_version, canonical.projection_version) ||
           row.normalized_tokens != canonical.normalized_tokens) return false;
    }
    return true;
}

} // namespace

class MdbxPersistentLexicalIndex::Impl final {
public:
    explicit Impl(MdbxPersistentLexicalIndexOptions options)
        : descriptor(std::move(options.descriptor)),
          context(options.context ? std::move(options.context)
                                  : MdbxStorageContext::open(
                                      std::move(options.path),
                                      options.relative_to_exe,
                                      options.max_dbs)),
          table(context->connection(), table_name(options.table_prefix)),
          key(state_key(descriptor)),
          legacy_key(legacy_state_key(descriptor)),
          max_payload_bytes(options.max_payload_bytes),
          max_active_units(options.max_active_units),
          max_total_tokens(options.max_total_tokens),
          max_dictionary_entries(options.max_dictionary_entries),
          max_token_bytes(options.max_token_bytes),
          max_layout_versions(options.max_layout_versions) {
        if(!is_valid_lexical_index_descriptor(descriptor)) {
            throw std::invalid_argument("invalid persistent lexical index descriptor");
        }
        validate_descriptor_limits(descriptor);
        auto txn = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        const auto stored = table.find(key, txn);
        if(stored) {
            (void)decode_state(*stored);
        } else if(table.find(legacy_key, txn)) {
            throw std::runtime_error(
                "legacy flat-v1 lexical state requires quiesced rebuild");
        }
    }

    template<typename Transaction>
    StoredState read_state(Transaction& txn) const {
        const auto stored = table.find(key, txn);
        if(!stored) {
            return empty_state(descriptor);
        }
        return decode_state(*stored);
    }

    StoredState decode_state(std::string_view bytes) const {
        if(bytes.size() > max_payload_bytes) {
            throw std::runtime_error("persistent lexical payload exceeds configured limit");
        }
        auto state = deserialize_state(bytes, decode_limits());
        validate_descriptor_match(descriptor, state.descriptor);
        validate_state_limits(state);
        return state;
    }

    StoredState read_state_bounded(
        MDBX_txn* transaction,
        std::size_t* payload_bytes = nullptr,
        std::size_t operation_limit = std::numeric_limits<std::size_t>::max()) const {
        MDBX_dbi dbi;
        mdbxc::check_mdbx(mdbx_dbi_open(transaction, table.dbi_name().c_str(),
                                       MDBX_DB_DEFAULTS, &dbi),
                         "Failed to open persistent lexical table");
        mdbxc::SerializeScratch scratch;
        const auto persisted_key = mdbxc::serialize_key(key, scratch);
        MDBX_val value{};
        const auto status = mdbx_get(transaction, dbi, &persisted_key, &value);
        if(status == MDBX_NOTFOUND) {
            if(payload_bytes) *payload_bytes = 0;
            return empty_state(descriptor);
        }
        mdbxc::check_mdbx(status, "Failed to retrieve persistent lexical state");
        // Check the mapped value size before decoding or allocating its rows.
        // No view into MDBX escapes this call.
        if(payload_bytes) *payload_bytes = value.iov_len;
        if(value.iov_len > operation_limit) {
            throw ProjectionAwareLexicalRetrievalBudgetExceeded(
                "persistent lexical mapped payload exceeds operation budget");
        }
        return decode_state({static_cast<const char*>(value.iov_base), value.iov_len});
    }

    mdbx_detail::OwnedPersistentLexicalView materialize(const StoredState& state) {
        auto index = rebuild_index(state);
        if(statistics_fault != FlatLexicalStatisticsFaultPoint::None) {
            index.apply_statistics_fault_for_testing(statistics_fault_token, statistics_fault);
            statistics_fault = FlatLexicalStatisticsFaultPoint::None;
        }
        return {std::move(index), make_frontier(state)};
    }

    void validate_state_limits(const StoredState& state) const {
        validate_descriptor_limits(state.descriptor);
        if(state.units.size() > max_active_units
            || state.token_dictionary.size() > max_dictionary_entries) {
            throw std::runtime_error("persistent lexical state exceeds configured limits");
        }
        std::size_t total_tokens = 0;
        for(const auto& unit : state.units) {
            if(unit.normalized_tokens.size() > max_total_tokens - total_tokens) {
                throw std::runtime_error("persistent lexical token count exceeds configured limit");
            }
            total_tokens += unit.normalized_tokens.size();
            for(const auto& token : unit.normalized_tokens) {
                if(token.size() > max_token_bytes) {
                    throw std::runtime_error("persistent lexical token exceeds configured limit");
                }
            }
        }
        for(const auto& token : state.token_dictionary) {
            if(token.first.size() > max_token_bytes || token.second.empty()) {
                throw std::runtime_error("persistent lexical dictionary exceeds configured limits");
            }
        }
    }

    void validate_descriptor_limits(const LexicalIndexDescriptor& value) const {
        if(value.supported_posting_layout_versions.size() > max_layout_versions) {
            throw std::invalid_argument(
                "persistent lexical descriptor layout count exceeds configured limit");
        }
    }

    [[nodiscard]] PayloadDecodeLimits decode_limits() const noexcept {
        return PayloadDecodeLimits{
            max_active_units,
            max_total_tokens,
            max_dictionary_entries,
            max_token_bytes,
            max_layout_versions
        };
    }

    void validate_input_limits(const FlatLexicalUnitInput& input,
                               const StoredState& state) const {
        if(input.normalized_tokens.size() > max_total_tokens) {
            throw std::runtime_error("persistent lexical input exceeds token limit");
        }
        for(const auto& token : input.normalized_tokens) {
            if(token.size() > max_token_bytes) {
                throw std::runtime_error("persistent lexical token exceeds configured limit");
            }
        }
        std::map<std::string, bool> prospective_dictionary_entries;
        for(const auto& token : input.normalized_tokens) {
            if(state.token_dictionary.end() == std::find_if(
                state.token_dictionary.begin(), state.token_dictionary.end(),
                [&token](const auto& entry) { return entry.first == token; })) {
                prospective_dictionary_entries.emplace(token, true);
            }
        }
        if(state.token_dictionary.size() > max_dictionary_entries
            || prospective_dictionary_entries.size()
                > max_dictionary_entries - state.token_dictionary.size()) {
            throw std::runtime_error("persistent lexical dictionary limit exceeded");
        }
        const auto existing = std::find_if(state.units.begin(), state.units.end(),
            [&input](const FlatLexicalUnitInput& unit) {
                return unit.unit_id == input.unit_id;
            });
        const auto unit_count = state.units.size()
            + (existing == state.units.end() ? 1U : 0U);
        if(unit_count > max_active_units) {
            throw std::runtime_error("persistent lexical active unit limit exceeded");
        }
        std::size_t total_tokens = 0;
        for(const auto& unit : state.units) {
            if(existing != state.units.end() && unit.unit_id == input.unit_id) {
                continue;
            }
            if(unit.normalized_tokens.size() > max_total_tokens - total_tokens) {
                throw std::runtime_error("persistent lexical token count exceeds configured limit");
            }
            total_tokens += unit.normalized_tokens.size();
        }
        if(input.normalized_tokens.size() > max_total_tokens - total_tokens) {
            throw std::runtime_error("persistent lexical token count exceeds configured limit");
        }
    }

    LexicalIndexDescriptor descriptor;
    std::shared_ptr<MdbxStorageContext> context;
    mdbxc::KeyValueTable<std::string, std::string> table;
    std::string key;
    std::string legacy_key;
    std::size_t max_payload_bytes;
    std::size_t max_active_units;
    std::size_t max_total_tokens;
    std::size_t max_dictionary_entries;
    std::size_t max_token_bytes;
    std::size_t max_layout_versions;
    MdbxPersistentLexicalIndexFaultPoint failure =
        MdbxPersistentLexicalIndexFaultPoint::None;
    TokenId statistics_fault_token;
    FlatLexicalStatisticsFaultPoint statistics_fault =
        FlatLexicalStatisticsFaultPoint::None;
};

MdbxPersistentLexicalIndex::MdbxPersistentLexicalIndex(
    MdbxPersistentLexicalIndexOptions options
) : m_impl(std::make_unique<Impl>(std::move(options))) {}

MdbxPersistentLexicalIndex::~MdbxPersistentLexicalIndex() = default;

const LexicalIndexDescriptor& MdbxPersistentLexicalIndex::descriptor() const noexcept {
    return m_impl->descriptor;
}

LexicalActiveSnapshot MdbxPersistentLexicalIndex::active_snapshot() const {
    auto txn = m_impl->context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    return m_impl->read_state(txn).snapshot;
}

LexicalPublicationSequence MdbxPersistentLexicalIndex::publication_sequence() const {
    auto txn = m_impl->context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    return m_impl->read_state(txn).publication_sequence;
}

void MdbxPersistentLexicalIndex::upsert(
    FlatLexicalUnitInput input,
    std::optional<FlatLexicalExpectedState> expected_current
) {
    auto txn = m_impl->context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
    auto state = m_impl->read_state(txn);
    m_impl->validate_input_limits(input, state);
    auto index = rebuild_index(state);
    const auto before_generation = state.snapshot.statistics_generation;
    const auto before_publication = state.publication_sequence.value();
    index.upsert(input, expected_current);

    bool changed = true;
    for(const auto& current : state.units) {
        if(current.unit_id == input.unit_id) {
            changed = current.normalized_tokens != input.normalized_tokens
                || current.resource_id != input.resource_id
                || current.resource_generation != input.resource_generation
                || current.unit_revision != input.unit_revision
                || current.projection_version.unit_revision_at_build
                    != input.projection_version.unit_revision_at_build
                || current.projection_version.projection_revision
                    != input.projection_version.projection_revision
                || current.projection_version.derivation_generation
                    != input.projection_version.derivation_generation
                || current.projection_version.derivation_fingerprint
                    != input.projection_version.derivation_fingerprint;
            break;
        }
    }
    if(!changed) {
        return;
    }
    auto existing = std::find_if(state.units.begin(), state.units.end(),
        [&input](const FlatLexicalUnitInput& current) {
            return current.unit_id == input.unit_id;
        });
    if(existing == state.units.end()) {
        state.units.push_back(std::move(input));
    } else {
        *existing = std::move(input);
    }
    if(before_generation == std::numeric_limits<std::uint64_t>::max()
        || before_publication == std::numeric_limits<std::uint64_t>::max()) {
        throw std::overflow_error("persistent lexical generation exhausted");
    }
    state.snapshot.statistics_generation = before_generation + 1U;
    state.publication_sequence = LexicalPublicationSequence{before_publication + 1U};
    state.snapshot.statistics_epoch = descriptor().ref.statistics_epoch;
    state.token_dictionary = index.token_dictionary_for_storage();
    state.next_token_id = index.next_token_id_for_storage();
    m_impl->validate_state_limits(state);
    const auto payload = serialize_state(state);
    if(payload.size() > m_impl->max_payload_bytes) {
        throw std::runtime_error("persistent lexical payload exceeds configured limit");
    }
    if(m_impl->failure == MdbxPersistentLexicalIndexFaultPoint::BeforeCommit) {
        m_impl->failure = MdbxPersistentLexicalIndexFaultPoint::None;
        throw std::runtime_error("injected persistent lexical interruption");
    }
    m_impl->table.insert_or_assign(m_impl->key, payload, txn);
    if(m_impl->failure == MdbxPersistentLexicalIndexFaultPoint::AfterWriteBeforeCommit) {
        m_impl->failure = MdbxPersistentLexicalIndexFaultPoint::None;
        throw std::runtime_error("injected persistent lexical interruption after write");
    }
    txn.commit();
}

bool MdbxPersistentLexicalIndex::erase(const KnowledgeUnitId& unit_id) {
    auto txn = m_impl->context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
    auto state = m_impl->read_state(txn);
    auto index = rebuild_index(state);
    if(!index.erase(unit_id)) {
        return false;
    }
    state.units.erase(std::remove_if(state.units.begin(), state.units.end(),
        [unit_id](const FlatLexicalUnitInput& unit) { return unit.unit_id == unit_id; }),
        state.units.end());
    if(state.snapshot.statistics_generation == std::numeric_limits<std::uint64_t>::max()
        || state.publication_sequence.value() == std::numeric_limits<std::uint64_t>::max()) {
        throw std::overflow_error("persistent lexical generation exhausted");
    }
    ++state.snapshot.statistics_generation;
    state.publication_sequence = LexicalPublicationSequence{
        state.publication_sequence.value() + 1U};
    state.token_dictionary = index.token_dictionary_for_storage();
    state.next_token_id = index.next_token_id_for_storage();
    m_impl->validate_state_limits(state);
    const auto payload = serialize_state(state);
    if(payload.size() > m_impl->max_payload_bytes) {
        throw std::runtime_error("persistent lexical payload exceeds configured limit");
    }
    m_impl->table.insert_or_assign(m_impl->key, payload, txn);
    if(m_impl->failure == MdbxPersistentLexicalIndexFaultPoint::AfterWriteBeforeCommit) {
        m_impl->failure = MdbxPersistentLexicalIndexFaultPoint::None;
        throw std::runtime_error("injected persistent lexical interruption after write");
    }
    txn.commit();
    return true;
}

void MdbxPersistentLexicalIndex::clear() {
    auto txn = m_impl->context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
    auto state = m_impl->read_state(txn);
    if(state.units.empty()) {
        return;
    }
    if(state.snapshot.statistics_generation == std::numeric_limits<std::uint64_t>::max()
        || state.publication_sequence.value() == std::numeric_limits<std::uint64_t>::max()) {
        throw std::overflow_error("persistent lexical generation exhausted");
    }
    state.units.clear();
    ++state.snapshot.statistics_generation;
    state.publication_sequence = LexicalPublicationSequence{
        state.publication_sequence.value() + 1U};
    m_impl->validate_state_limits(state);
    const auto payload = serialize_state(state);
    if(payload.size() > m_impl->max_payload_bytes) {
        throw std::runtime_error("persistent lexical payload exceeds configured limit");
    }
    m_impl->table.insert_or_assign(m_impl->key, payload, txn);
    if(m_impl->failure == MdbxPersistentLexicalIndexFaultPoint::AfterWriteBeforeCommit) {
        m_impl->failure = MdbxPersistentLexicalIndexFaultPoint::None;
        throw std::runtime_error("injected persistent lexical interruption after write");
    }
    txn.commit();
}

MdbxPersistentLexicalIndexSnapshot MdbxPersistentLexicalIndex::read_snapshot() const {
    auto transaction = std::make_shared<mdbxc::Transaction>(
        m_impl->context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY));
    auto view = m_impl->materialize(m_impl->read_state(*transaction));
    std::shared_ptr<void> transaction_owner{std::move(transaction)};
    return MdbxPersistentLexicalIndexSnapshot{
        std::move(view.index), std::move(view.frontier), std::move(transaction_owner)};
}

void mdbx_detail::require_persistent_read_transaction(
    const MdbxStorageContext& context,
    const mdbxc::Transaction& transaction
) {
    auto* handle = transaction.handle();
    auto* env = context.connection()->env_handle();
    if(!env || !handle || mdbx_txn_env(handle) != env) {
        throw std::invalid_argument("lexical read transaction is inactive or belongs to another environment");
    }
    const auto flags = mdbx_txn_flags(handle);
    if(flags == MDBX_TXN_INVALID || (flags & MDBX_TXN_BLOCKED) != 0 ||
       (flags & MDBX_TXN_RDONLY) == 0 || mdbx_txn_id(handle) == 0) {
        throw std::invalid_argument("lexical read requires an active read-only transaction");
    }
}

mdbx_detail::OwnedPersistentLexicalView mdbx_detail::PersistentLexicalReadAccess::capture(
    const MdbxPersistentLexicalIndex& source,
    const mdbxc::Transaction& transaction
) {
    auto& impl = *source.m_impl;
    require_persistent_read_transaction(*impl.context, transaction);
    return impl.materialize(impl.read_state_bounded(transaction.handle()));
}

bool mdbx_detail::PersistentLexicalReadAccess::matches_namespace(
    const MdbxPersistentLexicalIndex& source,
    const MdbxStorageContext& context,
    std::string_view table_prefix
) {
    const auto& impl = *source.m_impl;
    auto* const env = context.connection()->env_handle();
    return env && impl.context->connection()->env_handle() == env &&
           impl.table.dbi_name() == table_name(std::string{table_prefix});
}

std::optional<mdbx_detail::OwnedPersistentLexicalView>
mdbx_detail::PersistentLexicalReadAccess::capture_matching_publication(
    const MdbxPersistentLexicalIndex& source,
    const mdbxc::Transaction& transaction,
    const std::map<KnowledgeUnitId, FlatLexicalUnitInput>& expected,
    std::size_t max_payload_bytes
) {
    auto& impl = *source.m_impl;
    require_persistent_read_transaction(*impl.context, transaction);
    std::size_t payload_bytes = 0;
    const auto state = impl.read_state_bounded(transaction.handle(), &payload_bytes,
                                               max_payload_bytes);
    if(payload_bytes == 0 || !matches_reference_publication(state, expected)) return std::nullopt;
    return impl.materialize(state);
}

std::optional<mdbx_detail::SelectedPersistentLexicalView>
mdbx_detail::PersistentLexicalReadAccess::capture_matching_selected_publication(
    const MdbxPersistentLexicalIndex& source,
    const mdbxc::Transaction& transaction,
    const std::map<KnowledgeUnitId, FlatLexicalUnitInput>& expected,
    const std::vector<Token>& query_terms,
    std::size_t max_payload_bytes,
    std::uint64_t max_postings_constructed
) {
    auto& impl = *source.m_impl;
    require_persistent_read_transaction(*impl.context, transaction);
    std::size_t payload_bytes = 0;
    const auto state = impl.read_state_bounded(transaction.handle(), &payload_bytes,
                                               max_payload_bytes);
    if(payload_bytes == 0 || !matches_reference_publication(state, expected)) return std::nullopt;
    return materialize_selected(state, query_terms, payload_bytes, max_postings_constructed);
}

mdbx_detail::SelectedPersistentLexicalView mdbx_detail::PersistentLexicalReadAccess::capture_selected(
    const MdbxPersistentLexicalIndex& source,
    const mdbxc::Transaction& transaction,
    const std::vector<Token>& query_terms
) {
    auto& impl = *source.m_impl;
    require_persistent_read_transaction(*impl.context, transaction);
    std::size_t payload_bytes = 0;
    const auto state = impl.read_state_bounded(transaction.handle(), &payload_bytes);
    auto view = materialize_selected(state, query_terms, payload_bytes);
    const auto fault = std::exchange(impl.statistics_fault, FlatLexicalStatisticsFaultPoint::None);
    if(fault == FlatLexicalStatisticsFaultPoint::None) return view;
    const auto term = view.terms.find(impl.statistics_fault_token);
    if(term != view.terms.end() && term->second.statistics) {
        auto& value = term->second.statistics;
        switch(fault) {
        case FlatLexicalStatisticsFaultPoint::None: break;
        case FlatLexicalStatisticsFaultPoint::RemoveTokenStatistics: value.reset(); break;
        case FlatLexicalStatisticsFaultPoint::DocumentFrequencyTooHigh:
            ++value->document_frequency;
            break;
        case FlatLexicalStatisticsFaultPoint::DocumentFrequencyTooLow:
            --value->document_frequency;
            break;
        }
    }
    return view;
}

void MdbxPersistentLexicalIndex::set_failure_injection_for_testing(
    const MdbxPersistentLexicalIndexFaultPoint point
) noexcept {
    m_impl->failure = point;
}

void MdbxPersistentLexicalIndex::set_statistics_fault_for_testing(
    const TokenId token_id,
    const FlatLexicalStatisticsFaultPoint point
) noexcept {
    m_impl->statistics_fault_token = token_id;
    m_impl->statistics_fault = point;
}

} // namespace agent_memory

#endif // AGENT_MEMORY_HAS_MDBX
