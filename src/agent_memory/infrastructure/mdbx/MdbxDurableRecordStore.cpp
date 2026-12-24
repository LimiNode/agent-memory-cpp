#include "MdbxDurableRecordStore.hpp"

#if AGENT_MEMORY_HAS_MDBX
#include <agent_memory/domain/Sha256.hpp>
#include <agent_memory/storage/DurableRecordRecoveryInternal.hpp>
#include <agent_memory/storage/RecordLogicalCharge.hpp>
#include <mdbx_containers/KeyValueTable.hpp>

#include <algorithm>
#include <array>
#include <limits>
#include <map>
#include <string_view>
#include <utility>

namespace agent_memory::experimental {
namespace {

constexpr std::string_view kMarker = "AMDR0002";
constexpr std::size_t kMaxName = 256;
constexpr std::size_t kMaxCount = 1U << 20;
constexpr std::size_t kMaxBytes = 512U * 1024U * 1024U;
constexpr int kMaxKey = 1 + 2 + kMaxName + 8;
constexpr auto kMaxOrdinal = (std::numeric_limits<std::uint64_t>::max)();
constexpr std::size_t kFrontierOutputCharge = sizeof(std::uint64_t);
using Digest = std::array<std::uint8_t, 32>;

struct ReadFailure final { RecordReadStatus status; };
[[noreturn]] void corrupt() { throw ReadFailure{RecordReadStatus::Corrupt}; }

RecordReadStatus storage_status(const mdbxc::MdbxException& error) noexcept {
    switch (error.failure()) {
        case mdbxc::StorageFailure::Corrupt: return RecordReadStatus::Corrupt;
        case mdbxc::StorageFailure::Incompatible: return RecordReadStatus::IncompatibleProfile;
        default: return RecordReadStatus::Unavailable;
    }
}

template<typename Result>
Result refusal(RecordReadStatus status) {
    Result result;
    result.status = status;
    return result;
}

template<typename Result, typename Function>
Result read_call(Function&& operation) {
    try { return operation(); }
    catch (ReadFailure failure) { return refusal<Result>(failure.status); }
    catch (const mdbxc::MdbxException& error) { return refusal<Result>(storage_status(error)); }
    catch (const std::bad_alloc&) { return refusal<Result>(RecordReadStatus::BudgetExhausted); }
    catch (const std::runtime_error&) { return refusal<Result>(RecordReadStatus::Unavailable); }
}

std::string_view bytes(const ByteBuffer& value) noexcept {
    return value.empty() ? std::string_view{} :
        std::string_view(reinterpret_cast<const char*>(value.data()), value.size());
}

std::string_view bytes(const Digest& value) noexcept {
    return {reinterpret_cast<const char*>(value.data()), value.size()};
}

std::string_view bytes(mdbxc::MappedBytes value) noexcept {
    return value.size ? std::string_view(reinterpret_cast<const char*>(value.data), value.size) :
        std::string_view{};
}

mdbxc::MappedBytes mapped(std::string_view value) noexcept {
    return {reinterpret_cast<const unsigned char*>(value.data()), value.size()};
}

ByteBuffer copy_bytes(std::string_view value) {
    if (value.empty()) return {};
    const auto* start = reinterpret_cast<const std::uint8_t*>(value.data());
    return ByteBuffer(start, start + value.size());
}

struct Writer final {
    ByteBuffer data;
    void put(std::string_view value) {
        if (value.empty()) return;
        const auto* start = reinterpret_cast<const std::uint8_t*>(value.data());
        data.insert(data.end(), start, start + value.size());
    }
    void u8(std::uint8_t value) { data.push_back(value); }
    void integer(std::uint64_t value, unsigned width) {
        for (auto i = width; i > 0; --i) u8(static_cast<std::uint8_t>(value >> (8 * (i - 1))));
    }
    void u64(std::uint64_t value) { integer(value, 8); }
    void sized(std::string_view value) { integer(value.size(), 4); put(value); }
    void name(std::string_view value) { integer(value.size(), 2); put(value); }
};

struct Reader final {
    std::string_view data;
    std::string_view take(std::uint64_t count) {
        if (count > data.size()) corrupt();
        const auto result = data.substr(0, static_cast<std::size_t>(count));
        data.remove_prefix(static_cast<std::size_t>(count));
        return result;
    }
    std::uint64_t integer(unsigned width) {
        std::uint64_t result = 0;
        for (unsigned char c : take(width)) result = (result << 8) | c;
        return result;
    }
    std::uint8_t u8() { return static_cast<std::uint8_t>(integer(1)); }
    std::uint64_t u64() { return integer(8); }
    bool flag() {
        auto value = u8();
        if (value > 1) corrupt();
        return value != 0;
    }
    std::string name() {
        const auto size = integer(2);
        if (size == 0 || size > kMaxName) corrupt();
        return std::string(take(size));
    }
    void end() const { if (!data.empty()) corrupt(); }
};

// The descriptor uses the bare domain. All other seals begin with
// the same immutable domain and digest of the complete descriptor.
Sha256Accumulator row_prefix(std::string_view profile) noexcept {
    Sha256Accumulator accumulator;
    accumulator.update("agent_memory.experimental.mdbx.record.v1");
    accumulator.update(profile);
    return accumulator;
}

Digest row_digest(Sha256Accumulator accumulator, char family, std::string_view key,
                  std::string_view body) noexcept {
    accumulator.update({&family, 1});
    const std::array<char, 2> size{static_cast<char>(key.size() >> 8), static_cast<char>(key.size())};
    accumulator.update({size.data(), size.size()});
    accumulator.update(key);
    accumulator.update(body);
    return accumulator.finish();
}

void seal(Writer& writer, const Sha256Accumulator& prefix, char family, std::string_view key) {
    writer.put(bytes(row_digest(prefix, family, key, bytes(writer.data))));
}

Reader unseal(const Sha256Accumulator& prefix, char family, std::string_view key, std::string_view row) {
    if (row.size() < 32) corrupt();
    const auto body = row.substr(0, row.size() - 32);
    if (row.substr(body.size()) != bytes(row_digest(prefix, family, key, body))) corrupt();
    return {body};
}

bool valid_name(std::string_view value) noexcept {
    return !value.empty() && value.size() <= kMaxName;
}

bool valid_digest(const QualifiedRecordDigest& digest) noexcept {
    return valid_name(digest.profile.name) && digest.profile.revision != 0;
}

bool supported(const QualifiedRecordDigest& digest) noexcept {
    return digest.algorithm == RecordDigestAlgorithm::Sha256V1;
}

void put_digest(Writer& writer, const QualifiedRecordDigest& digest) {
    writer.name(digest.profile.name);
    writer.u64(digest.profile.revision);
    writer.u8(static_cast<std::uint8_t>(digest.algorithm));
    writer.put(bytes(digest.bytes));
}

QualifiedRecordDigest get_digest(Reader& reader) {
    QualifiedRecordDigest result;
    result.profile = {reader.name(), reader.u64()};
    result.algorithm = static_cast<RecordDigestAlgorithm>(reader.u8());
    if (!valid_digest(result)) corrupt();
    if (!supported(result)) throw ReadFailure{RecordReadStatus::UnsupportedDigest};
    const auto digest = reader.take(result.bytes.size());
    std::copy(digest.begin(), digest.end(), result.bytes.begin());
    return result;
}

void put_optional(Writer& writer, const std::optional<QualifiedRecordDigest>& digest) {
    writer.u8(static_cast<bool>(digest));
    if (digest) put_digest(writer, *digest);
}

std::optional<QualifiedRecordDigest> get_optional(Reader& reader) {
    return reader.flag() ? std::optional<QualifiedRecordDigest>(get_digest(reader)) : std::nullopt;
}

bool valid_head(const RecordStreamHead& head) noexcept {
    return head.next_sequence != 0 &&
        static_cast<bool>(head.last_digest) == (head.next_sequence != 1) &&
        (!head.last_digest || valid_digest(*head.last_digest));
}

void put_head(Writer& writer, const RecordStreamHead& head) {
    writer.name(head.stream.name);
    writer.u64(head.next_sequence);
    put_optional(writer, head.last_digest);
}

RecordStreamHead get_head(Reader& reader, const ScopeId& scope) {
    RecordStreamHead head{{scope, reader.name()}, reader.u64(), get_optional(reader)};
    if (!valid_head(head)) corrupt();
    return head;
}

void put_ref(Writer& writer, const RecordRef& ref) {
    writer.name(ref.stream.name);
    writer.u64(ref.sequence);
}

RecordRef get_ref(Reader& reader, const ScopeId& scope) {
    RecordRef result{{scope, reader.name()}, reader.u64()};
    if (!result.sequence || result.sequence == kMaxOrdinal) corrupt();
    return result;
}

Writer name_key(char family, std::string_view name, std::optional<std::uint64_t> sequence = {}) {
    Writer result;
    result.u8(static_cast<std::uint8_t>(family));
    result.name(name);
    if (sequence) result.u64(*sequence);
    return result;
}

namespace charge = record_logical_charge;

struct Work final {
    std::size_t rows;
    std::size_t remaining_bytes;
    void consume(std::size_t key, std::size_t value) {
        if (!rows || key > remaining_bytes || value > remaining_bytes - key)
            throw ReadFailure{RecordReadStatus::BudgetExhausted};
        --rows;
        remaining_bytes -= key + value;
    }
};

using PhysicalTable = mdbxc::KeyValueTable<std::string, std::string>;
struct RecordTxn final {
    const mdbxc::Transaction& guard;
    const std::vector<PhysicalTable>& tables;

