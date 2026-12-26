#include "MdbxConversationDurableInternal.hpp"

#if AGENT_MEMORY_HAS_MDBX
#include "MdbxConversationImportSink.hpp"
#include <agent_memory/ingestion/ConversationSourceImporterInternal.hpp>
#include <agent_memory/storage/ConversationStoreInternal.hpp>
#include <mdbx_containers/KeyValueTable.hpp>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <limits>
#include <map>
#include <mutex>
#include <random>
#include <utility>
#include <vector>

namespace agent_memory::detail::conversation_durable {
namespace {

constexpr std::uint64_t kMiB = 1024U * 1024U;
constexpr std::size_t kMaxStateTraversal = 65536;
constexpr auto kMax = std::numeric_limits<std::uint64_t>::max();
constexpr std::size_t kConversationValueOverheadBytes = 4 + 8 + 8 + kValueOverheadBytes;
constexpr std::size_t kRevisionValueOverheadBytes = 8 + 1 + 8 + 4 + 128 + 4 + kValueOverheadBytes;
ByteView view(const ByteBuffer& value) { return {value.data(), value.size()}; }
ByteView view(ByteView value) { return value; }
std::size_t frame_size(const RevisionRowView& row) { return row.frame.size; }
template<std::size_t Size>
ByteView view(const std::array<std::uint8_t, Size>& value) { return {value.data(), value.size()}; }
[[noreturn]] void corrupt() { throw CodecError(CodecCode::Corruption); }
[[noreturn]] void unsupported() { throw CodecError(CodecCode::UnsupportedSchema); }
[[noreturn]] void resource_limit() { throw CodecError(CodecCode::ResourceLimit); }
template<typename Function>
auto stored(Function function) {
    try { return function(); }
    catch(const CodecError& error) {
        if(error.code() == CodecCode::ResourceLimit || error.code() == CodecCode::InvalidValue) corrupt();
        if(error.code() == CodecCode::InvalidLimits) unsupported();
        throw;
    }
}
std::uint64_t sum(std::uint64_t a, std::uint64_t b) {
    if(b > kMax - a) resource_limit();
    return a + b;
}
bool fits(std::uint64_t current, std::uint64_t amount, std::uint64_t quota) {
    return current <= quota && amount <= quota - current;
}
bool same_quotas(const Quotas& a, const Quotas& b) {
    return a.conversations == b.conversations && a.entries == b.entries &&
        a.revisions_per_entry == b.revisions_per_entry && a.canonical_bytes == b.canonical_bytes &&
        a.mapping_rows == b.mapping_rows && a.mapping_bytes == b.mapping_bytes;
}
bool valid_access(const ConversationStoreAccess& access) {
    return !access.scope.empty() && is_valid_conversation_namespace(access.policy_binding);
}
bool valid_limits(const ConversationReadLimits& limits) {
    return limits.max_items <= 65536 && limits.max_output_bytes <= 256U * kMiB &&
        limits.max_visited_records <= 262144 && limits.max_decoded_bytes <= 256U * kMiB;
}
ConversationWriteResult refused(ConversationWriteStatus status) { return {status, std::nullopt, 0}; }
ConversationReadResult refused(ConversationReadStatus status) {
    ConversationReadResult result;
    result.status = status;
    return result;
}

// A never-instantiated abstract access seam, not a partial store implementation.
struct ContinuationAccess : IConversationHistory {
    using IConversationHistory::make_continuation;
    using IConversationHistory::continuation_state;
};

struct HistoryState final : ConversationContinuation::BackendState {
    std::shared_ptr<const int> instance;
    Incarnation incarnation{};
    ConversationRef conversation;
    ScopeId scope;
    std::string policy_binding;
    std::uint64_t frontier = 0;
    std::uint64_t entry = 0;
    std::uint64_t revision = 0;
    bool is_current = false;
};

struct CurrentFold final {
    ConversationMessageView view;
    std::size_t root_bytes = 0, state_bytes = 0, content_bytes = 0;
    std::uint64_t origin_live_bytes = 0, retained_content_bytes = 0;
};

// One immutable derived result, not evidence, authorization or a token snapshot.
// Current callers serialize ownership changes/copying under the instance mutex,
// so eviction cannot leave arbitrarily many old snapshots alive in other calls.
struct CurrentCache final {
    std::shared_ptr<const int> instance;
    Incarnation incarnation{};
    ConversationRef conversation;
    std::string scope, policy_binding;
    std::uint64_t frontier = 0, owned_bytes = 0;
    std::map<std::uint64_t, CurrentFold> folds;
};

ConversationMessageView copy_message_view(const ConversationMessageView& value) {
    ConversationMessageView result;
    result.origin = value.origin;
    result.state = value.state;
    result.content_ref = value.content_ref;
    // External identities contain variants: use the explicit exception-safe
    // active-alternative copying shared by the domain, never aggregate copying.
    result.origin_metadata = copy_conversation_metadata(value.origin_metadata);
    result.content = value.content;
    result.status = value.status;
    result.is_snapshot_origin = value.is_snapshot_origin;
    return result;
}

std::uint64_t revision_charge(const RevisionRow& row) {
    return sum(row.frame.size(), row.receipt ? row.receipt->reason_code.size() : 0);
}

std::optional<ConversationCorrectionReceipt> public_receipt(const RevisionRow& row) {
    if(!row.receipt) return std::nullopt;
    return ConversationCorrectionReceipt{row.receipt->previous_revision, row.receipt->reason_code};
}

// Counts physical rows/bytes before any copies. Persistent preparation charges
// are conservative; bounded bucket scratch is reused one row at a time.
struct Work final {
    const DurableOptions& options;
    CurrentReadWork* report = nullptr;
    CurrentPhaseProfile* phase_profile = nullptr;
    std::uint64_t rows = 0, bytes = 0, live = 0;
    explicit Work(const DurableOptions& input, CurrentReadWork* output = nullptr) : options(input), report(output) {
        // Profile, fixed keys, row-vector storage and small result identities.
        prepare(16384);
    }
    void visit(ByteView key, ByteView value, std::uint64_t max_value_bytes) {
        // An already-fetched impossible stored length is corruption, regardless
        // of a stricter local budget. No decode or copy is needed to establish it.
        if(value.size > max_value_bytes) corrupt();
        const auto size = sum(key.size, value.size);
        if(rows >= options.max_read_rows || !fits(bytes, size, options.max_read_raw_bytes)) resource_limit();
        ++rows;
        bytes += size;
        if(report) { report->physical_rows = rows; report->raw_bytes = bytes; }
    }
    void observe(std::uint64_t amount) const noexcept {
        if(report) report->peak_live_bytes = std::max(report->peak_live_bytes, amount);
    }
    void prepare(std::uint64_t amount) {
        if(!fits(live, amount, options.max_live_bytes)) resource_limit();
        live += amount;
        observe(live);
    }
    void scratch(std::uint64_t amount) const {
        if(!fits(live, amount, options.max_live_bytes)) resource_limit();
        observe(live + amount);
    }
};

struct CurrentReadReport final {
    void (*callback)(const CurrentReadWork&) noexcept;
    CurrentReadWork& work;
    std::unique_lock<std::mutex>* cache_lock = nullptr;
    const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    ~CurrentReadReport() {
        // The qualification callback never runs under the cache mutex or an
        // MDBX transaction. A retry reacquires the mutex before touching cache.
        if(cache_lock && cache_lock->owns_lock()) cache_lock->unlock();
        if(callback) {
            work.transaction_nanoseconds = static_cast<std::uint64_t>(std::chrono::duration_cast<
                std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count());
            callback(work);
        }
    }
};

struct WorkPhase final {
    Work& work;
    std::uint64_t retained;
    explicit WorkPhase(Work& input) : work(input), retained(input.live) {}
    ~WorkPhase() { work.live = retained; }
};

std::uint64_t object_reserve(const ConversationCodecLimits& limits) {
    const auto unit = std::max({sizeof(ConversationLink), sizeof(ArtifactBindingId),
        sizeof(ConversationMetadataExtension), sizeof(ExternalIdentityComponent)});
    // Each nested AMXR frame has an independent bounded tuple allocation.
    return sum(limits.max_objects * unit,
        8U * kMaxExternalIdentityComponents * sizeof(ExternalIdentityComponent));
}

std::uint64_t key_objects(const ExternalObjectKey& key) {
    const auto* tuple = std::get_if<std::vector<ExternalIdentityComponent>>(&key.value);
    return tuple ? tuple->capacity() * sizeof(ExternalIdentityComponent) : 0;
}
std::uint64_t external_objects(const ExternalObjectRef& ref) {
    return sum(key_objects(ref.object_key), ref.parent_key ? key_objects(*ref.parent_key) : 0);
}
std::uint64_t metadata_objects(const ConversationMetadata& metadata) {
    std::uint64_t charge = metadata.links.capacity() * sizeof(ConversationLink);
    if(metadata.source) {
        if(metadata.source->object) charge = sum(charge, external_objects(*metadata.source->object));
        if(metadata.source->event) charge = sum(charge, external_objects(*metadata.source->event));
    }
    for(const auto& link : metadata.links) {
        const auto* unresolved = std::get_if<UnresolvedConversationTarget>(&link.target);
        if(unresolved && unresolved->external) charge = sum(charge, external_objects(*unresolved->external));
    }
    return charge;
}
std::uint64_t content_live_bytes(const ConversationContent& content) {
    auto charge = static_cast<std::uint64_t>(content.attachments.capacity() * sizeof(ArtifactBindingId));
    if(content.text) charge = sum(charge, sum(content.text->capacity(), 1));
    for(const auto& attachment : content.attachments) charge = sum(charge, sum(attachment.value().capacity(), 1));
    return charge;
}

// Tables belong to the initialized profile. Transactions, cursors and views are per call.
using PhysicalTable = mdbxc::KeyValueTable<std::string, std::string>;
struct JournalTxn final {
    mdbxc::Transaction guard;
    const std::vector<PhysicalTable>& tables;

