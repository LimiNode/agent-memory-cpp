#include "MdbxRecoveryArtifactHolds.hpp"

#if AGENT_MEMORY_HAS_MDBX
#include <agent_memory/storage/FileRawBlobStoreInternal.hpp>
#include <agent_memory/domain/Sha256.hpp>
#include <mdbx_containers/TransactionTable.hpp>

#include <algorithm>
#include <limits>
#include <set>
#include <stdexcept>
#include <utility>

namespace agent_memory {
namespace {

constexpr std::string_view kMarker = "AMRH0001";
constexpr std::uint64_t kMaxPart = 256;
constexpr std::uint64_t kMaxEvidence = 4096;
constexpr std::uint64_t kEvidenceVersion = 1;
constexpr std::uint64_t kMaxKey = 1 + 3 * (2 + kMaxPart);
constexpr std::uint64_t kMaxRow = 4608;
constexpr std::uint64_t kSealBytes = 32;
constexpr std::uint64_t kReserveDbis = 16;

struct InvalidRecord final : std::runtime_error { using std::runtime_error::runtime_error; };
struct CommitOutcomeUnknown final : std::runtime_error { using std::runtime_error::runtime_error; };

void number(std::string& value, std::uint64_t v, unsigned bytes) {
    for(unsigned shift = bytes; shift != 0; --shift)
        value.push_back(static_cast<char>((v >> ((shift - 1) * 8)) & 0xffU));
}

void frame(std::string& value, std::string_view v, unsigned bytes) {
    number(value, v.size(), bytes);
    value.append(v);
}

std::string_view as_string(const std::uint8_t* bytes, std::size_t count) {
    return {reinterpret_cast<const char*>(bytes), count};
}

class Reader final {
public:
    explicit Reader(std::string_view value) : m_value(value) {}
    std::string_view take(std::uint64_t n) {
        if(n > m_value.size()) throw InvalidRecord("truncated recovery hold row");
        const auto result = m_value.substr(0, static_cast<std::size_t>(n));
        m_value.remove_prefix(result.size());
        return result;
    }
    std::uint64_t number(unsigned bytes) {
        std::uint64_t result = 0;
        for(const unsigned char c : take(bytes)) result = (result << 8) | c;
        return result;
    }
    std::string_view frame(unsigned bytes, std::uint64_t maximum) {
        const auto count = number(bytes);
        if(count > maximum) throw InvalidRecord("oversized recovery hold field");
        return take(count);
    }
    void end() const {
        if(!m_value.empty()) throw InvalidRecord("trailing recovery hold bytes");
    }
private:
    std::string_view m_value;
};

bool valid_part(std::string_view value) { return !value.empty() && value.size() <= kMaxPart; }
bool valid_ref(const RecoveryArtifactHoldRef& ref) {
    return valid_part(ref.binding_id.value()) && valid_part(ref.scope) && valid_part(ref.obligation);
}

std::string publication_key(const ArtifactBindingId& binding) {
    std::string key = "P";
    frame(key, binding.value(), 2);
    return key;
}

std::string hold_key(const RecoveryArtifactHoldRef& ref) {
    std::string key = "H";
    frame(key, ref.binding_id.value(), 2);
    frame(key, ref.scope, 2);
    frame(key, ref.obligation, 2);
    return key;
}

RecoveryArtifactHoldRef parse_key(std::string_view key, bool hold) {
    Reader reader(key.substr(1));
    RecoveryArtifactHoldRef ref{ArtifactBindingId(std::string(reader.frame(2, kMaxPart))), {}, {}};
    if(hold) {
        ref.scope = reader.frame(2, kMaxPart);
        ref.obligation = reader.frame(2, kMaxPart);
    }
    reader.end();
    if(!valid_part(ref.binding_id.value()) || (hold && !valid_ref(ref)))
        throw InvalidRecord("invalid recovery hold key");
    return ref;
}

std::array<std::uint8_t, 32> seal(std::string_view anchor, std::string_view key,
                                 std::string_view body) {
    Sha256Accumulator hash;
    hash.update("agent_memory.recovery.hold.exp1");
    hash.update(anchor);
    const char count[]{static_cast<char>(key.size() >> 8), static_cast<char>(key.size() & 0xffU)};
    hash.update({count, sizeof(count)});
    hash.update(key);
    hash.update(body);
    return hash.finish();
}

std::string sealed(std::string_view anchor, std::string_view key, std::string body) {
    const auto digest = seal(anchor, key, body);
    body.append(as_string(digest.data(), digest.size()));
    return body;
}

std::string_view unseal(std::string_view anchor, std::string_view key, std::string_view payload) {
    if(payload.size() < kSealBytes || payload.size() > kMaxRow)
        throw InvalidRecord("invalid recovery hold row size");
    const auto body = payload.substr(0, payload.size() - kSealBytes);
    const auto digest = seal(anchor, key, body);
    if(payload.substr(body.size()) != as_string(digest.data(), digest.size()))
        throw InvalidRecord("recovery hold row seal mismatch");
    return body;
}

mdbxc::MappedBytes mapped(std::string_view value) {
    return {reinterpret_cast<const unsigned char*>(value.data()), value.size()};
}

std::string_view view(mdbxc::MappedBytes value) {
    return {value.size ? reinterpret_cast<const char*>(value.data) : "", value.size};
}

// One strict bytewise binding per activation, including the creating writer.
// Never reuse a table binding after commit or let a view escape its callback.
struct HoldTxn final {
    mdbxc::Transaction guard;
    mdbxc::TransactionTable table;