    RecordTxn(const mdbxc::Transaction& input, const std::vector<PhysicalTable>& handles)
        : guard(input), tables(handles) {}
};

void check_read(mdbxc::ReadStatus status) {
    if (status == mdbxc::ReadStatus::LimitExceeded)
        throw ReadFailure{RecordReadStatus::BudgetExhausted};
    if (status != mdbxc::ReadStatus::Complete && status != mdbxc::ReadStatus::Stopped)
        throw ReadFailure{RecordReadStatus::Unavailable};
}

template<typename Visitor>
bool get(const RecordTxn& tx, std::size_t table, std::string_view key, Work& work, Visitor&& visit) {
    mdbxc::ReadBudget budget({SIZE_MAX, SIZE_MAX, work.rows, work.remaining_bytes, 1});
    const auto status = tx.tables[table].with_bytes(mapped(key), budget, [&](mdbxc::MappedBytes value) {
        work.consume(key.size(), value.size);
        visit(bytes(value));
        return true;
    }, tx.guard);
    if (status == mdbxc::ReadStatus::NotFound) {
        work.consume(key.size(), 0);
        return false;
    }
    check_read(status);
    return true;
}

template<typename Visitor>
void for_each_row(const RecordTxn& tx, std::size_t table, Work& work, Visitor&& visit) {
    mdbxc::ReadBudget budget({SIZE_MAX, SIZE_MAX, work.rows, work.remaining_bytes, work.rows + 1});
    check_read(tx.tables[table].scan_prefix({}, budget, [&](auto key, auto value) {
        work.consume(key.size, value.size);
        visit(bytes(key), bytes(value));
        return true;
    }, tx.guard));
}

void put(const RecordTxn& tx, std::size_t table, std::string_view key, const Writer& writer, bool replace = false) {
    const auto value = mapped(bytes(writer.data));
    const auto& binding = tx.tables[table];
    const bool inserted = replace ? binding.store_bytes(mapped(key), value, tx.guard) :
        binding.insert_bytes(mapped(key), value, tx.guard);
    if (!inserted) corrupt();
}

bool key_has_prefix(const RecordTxn& tx, std::size_t table, std::string_view key,
                    std::string_view prefix, Work& work) {
    // The existing guard budget charges this boundary key only. Never
    // decode or copy a value belonging to an unrelated stream.
    mdbxc::ReadBudget budget({SIZE_MAX, SIZE_MAX, 1, SIZE_MAX, 1});
    bool found = false, match = false;
    check_read(tx.tables[table].scan_from(mapped(key), budget, [&](auto actual, auto) {
        work.consume(actual.size, 0);
        found = true;
        match = bytes(actual).substr(0, prefix.size()) == prefix;
        return false;
    }, tx.guard));
    if (!found) work.consume(key.size(), 0);
    return match;
}

bool valid_limits(const RecordReadLimits& limits) noexcept {
    return limits.max_items <= kMaxCount && limits.max_work_items <= kMaxCount &&
        limits.max_output_bytes <= kMaxBytes && limits.max_work_bytes <= kMaxBytes;
}

bool allows_frontier_verification(const RecordReadLimits& limits) noexcept {
    return limits.max_items != 0 && limits.max_output_bytes >= kFrontierOutputCharge &&
        limits.max_work_items != 0 && limits.max_work_bytes != 0;
}

} // namespace

RecordProfileError::RecordProfileError(RecordProfileRefusal status, const char* message)
    : std::runtime_error(message), m_status(status) {}

struct MdbxDurableRecordStore::Impl final {
    struct State final {
        std::uint64_t frontier = 0;
        std::uint64_t stream_count = 0;
        std::uint64_t record_count = 0;
        std::uint64_t retained_bytes = 0;
    };