    JournalTxn(const DurableOptions& options, const std::vector<PhysicalTable>& handles, bool writing)
        : guard(options.context->connection()->transaction(writing ?
            mdbxc::TransactionMode::WRITABLE : mdbxc::TransactionMode::READ_ONLY)), tables(handles) {}
};

mdbxc::MappedBytes mapped(ByteView bytes) { return {bytes.data, bytes.size}; }
ByteView view(mdbxc::MappedBytes bytes) { return {bytes.data, bytes.size}; }

void completed(mdbxc::ReadStatus status) {
    if(status == mdbxc::ReadStatus::LimitExceeded) resource_limit();
    if(status != mdbxc::ReadStatus::Complete && status != mdbxc::ReadStatus::Stopped) unsupported();
}

// Work owns the aggregate domain quota (including the distinction between
// impossible stored sizes and a valid row exceeding a smaller local limit).
// The visitor admits bytes before any copying, decoding or other work.
template<typename Visitor>
bool read_row(const JournalTxn& txn, std::size_t table, ByteView key, Work& work,
    std::uint64_t max_value_bytes, Visitor&& visitor, CurrentReadPhase phase = CurrentReadPhase::RowLookup) {
    const CurrentPhaseScope observation(work.phase_profile, phase);
    mdbxc::ReadBudget budget({SIZE_MAX, SIZE_MAX, 1, SIZE_MAX, 1});
    const auto status = txn.tables[table].with_bytes(mapped(key), budget, [&](mdbxc::MappedBytes bytes) {
        const auto raw = view(bytes);
        work.visit(key, raw, max_value_bytes);
        visitor(raw);
        return true;
    }, txn.guard);
    if(status == mdbxc::ReadStatus::NotFound) return false;
    completed(status);
    return true;
}

void put(const JournalTxn& txn, std::size_t table, const ByteBuffer& key, const ByteBuffer& value, bool immutable) {
    const auto& binding = txn.tables[table];
    const auto stored = immutable ? binding.insert_bytes(mapped(view(key)), mapped(view(value)), txn.guard) :
        binding.store_bytes(mapped(view(key)), mapped(view(value)), txn.guard);
    if(!stored) corrupt();
}

mdbxc::EnvironmentInfo validate_environment(const DurableOptions& options, const JournalTxn& txn,
    bool writing, bool require_writable_environment = false) {
    const auto connection = options.context->connection();
    if(!connection->owns_active_transaction(txn.guard)) unsupported();
    const auto info = connection->inspect_environment(txn.guard);
    if((require_writable_environment && info.read_only) || info.write_map || info.relaxed_sync ||
        (writing && (txn.guard.mode() != mdbxc::TransactionMode::WRITABLE || info.transaction_relaxed_sync)) ||
        info.max_key_bytes < 46 || info.upper != options.map_policy.upper_bytes ||
        info.growth != options.map_policy.growth_bytes || info.lower > info.current || info.current > info.upper)
        unsupported();
    return info;
}

void capacity(const DurableOptions& options, const mdbxc::EnvironmentInfo& info, std::uint64_t missing) {
    // Conservatively include ordinary MainDB application rows.
    const auto occupied = sum(info.catalog_entries, missing);
    const auto declared = sum(options.other_profile_peak_dbis, 3);
    if(occupied > declared || sum(declared, 16) > info.max_dbs) unsupported();
}
void validate_options(const DurableOptions& options) {
    if(!options.context || !options.context->connection() || !is_valid_conversation_namespace(options.allocation_namespace) ||
        options.table_prefix.empty() || options.table_prefix.size() > 64 ||
        options.table_prefix.front() < 'a' || options.table_prefix.front() > 'z' ||
        !options.map_policy.upper_bytes || options.map_policy.growth_bytes > options.map_policy.upper_bytes ||
        options.max_live_bytes > 512 * kMiB || options.max_read_raw_bytes > 256 * kMiB ||
        options.max_read_rows > 262144 || options.max_current_cache_bytes > 64 * kMiB ||
        options.other_profile_peak_dbis > kMax - 19) {
        throw std::invalid_argument("Invalid durable conversation configuration");
    }
    for(char c : options.table_prefix) {
        if(!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'))
            throw std::invalid_argument("Invalid durable conversation prefix");
    }
    const auto& q = options.quotas;
    for(auto quota : {q.conversations, q.entries, q.revisions_per_entry, q.canonical_bytes, q.mapping_rows, q.mapping_bytes}) {
        if(quota == kMax) throw std::invalid_argument("Durable quotas reserve UINT64_MAX");
    }
    static_cast<void>(encode_descriptor(options.descriptor));
}

} // namespace

DurableOptions::DurableOptions(std::shared_ptr<MdbxStorageContext> input_context, std::string input_namespace,
    Quotas input_quotas, MapPolicy input_map)
    : context(std::move(input_context)), allocation_namespace(std::move(input_namespace)), quotas(input_quotas),
      map_policy(input_map) {}

struct MdbxConversationDurable::Impl final {
    DurableOptions options;
    QualificationHooks hooks;
    std::array<std::string, 3> names;
    std::vector<PhysicalTable> tables;
    Profile identity;
    // The marker, namespace, incarnation and table are invariant for this
    // open store. load() checks the identity before these prefixes are used.
    Sha256Accumulator metadata_prefix, events_prefix;
    ByteBuffer descriptor;
    const std::shared_ptr<const int> instance = std::make_shared<const int>(0);
    mutable std::mutex current_cache_mutex;
    mutable std::unique_ptr<const CurrentCache> current_cache;

    Impl(DurableOptions input, QualificationHooks input_hooks, ProfileBootstrap bootstrap)
        : options(std::move(input)), hooks(input_hooks) {
        validate_options(options);
        names = {options.table_prefix + "_conversation_meta_v1", options.table_prefix + "_conversation_events_v1",
            options.table_prefix + "_conversation_sources_v1"};
        descriptor = encode_descriptor(options.descriptor);
        const auto writable = bootstrap == ProfileBootstrap::CreateOnly ||
            (bootstrap == ProfileBootstrap::Qualification && options.allow_initialize);
        JournalTxn txn(options, tables, writable);
        const auto info = validate_environment(options, txn, writable, bootstrap != ProfileBootstrap::Qualification);
        const auto connection = options.context->connection();
        std::size_t missing = 0;
        for(const auto& name : names) {
            const auto status = connection->inspect_table_for<std::string>(name, txn.guard).status;
            if(status == mdbxc::TableStatus::Missing) ++missing;
            else if(status != mdbxc::TableStatus::FlagsMatch) unsupported();
        }
        // A missing profile must fit before creation. For an existing profile
        // preserve the provider's failure if the real DBIs cannot be opened.
        if(missing) capacity(options, info, missing);
        if(bootstrap == ProfileBootstrap::OpenExisting && missing == names.size())
            throw ConversationDurableProfileError(ConversationDurableProfileFailure::Missing);
        if(missing) {
            if(missing != names.size() || !writable) unsupported();
            identity.allocation_namespace = options.allocation_namespace;
            identity.quotas = options.quotas;
            identity.descriptor = options.descriptor;
            std::random_device random;
            for(auto& byte : identity.incarnation) byte = static_cast<std::uint8_t>(random());
            if(std::all_of(identity.incarnation.begin(), identity.incarnation.end(),
                [](std::uint8_t byte) { return byte == 0; })) identity.incarnation[0] = 1;
            const auto body = encode_profile(identity);
            const auto key = encode_profile_key();
            const auto value = wrap_value(identity, TableKind::Metadata, view(key), view(body));
            // No wrapper-owned per-table transaction: all DBIs and marker commit together.
            PhysicalTable::create_only(connection, names[0], txn.guard,
                {{std::string(key.begin(), key.end()), std::string(value.begin(), value.end())}});
            for(std::size_t i = 1; i < names.size(); ++i)
                PhysicalTable::create_only(connection, names[i], txn.guard);
            step(WriteStep::BeforeSchemaCommit);
            step(WriteStep::BeforeCommit);
        }
        if(missing) {
            txn.guard.commit();
            committed();
        } else if(writable) txn.guard.rollback();
        // Existing DBIs can be retained across readers. A new DBI cannot escape its writer.
        const auto attach = [&](const JournalTxn& opening) {
            tables.reserve(names.size());
            try {
                for(const auto& name : names)
                    tables.push_back(PhysicalTable::open_existing(connection, name, opening.guard));
            } catch(const mdbxc::MdbxException& error) {
                if(error.failure() == mdbxc::StorageFailure::Incompatible) unsupported();
                throw;
            }
            const auto opened = writable ? validate_environment(options, opening, false,
                bootstrap != ProfileBootstrap::Qualification) : info;
            capacity(options, opened, 0);
            if(bootstrap == ProfileBootstrap::CreateOnly && missing == 0)
                throw ConversationDurableProfileError(ConversationDurableProfileFailure::AlreadyExists);
            // Schema bootstrap is a separate, fixed-size verification operation;
            // local per-read limits may legitimately be zero after open.
            auto startup = options;
            startup.max_read_raw_bytes = 65536;
            startup.max_read_rows = 1;
            startup.max_live_bytes = 65536;
            Work work{startup};
            if(!read_row(opening, 0, view(encode_profile_key()), work, kMaxProfileValueBytes, [&](ByteView bytes) {
                const auto decoded = stored([&bytes] { return decode_profile_value(bytes); });
                if(missing && identity.incarnation != decoded.incarnation) unsupported();
                identity = decoded;
            })) unsupported();
            compatible(identity);
        };
        if(writable) {
            JournalTxn reader(options, tables, false);
            attach(reader);
            reader.guard.commit();
        } else {
            attach(txn);
            txn.guard.commit();
        }
        metadata_prefix = value_digest_prefix(identity, TableKind::Metadata);
        events_prefix = value_digest_prefix(identity, TableKind::Events);
    }

    void compatible(const Profile& profile) const {
        if(profile.allocation_namespace != options.allocation_namespace ||
            encode_descriptor(profile.descriptor) != descriptor || !same_quotas(profile.quotas, options.quotas) ||
            profile.quota_policy_version != 1) unsupported();
        if(profile.conversation_count > profile.quotas.conversations || profile.entry_count > profile.quotas.entries ||
            profile.mapping_count > profile.quotas.mapping_rows || profile.canonical_charge > profile.quotas.canonical_bytes ||
            profile.mapping_charge > profile.quotas.mapping_bytes || profile.revision_count < profile.entry_count ||
            profile.mapping_count != profile.entry_count || profile.generation < profile.conversation_count ||
            profile.entry_count > profile.generation - profile.conversation_count) corrupt();
    }
    Profile load(JournalTxn& txn, Work& work, bool writing) const {
        const auto info = validate_environment(options, txn, writing);
        capacity(options, info, 0);
        Profile result;
        if(!read_row(txn, 0, view(encode_profile_key()), work, kMaxProfileValueBytes, [&](ByteView raw) {
            result = stored([&raw] { return decode_profile_value(raw); });
        })) corrupt();
        compatible(result);
        if(result.incarnation != identity.incarnation) unsupported();
        return result;
    }