    HoldTxn(const std::shared_ptr<mdbxc::Connection>& connection, const std::string& name,
            bool writing, mdbxc::TableOpenMode mode = mdbxc::TableOpenMode::Existing)
        : guard(connection->transaction(writing ? mdbxc::TransactionMode::WRITABLE :
                                                 mdbxc::TransactionMode::READ_ONLY)) {
        if(table.open(connection, name, mode, guard) != mdbxc::TableOpenStatus::Opened)
            throw std::runtime_error("missing, duplicate or incompatible recovery hold table");
    }

    template<class Visitor>
    bool visit(std::string_view key, Visitor&& visitor) const {
        mdbxc::ReadBudget budget({kMaxKey, kMaxRow, 1, kMaxKey + kMaxRow, 1});
        const auto status = table.with_value_view(mapped(key), budget, [&](mdbxc::MappedBytes value) {
            visitor(view(value));
            return true;
        }, guard);
        if(status == mdbxc::ReadStatus::NotFound) return false;
        if(status == mdbxc::ReadStatus::LimitExceeded) throw InvalidRecord("oversized recovery hold row");
        if(status != mdbxc::ReadStatus::Complete) throw std::runtime_error("recovery hold read refused");
        return true;
    }

    void put(std::string_view key, std::string_view value) const {
        if(!table.upsert(mapped(key), mapped(value), guard))
            throw std::runtime_error("recovery hold write refused");
    }
};

struct State final {
    std::uint64_t revision = 0;
    std::uint64_t publications = 0;
    std::uint64_t holds = 0;
    std::uint64_t metadata_bytes = 0;
    std::uint64_t pending_holds = 0;
};

std::string encode_state(const State& state) {
    std::string value;
    for(const auto word : {state.revision, state.publications, state.holds,
                           state.metadata_bytes, state.pending_holds}) number(value, word, 8);
    return value;
}

State decode_state(std::string_view value) {
    Reader r(value);
    const State result{r.number(8), r.number(8), r.number(8), r.number(8), r.number(8)};
    r.end();
    return result;
}

std::string encode_publication(const RecoveryArtifactPublication& p) {
    std::string value;
    frame(value, p.source_revision_id.value(), 2);
    value.append(as_string(p.digest.value.data(), p.digest.value.size()));
    number(value, p.size_bytes, 8);
    number(value, static_cast<std::uint8_t>(p.state), 1);
    number(value, p.revision, 8);
    return value;
}

RecoveryArtifactPublication decode_publication(std::string_view value, ArtifactBindingId binding) {
    Reader r(value);
    RecoveryArtifactPublication p;
    p.binding_id = std::move(binding);
    p.source_revision_id = SourceRevisionId(std::string(r.frame(2, kMaxPart)));
    const auto digest = r.take(32);
    std::copy(digest.begin(), digest.end(), p.digest.value.begin());
    p.artifact_id = artifact_id_for_digest(p.digest);
    p.size_bytes = r.number(8);
    p.state = static_cast<RecoveryPublicationState>(r.number(1));
    p.revision = r.number(8);
    r.end();
    if(p.source_revision_id.empty() || p.state > RecoveryPublicationState::Finalized ||
       (p.state == RecoveryPublicationState::Finalized) != (p.revision != 0))
        throw InvalidRecord("invalid recovery publication");
    return p;
}

std::string encode_hold(const RecoveryArtifactHold& h) {
    std::string value;
    number(value, static_cast<std::uint8_t>(h.state), 1);
    number(value, h.reservation_revision, 8);
    number(value, h.release_revision, 8);
    std::string evidence;
    if(!h.release_receipt.empty()) {
        number(evidence, kEvidenceVersion, 1);
        evidence.append(h.release_receipt);
    }
    frame(value, evidence, 4);
    return value;
}

RecoveryArtifactHold decode_hold(std::string_view value, RecoveryArtifactHoldRef ref) {
    Reader r(value);
    RecoveryArtifactHold h{std::move(ref), static_cast<RecoveryHoldState>(r.number(1)),
                          r.number(8), r.number(8), {}};
    auto evidence = r.frame(4, kMaxEvidence);
    if(!evidence.empty()) {
        if(evidence.size() == 1 || static_cast<unsigned char>(evidence.front()) != kEvidenceVersion)
            throw InvalidRecord("unknown or empty recovery hold closing evidence");
        h.release_receipt = evidence.substr(1);
    }
    r.end();
    const bool released = h.state == RecoveryHoldState::Released;
    if(h.state > RecoveryHoldState::Released || !h.reservation_revision ||
       released != (h.release_revision > h.reservation_revision) ||
       (!released && h.release_revision != 0) || released != !h.release_receipt.empty())
        throw InvalidRecord("invalid recovery hold");
    return h;
}

RecoveryArtifactHoldResult refusal(RecoveryHoldStatus status, std::string message) {
    return {status, {}, {}, std::move(message)};
}

RecoveryHoldStatus raw_status(RawBlobStatus status) {
    switch(status) {
    case RawBlobStatus::Ok: return RecoveryHoldStatus::Ok;
    case RawBlobStatus::VerificationBudgetExceeded: return RecoveryHoldStatus::VerificationBudgetExceeded;
    case RawBlobStatus::NotFound: return RecoveryHoldStatus::NotFound;
    case RawBlobStatus::InvalidArgument:
    case RawBlobStatus::Corrupt: return RecoveryHoldStatus::Corrupt;
    default: return RecoveryHoldStatus::Unavailable;
    }
}

template <typename Callback>
RecoveryArtifactHoldResult perform(Callback&& callback) {
    try { return callback(); }
    catch(const CommitOutcomeUnknown& error) { return refusal(RecoveryHoldStatus::Indeterminate, error.what()); }
    catch(const InvalidRecord& error) { return refusal(RecoveryHoldStatus::Corrupt, error.what()); }
    catch(const std::exception& error) { return refusal(RecoveryHoldStatus::Unavailable, error.what()); }
}

bool matches(const RecoveryArtifactPublication& p, const ArtifactCatalogRecord& record) {
    return p.binding_id == record.binding.id && p.source_revision_id == record.binding.source_revision_id &&
        p.artifact_id == record.artifact.id && p.digest.value == record.artifact.digest.value &&
        p.size_bytes == record.artifact.size_bytes;
}

std::uint64_t key_charge(std::string_view key, std::string_view body) {
    return key.size() + body.size() + kSealBytes;
}

} // namespace

class MdbxRecoveryArtifactHolds::Impl final {
public:
    Impl(MdbxArtifactCatalog& source, RecoveryArtifactHoldOptions options, RecoveryHoldOpenMode mode)
        : catalog(source), context(source.storage_context()), limits(std::move(options)) {
        const auto& prefix = source.table_prefix();
        const auto ref = serialize_external_object_ref_bytes(limits.logical_catalog);
        if(!valid_part(prefix) || ref.size() > kMaxEvidence ||
           std::all_of(limits.catalog_incarnation.begin(), limits.catalog_incarnation.end(),
                       [](std::uint8_t b) { return !b; }))
            throw std::invalid_argument("invalid recovery artifact catalog identity");
        std::string descriptor(kMarker);
        frame(descriptor, as_string(ref.data(), ref.size()), 4);
        descriptor.append(as_string(limits.catalog_incarnation.data(), limits.catalog_incarnation.size()));
        frame(descriptor, prefix, 2);
        for(const auto word : {limits.max_publications, limits.max_holds, limits.max_pending_holds,
                               limits.max_metadata_bytes, limits.max_object_bytes}) number(descriptor, word, 8);
        descriptor = sealed({}, "D", std::move(descriptor));
        const auto hash = sha256(descriptor);
        anchor.assign(as_string(hash.data(), hash.size()));

        const bool create = mode == RecoveryHoldOpenMode::CreateOnly;
        name = prefix + "_recovery_hold_exp1";
        HoldTxn txn(context->connection(), name, create,
                    create ? mdbxc::TableOpenMode::CreateOnly : mdbxc::TableOpenMode::Existing);
        const auto info = context->connection()->inspect_environment(txn.guard);
        if(info.write_map || info.relaxed_sync || (create && info.transaction_relaxed_sync) ||
           info.max_key_bytes < kMaxKey)
            throw std::runtime_error("incompatible recovery hold MDBX context");
        // The creating transaction already sees its new entry. Ordinary MainDB
        // rows conservatively count against this profile's reserve.
        if(info.max_dbs < kReserveDbis || info.catalog_entries > info.max_dbs - kReserveDbis)
            throw std::runtime_error("insufficient recovery hold MDBX DBI reserve");
        if(create) {
            txn.put("D", descriptor);
            write(txn, "S", encode_state(State{}));
        } else {
            bool matches = false;
            if(!txn.visit("D", [&](std::string_view value) { matches = value == descriptor; }) || !matches)
                throw std::runtime_error("incompatible recovery hold profile identity or quotas");
            static_cast<void>(state(txn));
        }
        txn.guard.commit();
    }