    struct VerifiedRow final {
        // The metadata has no owning payload. Use it for chain/receipt checks
        // and materialize only an admitted result, inside the mapped callback.
        StoredRecord metadata;
        std::string_view payload;
        std::uint64_t ordinal;

        std::size_t output_charge() const noexcept {
            return charge::record_charge(metadata.envelope, metadata.membership.batch, payload.size());
        }

        StoredRecord materialize() && {
            metadata.envelope.canonical_payload = copy_bytes(payload);
            return std::move(metadata);
        }
    };

    MdbxDurableRecordOptions options;
    ByteBuffer descriptor;
    Sha256Accumulator bound_prefix;
    std::array<std::string, 3> table_names;
    std::vector<PhysicalTable> tables;
    std::shared_ptr<const void> instance = std::make_shared<const bool>(true);
    void (*write_checkpoint)(WriteStage) = nullptr;
    bool break_native_commit = false;

    static constexpr std::string_view kDescriptorKey = "D";
    static constexpr std::string_view kStateKey = "S";

    explicit Impl(MdbxDurableRecordOptions input, RecordProfileOpenMode mode) : options(std::move(input)) {
        validate_options();
        Writer encoded;
        encoded.put(kMarker);
        const auto amxr = serialize_external_object_ref_bytes(options.identity.logical_store);
        encoded.sized(bytes(amxr));
        encoded.put({reinterpret_cast<const char*>(options.identity.incarnation.data()),
                     options.identity.incarnation.size()});
        encoded.name(scope().value());
        const auto& limits = options.limits;
        for (auto v : {limits.max_streams, limits.max_records, limits.max_commits, limits.max_record_bytes,
                       limits.max_batch_records, limits.max_expected_heads, limits.max_batch_bytes,
                       limits.max_retained_bytes}) encoded.u64(v);
        seal(encoded, row_prefix({}), 'D', kDescriptorKey);
        descriptor = std::move(encoded.data);
        bound_prefix = row_prefix(bytes(sha256(bytes(descriptor))));
        table_names = {options.table_prefix + "_dr_meta_exp1", options.table_prefix + "_dr_records_exp1",
                       options.table_prefix + "_dr_receipts_exp1"};

        const bool create = mode == RecordProfileOpenMode::CreateOnly;
        bool committing = false;
        try {
            auto transaction = options.context->connection()->transaction(create ?
                mdbxc::TransactionMode::WRITABLE : mdbxc::TransactionMode::READ_ONLY);
            RecordTxn tx{transaction, tables};
            const auto info = inspect(tx);
            const auto connection = options.context->connection();
            std::size_t missing = 0;
            for (const auto& name : table_names) {
                const auto status = connection->inspect_table_for<std::string>(name, transaction).status;
                if (status == mdbxc::TableStatus::Missing) ++missing;
                else if (status != mdbxc::TableStatus::FlagsMatch) throw ReadFailure{RecordReadStatus::IncompatibleProfile};
            }
            if (missing && missing != table_names.size())
                throw RecordProfileError(RecordProfileRefusal::Incompatible, "partial record profile");
            if (!create && missing)
                throw RecordProfileError(RecordProfileRefusal::Missing, "record profile not found");
            if (create && missing) {
                validate_capacity(info, missing);
                const auto initial = encode_state({});
                PhysicalTable::create_only(connection, table_names[0], transaction, {
                    {std::string(kDescriptorKey), std::string(bytes(descriptor))},
                    {std::string(kStateKey), std::string(bytes(initial.data))}
                });
                for (std::size_t i = 1; i < table_names.size(); ++i)
                    PhysicalTable::create_only(connection, table_names[i], transaction);
                committing = true;
            }
            const auto open = [&](const RecordTxn& reading) {
                tables.reserve(table_names.size());
                for (const auto& name : table_names)
                    tables.push_back(PhysicalTable::open_existing(connection, name, reading.guard));
                if (create && !missing)
                    throw RecordProfileError(RecordProfileRefusal::AlreadyExists, "record profile already exists");
                validate_capacity(create ? inspect(reading) : info, 0);
                Work work{2, kMaxExternalObjectRefBytes + 1024};
                static_cast<void>(snapshot(reading, work));
            };
            if (create) {
                if (missing) {
                    transaction.commit();
                    committing = false;
                } else transaction.rollback();
                auto reader = connection->transaction(mdbxc::TransactionMode::READ_ONLY);
                open(RecordTxn{reader, tables});
                reader.commit();
            } else {
                open(tx);
                transaction.commit();
            }
        } catch (ReadFailure failure) {
            throw RecordProfileError(failure.status == RecordReadStatus::IncompatibleProfile ?
                RecordProfileRefusal::Incompatible : RecordProfileRefusal::Corrupt, "record profile validation refused");
        } catch (const mdbxc::MdbxException& error) {
            const auto refusal = committing ? RecordProfileRefusal::Indeterminate :
                error.failure() == mdbxc::StorageFailure::Capacity ? RecordProfileRefusal::Capacity :
                storage_status(error) == RecordReadStatus::IncompatibleProfile ? RecordProfileRefusal::Incompatible :
                storage_status(error) == RecordReadStatus::Corrupt ? RecordProfileRefusal::Corrupt :
                    RecordProfileRefusal::Unavailable;
            throw RecordProfileError(refusal, error.what());
        } catch (const RecordProfileError&) {
            throw;
        } catch (const std::runtime_error&) {
            throw RecordProfileError(committing ? RecordProfileRefusal::Indeterminate :
                RecordProfileRefusal::Unavailable, "record profile transaction failed");
        }
    }

    const ScopeId& scope() const noexcept { return options.limits.scope; }

    template<typename Id>
    bool accepts(const Id& id) const noexcept {
        return id.scope.value() == scope().value() && valid_name(id.name);
    }

