#include <agent_memory/infrastructure/mdbx/MdbxDurableRecordStore.hpp>
#include <mdbx_containers/common.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace am = agent_memory;
namespace ex = am::experimental;
using Read = am::RecordReadStatus;
using Write = am::RecordMutationStatus;
using Mode = ex::RecordProfileOpenMode;

namespace agent_memory::experimental::detail {
struct MdbxRecordTestAccess {
    using Stage = MdbxDurableRecordStore::WriteStage;
    static void set_checkpoint(MdbxDurableRecordStore& store, void (*fn)(Stage)) {
        store.set_write_checkpoint_for_test(fn);
    }
};
}

namespace {

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void check(int code) { require(code == MDBX_SUCCESS, mdbx_strerror(code)); }

const am::ScopeId scope{"runtime-fixture"};
const am::RecordStreamId workflow{scope, "workflow"};
const am::RecordStreamId attempt{scope, "attempt"};
const am::RecordStreamId authority{scope, "authority"};

am::RecordStoreIdentity identity(std::uint8_t incarnation = 1) {
    am::RecordStoreIdentity result{
        {"fixture", "localhost", "tests", "record-store", std::nullopt, {std::uint64_t{1}}}, {}};
    result.incarnation.back() = incarnation;
    return result;
}

ex::MdbxDurableRecordOptions options(const std::filesystem::path& path, std::int64_t dbis = 32,
                                    std::int64_t page_size = 4096, std::int64_t map_bytes = -1) {
    ex::MdbxDurableRecordOptions result;
    mdbxc::Config config;
    config.pathname = path.string();
    config.max_dbs = dbis;
    config.relative_to_exe = false;
    config.no_subdir = true;
    config.page_size = page_size;
    config.size_upper = map_bytes;
    result.context = am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
    result.table_prefix = "fixture";
    result.identity = identity();
    result.limits.scope = scope;
    result.limits.max_streams = 12;
    result.limits.max_records = 512;
    result.limits.max_commits = 512;
    return result;
}

am::RecordEnvelope make_record(const am::RecordStreamHead& head, std::uint8_t salt) {
    am::ByteBuffer payload{salt, 0, 0xff, 0x80};
    auto digest = am::digest_record_payload({"opaque-future-profile", 53}, {payload.data(), payload.size()});
    return {{head.stream, head.next_sequence}, std::move(digest), std::move(payload), head.last_digest};
}

am::RecordBatch write_batch(const am::IDurableRecordStore& store, std::string id, std::uint8_t salt = 3) {
    const auto w = store.head(workflow), a = store.head(attempt), c = store.head(authority);
    require(w.head && a.head && c.head, "missing test heads");
    auto first = make_record(*w.head, salt);
    am::RecordStreamHead next{workflow, w.head->next_sequence + 1, first.content_digest};
    return {{scope, std::move(id)}, {*w.head, *c.head, *a.head},
        {first, make_record(*a.head, salt + 1), make_record(next, salt + 2)}};
}

void profile_refusal(const ex::MdbxDurableRecordOptions& opt, Mode mode, ex::RecordProfileRefusal expected) {
    try { ex::MdbxDurableRecordStore invalid(opt, mode); }
    catch (const ex::RecordProfileError& error) {
        if (error.code() != expected)
            throw std::runtime_error("wrong construction refusal: " + std::string(error.what()));
        return;
    }
    throw std::runtime_error("invalid construction accepted");
}

void erase(const ex::MdbxDurableRecordOptions& opt, const char* table, std::string key, bool erase_value) {
    auto txn = opt.context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
    MDBX_dbi db = 0;
    check(mdbx_dbi_open(txn.handle(), table, MDBX_DB_DEFAULTS, &db));
    MDBX_val input{};
    input.iov_base = key.data();
    input.iov_len = key.size();
    MDBX_val output{};
    check(mdbx_get(txn.handle(), db, &input, &output));
    if (erase_value) {
        check(mdbx_del(txn.handle(), db, &input, nullptr));
    } else {
        const auto* start = static_cast<const char*>(output.iov_base);
        std::string altered(start, start + output.iov_len);
        altered.back() ^= 1;
        output.iov_base = altered.data();
        check(mdbx_put(txn.handle(), db, &input, &output, MDBX_UPSERT));
    }
    txn.commit();
}

void parity(const std::filesystem::path& root) {
    auto opt = options(root / "parity.mdbx");
    std::cout << "native max key bytes: " <<
        mdbx_env_get_maxkeysize_ex(opt.context->connection()->env_handle(), MDBX_DB_DEFAULTS) << '\n';
    profile_refusal(opt, Mode::ExistingOnly, ex::RecordProfileRefusal::Missing);
    auto db = std::make_unique<ex::MdbxDurableRecordStore>(opt, Mode::CreateOnly);
    profile_refusal(opt, Mode::CreateOnly, ex::RecordProfileRefusal::AlreadyExists);
    auto other = opt;
    other.identity = identity(2);
    profile_refusal(other, Mode::ExistingOnly, ex::RecordProfileRefusal::Incompatible);
    auto wrong_quota = opt;
    ++wrong_quota.limits.max_records;
    profile_refusal(wrong_quota, Mode::ExistingOnly, ex::RecordProfileRefusal::Incompatible);
    other.table_prefix = "other";
    other.companion_peak_dbis = 3;
    ex::MdbxDurableRecordStore isolated(other, Mode::CreateOnly);
    opt.companion_peak_dbis = 3;
    db = std::make_unique<ex::MdbxDurableRecordStore>(opt, Mode::ExistingOnly);
    am::InMemoryDurableRecordStore oracle(opt.limits);
    const am::RecordBatch seed{{scope, "seed"}, {{authority, 1, std::nullopt}},
        {make_record({authority, 1, std::nullopt}, 1)}};
    require(oracle.append_batch(seed) == Write::Committed && db->append_batch(seed) == Write::Committed,
        "authority initialization failed");
    auto first = write_batch(oracle, "initial");
    auto stale = first;
    stale.expected_heads.at(1) = {authority, 1, std::nullopt};
    require(db->append_batch(stale) == Write::Conflict && db->lookup_commit(stale.id).status == Read::NotFound,
        "guard-only stale admitted");
    auto malformed = first;
    malformed.appends[0].canonical_payload.front() ^= 1;
    require(db->append_batch(malformed) == Write::IntegrityMismatch, "bad payload admitted");
    malformed = first;
    malformed.appends[2].predecessor.reset();
    require(db->append_batch(malformed) == Write::IntegrityMismatch, "bad predecessor admitted");
    require(db->append_batch(first) == Write::Committed && oracle.append_batch(first) == Write::Committed,
        "first batch refused");
    require(db->append_batch(first) == Write::Conflict, "exact duplicate admitted");
    auto changed = first;
    changed.appends[0].canonical_payload[0] ^= 1;
    require(db->append_batch(changed) == Write::Conflict, "changed duplicate admitted");
    const auto pinned = db->capture_frontier();
    require(pinned.status == Read::Found && pinned.frontier, "capture failed");
    const auto historical = db->lookup_commit(first.id);
    require(historical.commit && historical.commit->publication_ordinal == 2 &&
        historical.commit->expected_heads.at(1).stream == authority &&
        historical.commit->ordered_records.at(1).stream == attempt, "original order or guard lost");

    std::uint32_t seed32 = 2345;
    for (unsigned i = 0; i < 24; ++i) {
        seed32 = seed32 * 1664525U + 1013904223U;
        auto proposal = write_batch(oracle, "random" + std::to_string(i), static_cast<std::uint8_t>(seed32));
        if (seed32 & 2) std::swap(proposal.appends[0], proposal.appends[1]);
        if (seed32 & 8) --proposal.expected_heads[0].next_sequence;
        const auto status = oracle.append_batch(proposal);
        require(db->append_batch(proposal) == status, "random history status parity failed");
        if (status != Write::Committed) continue;
        for (const auto& member : proposal.appends) {
            const auto one = db->read_exact(member.ref), two = oracle.read_exact(member.ref);
            require(one.record && two.record && one.record->envelope.canonical_payload ==
                two.record->envelope.canonical_payload && one.record->membership.record_index ==
                two.record->membership.record_index, "random history payload/membership parity failed");
        }
    }
    const auto page1 = db->read_range(workflow, 1, *pinned.frontier, {1});
    require(page1.status == Read::Partial && page1.records.size() == 1 && page1.next_sequence == 2,
        "first bounded page incorrect");
    const auto page2 = db->read_range(workflow, *page1.next_sequence, *pinned.frontier, {2});
    require(page2.status == Read::Found && page2.records.size() == 1 && !page2.next_sequence,
        "historical final page inconsistent");
    const auto refused = db->head(workflow, {64, 4096, 2, 4096});
    require(refused.status == Read::BudgetExhausted && !refused.head, "strict head exceeded work budget");
    require(isolated.read_qualified({opt.identity, first.appends[0].ref}).status == Read::ForeignStore,
        "profile replacement aliased qualified identities");
    require(isolated.read_range(workflow, 1, *pinned.frontier).status == Read::InvalidFrontier,
        "foreign instance accepted token");

    db.reset();
    db = std::make_unique<ex::MdbxDurableRecordStore>(opt, Mode::ExistingOnly);
    require(db->read_range(workflow, 1, *pinned.frontier).status == Read::InvalidFrontier,
        "reopen accepted old instance token");
    const auto resolved = db->resolve_frontier({opt.identity, first.id, 2});
    require(resolved.frontier && db->read_range(workflow, 1, *resolved.frontier).records.size() == 2,
        "exact historical anchor did not resolve on reopen");
    require(db->resolve_frontier({opt.identity, first.id, 1}).status == Read::InvalidFrontier,
        "wrong receipt ordinal accepted");

    // Stream-key grammar is byte-exact and supports the full declared name cap.
    const am::RecordStreamId binary{scope, std::string(256, '\xff')};
    const am::RecordStreamHead empty{binary, 1, std::nullopt};
    const am::RecordBatch large_name{{scope, std::string(256, '\0')}, {empty}, {make_record(empty, 7)}};
    require(db->append_batch(large_name) == Write::Committed &&
        db->read_exact(large_name.appends[0].ref).status == Read::Found, "binary maximal name not admitted");

    const auto key = std::string{"R\0\x08" "workflow", 11} + std::string(7, '\0') + '\x01';
    erase(opt, "fixture_dr_records_exp1", key, false);
    require(db->read_exact(first.appends[2].ref).status == Read::Corrupt &&
        db->head(workflow).status == Read::Corrupt &&
        db->lookup_commit(first.id).status == Read::Corrupt &&
        db->read_exact({workflow, 900}).status == Read::Corrupt,
        "earlier corruption masked by later row, receipt, head or false absence");
}

void deleted_rows(const std::filesystem::path& root) {
    auto opt = options(root / "deleted.mdbx");
    ex::MdbxDurableRecordStore db(opt, Mode::CreateOnly);
    const auto batch = write_batch(db, "missing");
    require(db.append_batch(batch) == Write::Committed, "delete fixture seed refused");
    erase(opt, "fixture_dr_receipts_exp1", std::string{"B\0\x07" "missing", 10}, true);
    require(db.lookup_commit(batch.id).status == Read::Corrupt && db.head(workflow).status == Read::Corrupt,
        "missing receipt was treated as absent");
}

void bounded_refusals(const std::filesystem::path& root) {
    {
        auto opt = options(root / "quota.mdbx");
        opt.limits.max_records = 2;
        ex::MdbxDurableRecordStore db(opt, Mode::CreateOnly);
        am::InMemoryDurableRecordStore oracle(opt.limits);
        const auto batch = write_batch(db, "quota");
        require(oracle.append_batch(batch) == Write::ResourceLimit &&
            db.append_batch(batch) == Write::ResourceLimit &&
            db.lookup_commit(batch.id).status == Read::NotFound &&
            db.read_exact(batch.appends[0].ref).status == Read::NotFound,
            "quota rejection did not match reference atomicity");
    }
    {
        auto under = options(root / "shared-under.mdbx", 96);
        under.companion_peak_dbis = 79;
        profile_refusal(under, Mode::CreateOnly, ex::RecordProfileRefusal::Capacity);
        under.companion_peak_dbis = 0;
        profile_refusal(under, Mode::ExistingOnly, ex::RecordProfileRefusal::Missing);
        auto exact = options(root / "shared-exact.mdbx", 98);
        exact.companion_peak_dbis = 79;
        ex::MdbxDurableRecordStore db(exact, Mode::CreateOnly);
        require(db.append_batch(write_batch(db, "shared")) == Write::Committed,
            "supported declared shared capacity was rejected");
    }
    {
        auto opt = options(root / "map-refusal.mdbx", 32, 4096, 1024 * 1024);
        ex::MdbxDurableRecordStore db(opt, Mode::CreateOnly);
        auto batch = write_batch(db, "map-refusal");
        auto& member = batch.appends[1];
        member.canonical_payload.resize(2U * 1024U * 1024U, 0x65);
        member.content_digest = am::digest_record_payload({"opaque-future-profile", 53},
            {member.canonical_payload.data(), member.canonical_payload.size()});
        require(db.append_batch(batch) == Write::ResourceLimit &&
            db.lookup_commit(batch.id).status == Read::NotFound &&
            db.read_exact(batch.appends[0].ref).status == Read::NotFound,
            "native map refusal published a partial batch or returned a misleading status");
        require(db.append_batch(write_batch(db, "small-after-refusal")) == Write::Committed,
            "native map refusal left writer unusable");
    }
}

int child(const std::filesystem::path& root, std::string_view mode) {
    auto opt = options(root / "child.mdbx");
    if (mode == "init") {
        ex::MdbxDurableRecordStore db(opt, Mode::CreateOnly);
        return 0;
    }
    ex::MdbxDurableRecordStore db(opt, Mode::ExistingOnly);
    if (mode == "verify") {
        std::size_t count = 0;
        for (const auto name : {"a", "b"}) {
            const auto found = db.lookup_commit({scope, name});
            if (found.status == Read::NotFound) continue;
            require(found.commit && found.commit->ordered_records.size() == 3 &&
                found.commit->expected_heads.at(1).stream == authority, "partial child commit");
            ++count;
        }
        require(count <= 1, "two writers won same expected heads");
        const auto head = db.head(workflow);
        require(head.head && head.head->next_sequence == (count ? 3 : 1), "partial process mutation");
        std::cout << count << '\n';
        return 0;
    }
    auto proposal = write_batch(db, mode == "writer-b" ? "b" : "a");
    using Access = ex::detail::MdbxRecordTestAccess;
    using Stage = Access::Stage;
    if (mode == "before-writes")
        Access::set_checkpoint(db, [](Stage stage) { if (stage == Stage::BeforeWrites) std::_Exit(41); });
    if (mode == "partial")
        Access::set_checkpoint(db, [](Stage stage) { if (stage == Stage::AfterFirstRecord) std::_Exit(42); });
    if (mode == "precommit")
        Access::set_checkpoint(db, [](Stage stage) { if (stage == Stage::BeforeCommit) std::_Exit(43); });
    if (mode == "lost-ack")
        Access::set_checkpoint(db, [](Stage stage) { if (stage == Stage::AfterCommit) std::_Exit(44); });
    if (mode == "writer-a" || mode == "writer-b") {
        // The driver starts both children together. They propose the initial heads
        // even if one has already committed before the other starts.
        const am::RecordStreamHead w{workflow, 1, std::nullopt};
        const am::RecordStreamHead a{attempt, 1, std::nullopt};
        auto first = make_record(w, 3);
        proposal.expected_heads = {w, {authority, 1, std::nullopt}, a};
        proposal.appends = {first, make_record(a, 4), make_record({workflow, 2, first.content_digest}, 5)};
    }
    const auto result = db.append_batch(proposal);
    if (result == Write::Committed) std::cout << "committed\n";
    else if (result == Write::Conflict) std::cout << "conflict\n";
    else throw std::runtime_error("child append failed");
    return 0;
}

} // namespace

int main(int argc, char** argv) try {
    require(argc == 3, "usage: mdbx_durable_record_store_test MODE FIXTURE_ROOT");
    const std::string_view mode = argv[1];
    const std::filesystem::path root = argv[2];
    std::ifstream marker(root / "mdbx-record-test.marker");
    std::string label;
    require(static_cast<bool>(std::getline(marker, label)) && label == "temporary mdbx record store test",
        "a fixture-owned directory is required");
    if (mode != "parity") return child(root, mode);
    parity(root);
    deleted_rows(root);
    bounded_refusals(root);
    profile_refusal(options(root / "capacity.mdbx", 18), Mode::CreateOnly, ex::RecordProfileRefusal::Capacity);
    profile_refusal(options(root / "geometry.mdbx", 32, 256), Mode::CreateOnly, ex::RecordProfileRefusal::Incompatible);
    return 0;
} catch (const std::exception& error) {
    std::cerr << "MDBX durable record test: " << error.what() << '\n';
    return 1;
}