    HoldTxn transaction(bool write) const {
        return HoldTxn(context->connection(), name, write);
    }

    void write(const HoldTxn& tx, std::string_view key, std::string body) const {
        tx.put(key, sealed(anchor, key, std::move(body)));
    }

    State state(const HoldTxn& tx) const {
        State s;
        if(!tx.visit("S", [&](std::string_view bytes) { s = decode_state(unseal(anchor, "S", bytes)); }))
            throw InvalidRecord("missing recovery hold state");
        const auto entries = tx.table.count(tx.guard);
        if(s.publications > limits.max_publications || s.holds > limits.max_holds ||
           s.pending_holds > s.holds || s.pending_holds > limits.max_pending_holds ||
           s.metadata_bytes > limits.max_metadata_bytes || entries < 2 ||
           s.publications > entries - 2 || s.holds != entries - 2 - s.publications)
            throw InvalidRecord("inconsistent recovery hold state");
        return s;
    }

    void write_state(HoldTxn& tx, const State& s) const {
        write(tx, "S", encode_state(s));
        try { tx.guard.commit(); }
        catch(const std::exception& error) { throw CommitOutcomeUnknown(error.what()); }
    }

    std::optional<RecoveryArtifactPublication> publication(
        const HoldTxn& tx, const ArtifactBindingId& id) const {
        std::optional<RecoveryArtifactPublication> result;
        const auto key = publication_key(id);
        tx.visit(key, [&](std::string_view value) {
            result = decode_publication(unseal(anchor, key, value), id);
        });
        return result;
    }