    void validate_options() const {
        const auto& name = options.table_prefix;
        const auto& limit = options.limits;
        if (!options.context || !options.context->connection() || name.empty() || name.size() > 64 ||
            name.front() < 'a' || name.front() > 'z' || !valid_name(scope().value()) ||
            !is_valid_record_store_identity(options.identity) ||
            (limit.identity && !(*limit.identity == options.identity)) ||
            limit.max_streams > kMaxCount || limit.max_records > kMaxCount ||
            limit.max_commits > kMaxCount || limit.max_batch_records > kMaxCount ||
            limit.max_expected_heads > kMaxCount || limit.max_record_bytes > kMaxBytes ||
            limit.max_batch_bytes > kMaxBytes || limit.max_retained_bytes > kMaxBytes ||
            options.max_guard_rows > kMaxCount || options.max_guard_bytes > kMaxBytes ||
            options.companion_peak_dbis > kMaxOrdinal - 19)
            throw std::invalid_argument("invalid experimental record profile options");
        for (const char c : name) {
            if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'))
                throw std::invalid_argument("invalid experimental record table prefix");
        }
    }

    mdbxc::EnvironmentInfo inspect(const RecordTxn& tx) const {
        const auto info = options.context->connection()->inspect_environment(tx.guard);
        if (info.read_only || info.relaxed_sync || info.write_map || info.transaction_relaxed_sync)
            throw RecordProfileError(RecordProfileRefusal::Incompatible, "unsupported record MDBX environment");
        if (info.max_key_bytes < kMaxKey)
            throw RecordProfileError(RecordProfileRefusal::Incompatible, "MDBX key limit below record profile minimum");
        return info;
    }

    void validate_capacity(const mdbxc::EnvironmentInfo& info, std::uint64_t missing) const {
        const auto declared = options.companion_peak_dbis + 3;
        if (declared + 16 > info.max_dbs || info.catalog_entries > declared - missing)
            throw RecordProfileError(RecordProfileRefusal::Capacity, "insufficient shared record DBI budget");
    }

    State snapshot(const RecordTxn& tx, Work& work) const {
        if (!get(tx, 0, kDescriptorKey, work, [&](std::string_view row) {
            if (row.substr(0, kMarker.size()) != kMarker)
                throw ReadFailure{RecordReadStatus::IncompatibleProfile};
            static_cast<void>(unseal(row_prefix({}), 'D', kDescriptorKey, row));
            if (row != bytes(descriptor)) throw ReadFailure{RecordReadStatus::IncompatibleProfile};
        })) corrupt();
        State state;
        if (!get(tx, 0, kStateKey, work, [&](std::string_view row) {
            auto value = unseal(bound_prefix, 'S', kStateKey, row);
            state = {value.u64(), value.u64(), value.u64(), value.u64()};
            value.end();
        })) corrupt();
        if (state.frontier > options.limits.max_commits || state.stream_count > options.limits.max_streams ||
            state.record_count > options.limits.max_records || state.retained_bytes > options.limits.max_retained_bytes ||
            state.frontier > state.record_count || state.stream_count > state.record_count ||
            (state.frontier == 0) != (state.record_count == 0) ||
            (state.stream_count == 0) != (state.record_count == 0) ||
            tx.tables[0].count(tx.guard) != state.stream_count + 2 ||
            tx.tables[1].count(tx.guard) != state.record_count ||
            tx.tables[2].count(tx.guard) != state.frontier) corrupt();
        return state;
    }

    Writer encode_state(const State& state) const {
        Writer writer;
        writer.u64(state.frontier);
        writer.u64(state.stream_count);
        writer.u64(state.record_count);
        writer.u64(state.retained_bytes);
        seal(writer, bound_prefix, 'S', kStateKey);
        return writer;
    }

    void write_state(const RecordTxn& tx, const State& state) const {
        put(tx, 0, kStateKey, encode_state(state), true);
    }

    std::optional<RecordCommit> receipt(const RecordTxn& tx, const RecordBatchId& id, const State& state,
                                       Work& work) const {
        const auto key = name_key('B', id.name);
        std::optional<RecordCommit> result;
        get(tx, 2, bytes(key.data), work, [&](std::string_view value) {
            result = decode_receipt(id, bytes(key.data), value, state);
        });
        return result;
    }

    RecordCommit decode_receipt(const RecordBatchId& id, std::string_view key, std::string_view value,
                                 const State& state) const {
        auto row = unseal(bound_prefix, 'B', key, value);
        RecordCommit result;
        result.publication_ordinal = row.u64();
        result.batch = {scope(), row.name()};
        auto guard_count = row.integer(4), ref_count = row.integer(4);
        if (!(result.batch == id) || !result.publication_ordinal ||
            result.publication_ordinal > state.frontier ||
            !guard_count || guard_count > options.limits.max_expected_heads ||
            !ref_count || ref_count > options.limits.max_batch_records ||
            guard_count * 12 + ref_count * 11 > row.data.size()) corrupt();
        result.expected_heads.reserve(static_cast<std::size_t>(guard_count));
        result.ordered_records.reserve(static_cast<std::size_t>(ref_count));
        std::map<std::string_view, std::uint64_t> next;
        for (std::uint64_t i = 0; i < guard_count; ++i) {
            result.expected_heads.push_back(get_head(row, scope()));
            const auto& head = result.expected_heads.back();
            if (!next.emplace(head.stream.name, head.next_sequence).second) corrupt();
        }
        for (std::uint64_t i = 0; i < ref_count; ++i) {
            auto ref = get_ref(row, scope());
            const auto found = next.find(ref.stream.name);
            if (found == next.end() || found->second != ref.sequence) corrupt();
            ++found->second;
            result.ordered_records.push_back(std::move(ref));
        }
        row.end();
        return result;
    }

    void write_receipt(const RecordTxn& tx, const RecordBatch& batch, std::uint64_t ordinal) const {
        const auto key = name_key('B', batch.id.name);
        Writer writer;
        writer.u64(ordinal);
        writer.name(batch.id.name);
        writer.integer(batch.expected_heads.size(), 4);
        writer.integer(batch.appends.size(), 4);
        for (const auto& guard : batch.expected_heads) put_head(writer, guard);
        for (const auto& record : batch.appends) put_ref(writer, record.ref);
        seal(writer, bound_prefix, 'B', bytes(key.data));
        put(tx, 2, bytes(key.data), writer);
    }