    std::optional<ConversationRow> conversation(const JournalTxn& txn, const Profile& profile,
        const ConversationRef& ref, const ConversationStoreAccess& access, Work& work) const {
        const auto key = encode_conversation_key(ref.id);
        ConversationRow result;
        const auto found = read_row(txn, 0, view(key), work,
            profile.descriptor.codec.max_frame_bytes + kConversationValueOverheadBytes, [&](ByteView raw) {
                work.prepare(raw.size);
                result = stored([&] {
                    // Like the profile, metadata is verified and charged on
                    // every read. Only event and generation digests belong
                    // to the Current reconstruction counters.
                    return decode_conversation_row(unwrap_value(profile, TableKind::Metadata, view(key), raw,
                        kMaxPhysicalBytes, nullptr, &metadata_prefix));
                });
            });
        if(!found) return std::nullopt;
        if(!result.created_generation || result.created_generation > profile.generation) corrupt();
        if(result.scope.value() != access.scope.value()) return std::nullopt;
        return result;
    }
    ByteBuffer value(const Profile& profile, TableKind kind, const ByteBuffer& key, const ByteBuffer& body) const {
        return wrap_value(profile, kind, view(key), view(body));
    }
    void step(WriteStep point) const { if(hooks.before_commit_step) hooks.before_commit_step(point); }
    void committed() const noexcept { if(hooks.after_commit) hooks.after_commit(); }
    template<std::size_t Count>
    void transaction_size(const std::array<std::pair<ByteBuffer, ByteBuffer>, Count>& rows) const {
        if(rows.size() > 16) resource_limit();
        std::uint64_t charge = 0;
        for(const auto& row : rows) charge = sum(charge, sum(row.first.size(), row.second.size()));
        if(charge > options.descriptor.max_transaction_bytes) resource_limit();
    }
    Digest digest(ByteView key) const { return hooks.force_digest_collision ? Digest{} : source_digest(key); }

    struct Bucket final {
        std::optional<SourceRow> match;
        std::uint64_t rows = 0, bytes = 0;
    };
    Bucket bucket(const JournalTxn& txn, const Profile& profile, const ConversationRef& ref,
        const ByteBuffer& full_key, Work& work) const {
        const auto hashed = digest(view(full_key));
        const auto start = encode_source_key({ref.id, hashed, 0});
        Bucket result;
        mdbxc::ReadBudget budget({SIZE_MAX, SIZE_MAX, SIZE_MAX, SIZE_MAX, SIZE_MAX});
        completed(txn.tables[2].scan_prefix({start.data(), 42}, budget, [&](auto key, auto raw) {
            if(result.rows >= profile.descriptor.bucket_rows) corrupt();
            work.visit(view(key), view(raw), profile.descriptor.bucket_bytes - result.bytes);
            const auto physical = decode_source_key(view(key));
            if(physical.slot != result.rows) corrupt();
            ++result.rows;
            result.bytes += raw.size;
            work.scratch(sum(4U * raw.size,
                sum(object_reserve(profile.descriptor.codec),
                    4096U * sizeof(ArtifactBindingId))));
            auto row = stored([&profile, &key, &raw] {
                return decode_source_row(unwrap_value(profile, TableKind::Sources, view(key), view(raw)));
            });
            stored([&row] { validate_logical_source_key(view(row.key)); });
            auto original = stored([&row, &profile] {
                return decode_witness(view(row.witness), static_cast<std::size_t>(profile.descriptor.max_observation_bytes));
            });
            // Wire length and logical observation charge are different budgets.
            // Validate retained input against its immutable profile after the
            // physical parser, rather than treating the logical cap as a wire cap.
            const auto original_preflight = detail::preflight_observation(original,
                profile.descriptor.codec.fields, static_cast<std::size_t>(profile.descriptor.max_observation_bytes));
            if(original_preflight.status != ConversationWriteStatus::Applied ||
                detail::source_status(original.source, original.conversation, original.scope,
                    profile.descriptor.codec.fields) != ConversationWriteStatus::Applied ||
                detail::target_status(original, profile.descriptor.codec.fields) != ConversationWriteStatus::Applied ||
                detail::observation_status(original) != ConversationWriteStatus::Applied) corrupt();
            if(row.ref.conversation != ref || row.ref.revision.value() != 1 || !row.generation ||
                row.generation > profile.generation || original.conversation != ref ||
                encode_logical_source_key(original.source) != row.key || digest(view(row.key)) != hashed) corrupt();
            if(row.key == full_key) {
                if(result.match) corrupt();
                work.prepare(sum(sizeof(SourceRow), sum(row.key.size(), row.witness.size())));
                result.match.emplace(std::move(row));
            }
            return true;
        }, txn.guard));
        return result;
    }

    // Only owned state may leave the callback. Current decodes directly
    // from a view, while exact/history retain their existing owning rows.
    template<typename Visitor>
    std::uint64_t inspect_revision(const Profile& profile, const EntryRef& ref, ByteView key, ByteView raw,
        Work& work, Visitor&& visitor) const {
        const CurrentPhaseScope phase(work.phase_profile, CurrentReadPhase::RowValidation);
        work.prepare(sum(sum(raw.size, sum(raw.size, raw.size)), object_reserve(profile.descriptor.codec)));
        const auto row = stored([&] {
            const auto body = unwrap_value(profile, TableKind::Events, key, raw,
                kMaxPhysicalBytes, work.phase_profile, &events_prefix);
            const CurrentPhaseScope framing(work.phase_profile, CurrentReadPhase::RevisionFraming);
            return decode_revision_row_view(body);
        });
        if(!row.generation || row.generation > profile.generation ||
            ref.revision.value() > profile.quotas.revisions_per_entry) corrupt();
        const bool original = ref.revision.value() == 1;
        if(original ? row.receipt.has_value() : (!row.receipt ||
            row.receipt->previous_revision.value() != ref.revision.value() - 1)) corrupt();
        visitor(row);
        return row.generation;
    }

    void verify_generation(const JournalTxn& txn, const Profile& profile, const EntryRef& ref,
        std::uint64_t ordinal, Work& work) const {
        const auto key = generation_key_bytes(ordinal);
        if(!read_row(txn, 1, view(key), work, kMaxGenerationValueBytes, [&](ByteView bytes) {
            const CurrentPhaseScope phase(work.phase_profile, CurrentReadPhase::GenerationValidation);
            const auto generation = stored([&] {
                return decode_generation_row(unwrap_value(profile, TableKind::Events, view(key), bytes,
                    kMaxPhysicalBytes, work.phase_profile, &events_prefix));
            });
            const auto operation = ref.revision.value() == 1 ? GenerationKind::Import : GenerationKind::Correction;
            if(generation.kind != operation || generation.conversation != ref.conversation || !generation.entry ||
                generation.entry->first != ref.entry || generation.entry->second != ref.revision) corrupt();
        }, CurrentReadPhase::GenerationLookup)) corrupt();
    }

    RevisionRow own_revision(const Profile& profile, const EntryRef& ref, ByteView key, ByteView bytes,
        Work& work) const {
        RevisionRow row;
        inspect_revision(profile, ref, key, bytes, work, [&](const RevisionRowView& input) {
            row.generation = input.generation;
            row.receipt = input.receipt;
            row.frame.assign(input.frame.data, input.frame.data + input.frame.size);
        });
        return row;
    }

    std::optional<RevisionRow> revision(const JournalTxn& txn, const Profile& profile, const EntryRef& ref,
        const ScopeId&, Work& work) const {
        const auto key = revision_key_bytes({ref.conversation.id, ref.entry, ref.revision});
        std::optional<RevisionRow> row;
        if(!read_row(txn, 1, view(key), work,
            profile.descriptor.codec.max_frame_bytes + kRevisionValueOverheadBytes, [&](ByteView bytes) {
                row.emplace(own_revision(profile, ref, view(key), bytes, work));
            }, CurrentReadPhase::RevisionGet)) return std::nullopt;
        verify_generation(txn, profile, ref, row->generation, work);
        return row;
    }

    template<typename Visitor>
    std::optional<EntryRef> latest(const JournalTxn& txn, const Profile& profile,
        const ConversationRef& ref, EntryId entry, Work& work, Visitor&& visitor) const {
        const CurrentPhaseScope phase(work.phase_profile, CurrentReadPhase::RowLookup);
        const auto start = revision_key_bytes({ref.id, entry, EventRevision{kMax}});
        std::optional<EntryRef> selected;
        mdbxc::ReadBudget budget({SIZE_MAX, SIZE_MAX, 1, SIZE_MAX, 1});
        const CurrentPhaseScope seek_phase(work.phase_profile, CurrentReadPhase::CursorSeek);
        completed(txn.tables[1].scan_from(mapped(view(start)), budget, [&](auto key, auto raw) {
            if(key.size < 18 || std::memcmp(key.data, start.data(), 18) != 0) return false;
            work.visit(view(key), view(raw), profile.descriptor.codec.max_frame_bytes + kRevisionValueOverheadBytes);
            const auto physical = decode_revision_key(view(key));
            selected = EntryRef{ref, physical.entry, physical.revision};
            visitor(*selected, view(key), view(raw));
            return false;
        }, txn.guard, true));
        return selected;
    }

    bool targets_valid(const JournalTxn& txn, const Profile& profile, const ConversationEnvelope& envelope,
        const ConversationStoreAccess& access, Work& work) const {
        const auto accessible = [&](const EntryRef& target) {
            return target.conversation.allocation_namespace == options.allocation_namespace &&
                conversation(txn, profile, target.conversation, access, work).has_value();
        };
        for(const auto& link : envelope.metadata.links) {
            if(const auto* target = std::get_if<EntryRef>(&link.target)) {
                WorkPhase lookup(work);
                if(!accessible(*target)) return false;
                const auto row = revision(txn, profile, *target, access.scope, work);
                if(!row) return false;
                static_cast<void>(decode(profile, *row, *target, access.scope));
            }
        }
        if(const auto* result = std::get_if<ConversationToolResultObserved>(&envelope.payload)) {
            if(const auto* target = std::get_if<EntryRef>(&result->call)) {
                WorkPhase lookup(work);
                if(!accessible(*target)) return false;
                const auto row = revision(txn, profile, *target, access.scope, work);
                if(!row) return false;
                const auto target_envelope = decode(profile, *row, *target, access.scope);
                const auto* call = std::get_if<ConversationToolCallObserved>(&target_envelope.payload);
                if(!call || call->call_id != result->call_id) return false;
            }
        }
        return true;
    }