    RecoveryArtifactHoldResult read(const HoldTxn& tx, const RecoveryArtifactHoldRef& ref) const {
        const auto s = state(tx);
        auto p = publication(tx, ref.binding_id);
        std::optional<RecoveryArtifactHold> h;
        const auto key = hold_key(ref);
        tx.visit(key, [&](std::string_view value) {
            h = decode_hold(unseal(anchor, key, value), ref);
        });
        if(h && !p) throw InvalidRecord("orphan recovery hold");
        if(!p || !h) return refusal(RecoveryHoldStatus::NotFound, "recovery hold not found");
        if(p->revision > s.revision || h->reservation_revision > s.revision || h->release_revision > s.revision ||
           (h->state != RecoveryHoldState::Pending && p->state != RecoveryPublicationState::Finalized))
            throw InvalidRecord("inconsistent recovery hold revision");
        return {RecoveryHoldStatus::Ok, std::move(p), std::move(h), {}};
    }

    MdbxArtifactCatalog& catalog;
    std::shared_ptr<MdbxStorageContext> context;
    RecoveryArtifactHoldOptions limits;
    std::string name;
    std::string anchor;
};

MdbxRecoveryArtifactHolds::MdbxRecoveryArtifactHolds(
    MdbxArtifactCatalog& catalog, RecoveryArtifactHoldOptions options, RecoveryHoldOpenMode mode)
    : m_impl(std::make_unique<Impl>(catalog, std::move(options), mode)) {}
MdbxRecoveryArtifactHolds::~MdbxRecoveryArtifactHolds() = default;

RecoveryArtifactHoldResult MdbxRecoveryArtifactHolds::reserve(
    const RecoveryArtifactHoldRef& ref, const SourceRevisionId& source,
    const BlobDigest& digest, std::uint64_t size) {
    if(!valid_ref(ref) || !valid_part(source.value()) || !is_valid_blob_digest(digest))
        return refusal(RecoveryHoldStatus::InvalidArgument, "invalid publication or hold identity");
    if(size > m_impl->limits.max_object_bytes)
        return refusal(RecoveryHoldStatus::Capacity, "recovery artifact exceeds object quota");
    return perform([&] {
        auto tx = m_impl->transaction(true);
        auto s = m_impl->state(tx);
        const auto pk = publication_key(ref.binding_id), hk = hold_key(ref);
        auto prior = m_impl->publication(tx, ref.binding_id);
        RecoveryArtifactPublication p{ref.binding_id, source, artifact_id_for_digest(digest), digest, size};
        if(prior) {
            p = std::move(*prior);
            if(p.source_revision_id != source || p.digest.value != digest.value || p.size_bytes != size)
                return refusal(RecoveryHoldStatus::Conflict, "reservation differs from original publication");
        }
        const auto existing = m_impl->read(tx, ref);
        if(existing.hold) return existing.hold->state != RecoveryHoldState::Released ? existing :
            refusal(RecoveryHoldStatus::Conflict, "released obligation cannot be reserved again");
        const auto catalog = m_impl->catalog.read_binding_for_hold(ref.binding_id, tx.guard);
        if(catalog.status == ArtifactCatalogStatus::Corrupt)
            return refusal(RecoveryHoldStatus::Corrupt, catalog.diagnostic);
        if(catalog.record && !matches(p, *catalog.record))
            return refusal(RecoveryHoldStatus::Conflict, "reservation differs from catalog binding");
        if((!prior && s.publications == m_impl->limits.max_publications) || s.holds == m_impl->limits.max_holds ||
           s.pending_holds == m_impl->limits.max_pending_holds || s.revision == UINT64_MAX)
            return refusal(RecoveryHoldStatus::Capacity, "recovery hold row quota exhausted");
        const RecoveryArtifactHold h{ref, RecoveryHoldState::Pending, ++s.revision, 0, {}};
        auto pv = encode_publication(p), hv = encode_hold(h);
        const auto charge = key_charge(hk, hv) + (prior ? 0 : key_charge(pk, pv));
        if(charge > m_impl->limits.max_metadata_bytes - s.metadata_bytes)
            return refusal(RecoveryHoldStatus::Capacity, "recovery hold byte quota exhausted");
        s.metadata_bytes += charge;
        if(!prior) { m_impl->write(tx, pk, std::move(pv)); ++s.publications; }
        m_impl->write(tx, hk, std::move(hv));
        ++s.holds;
        ++s.pending_holds;
        m_impl->write_state(tx, s);
        return RecoveryArtifactHoldResult{RecoveryHoldStatus::Ok, p, h, {}};
    });
}

RecoveryArtifactHoldResult MdbxRecoveryArtifactHolds::finalize(
    const RecoveryArtifactHoldRef& ref, std::uint64_t budget) {
    return perform([&] {
        const auto reserved = read(ref);
        if(!reserved.publication || !reserved.hold) return reserved;
        const auto& p = *reserved.publication;
        if(reserved.hold->state == RecoveryHoldState::Released)
            return refusal(RecoveryHoldStatus::Conflict, "released hold cannot be finalized");
        if(p.size_bytes > budget) return refusal(RecoveryHoldStatus::VerificationBudgetExceeded, "artifact exceeds byte budget");
        // Verify exactly the declared length with no returned range. A
        // zero-length range at the claimed end would also fit longer bodies.
        detail::RawBlobVerificationWork work;
        const auto verified = detail::RawBlobVerificationAccess::read_expected_size(
            m_impl->catalog.raw_cas(), p.artifact_id, 0, 0, p.size_bytes, work);
        if(verified.status != RawBlobStatus::Ok) return refusal(raw_status(verified.status), verified.diagnostic);
        auto txn = m_impl->transaction(true);
        const auto catalog = m_impl->catalog.read_binding_for_hold(ref.binding_id, txn.guard);
        if(!catalog.record || !catalog.record->receipt_finalized ||
           catalog.record->body_state != BindingBodyState::Materialized)
            return refusal(catalog.status == ArtifactCatalogStatus::Corrupt ? RecoveryHoldStatus::Corrupt :
                           RecoveryHoldStatus::NotFound, "missing finalized catalog receipt");
        auto current = m_impl->read(txn, ref);
        if(!current.publication || !current.hold) return current;
        if(!matches(*current.publication, *catalog.record) || p.artifact_id != current.publication->artifact_id ||
           p.size_bytes != current.publication->size_bytes)
            return refusal(RecoveryHoldStatus::Conflict, "catalog proof does not match exact reserved publication");
        auto& hold = *current.hold;
        if(hold.state == RecoveryHoldState::Released)
            return refusal(RecoveryHoldStatus::Conflict, "released hold cannot be finalized");
        if(hold.state == RecoveryHoldState::Active) return current;
        auto s = m_impl->state(txn);
        if(!s.pending_holds) throw InvalidRecord("pending recovery hold count underflow");
        if(s.revision == UINT64_MAX) return refusal(RecoveryHoldStatus::Capacity, "recovery hold revisions exhausted");
        ++s.revision;
        if(current.publication->state == RecoveryPublicationState::Pending) {
            current.publication->state = RecoveryPublicationState::Finalized;
            current.publication->revision = s.revision;
            m_impl->write(txn, publication_key(ref.binding_id), encode_publication(*current.publication));
        }
        hold.state = RecoveryHoldState::Active;
        --s.pending_holds;
        m_impl->write(txn, hold_key(ref), encode_hold(hold));
        m_impl->write_state(txn, s);
        return current;
    });
}

RecoveryArtifactHoldResult MdbxRecoveryArtifactHolds::read(const RecoveryArtifactHoldRef& ref) const {
    if(!valid_ref(ref)) return refusal(RecoveryHoldStatus::InvalidArgument, "invalid recovery hold identity");
    return perform([&] { auto txn = m_impl->transaction(false); return m_impl->read(txn, ref); });
}

RecoveryArtifactHoldResult MdbxRecoveryArtifactHolds::release(
    const RecoveryArtifactHoldRef& ref, std::string evidence) {
    if(evidence.empty() || evidence.size() >= kMaxEvidence)
        return refusal(RecoveryHoldStatus::InvalidArgument, "bounded release evidence is required");
    return perform([&] {
        const auto original = read(ref);
        if(!original.publication || !original.hold) return original;
        if(!m_impl->limits.verify_release || !m_impl->limits.verify_release(*original.publication, ref, evidence))
            return refusal(RecoveryHoldStatus::Conflict, "owner evidence did not authorize this exact release");
        auto txn = m_impl->transaction(true);
        auto current = m_impl->read(txn, ref);
        if(!current.hold || !current.publication) return current;
        auto& hold = *current.hold;
        if(hold.state == RecoveryHoldState::Released) return hold.release_receipt == evidence ? current :
            refusal(RecoveryHoldStatus::Conflict, "release differs from durable closing receipt");
        if(hold.state != RecoveryHoldState::Active || original.publication->revision != current.publication->revision ||
           original.hold->reservation_revision != hold.reservation_revision)
            return refusal(RecoveryHoldStatus::Conflict, "release requires the same active hold and finalized publication");
        auto s = m_impl->state(txn);
        const auto charge = 1U + evidence.size();
        if(s.revision == UINT64_MAX || charge > m_impl->limits.max_metadata_bytes - s.metadata_bytes)
            return refusal(RecoveryHoldStatus::Capacity, "release exceeds recovery metadata quota");
        s.metadata_bytes += charge;
        hold.state = RecoveryHoldState::Released;
        hold.release_revision = ++s.revision;
        hold.release_receipt = std::move(evidence);
        m_impl->write(txn, hold_key(ref), encode_hold(hold));
        m_impl->write_state(txn, s);
        return current;
    });
}

RecoveryArtifactCollectionResult MdbxRecoveryArtifactHolds::report_unheld(
    std::uint64_t max_rows, std::uint64_t max_bytes) const {
    try {
        auto txn = m_impl->transaction(false);
        const auto s = m_impl->state(txn);
        std::vector<RecoveryArtifactPublication> publications;
        std::set<ArtifactBindingId> referenced, held, requires_finalized;
        const auto size = [](std::uint64_t n) {
            return static_cast<std::size_t>(std::min<std::uint64_t>(n, SIZE_MAX));
        };
        mdbxc::ReadBudget budget({SIZE_MAX, SIZE_MAX, size(max_rows), size(max_bytes), SIZE_MAX});
        std::uint64_t charged = 0, pending = 0, holds = 0, descriptor_rows = 0, state_rows = 0;
        const auto status = txn.table.for_each_prefix_view({}, budget, [&](auto key, auto value) {
            auto k = view(key), v = view(value);
            if(k.empty()) throw InvalidRecord("empty recovery hold key");
            if(k == "D") {
                const auto fingerprint = sha256(v);
                if(m_impl->anchor != as_string(fingerprint.data(), fingerprint.size()))
                    throw InvalidRecord("recovery hold descriptor changed");
                ++descriptor_rows;
            } else if(k == "S") {
                ++state_rows;
            } else if(k.front() == 'P') {
                auto p = decode_publication(unseal(m_impl->anchor, k, v), parse_key(k, false).binding_id);
                if(p.revision > s.revision) throw InvalidRecord("invalid recovery publication revision");
                publications.push_back(std::move(p));
                charged += k.size() + v.size();
            } else if(k.front() == 'H') {
                const auto h = decode_hold(unseal(m_impl->anchor, k, v), parse_key(k, true));
                if(h.reservation_revision > s.revision || h.release_revision > s.revision)
                    throw InvalidRecord("invalid recovery hold revision");
                referenced.insert(h.ref.binding_id);
                if(h.state != RecoveryHoldState::Released) held.insert(h.ref.binding_id);
                if(h.state == RecoveryHoldState::Pending) ++pending;
                else requires_finalized.insert(h.ref.binding_id);
                ++holds;
                charged += k.size() + v.size();
            } else {
                throw InvalidRecord("unknown recovery hold row family");
            }
            return true;
        }, txn.guard);
        if(status == mdbxc::ReadStatus::LimitExceeded)
            return {RecoveryHoldStatus::VerificationBudgetExceeded, {}, "incomplete recovery hold enumeration"};
        if(status != mdbxc::ReadStatus::Complete)
            throw std::runtime_error("recovery hold enumeration refused");
        if(descriptor_rows != 1 || state_rows != 1 || holds != s.holds || publications.size() != s.publications ||
           charged != s.metadata_bytes || pending != s.pending_holds)
            throw InvalidRecord("recovery hold inventory differs from state");
        for(const auto& p : publications) {
            if(!referenced.erase(p.binding_id)) throw InvalidRecord("recovery publication lacks a hold receipt");
            if(p.state != RecoveryPublicationState::Finalized && requires_finalized.count(p.binding_id))
                throw InvalidRecord("active or released hold references a pending publication");
        }
        if(!referenced.empty()) throw InvalidRecord("recovery hold references a missing publication");
        publications.erase(std::remove_if(publications.begin(), publications.end(), [&](const auto& p) {
            return p.state != RecoveryPublicationState::Finalized || held.count(p.binding_id) != 0;
        }), publications.end());
        return {RecoveryHoldStatus::Ok, std::move(publications), {}};
    } catch(const InvalidRecord& error) {
        return {RecoveryHoldStatus::Corrupt, {}, error.what()};
    } catch(const std::exception& error) {
        return {RecoveryHoldStatus::Unavailable, {}, error.what()};
    }
}

} // namespace agent_memory
#endif