    // The view expires at the end of get(). Never re-enter the managed
    // transaction from a callback. Keep only the membership needed to check
    // the receipt afterwards. All visitors below are internal: their results
    // remain provisional until this function succeeds in full.
    template<typename Visitor>
    void read_row(const RecordTxn& tx, const RecordRef& expected, const State& state, Work& work,
                  Visitor&& visit, const RecordCommit* known_receipt = nullptr) const {
        const auto key = name_key('R', expected.stream.name, expected.sequence);
        RecordBatchMembership membership;
        std::uint64_t ordinal = 0;
        const auto verify = [&](const RecordCommit& commit) {
            if (!(commit.batch == membership.batch) || commit.publication_ordinal != ordinal ||
                commit.ordered_records.size() != membership.record_count ||
                !(commit.ordered_records[membership.record_index] == expected)) corrupt();
        };
        if (!get(tx, 1, bytes(key.data), work, [&](std::string_view value) {
            auto row = unseal(bound_prefix, 'R', bytes(key.data), value);
            ordinal = row.u64();
            auto ref = get_ref(row, scope());
            RecordBatchId batch{scope(), row.name()};
            const auto index = row.integer(4), count = row.integer(4);
            auto digest = get_digest(row);
            auto predecessor = get_optional(row);
            const auto size = row.integer(4);
            if (!(ref == expected) || ordinal == 0 || ordinal > state.frontier || index >= count ||
                count > options.limits.max_batch_records || size > options.limits.max_record_bytes) corrupt();
            const auto payload = row.take(size);
            row.end();
            if (sha256(payload) != digest.bytes) corrupt();
            membership = {std::move(batch), static_cast<std::size_t>(index), static_cast<std::size_t>(count)};
            if (known_receipt) verify(*known_receipt);
            visit(VerifiedRow{{{std::move(ref), std::move(digest), {}, std::move(predecessor)}, membership},
                              payload, ordinal});
        })) corrupt();
        if (!known_receipt) {
            const auto commit = receipt(tx, membership.batch, state, work);
            if (!commit) corrupt();
            verify(*commit);
        }
    }

    void write_row(const RecordTxn& tx, const RecordBatch& batch, std::size_t index, std::uint64_t ordinal) const {
        const auto& record = batch.appends[index];
        const auto key = name_key('R', record.ref.stream.name, record.ref.sequence);
        Writer writer;
        writer.data.reserve(record.canonical_payload.size() + 1024);
        writer.u64(ordinal);
        put_ref(writer, record.ref);
        writer.name(batch.id.name);
        writer.integer(index, 4);
        writer.integer(batch.appends.size(), 4);
        put_digest(writer, record.content_digest);
        put_optional(writer, record.predecessor);
        writer.sized(bytes(record.canonical_payload));
        seal(writer, bound_prefix, 'R', bytes(key.data));
        put(tx, 1, bytes(key.data), writer);
    }

    RecordStreamHead declared_head(const RecordTxn& tx, const RecordStreamId& stream, const State& state,
                                   Work& work) const {
        const auto key = name_key('H', stream.name);
        RecordStreamHead result{stream, 1, std::nullopt};
        get(tx, 0, bytes(key.data), work, [&](std::string_view value) {
            auto row = unseal(bound_prefix, 'H', bytes(key.data), value);
            result = get_head(row, scope());
            row.end();
            if (!(result.stream == stream) || result.next_sequence == 1 ||
                result.next_sequence - 1 > state.record_count) corrupt();
        });
        return result;
    }

    void write_head(const RecordTxn& tx, const RecordStreamHead& head) const {
        const auto key = name_key('H', head.stream.name);
        Writer writer;
        put_head(writer, head);
        seal(writer, bound_prefix, 'H', bytes(key.data));
        put(tx, 0, bytes(key.data), writer, true);
    }

    void checkpoint(WriteStage stage) const {
        if (write_checkpoint) write_checkpoint(stage);
    }

    template<typename Visitor>
    RecordStreamHead scan(const RecordTxn& tx, const RecordStreamId& stream, const State& state,
                          Work& work, Visitor&& visit) const {
        auto head = declared_head(tx, stream, state, work);
        std::optional<QualifiedRecordDigest> predecessor;
        std::uint64_t last_ordinal = 0;
        for (std::uint64_t i = 1; i < head.next_sequence; ++i) {
            bool more = false;
            read_row(tx, {stream, i}, state, work, [&](VerifiedRow data) {
                const auto& record = data.metadata.envelope;
                if (!(record.predecessor == predecessor) || data.ordinal < last_ordinal) corrupt();
                if (i + 1 == head.next_sequence && !(record.content_digest == *head.last_digest)) corrupt();
                predecessor = record.content_digest;
                last_ordinal = data.ordinal;
                more = visit(std::move(data));
            });
            if (!more && i + 1 < head.next_sequence) return head;
        }
        const auto prefix = name_key('R', stream.name);
        const auto end = name_key('R', stream.name, head.next_sequence);
        if (key_has_prefix(tx, 1, bytes(end.data), bytes(prefix.data), work)) corrupt();
        return head;
    }