    template<typename Row>
    ConversationEnvelope decode(const Profile& profile, const Row& row,
        const EntryRef& ref, const ScopeId& scope) const {
        try {
            auto envelope = deserialize_conversation_envelope(view(row.frame), {profile.descriptor.codec, true});
            if(envelope.metadata.ref != ref || envelope.metadata.scope.value() != scope.value()) corrupt();
            return envelope;
        } catch(const ConversationCodecError&) { corrupt(); }
    }

    struct MessageState final {
        EntryRef root;
        std::optional<EntryRef> content_ref;
    };

    std::optional<MessageState> message_state(const JournalTxn& txn, const Profile& profile,
        const ConversationStoreAccess& access, const EntryRef& target, Work& work) const {
        MessageState result;
        auto current = target;
        std::size_t hops = 0;
        const auto advance = [&current, &target](const EntryRef& next) {
            // Admission only targets earlier retained occurrences. Corrections
            // cannot retarget them, so strict descent detects cycles/forward
            // edges without quadratic visited searches or an ancestry buffer.
            if(!is_valid_entry_ref(next) || next.conversation != target.conversation ||
                next.entry.value() >= current.entry.value()) corrupt();
            current = next;
        };
        // Each target hop consumes physical read budgets. No recursion or
        // persistent graph/index is needed to follow exact retained bindings.
        for(;;) {
            if(hops >= kMaxStateTraversal || hops >= profile.quotas.entries)
                resource_limit();
            if(!is_valid_entry_ref(current) || current.conversation != target.conversation ||
                current.conversation.allocation_namespace != options.allocation_namespace) return std::nullopt;
            ++hops;
            WorkPhase row_work(work);
            const auto row = revision(txn, profile, current, access.scope, work);
            if(!row) return std::nullopt;
            const auto envelope = decode(profile, *row, current, access.scope);
            const auto type = detail::conversation_payload_family(envelope);
            if(type == 0 || type == 1) { result.root = current; break; }
            const auto* payload = std::get_if<ConversationPayload>(&envelope.payload);
            if(!payload) return std::nullopt;
            if(const auto* value = std::get_if<ConversationEdited>(payload)) advance(value->affected);
            else if(const auto* value = std::get_if<ConversationTombstoned>(payload)) advance(value->affected);
            else if(const auto* value = std::get_if<ConversationRestored>(payload)) advance(value->affected);
            else return std::nullopt;
        }
        current = target;
        hops = 0;
        for(;;) {
            if(hops >= kMaxStateTraversal || hops >= profile.quotas.entries)
                resource_limit();
            ++hops;
            WorkPhase row_work(work);
            const auto row = revision(txn, profile, current, access.scope, work);
            if(!row) return std::nullopt;
            const auto envelope = decode(profile, *row, current, access.scope);
            const auto type = detail::conversation_payload_family(envelope);
            if(type == 0 || type == 1 || type == 2) { result.content_ref = current; break; }
            if(type == 3) break;
            const auto* payload = std::get_if<ConversationPayload>(&envelope.payload);
            const auto* restore = payload ? std::get_if<ConversationRestored>(payload) : nullptr;
            if(!restore) return std::nullopt;
            advance(restore->retained_state);
        }
        return result;
    }

    bool state_target_valid(const JournalTxn& txn, const Profile& profile,
        const ConversationStoreAccess& access, const ConversationEnvelope& envelope, Work& work) const {
        const auto* payload = std::get_if<ConversationPayload>(&envelope.payload);
        if(!payload) return true;
        const EntryRef* affected = nullptr;
        if(const auto* value = std::get_if<ConversationEdited>(payload)) affected = &value->affected;
        else if(const auto* value = std::get_if<ConversationTombstoned>(payload)) affected = &value->affected;
        else if(const auto* value = std::get_if<ConversationRestored>(payload)) affected = &value->affected;
        if(!affected) return true;
        if(affected->conversation != envelope.metadata.ref.conversation) return false;
        const auto prior = message_state(txn, profile, access, *affected, work);
        if(!prior) return false;
        if(const auto* restore = std::get_if<ConversationRestored>(payload)) {
            const auto retained = message_state(txn, profile, access, restore->retained_state, work);
            return retained && retained->root.entry == prior->root.entry && retained->content_ref.has_value();
        }
        return true;
    }

    ConversationContinuation continuation(const ConversationStoreAccess& access, const ConversationRef& ref,
        std::uint64_t frontier, std::uint64_t entry, std::uint64_t revision, bool is_current = false) const {
        auto state = std::make_shared<HistoryState>();
        state->instance = instance;
        state->incarnation = identity.incarnation;
        state->conversation = ref;
        state->scope = access.scope;
        state->policy_binding = access.policy_binding;
        state->frontier = frontier;
        state->entry = entry;
        state->revision = revision;
        state->is_current = is_current;
        return ContinuationAccess::make_continuation(std::move(state));
    }