    void verify_receipt(const RecordTxn& tx, const RecordCommit& commit, const State& state, Work& work) const {
        // Verify each original guard at the commit boundary, including streams
        // with no published member. Never substitute the live stream head.
        std::map<std::string_view, std::vector<std::size_t>> members;
        for (std::size_t i = 0; i < commit.ordered_records.size(); ++i)
            members[commit.ordered_records[i].stream.name].push_back(i);
        for (const auto& guard : commit.expected_heads) {
            const auto group = members.find(guard.stream.name);
            const auto* indices = group == members.end() ? nullptr : &group->second;
            const auto last_sequence = indices ? commit.ordered_records[indices->back()].sequence : guard.next_sequence;
            std::size_t matched = 0;
            bool verified_guard = guard.next_sequence == 1;
            const auto head = scan(tx, guard.stream, state, work, [&](const VerifiedRow& data) {
                const auto sequence = data.metadata.envelope.ref.sequence;
                if (sequence == guard.next_sequence - 1) {
                    if (data.ordinal >= commit.publication_ordinal ||
                        !(guard.last_digest == data.metadata.envelope.content_digest)) corrupt();
                    verified_guard = true;
                }
                if (!indices && sequence == guard.next_sequence && data.ordinal <= commit.publication_ordinal)
                    corrupt();
                if (indices && matched < indices->size() &&
                    sequence == commit.ordered_records[(*indices)[matched]].sequence) {
                    if (!(data.metadata.membership.batch == commit.batch) ||
                        data.metadata.membership.record_index != (*indices)[matched] ||
                        data.ordinal != commit.publication_ordinal) corrupt();
                    ++matched;
                }
                return sequence < last_sequence;
            });
            if (!verified_guard || head.next_sequence < guard.next_sequence ||
                (indices && matched != indices->size())) corrupt();
        }
    }
};

MdbxDurableRecordStore::MdbxDurableRecordStore(MdbxDurableRecordOptions options, RecordProfileOpenMode mode)
    : m_impl(std::make_unique<Impl>(std::move(options), mode)) {}

MdbxDurableRecordStore::~MdbxDurableRecordStore() = default;

void MdbxDurableRecordStore::set_write_checkpoint_for_test(void (*checkpoint)(WriteStage),
                                                          bool break_native_commit) noexcept {
    m_impl->write_checkpoint = checkpoint;
    m_impl->break_native_commit = break_native_commit;
}

RecordMutationStatus MdbxDurableRecordStore::append_batch(const RecordBatch& batch) {
    using Status = RecordMutationStatus;
    const auto& store = *m_impl;
    const auto& options = store.options;
    const auto& limits = options.limits;
    bool committing = false;
    try {
        if (!store.accepts(batch.id) || batch.expected_heads.empty() || batch.appends.empty())
            return Status::InvalidRequest;
        if (batch.expected_heads.size() > limits.max_expected_heads || batch.appends.size() > limits.max_batch_records)
            return Status::ResourceLimit;

        struct Guard final {
            const RecordStreamHead* expected;
            std::uint64_t next;
            const std::optional<QualifiedRecordDigest>* predecessor;
            const QualifiedRecordDigest* last = nullptr;
        };
        std::map<std::string_view, Guard> guards;
        charge::Admission logical_charge{charge::receipt_base_charge(batch.id)};
        if (logical_charge.receipt > limits.max_batch_bytes)
            return Status::ResourceLimit;
        for (const auto& guard : batch.expected_heads) {
            if (!store.accepts(guard.stream) || !valid_head(guard) ||
                !guards.emplace(guard.stream.name, Guard{&guard, guard.next_sequence, &guard.last_digest}).second)
                return Status::InvalidRequest;
            if (!charge::add_expected_head(logical_charge, guard, limits.max_batch_bytes))
                return Status::ResourceLimit;
        }
        for (const auto& record : batch.appends) {
            if (!store.accepts(record.ref.stream) || !record.ref.sequence || !valid_digest(record.content_digest) ||
                (record.predecessor && !valid_digest(*record.predecessor)) || !guards.count(record.ref.stream.name))
                return Status::InvalidRequest;
            if (record.ref.sequence == kMaxOrdinal || record.canonical_payload.size() > limits.max_record_bytes ||
                !charge::add_record(logical_charge, record, batch.id, limits.max_batch_bytes))
                return Status::ResourceLimit;
        }
        std::size_t batch_bytes = 0;
        if (!charge::total_without_new_streams(logical_charge, batch.id, limits.max_batch_bytes, batch_bytes))
            return Status::ResourceLimit;

        auto transaction = options.context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
        RecordTxn tx{transaction, store.tables};
        store.validate_capacity(store.inspect(tx), 0);
        Work work{options.max_guard_rows, options.max_guard_bytes};
        auto state = store.snapshot(tx, work);
        if (const auto prior = store.receipt(tx, batch.id, state, work)) {
            store.verify_receipt(tx, *prior, state, work);
            return Status::Conflict;
        }

        bool conflict = false;
        for (const auto& pair : guards) {
            const auto& guard = *pair.second.expected;
            if (guard.last_digest && !supported(*guard.last_digest)) return Status::UnsupportedDigest;
            const auto found = store.scan(tx, guard.stream, state, work,
                [](const Impl::VerifiedRow&) { return true; });
            if (found.next_sequence != guard.next_sequence || !(found.last_digest == guard.last_digest))
                conflict = true;
        }
        if (conflict) return Status::Conflict;

        std::size_t new_streams = 0;
        for (const auto& record : batch.appends) {
            auto& guard = guards.at(record.ref.stream.name);
            if (!supported(record.content_digest) || (record.predecessor && !supported(*record.predecessor)))
                return Status::UnsupportedDigest;
            if (guard.next == kMaxOrdinal) return Status::ResourceLimit;
            const auto* required = guard.last ? guard.last :
                (*guard.predecessor ? &**guard.predecessor : nullptr);
            if (record.ref.sequence != guard.next ||
                static_cast<bool>(required) != static_cast<bool>(record.predecessor) ||
                (required && !(*required == *record.predecessor)) ||
                sha256(bytes(record.canonical_payload)) != record.content_digest.bytes)
                return Status::IntegrityMismatch;
            if (guard.next == 1) {
                ++new_streams;
                if (!charge::add_new_stream(batch_bytes, record.ref.stream, limits.max_batch_bytes))
                    return Status::ResourceLimit;
            }
            ++guard.next;
            guard.last = &record.content_digest;
        }
        auto retained_bytes = static_cast<std::size_t>(state.retained_bytes);
        if (new_streams > limits.max_streams - state.stream_count ||
            batch.appends.size() > limits.max_records - state.record_count ||
            state.frontier >= limits.max_commits ||
            !charge::checked_add(retained_bytes, batch_bytes, limits.max_retained_bytes))
            return Status::ResourceLimit;

        ++state.frontier;
        state.stream_count += new_streams;
        state.record_count += batch.appends.size();
        state.retained_bytes = retained_bytes;
        store.checkpoint(WriteStage::BeforeWrites);
        for (std::size_t i = 0; i < batch.appends.size(); ++i) {
            store.write_row(tx, batch, i, state.frontier);
            if (i == 0) store.checkpoint(WriteStage::AfterFirstRecord);
        }
        for (const auto& entry : guards) {
            const auto& guard = entry.second;
            if (guard.last) store.write_head(tx, {guard.expected->stream, guard.next, *guard.last});
        }
        store.write_receipt(tx, batch, state.frontier);
        store.write_state(tx, state);
        store.checkpoint(WriteStage::BeforeCommit);
        // The private fixture arms MDBX's native broken-transaction state.
        // Still call commit through the ordinary wrapper and classify its result.
        if (store.break_native_commit) transaction.mark_uncommittable();
        committing = true;
        transaction.commit();
        store.checkpoint(WriteStage::AfterCommit);
        return Status::Committed;
    } catch (ReadFailure failure) {
        switch (failure.status) {
            case RecordReadStatus::BudgetExhausted: return Status::ResourceLimit;
            case RecordReadStatus::UnsupportedDigest: return Status::UnsupportedDigest;
            case RecordReadStatus::IncompatibleProfile: return Status::IncompatibleProfile;
            case RecordReadStatus::Corrupt: return Status::IntegrityMismatch;
            default: return Status::Unavailable;
        }
    } catch (const RecordProfileError& failure) {
        return failure.code() == RecordProfileRefusal::Capacity ?
            Status::ResourceLimit : Status::IncompatibleProfile;
    } catch (const mdbxc::MdbxException& error) {
        if (committing) return Status::Indeterminate;
        if (error.failure() == mdbxc::StorageFailure::Capacity) return Status::ResourceLimit;
        if (storage_status(error) == RecordReadStatus::Corrupt) return Status::IntegrityMismatch;
        if (storage_status(error) == RecordReadStatus::IncompatibleProfile)
            return Status::IncompatibleProfile;
        return Status::Unavailable;
    } catch (const std::bad_alloc&) {
        return committing ? Status::Indeterminate : Status::ResourceLimit;
    } catch (const std::runtime_error&) {
        return committing ? Status::Indeterminate : Status::Unavailable;
    }
}

RecordHeadResult MdbxDurableRecordStore::head(const RecordStreamId& stream, const RecordReadLimits& limits) const {
    const auto& store = *m_impl;
    if (!store.accepts(stream) || !valid_limits(limits)) return {};
    return read_call<RecordHeadResult>([&] {
        auto txn = store.options.context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        RecordTxn tx{txn, store.tables};
        Work work{limits.max_work_items, limits.max_work_bytes};
        const auto state = store.snapshot(tx, work);
        auto found = store.scan(tx, stream, state, work,
            [](const Impl::VerifiedRow&) { return true; });
        if (!limits.max_items || charge::head_charge(found) > limits.max_output_bytes)
            return refusal<RecordHeadResult>(RecordReadStatus::BudgetExhausted);
        return RecordHeadResult{RecordReadStatus::Found, std::move(found)};
    });
}

RecordCommitResult MdbxDurableRecordStore::lookup_commit(const RecordBatchId& id, const RecordReadLimits& limits,
    const RecordFrontier* frontier) const {
    const auto& store = *m_impl;
    if (!store.accepts(id) || !valid_limits(limits)) return {};
    const auto pin = frontier ? match_frontier(*frontier, store.instance) : std::nullopt;
    if (frontier && !pin) return refusal<RecordCommitResult>(RecordReadStatus::InvalidFrontier);
    return read_call<RecordCommitResult>([&] {
        auto txn = store.options.context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        RecordTxn tx{txn, store.tables};
        Work work{limits.max_work_items, limits.max_work_bytes};
        const auto state = store.snapshot(tx, work);
        if (pin && *pin > state.frontier) return refusal<RecordCommitResult>(RecordReadStatus::InvalidFrontier);
        auto found = store.receipt(tx, id, state, work);
        if (!found || (pin && found->publication_ordinal > *pin))
            return refusal<RecordCommitResult>(RecordReadStatus::NotFound);
        if (found->expected_heads.size() + found->ordered_records.size() > limits.max_items ||
            !charge::receipt_fits(*found, limits.max_output_bytes))
            return refusal<RecordCommitResult>(RecordReadStatus::BudgetExhausted);
        store.verify_receipt(tx, *found, state, work);
        return RecordCommitResult{RecordReadStatus::Found, std::move(found)};
    });
}

ExactRecordResult MdbxDurableRecordStore::read_exact(const RecordRef& ref, const RecordReadLimits& limits,
    const RecordFrontier* frontier) const {
    const auto& store = *m_impl;
    if (!store.accepts(ref.stream) || !ref.sequence || ref.sequence == kMaxOrdinal || !valid_limits(limits)) return {};
    const auto pin = frontier ? match_frontier(*frontier, store.instance) : std::nullopt;
    if (frontier && !pin) return refusal<ExactRecordResult>(RecordReadStatus::InvalidFrontier);
    return read_call<ExactRecordResult>([&] {
        auto txn = store.options.context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        RecordTxn tx{txn, store.tables};
        Work work{limits.max_work_items, limits.max_work_bytes};
        const auto state = store.snapshot(tx, work);
        if (pin && *pin > state.frontier) return refusal<ExactRecordResult>(RecordReadStatus::InvalidFrontier);
        auto result = refusal<ExactRecordResult>(RecordReadStatus::NotFound);
        store.scan(tx, ref.stream, state, work, [&](Impl::VerifiedRow row) {
            if (pin && row.ordinal > *pin) return false;
            if (row.metadata.envelope.ref.sequence < ref.sequence) return true;
            if (!limits.max_items || row.output_charge() > limits.max_output_bytes)
                result.status = RecordReadStatus::BudgetExhausted;
            else result = {RecordReadStatus::Found, std::move(row).materialize()};
            return false;
        });
        return result;
    });
}

ExactRecordResult MdbxDurableRecordStore::read_qualified(const QualifiedRecordRef& ref,
    const RecordReadLimits& limits, const RecordFrontier* frontier) const {
    if (!is_valid_record_store_identity(ref.store)) return {};
    if (!(ref.store == m_impl->options.identity)) return refusal<ExactRecordResult>(RecordReadStatus::ForeignStore);
    return read_exact(ref.local, limits, frontier);
}

RecordFrontierResult MdbxDurableRecordStore::capture_frontier(const RecordReadLimits& limits) const {
    const auto& store = *m_impl;
    if (!valid_limits(limits)) return {};
    if (!allows_frontier_verification(limits))
        return refusal<RecordFrontierResult>(RecordReadStatus::BudgetExhausted);
    return read_call<RecordFrontierResult>([&] {
        auto txn = store.options.context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        RecordTxn tx{txn, store.tables};
        Work work{limits.max_work_items, limits.max_work_bytes};
        const auto state = store.snapshot(tx, work);
        return RecordFrontierResult{RecordReadStatus::Found, make_frontier(store.instance, state.frontier)};
    });
}

RecordFrontierResult MdbxDurableRecordStore::resolve_frontier(const RecordHistoricalFrontier& ref,
    const RecordReadLimits& limits) const {
    const auto& store = *m_impl;
    if (!is_valid_record_store_identity(ref.store) || !ref.publication_ordinal || !store.accepts(ref.batch) ||
        !valid_limits(limits)) return {};
    if (!(ref.store == store.options.identity)) return refusal<RecordFrontierResult>(RecordReadStatus::ForeignStore);
    if (!allows_frontier_verification(limits))
        return refusal<RecordFrontierResult>(RecordReadStatus::BudgetExhausted);
    return read_call<RecordFrontierResult>([&] {
        auto txn = store.options.context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        RecordTxn tx{txn, store.tables};
        Work work{limits.max_work_items, limits.max_work_bytes};
        const auto state = store.snapshot(tx, work);
        const auto commit = store.receipt(tx, ref.batch, state, work);
        if (!commit) return refusal<RecordFrontierResult>(RecordReadStatus::NotFound);
        if (commit->publication_ordinal != ref.publication_ordinal)
            return refusal<RecordFrontierResult>(RecordReadStatus::InvalidFrontier);
        store.verify_receipt(tx, *commit, state, work);
        return RecordFrontierResult{RecordReadStatus::Found, make_frontier(store.instance, ref.publication_ordinal)};
    });
}

RecordRangeResult MdbxDurableRecordStore::read_range(const RecordStreamId& stream, std::uint64_t first,
    const RecordFrontier& frontier, const RecordReadLimits& limits) const {
    const auto& store = *m_impl;
    if (!store.accepts(stream) || !first || first == kMaxOrdinal || !valid_limits(limits)) return {};
    const auto pin = match_frontier(frontier, store.instance);
    if (!pin) return refusal<RecordRangeResult>(RecordReadStatus::InvalidFrontier);
    return read_call<RecordRangeResult>([&] {
        auto txn = store.options.context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        RecordTxn tx{txn, store.tables};
        Work work{limits.max_work_items, limits.max_work_bytes};
        const auto state = store.snapshot(tx, work);
        if (*pin > state.frontier) return refusal<RecordRangeResult>(RecordReadStatus::InvalidFrontier);
        auto result = refusal<RecordRangeResult>(RecordReadStatus::NotFound);
        std::size_t returned_bytes = 0;
        store.scan(tx, stream, state, work, [&](Impl::VerifiedRow row) {
            if (row.ordinal > *pin) return false;
            const auto sequence = row.metadata.envelope.ref.sequence;
            if (sequence < first) return true;
            if (result.records.size() == limits.max_items ||
                !charge::checked_add(returned_bytes, row.output_charge(), limits.max_output_bytes)) {
                result.status = result.records.empty() ? RecordReadStatus::BudgetExhausted : RecordReadStatus::Partial;
                result.next_sequence = sequence;
                return false;
            }
            result.records.push_back(std::move(row).materialize());
            result.status = RecordReadStatus::Found;
            return true;
        });
        return result;
    });
}

RecordRecoveryResult MdbxDurableRecordStore::recover_journal(const RecordRecoveryRequest& request) const {
    using Status = RecordRecoveryStatus;
    const auto& store = *m_impl;
    try {
        agent_memory::detail::RecordRecoveryAudit audit(request, store.scope());
        if (!(request.store == store.options.identity)) return {Status::ForeignStore, std::nullopt};
        auto transaction = store.options.context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        RecordTxn tx{transaction, store.tables};
        Work work{request.max_work_items, request.max_work_bytes};
        const auto state = store.snapshot(tx, work);
        if (state.frontier > request.max_batches || state.record_count > request.max_records ||
            state.frontier > work.rows) return {Status::BudgetExhausted, std::nullopt};

        // Physical keys are ordered by exact batch ID, not publication ordinal.
        // The bounded slot vector proves unique, gap-free publication ordinals.
        std::vector<std::optional<RecordCommit>> ordered(static_cast<std::size_t>(state.frontier));
        for_each_row(tx, 2, work, [&](std::string_view key, std::string_view value) {
            Reader identity{key};
            if (identity.u8() != 'B') corrupt();
            const RecordBatchId id{store.scope(), identity.name()};
            identity.end();
            auto receipt = store.decode_receipt(id, key, value, state);
            auto& slot = ordered[static_cast<std::size_t>(receipt.publication_ordinal - 1U)];
            if (slot) corrupt();
            slot = std::move(receipt);
        });
        std::size_t verified_retained_bytes = 0;
        const auto& limits = store.options.limits;
        for (const auto& receipt : ordered) {
            if (!receipt) corrupt();
            audit.begin_commit(*receipt);
            charge::Admission logical_charge{charge::receipt_base_charge(receipt->batch)};
            for (const auto& guard : receipt->expected_heads) {
                if (!charge::add_expected_head(logical_charge, guard, limits.max_batch_bytes)) corrupt();
            }
            std::size_t new_stream_bytes = 0;
            for (const auto& ref : receipt->ordered_records) {
                store.read_row(tx, ref, state, work, [&](const Impl::VerifiedRow& row) {
                    audit.accept_member(row.metadata);
                    // Membership and the payload digest passed above. Recount the
                    // verified borrowed wire payload, not the empty owning buffer.
                    if (!charge::add_record(logical_charge, row.metadata.envelope, receipt->batch,
                            row.payload.size(), limits.max_batch_bytes) ||
                        (ref.sequence == 1 && !charge::add_new_stream(new_stream_bytes, ref.stream,
                            limits.max_batch_bytes))) corrupt();
                }, &*receipt);
            }
            std::size_t batch_bytes = 0;
            if (!charge::total_without_new_streams(logical_charge, receipt->batch, limits.max_batch_bytes, batch_bytes) ||
                !charge::checked_add(batch_bytes, new_stream_bytes, limits.max_batch_bytes) ||
                !charge::checked_add(verified_retained_bytes, batch_bytes, limits.max_retained_bytes)) corrupt();
            audit.finish_commit();
        }

        std::size_t heads = 0;
        for_each_row(tx, 0, work, [&](std::string_view key, std::string_view value) {
            if (key == Impl::kDescriptorKey || key == Impl::kStateKey) return;
            Reader identity{key};
            if (identity.u8() != 'H') corrupt();
            const auto name = identity.name();
            identity.end();
            auto body = unseal(store.bound_prefix, 'H', key, value);
            const auto head = get_head(body, store.scope());
            body.end();
            if (head.stream.name != name || head.next_sequence == 1) corrupt();
            audit.check_head(head);
            ++heads;
        });
        if (heads != state.stream_count) corrupt();
        // The audit visited one unique physical row for every verified member.
        // snapshot() checked State's row counts against the actual MDBX DBI
        // statistics. Equality here rules out orphan record rows, not just gaps.
        audit.check_coverage(state.frontier, static_cast<std::size_t>(state.record_count), heads);
        if (verified_retained_bytes != state.retained_bytes) corrupt();
        return {Status::Complete, std::move(audit).finish(make_frontier(store.instance, state.frontier))};
    } catch (const agent_memory::detail::RecordRecoveryFailure& failure) {
        return {failure.status, std::nullopt};
    } catch (ReadFailure failure) {
        return {agent_memory::detail::recover_status(failure.status), std::nullopt};
    } catch (const mdbxc::MdbxException& error) {
        return {agent_memory::detail::recover_status(storage_status(error)), std::nullopt};
    } catch (const std::bad_alloc&) {
        return {Status::BudgetExhausted, std::nullopt};
    } catch (const std::runtime_error&) {
        return {Status::Unavailable, std::nullopt};
    }
}

} // namespace agent_memory::experimental
#endif