    ConversationReadResult history(const ConversationStoreAccess&, const ConversationRef&,
        const ConversationReadLimits&, const std::optional<ConversationContinuation>&,
        std::optional<std::uint64_t> explicit_frontier, std::uint64_t entry, std::uint64_t revision) const;
    ConversationReadResult current(const ConversationStoreAccess&, const ConversationRef&,
        const ConversationReadLimits&, const std::optional<ConversationContinuation>&,
        std::optional<std::uint64_t> explicit_frontier, std::uint64_t seek_root) const;
};

MdbxConversationDurable::MdbxConversationDurable(DurableOptions options, QualificationHooks hooks)
    : m_impl(std::make_unique<Impl>(std::move(options), hooks, ProfileBootstrap::Qualification)) {}
MdbxConversationDurable::MdbxConversationDurable(DurableOptions options, ProfileBootstrap bootstrap)
    : m_impl(std::make_unique<Impl>(std::move(options), QualificationHooks{}, bootstrap)) {}
MdbxConversationDurable::~MdbxConversationDurable() = default;

ConversationWriteResult MdbxConversationDurable::create_conversation(
    const ConversationStoreAccess& access, const ConversationRef& ref) {
    if(!valid_access(access)) return refused(ConversationWriteStatus::Denied);
    if(!is_valid_conversation_ref(ref) || ref.allocation_namespace != m_impl->options.allocation_namespace)
        return refused(ConversationWriteStatus::InvalidRequest);
    try {
        Work work{m_impl->options};
        m_impl->step(WriteStep::BeforeTransaction);
        JournalTxn txn(m_impl->options, m_impl->tables, true);
        auto profile = m_impl->load(txn, work, true);
        const auto key = encode_conversation_key(ref.id);
        if(read_row(txn, 0, view(key), work,
            profile.descriptor.codec.max_frame_bytes + kConversationValueOverheadBytes, [](ByteView) {})) {
            const auto row = m_impl->conversation(txn, profile, ref, access, work);
            if(!row) return refused(ConversationWriteStatus::NotFound);
            return {ConversationWriteStatus::NoChange, std::nullopt, profile.generation};
        }
        const auto size = access.scope.value().size();
        if(profile.generation == kMax || !fits(profile.conversation_count, 1, profile.quotas.conversations) ||
            size > profile.descriptor.codec.max_frame_bytes || size > profile.descriptor.codec.max_owned_bytes ||
            !fits(profile.canonical_charge, size, profile.quotas.canonical_bytes)) return refused(ConversationWriteStatus::ResourceLimit);
        work.prepare(sum(4096, sum(size, sum(size, size))));
        ++profile.generation;
        ++profile.conversation_count;
        profile.canonical_charge += size;
        const auto body = encode_conversation_row({access.scope, profile.generation, 1});
        const auto generation_key = encode_generation_key(profile.generation);
        const auto generation_body = encode_generation_row({GenerationKind::Create, ref, std::nullopt});
        const auto profile_key = encode_profile_key();
        const auto profile_body = encode_profile(profile);
        const std::array<std::pair<ByteBuffer, ByteBuffer>, 3> rows{{
            {key, m_impl->value(profile, TableKind::Metadata, key, body)},
            {generation_key, m_impl->value(profile, TableKind::Events, generation_key, generation_body)},
            {profile_key, m_impl->value(profile, TableKind::Metadata, profile_key, profile_body)}}};
        m_impl->transaction_size(rows);
        ConversationWriteResult result{ConversationWriteStatus::Applied, std::nullopt, profile.generation};
        m_impl->step(WriteStep::BeforeWrites);
        put(txn, 0, rows[0].first, rows[0].second, true);
        m_impl->step(WriteStep::AfterConversation);
        put(txn, 1, rows[1].first, rows[1].second, true);
        m_impl->step(WriteStep::AfterGeneration);
        put(txn, 0, rows[2].first, rows[2].second, false);
        m_impl->step(WriteStep::AfterProfile);
        m_impl->step(WriteStep::BeforeCommit);
        txn.guard.commit();
        m_impl->committed();
        return result;
    } catch(const CodecError& error) {
        if(error.code() == CodecCode::ResourceLimit) return refused(ConversationWriteStatus::ResourceLimit);
        throw;
    }
}

ConversationWriteResult MdbxConversationDurable::import_observation(
    const ConversationStoreAccess& access, const ConversationSourceObservation& input) {
    if(!valid_access(access) || access.scope.value() != input.scope.value()) return refused(ConversationWriteStatus::Denied);
    if(!is_valid_conversation_ref(input.conversation) ||
        input.conversation.allocation_namespace != m_impl->options.allocation_namespace)
        return refused(ConversationWriteStatus::NotFound);
    try {
        Work work{m_impl->options};
        m_impl->step(WriteStep::BeforeTransaction);
        JournalTxn txn(m_impl->options, m_impl->tables, true);
        auto profile = m_impl->load(txn, work, true);
        auto conversation = m_impl->conversation(txn, profile, input.conversation, access, work);
        if(!conversation) return refused(ConversationWriteStatus::NotFound);
        work.scratch(kMaxExternalObjectRefBytes);
        const auto preflight = detail::preflight_observation(input, profile.descriptor.codec.fields,
            static_cast<std::size_t>(profile.descriptor.max_observation_bytes));
        if(preflight.status != ConversationWriteStatus::Applied) return refused(preflight.status);
        // Validation probes are temporary, not future writer buffers. Replay
        // must not reserve normalisation/encoding storage it will never use.
        work.scratch(sum(3U * preflight.bytes, 2U * object_reserve(profile.descriptor.codec)));
        const auto source_status = detail::source_status(input.source, input.conversation, input.scope,
            profile.descriptor.codec.fields);
        if(source_status != ConversationWriteStatus::Applied) return refused(source_status);
        const auto target_status = detail::target_status(input, profile.descriptor.codec.fields);
        if(target_status != ConversationWriteStatus::Applied) return refused(target_status);
        const auto observation_status = detail::observation_status(input);
        if(observation_status != ConversationWriteStatus::Applied) return refused(observation_status);
        work.prepare(sum(preflight.bytes, 4096)); // Retained logical key, before allocation.
        auto full_key = encode_logical_source_key(input.source);
        auto bucket = m_impl->bucket(txn, profile, input.conversation, full_key, work);
        if(bucket.match) {
            {
                work.scratch(sum(2U * bucket.match->witness.size(), sum(object_reserve(profile.descriptor.codec),
                    4096U * sizeof(ArtifactBindingId))));
                const auto original = stored([&bucket, &profile] {
                    return decode_witness(view(bucket.match->witness),
                        static_cast<std::size_t>(profile.descriptor.max_observation_bytes));
                });
                if(!detail::same_witness(input, original)) return refused(ConversationWriteStatus::Conflict);
                if(original.scope.value() != access.scope.value()) corrupt();
            }
            const auto record = m_impl->revision(txn, profile, bucket.match->ref, access.scope, work);
            if(!record || record->generation != bucket.match->generation) corrupt();
            static_cast<void>(m_impl->decode(profile, *record, bucket.match->ref, access.scope));
            return {ConversationWriteStatus::NoChange, bucket.match->ref, bucket.match->generation};
        }
        std::optional<ConversationLinkTarget> resolved;
        // The selected target survives the lookup phase; bucket and decoded
        // target-revision scratch do not survive into writer preparation.
        work.prepare(sum(preflight.bytes, object_reserve(profile.descriptor.codec)));
        {
        WorkPhase lookup(work);
        if(const auto* result = std::get_if<ConversationSourceToolResult>(&input.payload)) {
            if(const auto* exact = std::get_if<EntryRef>(&result->call)) resolved = *exact;
            else if(const auto* target = std::get_if<ConversationSourceTarget>(&result->call)) {
                const auto key = encode_logical_source_key(target->source);
                const auto found = m_impl->bucket(txn, profile, input.conversation, key, work);
                if(found.match) resolved = found.match->ref;
                else resolved = detail::unresolved_source_target(*target);
            } else resolved = copy_unresolved_conversation_target(std::get<UnresolvedConversationTarget>(result->call));
            if(const auto* exact = std::get_if<EntryRef>(&*resolved)) {
                if(!is_valid_entry_ref(*exact)) return refused(ConversationWriteStatus::InvalidRequest);
                const auto target = m_impl->revision(txn, profile, *exact, access.scope, work);
                if(!target) return refused(ConversationWriteStatus::InvalidRequest);
                const auto envelope = m_impl->decode(profile, *target, *exact, access.scope);
                const auto* call = std::get_if<ConversationToolCallObserved>(&envelope.payload);
                if(!call || call->call_id != result->call_id) return refused(ConversationWriteStatus::InvalidRequest);
            }
        }
        const auto state_ref = EntryRef{input.conversation, EntryId{conversation->next_entry}, EventRevision{std::uint64_t{1}}};
        ConversationEnvelope state_probe;
        state_probe.metadata.ref = state_ref;
        state_probe.metadata.scope = input.scope;
        state_probe.payload = detail::normalize_observation(input, state_ref, std::nullopt).payload;
        if(!m_impl->state_target_valid(txn, profile, access, state_probe, work))
            return refused(ConversationWriteStatus::InvalidRequest);
        }
        if(profile.generation == kMax || profile.revision_count == kMax || conversation->next_entry == kMax ||
            !profile.quotas.revisions_per_entry ||
            !fits(profile.entry_count, 1, profile.quotas.entries) || !fits(profile.mapping_count, 1, profile.quotas.mapping_rows))
            return refused(ConversationWriteStatus::ResourceLimit);
        // Twelve logical-input copies cover normalisation, AMCE validation/
        // encode scratch, witness, physical bodies and wrapped values. Four
        // independent object slabs cover non-wire container storage. This is a
        // conservative buffer charge, not allocator overhead or an RSS bound.
        work.prepare(sum(12U * sum(preflight.bytes, 4096), 4U * object_reserve(profile.descriptor.codec)));
        const EntryRef ref{input.conversation, EntryId{conversation->next_entry}, EventRevision{std::uint64_t{1}}};
        auto envelope = detail::normalize_observation(input, ref, std::move(resolved));
        auto frame = serialize_conversation_envelope(envelope, profile.descriptor.codec);
        auto witness = encode_witness(input, static_cast<std::size_t>(profile.descriptor.max_observation_bytes));
        const auto logical = detail::source_key(input.source);
        const auto mapping_charge = sum(sum(preflight.bytes, logical.charge()), sum(32, input.conversation.allocation_namespace.size()));
        if(!fits(profile.canonical_charge, frame.size(), profile.quotas.canonical_bytes) ||
            !fits(profile.mapping_charge, mapping_charge, profile.quotas.mapping_bytes)) return refused(ConversationWriteStatus::ResourceLimit);
        ++profile.generation;
        ++profile.entry_count;
        ++profile.revision_count;
        ++profile.mapping_count;
        profile.canonical_charge += frame.size();
        profile.mapping_charge += mapping_charge;
        ++conversation->next_entry;
        const auto revision_key = encode_revision_key({ref.conversation.id, ref.entry, ref.revision});
        const auto revision_body = encode_revision_row({profile.generation, std::nullopt, std::move(frame)});
        const auto source_key = encode_source_key({ref.conversation.id, m_impl->digest(view(full_key)), static_cast<std::uint32_t>(bucket.rows)});
        const auto source_body = encode_source_row({std::move(full_key), std::move(witness), ref, profile.generation});
        auto source_value = m_impl->value(profile, TableKind::Sources, source_key, source_body);
        if(bucket.rows >= profile.descriptor.bucket_rows ||
            !fits(bucket.bytes, source_value.size(), profile.descriptor.bucket_bytes)) return refused(ConversationWriteStatus::ResourceLimit);
        const auto generation_key = encode_generation_key(profile.generation);
        const auto generation_body = encode_generation_row({GenerationKind::Import, ref.conversation, std::make_pair(ref.entry, ref.revision)});
        const auto conversation_key = encode_conversation_key(ref.conversation.id);
        const auto conversation_body = encode_conversation_row(*conversation);
        const auto profile_key = encode_profile_key();
        const auto profile_body = encode_profile(profile);
        // An array avoids initializer_list's hidden copy of every owning value.
        const std::array<std::pair<ByteBuffer, ByteBuffer>, 5> rows{{
            {revision_key, m_impl->value(profile, TableKind::Events, revision_key, revision_body)},
            {source_key, std::move(source_value)},
            {generation_key, m_impl->value(profile, TableKind::Events, generation_key, generation_body)},
            {conversation_key, m_impl->value(profile, TableKind::Metadata, conversation_key, conversation_body)},
            {profile_key, m_impl->value(profile, TableKind::Metadata, profile_key, profile_body)}}};
        m_impl->transaction_size(rows);
        ConversationWriteResult result{ConversationWriteStatus::Applied, ref, profile.generation};
        static_assert(std::is_nothrow_move_constructible_v<ConversationWriteResult>);
        m_impl->step(WriteStep::BeforeWrites);
        put(txn, 1, rows[0].first, rows[0].second, true);
        m_impl->step(WriteStep::AfterRevision);
        put(txn, 2, rows[1].first, rows[1].second, true);
        m_impl->step(WriteStep::AfterSource);
        put(txn, 1, rows[2].first, rows[2].second, true);
        m_impl->step(WriteStep::AfterGeneration);
        put(txn, 0, rows[3].first, rows[3].second, false);
        m_impl->step(WriteStep::AfterConversation);
        put(txn, 0, rows[4].first, rows[4].second, false);
        m_impl->step(WriteStep::AfterProfile);
        m_impl->step(WriteStep::BeforeCommit);
        txn.guard.commit();
        m_impl->committed();
        return result;
    } catch(const ConversationCodecError& error) {
        return refused(error.code() == ConversationCodecCode::ResourceLimit ?
            ConversationWriteStatus::ResourceLimit : ConversationWriteStatus::InvalidRequest);
    } catch(const CodecError& error) {
        if(error.code() == CodecCode::ResourceLimit) return refused(ConversationWriteStatus::ResourceLimit);
        throw;
    }
}

ConversationWriteResult MdbxConversationDurable::correct(const ConversationStoreAccess& access,
    const ConversationEnvelope& envelope, EventRevision expected, const std::string& reason_code) {
    if(!valid_access(access) || envelope.metadata.scope.value() != access.scope.value())
        return refused(ConversationWriteStatus::Denied);
    const auto& ref = envelope.metadata.ref;
    if(!is_valid_conversation_ref(ref.conversation) || ref.entry.empty() ||
        ref.conversation.allocation_namespace != m_impl->options.allocation_namespace)
        return refused(ConversationWriteStatus::NotFound);
    try {
        Work work{m_impl->options};
        m_impl->step(WriteStep::BeforeTransaction);
        JournalTxn txn(m_impl->options, m_impl->tables, true);
        auto profile = m_impl->load(txn, work, true);
        if(!m_impl->conversation(txn, profile, ref.conversation, access, work))
            return refused(ConversationWriteStatus::NotFound);
        const auto latest = m_impl->latest(txn, profile, ref.conversation, ref.entry, work,
            [](const EntryRef&, ByteView, ByteView) {});
        if(!latest) return refused(ConversationWriteStatus::NotFound);
        const auto previous = m_impl->revision(txn, profile, *latest, access.scope, work);
        if(!previous) corrupt();
        // A stale request is not converted into an identical-content replay.
        if(latest->revision != expected) return refused(ConversationWriteStatus::Conflict);
        if(expected.value() == kMax || ref.revision.value() != expected.value() + 1 ||
            !is_valid_conversation_namespace(reason_code)) return refused(ConversationWriteStatus::InvalidRequest);
        // Reserve a finite codec-sized output before encoding. This conservative
        // local scratch policy may refuse even a smaller value under a stricter
        // live budget; it never diagnoses existing data as corrupt. No future
        // changed-writer buffers are reserved on the NoChange path.
        const auto output_reserve = profile.descriptor.codec.max_frame_bytes;
        work.prepare(output_reserve);
        work.scratch(sum(2U * object_reserve(profile.descriptor.codec), kMaxExternalObjectRefBytes));
        auto frame = serialize_conversation_envelope(envelope, profile.descriptor.codec);
        work.live -= output_reserve - frame.size();
        if(detail::conversation_payload_family(envelope) < 0 ||
            std::any_of(envelope.extensions.begin(), envelope.extensions.end(),
                [](const auto& value) { return value.is_critical; }))
            return refused(ConversationWriteStatus::Unsupported);
        {
            WorkPhase comparison(work);
            work.prepare(sum(2U * frame.size(), 2U * object_reserve(profile.descriptor.codec)));
            auto normalized = copy_conversation_envelope(envelope);
            normalized.metadata.ref.revision = expected;
            if(serialize_conversation_envelope(normalized, profile.descriptor.codec) == previous->frame)
                return {ConversationWriteStatus::NoChange, *latest, profile.generation};
        }
        {
            WorkPhase validation(work);
            const auto old_envelope = m_impl->decode(profile, *previous, *latest, access.scope);
            if(!detail::same_conversation_immutable_binding(envelope, old_envelope) ||
                !m_impl->targets_valid(txn, profile, envelope, access, work))
                return refused(ConversationWriteStatus::InvalidRequest);
        }
        const auto charge = sum(frame.size(), reason_code.size());
        if(profile.generation == kMax || profile.revision_count == kMax ||
            ref.revision.value() > profile.quotas.revisions_per_entry ||
            !fits(profile.canonical_charge, charge, profile.quotas.canonical_bytes))
            return refused(ConversationWriteStatus::ResourceLimit);
        work.prepare(sum(3U * frame.size(), 4096));
        ++profile.generation;
        ++profile.revision_count;
        profile.canonical_charge += charge;
        const auto revision_key = encode_revision_key({ref.conversation.id, ref.entry, ref.revision});
        const auto revision_body = encode_revision_row({profile.generation,
            CorrectionReceipt{expected, reason_code}, std::move(frame)});
        const auto generation_key = encode_generation_key(profile.generation);
        const auto generation_body = encode_generation_row({GenerationKind::Correction, ref.conversation,
            std::make_pair(ref.entry, ref.revision)});
        const auto profile_key = encode_profile_key();
        const auto profile_body = encode_profile(profile);
        const std::array<std::pair<ByteBuffer, ByteBuffer>, 3> rows{{
            {revision_key, m_impl->value(profile, TableKind::Events, revision_key, revision_body)},
            {generation_key, m_impl->value(profile, TableKind::Events, generation_key, generation_body)},
            {profile_key, m_impl->value(profile, TableKind::Metadata, profile_key, profile_body)}}};
        m_impl->transaction_size(rows);
        ConversationWriteResult result{ConversationWriteStatus::Applied, ref, profile.generation};
        static_assert(std::is_nothrow_move_constructible_v<ConversationWriteResult>);
        m_impl->step(WriteStep::BeforeWrites);
        put(txn, 1, rows[0].first, rows[0].second, true);
        m_impl->step(WriteStep::AfterRevision);
        put(txn, 1, rows[1].first, rows[1].second, true);
        m_impl->step(WriteStep::AfterGeneration);
        put(txn, 0, rows[2].first, rows[2].second, false);
        m_impl->step(WriteStep::AfterProfile);
        m_impl->step(WriteStep::BeforeCommit);
        txn.guard.commit();
        m_impl->committed();
        return result;
    } catch(const ConversationCodecError& error) {
        return refused(error.code() == ConversationCodecCode::ResourceLimit ?
            ConversationWriteStatus::ResourceLimit : ConversationWriteStatus::InvalidRequest);
    } catch(const CodecError& error) {
        if(error.code() == CodecCode::ResourceLimit) return refused(ConversationWriteStatus::ResourceLimit);
        throw;
    }
}

ConversationReadResult MdbxConversationDurable::read_exact(const ConversationStoreAccess& access,
    const EntryRef& ref, const ConversationReadLimits& limits) const {
    if(!valid_access(access)) return refused(ConversationReadStatus::Denied);
    if(!is_valid_entry_ref(ref) || ref.conversation.allocation_namespace != m_impl->options.allocation_namespace ||
        !valid_limits(limits)) return refused(ConversationReadStatus::InvalidRequest);
    try {
        Work work{m_impl->options};
        JournalTxn txn(m_impl->options, m_impl->tables, false);
        const auto profile = m_impl->load(txn, work, false);
        if(!m_impl->conversation(txn, profile, ref.conversation, access, work)) return refused(ConversationReadStatus::NotFound);
        if(!limits.max_items || !limits.max_visited_records) return refused(ConversationReadStatus::BudgetExhausted);
        const auto row = m_impl->revision(txn, profile, ref, access.scope, work);
        if(!row) return refused(ConversationReadStatus::NotFound);
        auto result = refused(ConversationReadStatus::Complete);
        result.commit_generation = profile.generation;
        const auto charge = revision_charge(*row);
        if(charge > limits.max_output_bytes) { result.status = ConversationReadStatus::OversizedItem; return result; }
        if(row->frame.size() > limits.max_decoded_bytes) { result.status = ConversationReadStatus::BudgetExhausted; return result; }
        result.records.push_back({m_impl->decode(profile, *row, ref, access.scope),
            public_receipt(*row), row->generation});
        result.visited_records = 1;
        result.decoded_bytes = row->frame.size();
        result.output_bytes = static_cast<std::size_t>(charge);
        return result;
    } catch(const CodecError& error) {
        if(error.code() == CodecCode::ResourceLimit) return refused(ConversationReadStatus::BudgetExhausted);
        throw;
    }
}

ConversationReadResult MdbxConversationDurable::Impl::history(const ConversationStoreAccess& access,
    const ConversationRef& ref, const ConversationReadLimits& limits,
    const std::optional<ConversationContinuation>& token, std::optional<std::uint64_t> explicit_frontier,
    std::uint64_t seek_entry, std::uint64_t seek_revision) const {
    if(!valid_access(access)) return refused(ConversationReadStatus::Denied);
    if(!is_valid_conversation_ref(ref) || ref.allocation_namespace != options.allocation_namespace ||
        !valid_limits(limits)) return refused(ConversationReadStatus::InvalidRequest);
    std::uint64_t frontier = explicit_frontier.value_or(0);
    if(explicit_frontier && (!frontier || (!seek_entry != !seek_revision)))
        return refused(ConversationReadStatus::InvalidRequest);
    if(token) {
        const auto* state = dynamic_cast<const HistoryState*>(ContinuationAccess::continuation_state(*token));
        if(!state || state->instance != instance || state->incarnation != identity.incarnation ||
            state->conversation != ref || state->scope.value() != access.scope.value() ||
            state->policy_binding != access.policy_binding || !state->frontier ||
            state->is_current || (!state->entry != !state->revision)) return refused(ConversationReadStatus::InvalidContinuation);
        frontier = state->frontier;
        seek_entry = state->entry;
        seek_revision = state->revision;
    }
    try {
        Work work{options};
        JournalTxn txn(options, tables, false);
        const auto profile = load(txn, work, false);
        const auto stream = conversation(txn, profile, ref, access, work);
        if(!stream) return refused(ConversationReadStatus::NotFound);
        if(!token && !explicit_frontier) frontier = profile.generation;
        if(frontier < stream->created_generation || frontier > profile.generation ||
            (seek_entry && seek_entry >= stream->next_entry))
            return refused(token ? ConversationReadStatus::InvalidContinuation : ConversationReadStatus::InvalidRequest);
        // Reserve token ownership before retaining decoded rows so stopping a
        // page cannot lose consumed work to a late continuation-budget check.
        work.prepare(sum(access.scope.value().size(), sum(ref.allocation_namespace.size(),
            sum(access.policy_binding.size(), 4096))));
        auto result = refused(ConversationReadStatus::Complete);
        result.commit_generation = frontier;
        const auto stop = [&](ConversationReadStatus status) {
            result.status = status;
            result.continuation = continuation(access, ref, frontier, seek_entry, seek_revision);
            return std::move(result);
        };
        for(;;) {
            const auto start = revision_key_bytes({ref.id, EntryId{seek_entry ? seek_entry : std::uint64_t{1}},
                EventRevision{seek_revision ? seek_revision : std::uint64_t{1}}});
            std::optional<ConversationReadStatus> stopped;
            {
                // Future rows use bounded physical work but no complete AMCE
                // decode/output charge. Release their scratch before moving on.
                WorkPhase row_work(work);
                try {
                    std::optional<RevisionKey> position;
                    std::optional<RevisionRow> row;
                    mdbxc::ReadBudget budget({SIZE_MAX, SIZE_MAX, 1, SIZE_MAX, 1});
                    completed(txn.tables[1].scan_from(mapped(view(start)), budget, [&](auto key, auto raw) {
                        if(key.size >= 10 && std::memcmp(key.data, start.data(), 10) == 0) {
                            work.visit(view(key), view(raw),
                                profile.descriptor.codec.max_frame_bytes + kRevisionValueOverheadBytes);
                            position = decode_revision_key(view(key));
                            // Keep the historical two-visit admission charge without
                            // fetching the identical row twice. Validate the ordinal
                            // outside the visitor: it needs a separate lookup.
                            work.visit(view(key), view(raw),
                                profile.descriptor.codec.max_frame_bytes + kRevisionValueOverheadBytes);
                            const EntryRef exact{ref, position->entry, position->revision};
                            row.emplace(own_revision(profile, exact, view(key), view(raw), work));
                        }
                        return false;
                    }, txn.guard, false, seek_entry != 0));
                    if(!position) break;
                    const auto& physical = *position;
                    const EntryRef exact{ref, physical.entry, physical.revision};
                    verify_generation(txn, profile, exact, row->generation, work);
                    if(row->generation > frontier) {
                        // Physical key order is not generation order across
                        // Entries. Advancing this checked pair also avoids an
                        // invisible-prefix rescan after raw budget exhaustion.
                        seek_entry = physical.entry.value();
                        seek_revision = physical.revision.value();
                    } else {
                        const auto charge = revision_charge(*row);
                        if(result.records.size() >= limits.max_items)
                            stopped = result.records.empty() ? ConversationReadStatus::BudgetExhausted :
                                ConversationReadStatus::Partial;
                        else if(charge > limits.max_output_bytes - result.output_bytes)
                            stopped = result.records.empty() ? ConversationReadStatus::OversizedItem :
                                ConversationReadStatus::Partial;
                        else if(result.visited_records >= limits.max_visited_records ||
                            row->frame.size() > limits.max_decoded_bytes - result.decoded_bytes)
                            stopped = ConversationReadStatus::BudgetExhausted;
                        else {
                            result.records.push_back({decode(profile, *row, exact, access.scope),
                                public_receipt(*row), row->generation});
                            ++result.visited_records;
                            result.decoded_bytes += row->frame.size();
                            result.output_bytes += static_cast<std::size_t>(charge);
                            seek_entry = physical.entry.value();
                            seek_revision = physical.revision.value();
                            // Retain a conservative complete row/object charge
                            // for every owning output; only scratch is released.
                            row_work.retained = work.live;
                        }
                    }
                } catch(const CodecError& error) {
                    if(error.code() != CodecCode::ResourceLimit) throw;
                    stopped = ConversationReadStatus::BudgetExhausted;
                }
            }
            if(stopped) return stop(*stopped);
        }
        return result;
    } catch(const CodecError& error) {
        if(error.code() == CodecCode::ResourceLimit) return refused(ConversationReadStatus::BudgetExhausted);
        throw;
    }
}

ConversationReadResult MdbxConversationDurable::read_history(const ConversationStoreAccess& access,
    const ConversationRef& ref, const ConversationReadLimits& limits,
    const std::optional<ConversationContinuation>& token) const {
    return m_impl->history(access, ref, limits, token, std::nullopt, 0, 0);
}

ConversationReadResult MdbxConversationDurable::read_history_at(const ConversationStoreAccess& access,
    const ConversationRef& ref, const ConversationReadLimits& limits, std::uint64_t frontier,
    std::uint64_t seek_entry, std::uint64_t seek_revision) const {
    return m_impl->history(access, ref, limits, std::nullopt, frontier, seek_entry, seek_revision);
}

ConversationReadResult MdbxConversationDurable::Impl::current(const ConversationStoreAccess& access,
    const ConversationRef& ref, const ConversationReadLimits& limits,
    const std::optional<ConversationContinuation>& token, std::optional<std::uint64_t> explicit_frontier,
    std::uint64_t seek_root) const {
    if(!valid_access(access)) return refused(ConversationReadStatus::Denied);
    if(!is_valid_conversation_ref(ref) || ref.allocation_namespace != options.allocation_namespace ||
        !valid_limits(limits) || (explicit_frontier && !*explicit_frontier))
        return refused(ConversationReadStatus::InvalidRequest);
    std::uint64_t frontier = explicit_frontier.value_or(0);
    if(token) {
        const auto* state = dynamic_cast<const HistoryState*>(ContinuationAccess::continuation_state(*token));
        if(!state || state->instance != instance || state->incarnation != identity.incarnation ||
            state->conversation != ref || state->scope.value() != access.scope.value() ||
            state->policy_binding != access.policy_binding || !state->frontier ||
            !state->is_current || state->revision) return refused(ConversationReadStatus::InvalidContinuation);
        frontier = state->frontier;
        seek_root = state->entry;
    }
    std::unique_lock<std::mutex> cache_lock(current_cache_mutex, std::defer_lock);
    bool use_cache = options.max_current_cache_bytes != 0;
    if(use_cache) cache_lock.lock();
    const auto requested_seek_root = seek_root;
    bool cache_participated = false;
    // At most one cache-to-baseline retry. A derived cache must not turn an
    // otherwise admissible baseline read into a live-byte refusal.
    for(;;) try {
        if(options.max_current_cache_bytes && !cache_lock.owns_lock()) cache_lock.lock();
        cache_participated = use_cache && current_cache != nullptr;
        seek_root = requested_seek_root;
        CurrentReadWork report;
        CurrentReadReport reporting{hooks.after_current_read, report, &cache_lock};
        CurrentPhaseProfile phase_profile(report, hooks.profile_current_phases);
        Work work{options, &report};
        if(hooks.profile_current_phases) work.phase_profile = &phase_profile;
        if(use_cache && current_cache) {
            report.cached_live_bytes = current_cache->owned_bytes;
            work.prepare(current_cache->owned_bytes);
        }
        JournalTxn txn(options, tables, false);
        const auto profile = load(txn, work, false);
        const auto stream = conversation(txn, profile, ref, access, work);
        if(!stream) return refused(ConversationReadStatus::NotFound);
        if(!token && !explicit_frontier) frontier = profile.generation;
        if(frontier < stream->created_generation || frontier > profile.generation || seek_root >= stream->next_entry)
            return refused(token ? ConversationReadStatus::InvalidContinuation : ConversationReadStatus::InvalidRequest);
        work.prepare(sum(access.scope.value().size(), sum(ref.allocation_namespace.size(),
            sum(access.policy_binding.size(), 4096))));
        auto result = refused(ConversationReadStatus::Complete);
        result.commit_generation = frontier;
        const auto stop = [&](ConversationReadStatus status) {
            result.status = status;
            result.continuation = continuation(access, ref, frontier, seek_root, 0, true);
            return std::move(result);
        };
        const auto cached_output = [&](bool hit) {
            const CurrentPhaseScope phase(work.phase_profile, CurrentReadPhase::Output);
            report.cache_hit = hit;
            // The cache is immutable under the instance lock. Admit exactly
            // this page before allocating, including independent output copies.
            const auto first = current_cache->folds.upper_bound(seek_root);
            auto end = first;
            std::size_t count = 0;
            for(; end != current_cache->folds.end() && count < limits.max_items; ++end) {
                const auto& fold = end->second;
                const auto charge = sum(fold.root_bytes, sum(fold.state_bytes, fold.content_bytes));
                if(charge > limits.max_output_bytes - result.output_bytes) break;
                work.prepare(sum(sizeof(ConversationMessageView),
                    sum(fold.origin_live_bytes, fold.retained_content_bytes)));
                result.output_bytes += static_cast<std::size_t>(charge);
                ++count;
            }
            result.messages.reserve(count);
            for(auto item = first; item != end; ++item) {
                result.messages.push_back(copy_message_view(item->second.view));
                seek_root = item->first;
            }
            if(end != current_cache->folds.end())
                return stop(count ? ConversationReadStatus::Partial : (limits.max_items ?
                    ConversationReadStatus::OversizedItem : ConversationReadStatus::BudgetExhausted));
            return std::move(result);
        };
        if(use_cache && current_cache) {
            if(current_cache->instance == instance && current_cache->incarnation == profile.incarnation &&
                current_cache->conversation == ref && current_cache->scope == access.scope.value() &&
                current_cache->policy_binding == access.policy_binding && current_cache->frontier == frontier)
                return cached_output(true);
            work.live -= current_cache->owned_bytes;
            current_cache.reset();
            report.cached_live_bytes = 0;
        }
        // Includes bookkeeping and destruction of the temporary occurrence state.
        const CurrentPhaseScope fold_phase(work.phase_profile, CurrentReadPhase::Fold);
        struct ContentVersion final {
            EntryId entry;
            EventRevision revision;
        };
        struct State final {
            std::uint64_t root = 0;
            int type = -1;
            // Direct content uses the retained exact revision, not the latest.
            // Only a restore needs to carry a transitive reference.
            ContentVersion restored{};
        };
        // Entries are admitted sequentially, starting at one. Only the exact
        // earlier prefix is addressable, including at a pinned frontier.
        constexpr std::size_t kOccurrenceCharge = 512;
        static_assert(3 * sizeof(State) <= kOccurrenceCharge, "growth fits the per-occurrence charge");
        std::vector<State> states;
        const auto occurrence = [&](std::uint64_t id) -> const State& {
            if(!id || id > states.size()) corrupt();
            return states[static_cast<std::size_t>(id - 1)];
        };
        std::map<std::uint64_t, CurrentFold> folds;
        std::uint64_t state_live_bytes = 0;
        const auto decode_input = [&](const RevisionRowView& row, const EntryRef& exact) {
            const CurrentPhaseScope phase(work.phase_profile, CurrentReadPhase::FrameDecode);
            if(result.visited_records >= limits.max_visited_records ||
                frame_size(row) > limits.max_decoded_bytes - result.decoded_bytes) resource_limit();
            auto envelope = decode(profile, row, exact, access.scope);
            ++result.visited_records;
            result.decoded_bytes += frame_size(row);
            report.frame_decodes = result.visited_records;
            report.decoded_bytes = result.decoded_bytes;
            return envelope;
        };
        try {
            // No mapped value escapes a callback. Resolve the generation in
            // the same transaction after releasing the borrowed frame.
            struct SelectedFrame final {
                std::optional<ConversationEnvelope> envelope;
                std::optional<CodecCode> decode_failure;
                std::uint64_t generation = 0;
                std::size_t size = 0, metadata_bytes = 0;
            };
            const auto inspect = [&](const EntryRef& exact, ByteView key, ByteView raw) {
                SelectedFrame frame;
                frame.generation = inspect_revision(profile, exact, key, raw, work,
                    [&](const RevisionRowView& input) {
                        if(input.generation > frontier) return;
                        // A missing generation must still be diagnosed when
                        // this caller has no remaining AMCE decode budget.
                        try { frame.envelope = decode_input(input, exact); }
                        catch(const CodecError& error) { frame.decode_failure = error.code(); return; }
                        frame.size = frame_size(input);
                        const auto family = detail::conversation_payload_family(*frame.envelope);
                        if(family == 0 || family == 1)
                            frame.metadata_bytes = inspect_conversation_frame(input.frame,
                                profile.descriptor.codec).metadata_bytes;
                    });
                return frame;
            };
            const auto verify = [&](const EntryRef& exact, const SelectedFrame& frame) {
                verify_generation(txn, profile, exact, frame.generation, work);
                if(frame.decode_failure) throw CodecError(*frame.decode_failure);
            };
            const auto exact_frame = [&](const EntryRef& exact) {
                const auto key = revision_key_bytes({ref.id, exact.entry, exact.revision});
                SelectedFrame frame;
                if(!read_row(txn, 1, view(key), work,
                    profile.descriptor.codec.max_frame_bytes + kRevisionValueOverheadBytes,
                    [&](ByteView bytes) { frame = inspect(exact, view(key), bytes); },
                    CurrentReadPhase::RevisionGet)) corrupt();
                verify(exact, frame);
                return frame;
            };
            for(std::uint64_t entry = 1; entry < stream->next_entry; ++entry) {
                WorkPhase row_work(work);
                const auto retain = [&](std::uint64_t amount) {
                    const auto retained = sum(row_work.retained, amount);
                    if(retained > options.max_live_bytes) resource_limit();
                    row_work.retained = retained;
                    work.observe(retained);
                };
                const auto clear_content = [&](CurrentFold& fold) {
                    fold.view.content.reset();
                    fold.view.content_ref.reset();
                    // Release only content actually freed; origin metadata and
                    // small occurrence/chain nodes remain in the input fold.
                    work.live -= fold.retained_content_bytes;
                    row_work.retained -= fold.retained_content_bytes;
                    fold.retained_content_bytes = 0;
                    fold.content_bytes = 0;
                };
                SelectedFrame row;
                auto selected = latest(txn, profile, ref, EntryId{entry}, work,
                    [&](const EntryRef& exact, ByteView key, ByteView raw) { row = inspect(exact, key, raw); });
                if(!selected) corrupt();
                verify(*selected, row);
                while(row.generation > frontier && selected->revision.value() > 1) {
                    selected->revision = EventRevision{selected->revision.value() - 1};
                    row = exact_frame(*selected);
                }
                // Only original admissions allocate EntryIds. Their generation
                // increases strictly with EntryId, unlike later corrections.
                if(!row.envelope) break;
                auto& envelope = *row.envelope;
                const auto type = detail::conversation_payload_family(envelope);
                if(type < 0) corrupt();
                // Admit occurrence and reference ownership before copying.
                // Historical frames are decoded work, not retained fold state.
                const auto state_charge = sum(kOccurrenceCharge, 3U * ref.allocation_namespace.size());
                work.prepare(state_charge);
                retain(state_charge);
                state_live_bytes = sum(state_live_bytes, state_charge);
                State state;
                state.type = type;
                auto* payload = std::get_if<ConversationPayload>(&envelope.payload);
                ConversationContent* content = nullptr;
                const EntryRef* affected = nullptr;
                if(payload) {
                    if(auto* value = std::get_if<ConversationMessageCreated>(payload)) content = &value->content;
                    else if(auto* value = std::get_if<ConversationSnapshotObserved>(payload)) content = &value->content;
                    else if(auto* value = std::get_if<ConversationEdited>(payload)) {
                        content = &value->replacement; affected = &value->affected;
                    } else if(const auto* value = std::get_if<ConversationTombstoned>(payload)) affected = &value->affected;
                    else if(const auto* value = std::get_if<ConversationRestored>(payload)) affected = &value->affected;
                }
                if(type == 0 || type == 1) {
                    if(!content) corrupt();
                    const auto metadata_bytes = row.metadata_bytes;
                    const auto node_charge = sum(sizeof(CurrentFold) + 128, 4U * ref.allocation_namespace.size());
                    work.prepare(node_charge);
                    // Wire metadata bounds its retained string bytes; container
                    // element storage is charged separately. No payload bytes
                    // stay in origin metadata after the decoded frame is freed.
                    const auto origin_charge = sum(node_charge,
                        sum(2U * metadata_bytes, metadata_objects(envelope.metadata)));
                    const auto content_charge = content_live_bytes(*content);
                    retain(sum(origin_charge, content_charge));
                    state.root = entry;
                    CurrentFold fold;
                    fold.view.origin = *selected;
                    fold.view.state = *selected;
                    fold.view.origin_metadata = std::move(envelope.metadata);
                    fold.view.content = std::move(*content);
                    fold.view.content_ref = *selected;
                    fold.view.is_snapshot_origin = type == 1;
                    fold.root_bytes = fold.state_bytes = fold.content_bytes = row.size;
                    fold.origin_live_bytes = origin_charge;
                    fold.retained_content_bytes = content_charge;
                    folds.emplace_hint(folds.end(), entry, std::move(fold));
                } else if(type >= 2 && type <= 4) {
                    if(!affected || affected->conversation != ref || affected->entry.value() >= entry) corrupt();
                    state.root = occurrence(affected->entry.value()).root;
                    if(!state.root) corrupt();
                    if(type == 4) {
                        const auto& restore = std::get<ConversationRestored>(*payload);
                        const auto& retained = occurrence(restore.retained_state.entry.value());
                        if(restore.retained_state.conversation != ref || retained.root != state.root) corrupt();
                        if(retained.type == 0 || retained.type == 1 || retained.type == 2)
                            state.restored = ContentVersion{restore.retained_state.entry, restore.retained_state.revision};
                        else if(retained.type == 4) state.restored = retained.restored;
                        else corrupt();
                    }
                    auto& fold = folds.at(state.root);
                    if(fold.view.status != ConversationMessageState::Ambiguous) {
                        if(affected->entry != fold.view.state.entry ||
                            (type == 2 && fold.view.status == ConversationMessageState::Deleted)) {
                            fold.view.status = ConversationMessageState::Ambiguous;
                            fold.view.state = {};
                            clear_content(fold);
                        } else {
                            fold.view.state = *selected;
                            fold.state_bytes = row.size;
                            clear_content(fold);
                            fold.view.status = type == 3 ? ConversationMessageState::Deleted : ConversationMessageState::Live;
                            if(type == 2) {
                                const auto charge = content_live_bytes(*content);
                                retain(charge);
                                fold.view.content = std::move(*content);
                                fold.view.content_ref = *selected;
                                fold.content_bytes = row.size;
                                fold.retained_content_bytes = charge;
                            } else if(type == 4) {
                                WorkPhase retained_work(work);
                                const EntryRef exact{ref, state.restored.entry, state.restored.revision};
                                auto retained = exact_frame(exact);
                                if(!retained.envelope) corrupt();
                                auto& retained_envelope = *retained.envelope;
                                auto* retained_payload = std::get_if<ConversationPayload>(&retained_envelope.payload);
                                ConversationContent* retained_content = nullptr;
                                if(retained_payload) {
                                    if(auto* value = std::get_if<ConversationMessageCreated>(retained_payload)) retained_content = &value->content;
                                    else if(auto* value = std::get_if<ConversationSnapshotObserved>(retained_payload)) retained_content = &value->content;
                                    else if(auto* value = std::get_if<ConversationEdited>(retained_payload)) retained_content = &value->replacement;
                                }
                                if(!retained_content) corrupt();
                                const auto charge = content_live_bytes(*retained_content);
                                retain(charge);
                                // Transfer decoded ownership into the outer fold;
                                // preserve its charge when inner scratch ends.
                                const auto promoted = sum(retained_work.retained, charge);
                                if(promoted > options.max_live_bytes) resource_limit();
                                retained_work.retained = promoted;
                                work.observe(retained_work.retained);
                                fold.view.content = std::move(*retained_content);
                                fold.view.content_ref = exact;
                                fold.content_bytes = retained.size;
                                fold.retained_content_bytes = charge;
                            }
                        }
                    }
                }
                // Never reserve from persisted counts or the caller's maximum.
                // At a growth point the old and new buffers hold at most 3N
                // slots for N admitted rows. The live charge includes both.
                if(states.size() == states.capacity()) {
                    if(states.size() > states.max_size() / 2) resource_limit();
                    states.reserve(states.empty() ? 1 : 2 * states.size());
                }
                states.push_back(std::move(state));
            }
        } catch(const CodecError& error) {
            if(error.code() != CodecCode::ResourceLimit) throw;
            // An incomplete input fold never exposes an unqualified Current prefix.
            return stop(ConversationReadStatus::BudgetExhausted);
        }
        if(use_cache) {
            const CurrentPhaseScope phase(work.phase_profile, CurrentReadPhase::CachePromotion);
            // Move the completed fold, never copy a second full snapshot.
            // A too-small optional cache is a plain conformant baseline miss.
            const auto key_bytes = sum(sizeof(CurrentCache) + 1024,
                sum(2U * ref.allocation_namespace.size(), sum(2U * access.scope.value().size(),
                    2U * access.policy_binding.size())));
            auto owned_bytes = key_bytes;
            for(const auto& item : folds)
                owned_bytes = sum(owned_bytes,
                    sum(item.second.origin_live_bytes, item.second.retained_content_bytes));
            if(owned_bytes <= options.max_current_cache_bytes && fits(work.live, key_bytes, options.max_live_bytes)) {
                work.prepare(key_bytes);
                auto candidate = std::make_unique<CurrentCache>();
                candidate->instance = instance;
                candidate->incarnation = profile.incarnation;
                candidate->conversation = ref;
                candidate->scope = access.scope.value();
                candidate->policy_binding = access.policy_binding;
                candidate->frontier = frontier;
                candidate->owned_bytes = owned_bytes;
                candidate->folds = std::move(folds);
                std::vector<State>{}.swap(states);
                work.live -= state_live_bytes;
                current_cache = std::move(candidate);
                cache_participated = true;
                report.cached_live_bytes = owned_bytes;
                return cached_output(false);
            }
        }
        const CurrentPhaseScope output_phase(work.phase_profile, CurrentReadPhase::Output);
        for(auto& item : folds) {
            if(item.first <= seek_root) continue;
            auto& fold = item.second;
            const auto charge = sum(fold.root_bytes, sum(fold.state_bytes, fold.content_bytes));
            if(result.messages.size() >= limits.max_items || charge > limits.max_output_bytes - result.output_bytes)
                return stop(result.messages.empty() ? (limits.max_items ? ConversationReadStatus::OversizedItem :
                    ConversationReadStatus::BudgetExhausted) : ConversationReadStatus::Partial);
            if(result.messages.size() == result.messages.capacity()) {
                const auto capacity = std::min({result.messages.capacity() ? 2U * result.messages.capacity() :
                    std::size_t{1}, limits.max_items, folds.size()});
                try {
                    work.scratch(capacity * sizeof(ConversationMessageView));
                    work.prepare((capacity - result.messages.capacity()) * sizeof(ConversationMessageView));
                }
                catch(const CodecError& error) {
                    if(error.code() != CodecCode::ResourceLimit) throw;
                    return stop(ConversationReadStatus::BudgetExhausted);
                }
                result.messages.reserve(capacity);
            }
            result.messages.push_back(std::move(fold.view));
            result.output_bytes += static_cast<std::size_t>(charge);
            seek_root = item.first;
        }
        return result;
    } catch(const CodecError& error) {
        if(error.code() == CodecCode::ResourceLimit) {
            if(use_cache && !cache_lock.owns_lock()) cache_lock.lock();
            // Reporting releases the mutex before invoking the observer. Another
            // read may have evicted the cache during stack unwinding; eligibility
            // belongs to this attempt, not to mutable instance state afterward.
            if(use_cache && cache_participated) {
                current_cache.reset();
                use_cache = false;
                continue;
            }
            return refused(ConversationReadStatus::BudgetExhausted);
        }
        throw;
    }
}

ConversationReadResult MdbxConversationDurable::read_current(const ConversationStoreAccess& access,
    const ConversationRef& ref, const ConversationReadLimits& limits,
    const std::optional<ConversationContinuation>& token) const {
    return m_impl->current(access, ref, limits, token, std::nullopt, 0);
}

ConversationReadResult MdbxConversationDurable::read_current_at(const ConversationStoreAccess& access,
    const ConversationRef& ref, const ConversationReadLimits& limits, std::uint64_t frontier,
    std::uint64_t seek_root) const {
    return m_impl->current(access, ref, limits, std::nullopt, frontier, seek_root);
}

} // namespace agent_memory::detail::conversation_durable
#endif
