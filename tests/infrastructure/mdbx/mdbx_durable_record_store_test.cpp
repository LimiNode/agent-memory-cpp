#include <agent_memory/infrastructure/mdbx/MdbxDurableRecordStore.hpp>
#include <agent_memory/domain/Sha256.hpp>
#include <mdbx_containers/common.hpp>

#include "../../storage/durable_record_store_conformance.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <vector>

namespace am = agent_memory;
namespace ex = am::experimental;
using Read = am::RecordReadStatus;
using Write = am::RecordMutationStatus;
using Recover = am::RecordRecoveryStatus;
using Mode = ex::RecordProfileOpenMode;

namespace agent_memory::experimental::detail {
struct MdbxRecordTestAccess {
    using Stage = MdbxDurableRecordStore::WriteStage;
    static void set_checkpoint(MdbxDurableRecordStore& store, void (*fn)(Stage), bool break_commit = false) {
        store.set_write_checkpoint_for_test(fn, break_commit);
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
                                    std::int64_t page_size = 4096, std::int64_t map_bytes = -1,
                                    std::int64_t readers = 0) {
    ex::MdbxDurableRecordOptions result;
    mdbxc::Config config;
    config.pathname = path.string();
    config.max_dbs = dbis;
    config.relative_to_exe = false;
    config.no_subdir = true;
    config.page_size = page_size;
    config.size_upper = map_bytes;
    config.max_readers = readers;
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

am::RecordBatch initial_batch(std::string id) {
    const am::RecordStreamHead w{workflow, 1, std::nullopt};
    const am::RecordStreamHead a{attempt, 1, std::nullopt};
    auto first = make_record(w, 3);
    return {{scope, std::move(id)}, {w, {authority, 1, std::nullopt}, a},
        {first, make_record(a, 4), make_record({workflow, 2, first.content_digest}, 5)}};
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

std::string workflow_key(char family, std::uint8_t sequence = 0) {
    auto key = std::string(1, family) + std::string{"\0\x08" "workflow", 10};
    if (sequence) key += std::string(7, '\0') + static_cast<char>(sequence);
    return key;
}

void copy_record_row(const ex::MdbxDurableRecordOptions& source,
                     const ex::MdbxDurableRecordOptions& target, std::string key,
                     const char* family = "_dr_records_exp1") {
    const MDBX_val input{key.data(), key.size()};
    std::string copy;
    {
        auto transaction = source.context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        const auto tx = transaction.handle();
        MDBX_dbi from = 0;
        const auto source_name = source.table_prefix + family;
        check(mdbx_dbi_open(tx, source_name.c_str(), MDBX_DB_DEFAULTS, &from));
        MDBX_val native{};
        check(mdbx_get(tx, from, &input, &native));
        copy.assign(static_cast<const char*>(native.iov_base), native.iov_len);
    }
    auto transaction = target.context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
    const auto tx = transaction.handle();
    MDBX_dbi to = 0;
    const auto target_name = target.table_prefix + family;
    check(mdbx_dbi_open(tx, target_name.c_str(), MDBX_DB_DEFAULTS, &to));
    MDBX_val value{copy.data(), copy.size()};
    check(mdbx_put(tx, to, &input, &value, MDBX_UPSERT));
    transaction.commit();
}

std::string value_copy(MDBX_txn* tx, MDBX_dbi db, std::string_view key) {
    const MDBX_val input{const_cast<char*>(key.data()), key.size()};
    MDBX_val value{};
    check(mdbx_get(tx, db, &input, &value));
    return {static_cast<const char*>(value.iov_base), value.iov_len};
}

std::string profile_snapshot(const ex::MdbxDurableRecordOptions& opt) {
    auto txn = opt.context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    am::Sha256Accumulator snapshot;
    std::string marker;
    const auto charge = [&](std::string_view bytes) {
        const auto size = std::to_string(bytes.size()) + ':';
        snapshot.update(size);
        snapshot.update(bytes);
    };
    for (const auto* suffix : {"_dr_meta_exp1", "_dr_records_exp1", "_dr_receipts_exp1"}) {
        charge(suffix);
        MDBX_dbi table = 0;
        const auto table_name = opt.table_prefix + suffix;
        const auto open = mdbx_dbi_open(txn.handle(), table_name.c_str(), MDBX_DB_DEFAULTS, &table);
        if (open == MDBX_NOTFOUND) {
            charge("missing");
            continue;
        }
        check(open);
        charge("present");
        MDBX_cursor* opened = nullptr;
        check(mdbx_cursor_open(txn.handle(), table, &opened));
        std::unique_ptr<MDBX_cursor, decltype(&mdbx_cursor_close)> cursor(opened, mdbx_cursor_close);
        MDBX_val key{};
        MDBX_val value{};
        auto rc = mdbx_cursor_get(cursor.get(), &key, &value, MDBX_FIRST);
        while (rc != MDBX_NOTFOUND) {
            check(rc);
            const std::string_view k{static_cast<const char*>(key.iov_base), key.iov_len};
            const std::string_view v{static_cast<const char*>(value.iov_base), value.iov_len};
            charge(k);
            charge(v);
            if (std::string_view{suffix} == "_dr_meta_exp1" && k == "D") marker = v.substr(0, 8);
            rc = mdbx_cursor_get(cursor.get(), &key, &value, MDBX_NEXT);
        }
    }
    for (const auto byte : snapshot.finish()) {
        constexpr std::string_view hex = "0123456789abcdef";
        marker.push_back(hex[byte >> 4]);
        marker.push_back(hex[byte & 15]);
    }
    return marker;
}

void profile_open_refusals(const std::filesystem::path& root) {
    const auto full = options(root / "profile-existing.mdbx");
    {
        ex::MdbxDurableRecordStore db(full, Mode::CreateOnly);
        require(db.append_batch(initial_batch("a")) == Write::Committed, "existing profile seed refused");
    }
    const auto saved = profile_snapshot(full);
    require(saved.substr(0, 8) == "AMDR0002", "fresh creation did not select the new format");
    profile_refusal(full, Mode::CreateOnly, ex::RecordProfileRefusal::AlreadyExists);
    auto mismatched = full;
    ++mismatched.limits.max_batch_bytes;
    profile_refusal(mismatched, Mode::ExistingOnly, ex::RecordProfileRefusal::Incompatible);
    require(profile_snapshot(full) == saved, "refusing an existing profile altered its logical rows");

    const auto partial = options(root / "profile-partial.mdbx");
    {
        auto txn = partial.context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
        MDBX_dbi table = 0;
        check(mdbx_dbi_open(txn.handle(), "fixture_dr_records_exp1", MDBX_CREATE, &table));
        txn.commit();
    }
    const auto incomplete = profile_snapshot(partial);
    profile_refusal(partial, Mode::CreateOnly, ex::RecordProfileRefusal::Incompatible);
    profile_refusal(partial, Mode::ExistingOnly, ex::RecordProfileRefusal::Incompatible);
    require(profile_snapshot(partial) == incomplete, "refusing a partial profile created or replaced rows");
}

void set_sealed_retained_counter(const ex::MdbxDurableRecordOptions& opt, std::uint64_t retained) {
    auto txn = opt.context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
    MDBX_dbi table = 0;
    check(mdbx_dbi_open(txn.handle(), "fixture_dr_meta_exp1", MDBX_DB_DEFAULTS, &table));
    const auto descriptor = value_copy(txn.handle(), table, "D");
    require(descriptor.substr(0, 8) == "AMDR0002", "counter fixture requires the new profile");
    const auto binding = am::sha256(descriptor);
    auto state = value_copy(txn.handle(), table, "S");
    require(state.size() == 64, "unexpected state framing");
    for (unsigned i = 0; i < 8; ++i)
        state[24 + i] = static_cast<char>(retained >> (8U * (7U - i)));
    am::Sha256Accumulator seal;
    seal.update("agent_memory.experimental.mdbx.record.v1");
    seal.update({reinterpret_cast<const char*>(binding.data()), binding.size()});
    seal.update(std::string_view{"S\0\1S", 4}); // Family, uint16 key size, exact key.
    seal.update(std::string_view{state.data(), 32});
    const auto digest = seal.finish();
    state.replace(32, digest.size(), reinterpret_cast<const char*>(digest.data()), digest.size());
    char name = 'S';
    MDBX_val key{&name, 1};
    MDBX_val value{state.data(), state.size()};
    check(mdbx_put(txn.handle(), table, &key, &value, MDBX_UPSERT));
    txn.commit();
}

void recovery_retained_counter(const std::filesystem::path& root) {
    const auto path = root / "retained-counter.mdbx";
    auto opt = options(path);
    opt.limits.scope = am::ScopeId{"s"};
    const am::RecordStreamId stream{opt.limits.scope, "t"};
    const am::RecordBatchId id{opt.limits.scope, "b"};
    const am::ByteBuffer payload{0x80};
    const auto digest = am::digest_record_payload({"p", 1}, {payload.data(), payload.size()});
    const am::RecordBatch batch{id, {{stream, 1, {}}}, {{{stream, 1}, digest, payload, {}}}};
    {
        ex::MdbxDurableRecordStore db(opt, Mode::CreateOnly);
        require(db.append_batch(batch) == Write::Committed, "counter fixture seed refused");
        const auto recovery = db.recover_journal({opt.identity, {stream}});
        require(recovery.status == Recover::Complete && recovery.evidence &&
            recovery.evidence->committed_records == 1, "exact retained accounting refused");
    }
    for (const auto counter : {311U, 318U, 320U, 319U}) {
        set_sealed_retained_counter(opt, counter);
        ex::MdbxDurableRecordStore db(opt, Mode::ExistingOnly);
        require(db.capture_frontier().status == Read::Found && db.lookup_commit(id).status == Read::Found,
            "sealed state control already failed marker, cardinality or point receipt checks");
        const auto recovered = db.recover_journal({opt.identity, {stream}});
        require(recovered.status == (counter == 319 ? Recover::Complete : Recover::Corrupt) &&
            recovered.evidence.has_value() == (counter == 319), "independent retained recount mismatch");
    }
}

void charge_conformance(const std::filesystem::path& root) {
    std::size_t case_id = 0;
    am::test::check_record_charge_conformance([&](const auto& bounded, const auto& scenario) {
        const auto path = root / ("charge-" + std::to_string(++case_id) + ".mdbx");
        {
            auto opt = options(path);
            opt.limits = bounded;
            ex::MdbxDurableRecordStore store(opt, Mode::CreateOnly);
        }
        scenario([&](auto&& operation) {
            auto opt = options(path);
            opt.limits = bounded;
            ex::MdbxDurableRecordStore store(opt, Mode::ExistingOnly);
            operation(store);
            const auto journal = store.recover_journal({opt.identity, {
                {bounded.scope, "t"}, {bounded.scope, "n"}, {bounded.scope, "g"}, {bounded.scope, "o"}}});
            require(journal.status == Recover::Complete && journal.evidence,
                "admission accounting disagreed with independent recovery at a quota boundary");
        });
    });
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
    require(db->capture_frontier({0, 4096, 1, 4096}).status == Read::BudgetExhausted &&
        db->capture_frontier({1, 0, 1, 4096}).status == Read::BudgetExhausted &&
        db->resolve_frontier({opt.identity, first.id, 2}, {1, 0, 1, 4096}).status == Read::BudgetExhausted,
        "frontier output budget was not enforced");
    require(db->read_exact({workflow, (std::numeric_limits<std::uint64_t>::max)()}).status ==
        Read::InvalidRequest, "reserved sequence was accepted as an ordinary lookup");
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

    erase(opt, "fixture_dr_records_exp1", workflow_key('R', 1), false);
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
    const auto recovery = db.recover_journal({opt.identity, {workflow, attempt, authority}});
    require(recovery.status == Recover::Corrupt && !recovery.evidence, "audit accepted a missing receipt");
}

void malformed_rows(const std::filesystem::path& root) {
    {
        auto opt = options(root / "deleted-record.mdbx");
        ex::MdbxDurableRecordStore db(opt, Mode::CreateOnly);
        const auto batch = initial_batch("missing-position");
        require(db.append_batch(batch) == Write::Committed, "position fixture seed refused");
        erase(opt, "fixture_dr_records_exp1", workflow_key('R', 1), true);
        require(db.read_exact(batch.appends[2].ref).status == Read::Corrupt &&
            db.read_exact({workflow, 1000}).status == Read::Corrupt,
            "missing earlier position resulted in a valid later row or false absence");
        const auto recovery = db.recover_journal({opt.identity, {workflow, attempt, authority}});
        require(recovery.status == Recover::Corrupt && !recovery.evidence, "audit accepted a missing record");
    }
    {
        auto opt = options(root / "head.mdbx");
        ex::MdbxDurableRecordStore db(opt, Mode::CreateOnly);
        require(db.append_batch(initial_batch("head")) == Write::Committed, "head fixture seed refused");
        erase(opt, "fixture_dr_meta_exp1", workflow_key('H'), false);
        require(db.head(workflow).status == Read::Corrupt &&
            db.read_exact({workflow, 1}).status == Read::Corrupt,
            "damaged head passed strict exact or head read");
    }
    {
        auto opt = options(root / "transplanted-record.mdbx");
        opt.companion_peak_dbis = 3;
        auto other = opt;
        other.identity = identity(2);
        other.table_prefix = "other";
        ex::MdbxDurableRecordStore target(opt, Mode::CreateOnly), source(other, Mode::CreateOnly);
        const auto batch = initial_batch("same-local-id");
        require(target.append_batch(batch) == Write::Committed && source.append_batch(batch) == Write::Committed,
            "transplant fixture seeds refused");

        copy_record_row(other, opt, workflow_key('R', 1));
        require(source.read_exact({workflow, 1}).status == Read::Found &&
            target.read_exact({workflow, 1}).status == Read::Corrupt &&
            target.lookup_commit(batch.id).status == Read::Corrupt,
            "intact row from separate incarnation was accepted under the same local key");
    }
}

void inconsistent_sealed_rows(const std::filesystem::path& root) {
    // Test-only independently generated forks share a descriptor so the native
    // row digest still matches. Every copied row is valid in its own fixture;
    // the comparison exercises the chain and receipt checks beyond the seal.
    for (const std::string name : {"predecessor", "index", "count"}) {
        const auto opt = options(root / (name + "-main.mdbx"));
        const auto fork_opt = options(root / (name + "-fork.mdbx"));
        ex::MdbxDurableRecordStore base(opt, Mode::CreateOnly), fork(fork_opt, Mode::CreateOnly);
        const auto batch = initial_batch(name);
        auto alternate = batch;
        std::uint8_t sequence = 1;
        if (name == "predecessor") {
            auto& first = alternate.appends.at(0);
            first = make_record(alternate.expected_heads.at(0), 42);
            alternate.appends.at(2).predecessor = first.content_digest;
            sequence = 2;
        } else if (name == "index") {
            std::swap(alternate.appends.at(0), alternate.appends.at(1));
        } else {
            alternate.appends.push_back(make_record({attempt, 2, alternate.appends.at(1).content_digest}, 10));
        }
        require(base.append_batch(batch) == Write::Committed && fork.append_batch(alternate) == Write::Committed &&
            fork.read_exact({workflow, sequence}).status == Read::Found, "independent valid fork seed refused");
        copy_record_row(fork_opt, opt, workflow_key('R', sequence));
        require(base.read_exact({workflow, sequence}).status == Read::Corrupt &&
            base.lookup_commit(batch.id).status == Read::Corrupt,
            ("sealed row with wrong " + name + " was accepted").c_str());
    }
}

void historical_guard_evidence(const std::filesystem::path& root) {
    const auto opt = options(root / "guard-main.mdbx");
    const auto alternate = options(root / "guard-fork.mdbx");
    ex::MdbxDurableRecordStore base(opt, Mode::CreateOnly), fork(alternate, Mode::CreateOnly);
    const am::RecordStreamHead empty{authority, 1, std::nullopt};
    const auto seed = make_record(empty, 41);
    const auto other_seed = make_record(empty, 42);
    require(base.append_batch({{scope, "seed"}, {empty}, {seed}}) == Write::Committed &&
        fork.append_batch({{scope, "seed"}, {empty}, {other_seed}}) == Write::Committed, "guard fixture seed");

    const auto batch = write_batch(base, "guarded");
    const auto other_batch = write_batch(fork, "guarded");
    require(base.append_batch(batch) == Write::Committed && fork.append_batch(other_batch) == Write::Committed,
        "guard fixture commit");
    const auto head = base.head(authority).head;
    require(head && base.append_batch({{scope, "advance-guard"}, {*head}, {make_record(*head, 43)}}) ==
        Write::Committed, "guard fixture head advancement");
    const am::RecordHistoricalFrontier historical{opt.identity, batch.id, 2};
    require(base.lookup_commit(batch.id).status == Read::Found && base.resolve_frontier(historical).status ==
        Read::Found, "advanced guard was substituted for original evidence");

    // Both receipts have the same valid membership under the same descriptor.
    // Only the historical guard-only CAS digest is different.
    copy_record_row(alternate, opt, std::string{"B\0\x07" "guarded", 10}, "_dr_receipts_exp1");
    require(base.read_exact({workflow, 1}).status == Read::Found &&
        base.lookup_commit(batch.id).status == Read::Corrupt &&
        base.resolve_frontier(historical).status == Read::Corrupt,
        "sealed receipt with wrong original guard was accepted");
    const auto recovered = base.recover_journal({opt.identity, {workflow, attempt, authority}});
    require(recovered.status == Recover::Corrupt && !recovered.evidence,
        "whole-journal audit accepted wrong historical guard evidence");
}

void verified_payload_reads(const std::filesystem::path& root) {
    const auto opt = options(root / "verified-payload.mdbx");
    ex::MdbxDurableRecordStore store(opt, Mode::CreateOnly);
    const auto member = [](const am::RecordStreamHead& head, std::size_t size, std::uint8_t salt) {
        am::ByteBuffer payload(size);
        for (std::size_t i = 0; i < size; ++i)
            payload[i] = static_cast<std::uint8_t>(i + salt);
        auto digest = am::digest_record_payload({"borrowed-payload", 1}, {payload.data(), payload.size()});
        return am::RecordEnvelope{{head.stream, head.next_sequence}, std::move(digest),
            std::move(payload), head.last_digest};
    };
    const am::RecordStreamHead empty{workflow, 1, std::nullopt};
    constexpr std::size_t prefix_bytes = 512 * 1024, target_bytes = 8 * 1024;
    const auto first = member(empty, prefix_bytes, 17);
    require(store.append_batch({{scope, "payload-first"}, {empty}, {first}}) == Write::Committed,
        "large prefix fixture refused");
    const auto old = store.capture_frontier();
    require(old.status == Read::Found && old.frontier, "old payload frontier missing");
    const am::RecordStreamHead after_first{workflow, 2, first.content_digest};
    const auto target = member(after_first, target_bytes, 59);
    const am::RecordStreamHead after_target{workflow, 3, target.content_digest};
    const auto last = member(after_target, 16 * 1024, 101);
    const am::RecordBatch batch{{scope, "payload-page"}, {after_first}, {target, last}};
    require(store.append_batch(batch) == Write::Committed, "valid large historical guard refused");
    const auto head = store.head(workflow);
    const auto receipt = store.lookup_commit(batch.id);
    const am::RecordHistoricalFrontier historical{opt.identity, batch.id, 2};
    require(head.status == Read::Found && head.head && head.head->next_sequence == 4 &&
        head.head->last_digest == last.content_digest && receipt.status == Read::Found &&
        receipt.commit && receipt.commit->publication_ordinal == 2 &&
        receipt.commit->ordered_records == std::vector<am::RecordRef>{target.ref, last.ref} &&
        store.resolve_frontier(historical).status == Read::Found,
        "verification-only readers lost head, receipt or historical frontier evidence");
    const auto live = store.capture_frontier();
    require(live.status == Read::Found && live.frontier, "current payload frontier missing");
    require(store.read_exact(target.ref, {}, &*old.frontier).status == Read::NotFound &&
        store.read_range(workflow, target.ref.sequence, *old.frontier).status == Read::NotFound,
        "payload row escaped pinned visibility cut");
    am::RecordReadLimits output;
    output.max_output_bytes = target_bytes;
    const auto rejected = store.read_exact(target.ref, output);
    const auto rejected_page = store.read_range(workflow, target.ref.sequence, *live.frontier, output);
    require(rejected.status == Read::BudgetExhausted && !rejected.record &&
        rejected_page.status == Read::BudgetExhausted && rejected_page.records.empty() &&
        rejected_page.next_sequence == target.ref.sequence,
        "output charge did not include full verified payload bytes");
    output = {};
    output.max_items = 1;
    const auto exact = store.read_exact(target.ref, output);
    const auto page = store.read_range(workflow, target.ref.sequence, *live.frontier, output);
    require(exact.status == Read::Found && exact.record &&
        exact.record->envelope.canonical_payload == target.canonical_payload &&
        exact.record->membership.batch == batch.id && page.status == Read::Partial &&
        page.next_sequence == last.ref.sequence && page.records.size() == 1 &&
        page.records.front().envelope.canonical_payload == target.canonical_payload,
        "admitted exact/page payloads are not exact owning results");
    output.max_work_bytes = prefix_bytes;
    require(store.read_exact(target.ref, output).status == Read::BudgetExhausted &&
        store.read_range(workflow, target.ref.sequence, *live.frontier, output).status == Read::BudgetExhausted,
        "verification-only prefix escaped physical work charging");

    erase(opt, "fixture_dr_records_exp1", workflow_key('R', 1), false);
    const am::RecordStreamHead after_last{workflow, 4, last.content_digest};
    require(store.head(workflow).status == Read::Corrupt && store.lookup_commit(batch.id).status == Read::Corrupt &&
        store.resolve_frontier(historical).status == Read::Corrupt &&
        store.read_exact(target.ref).status == Read::Corrupt &&
        store.read_range(workflow, target.ref.sequence, *live.frontier).status == Read::Corrupt &&
        store.append_batch({{scope, "payload-refused"}, {after_last}, {member(after_last, 8, 77)}}) ==
            Write::IntegrityMismatch,
        "verification-only prefix hid corruption from a reader or append guard");
}

void recovery_audit(const std::filesystem::path& root) {
    const auto path = root / "recovery-audit.mdbx";
    const am::RecordStreamId extra{scope, "outside-session"};
    const am::RecordRecoveryRequest request{identity(), {workflow, attempt, authority}};
    am::RecordFrontier admitted_cut;
    {
        auto opt = options(path);
        opt.limits.identity = opt.identity;
        am::InMemoryDurableRecordStore reference(opt.limits);
        ex::MdbxDurableRecordStore durable(opt, Mode::CreateOnly);
        const auto exercise = [&](auto& store) {
            const auto empty = store.recover_journal(request);
            require(empty.status == Recover::Complete && empty.evidence && !empty.evidence->anchor &&
                empty.evidence->committed_records == 0 && empty.evidence->committed_batches == 0 &&
                empty.evidence->stream_heads.size() == 3 && empty.evidence->stream_heads[2].next_sequence == 1,
                "empty recovery shape mismatch");
            const auto first = initial_batch("z-first");
            require(store.append_batch(first) == Write::Committed, "first recovery fixture append failed");
            const auto second = write_batch(store, "a-second");
            require(store.append_batch(second) == Write::Committed, "second recovery fixture append failed");

            const auto report = store.recover_journal(request);
            require(report.status == Recover::Complete && report.evidence && report.evidence->anchor &&
                report.evidence->store == opt.identity && report.evidence->committed_records == 6 &&
                report.evidence->committed_batches == 2 && report.evidence->anchor->batch == second.id &&
                report.evidence->anchor->publication_ordinal == 2 && report.evidence->stream_heads[0].next_sequence == 5 &&
                report.evidence->stream_heads[1].next_sequence == 3 && report.evidence->stream_heads[2].next_sequence == 1,
                "recovery audit did not establish ordered publication and exact coverage");
            auto limited = request;
            limited.max_records = 5;
            const auto records_refused = store.recover_journal(limited);
            require(records_refused.status == Recover::BudgetExhausted && !records_refused.evidence,
                "record budget returned partial evidence");
            limited = request;
            limited.max_batches = 1;
            require(store.recover_journal(limited).status == Recover::BudgetExhausted,
                "batch budget ignored");
            limited = request;
            limited.max_work_bytes = 1;
            const auto work_refused = store.recover_journal(limited);
            require(work_refused.status == Recover::BudgetExhausted && !work_refused.evidence,
                "work budget returned partial evidence");
            limited = request;
            limited.store = identity(2);
            require(store.recover_journal(limited).status == Recover::ForeignStore,
                "foreign incarnation admitted by recovery");
            limited = request;
            limited.allowed_streams.push_back(workflow);
            require(store.recover_journal(limited).status == Recover::InvalidRequest,
                "duplicate recovery stream request admitted");
            limited = request;
            limited.allowed_streams.pop_back();
            require(store.recover_journal(limited).status == Recover::UnexpectedStream,
                "guard-only stream must be part of the journal policy");

            const am::RecordStreamHead extra_head{extra, 1, std::nullopt};
            const am::RecordBatch third{{scope, "extra"}, {extra_head}, {make_record(extra_head, 12)}};
            require(store.append_batch(third) == Write::Committed, "unrelated append control failed");
            const auto wrong_population = store.recover_journal(request);
            require(wrong_population.status == Recover::UnexpectedStream && !wrong_population.evidence,
                "audit treated the requested population as a filter");
            require(store.read_exact(third.appends[0].ref, {}, &report.evidence->frontier).status == Read::NotFound,
                "old verified cut included a later publication");
            return report.evidence->frontier;
        };
        static_cast<void>(exercise(reference));
        admitted_cut = exercise(durable);
    }
    {
        const auto opt = options(path);
        ex::MdbxDurableRecordStore reopened(opt, Mode::ExistingOnly);
        auto whole = request;
        whole.allowed_streams.push_back(extra);
        const auto report = reopened.recover_journal(whole);
        require(report.status == Recover::Complete && report.evidence && report.evidence->committed_records == 7 &&
            report.evidence->committed_batches == 3 && report.evidence->anchor &&
            report.evidence->anchor->batch.name == "extra" && report.evidence->stream_heads.back().next_sequence == 2,
            "reopened whole-journal evidence incomplete");
        require(reopened.read_exact({workflow, 1}, {}, &admitted_cut).status == Read::InvalidFrontier,
            "recovery pin escaped its original instance");
    }
}

void recovery_orphan_and_ordinal_controls(const std::filesystem::path& root) {
    const am::RecordRecoveryRequest request{identity(), {workflow, attempt, authority}};
    {
        const auto opt = options(root / "orphan-record.mdbx");
        const auto other = options(root / "orphan-record-fork.mdbx");
        ex::MdbxDurableRecordStore base(opt, Mode::CreateOnly), fork(other, Mode::CreateOnly);
        const auto batch = initial_batch("seed");
        auto bigger = batch;
        bigger.appends.push_back(make_record({attempt, 2, batch.appends[1].content_digest}, 10));
        require(base.append_batch(batch) == Write::Committed && fork.append_batch(bigger) == Write::Committed,
            "orphan record control seed refused");
        const auto key = std::string{"R\0\x07" "attempt", 10} + std::string(7, '\0') + '\x02';
        copy_record_row(other, opt, key);
        copy_record_row(other, opt, "S", "_dr_meta_exp1");
        require(base.capture_frontier().status == Read::Found && base.read_exact({workflow, 1}).status == Read::Found,
            "orphan control did not pass row counts and an unrelated point read");
        const auto recovered = base.recover_journal(request);
        require(recovered.status == Recover::Corrupt && !recovered.evidence,
            "audit accepted an orphan row despite matching state counts");
    }
    {
        const auto opt = options(root / "duplicate-ordinal.mdbx");
        const auto other = options(root / "duplicate-ordinal-fork.mdbx");
        ex::MdbxDurableRecordStore base(opt, Mode::CreateOnly), fork(other, Mode::CreateOnly);
        require(base.append_batch(initial_batch("a")) == Write::Committed &&
            base.append_batch(write_batch(base, "b")) == Write::Committed &&
            fork.append_batch(initial_batch("b")) == Write::Committed, "ordinal control seed refused");
        copy_record_row(other, opt, std::string{"B\0\x01" "b", 4}, "_dr_receipts_exp1");
        require(base.capture_frontier().status == Read::Found, "ordinal control did not pass state counts");
        const auto recovered = base.recover_journal(request);
        require(recovered.status == Recover::Corrupt && !recovered.evidence,
            "audit accepted duplicate ordinals or a non-covering receipt");
    }
}

void indeterminate_acknowledgment(const std::filesystem::path& root) {
    auto opt = options(root / "indeterminate.mdbx");
    ex::MdbxDurableRecordStore db(opt, Mode::CreateOnly);
    using Access = ex::detail::MdbxRecordTestAccess;
    using Stage = Access::Stage;
    Access::set_checkpoint(db, [](Stage stage) {
        if (stage == Stage::AfterCommit) throw std::runtime_error("test-only acknowledgment loss");
    });
    const auto batch = initial_batch("ack-interrupted");
    require(db.append_batch(batch) == Write::Indeterminate, "lost acknowledgment reported definite failure");
    Access::set_checkpoint(db, nullptr);
    require(db.lookup_commit(batch.id).status == Read::Found && db.append_batch(batch) == Write::Conflict,
        "durable receipt did not reconcile the lost acknowledgment");
}

void native_broken_commit(const std::filesystem::path& root) {
    auto opt = options(root / "native-broken-commit.mdbx");
    const auto batch = initial_batch("native-broken-commit");
    {
        ex::MdbxDurableRecordStore db(opt, Mode::CreateOnly);
        using Access = ex::detail::MdbxRecordTestAccess;
        using Stage = Access::Stage;
        Access::set_checkpoint(db, [](Stage stage) {
            if (stage == Stage::BeforeCommit) throw std::runtime_error("test-only pre-commit refusal");
        });
        require(db.append_batch(batch) == Write::Unavailable && db.lookup_commit(batch.id).status == Read::NotFound,
            "pre-commit refusal did not roll back");
        Access::set_checkpoint(db, nullptr, true);
        require(db.append_batch(batch) == Write::Indeterminate,
            "native broken-transaction commit did not report Indeterminate");
    }
    ex::MdbxDurableRecordStore reopened(opt, Mode::ExistingOnly);
    require(reopened.lookup_commit(batch.id).status == Read::NotFound &&
        reopened.read_exact(batch.appends[0].ref).status == Read::NotFound &&
        reopened.append_batch(batch) == Write::Committed,
        "native refusal left state, membership, or receipt after reopen");
}

void concurrent_snapshot(const std::filesystem::path& root) {
    auto opt = options(root / "concurrent-reader.mdbx");
    ex::MdbxDurableRecordStore db(opt, Mode::CreateOnly);
    const auto first = initial_batch("reader-first");
    require(db.append_batch(first) == Write::Committed, "reader fixture seed refused");
    const auto old = db.capture_frontier();
    require(old.frontier.has_value(), "reader fixture could not capture pin");
    const auto second = write_batch(db, "reader-second");
    auto writer = std::async(std::launch::async, [&] { return db.append_batch(second); });
    for (unsigned i = 0; i < 32; ++i) {
        const auto stable = db.read_range(workflow, 1, *old.frontier);
        require(stable.status == Read::Found && stable.records.size() == 2 &&
            db.lookup_commit(second.id, {}, &*old.frontier).status == Read::NotFound,
            "writer changed pinned history");
        const auto live = db.lookup_commit(second.id);
        require(live.status == Read::NotFound ||
            (live.commit && live.commit->ordered_records.size() == 3), "reader saw a partial publication");
        const auto recovery = db.recover_journal({opt.identity, {workflow, attempt, authority}});
        require(recovery.status == Recover::Complete && recovery.evidence && recovery.evidence->anchor &&
            ((recovery.evidence->committed_batches == 1 && recovery.evidence->committed_records == 3 &&
                recovery.evidence->anchor->batch == first.id) ||
             (recovery.evidence->committed_batches == 2 && recovery.evidence->committed_records == 6 &&
                recovery.evidence->anchor->batch == second.id)), "audit returned a mixed concurrent cut");
    }
    require(writer.get() == Write::Committed && db.lookup_commit(second.id).status == Read::Found,
        "writer did not publish the concurrent batch");
}

void reader_exhaustion(const std::filesystem::path& root) {
    auto opt = options(root / "reader-slots.mdbx", 32, 4096, -1, 4);
    ex::MdbxDurableRecordStore db(opt, Mode::CreateOnly);
    auto* env = opt.context->connection()->env_handle();
    unsigned max_readers = 0;
    check(mdbx_env_get_maxreaders(env, &max_readers));
    require(max_readers > 0 && max_readers <= 128, "reader exhaustion geometry is not bounded");
    std::promise<void> release;
    const auto wait = release.get_future().share();
    std::vector<std::thread> readers;
    std::vector<std::future<void>> tasks;
    readers.reserve(max_readers);
    tasks.reserve(max_readers);
    try {
        for (unsigned i = 0; i < max_readers; ++i) {
            std::promise<int> opened;
            auto ready = opened.get_future();
            std::packaged_task<void()> hold([env, wait, signal = std::move(opened)]() mutable {
                MDBX_txn* tx = nullptr;
                const auto rc = mdbx_txn_begin(env, nullptr, MDBX_TXN_RDONLY, &tx);
                signal.set_value(rc);
                if (rc == MDBX_SUCCESS) {
                    wait.wait();
                    check(mdbx_txn_abort(tx));
                    // Abort ends the read but does not release a sticky slot.
                    const auto unregister = mdbx_thread_unregister(env);
                    if (unregister != MDBX_RESULT_TRUE) check(unregister);
                }
            });
            tasks.push_back(hold.get_future());
            // Dedicated readers must coexist even on hosts where the async
            // worker pool grows slowly in response to blocked tasks.
            readers.emplace_back(std::move(hold));
            const auto open = ready.get();
            if (open == MDBX_READERS_FULL) break;
            check(open);
        }
        auto independent = std::async(std::launch::async, [&] {
            MDBX_txn* tx = nullptr;
            const auto status = mdbx_txn_begin(env, nullptr, MDBX_TXN_RDONLY, &tx);
            if (status == MDBX_SUCCESS) check(mdbx_txn_abort(tx));
            require(status == MDBX_READERS_FULL, "fixture did not exhaust native readers");
            require(db.read_exact({workflow, 1}).status == Read::Unavailable &&
                db.lookup_commit({scope, "unavailable"}).status == Read::Unavailable,
                "reader exhaustion was converted to authoritative absence");
            const auto recovery = db.recover_journal({opt.identity, {workflow, attempt, authority}});
            require(recovery.status == Recover::Unavailable && !recovery.evidence,
                "reader exhaustion produced complete recovery evidence");
        });
        independent.get();
    } catch (...) {
        release.set_value();
        for (auto& reader : readers) reader.join();
        throw;
    }
    release.set_value();
    for (auto& reader : readers) reader.join();
    for (auto& task : tasks) task.get();
    require(db.capture_frontier().status == Read::Found, "reader limit did not recover");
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

void reconnect_profiles(const std::filesystem::path& root, bool verify_only) {
    using Store = ex::MdbxDurableRecordStore;
    auto alpha = options(root / "reconnect.mdbx", 32, 4096);
    alpha.table_prefix = "alpha";
    alpha.companion_peak_dbis = 3;
    auto beta = alpha;
    beta.table_prefix = "beta";
    beta.identity = identity(2);
    const am::RecordRef key{workflow, 1};
    // Both profiles admit this exact proposal: a mismatch cannot hide a stale writer.
    const am::RecordStreamHead empty{authority, 1, std::nullopt};
    const am::RecordBatch proposal{{scope, "probe"}, {empty}, {make_record(empty, 99)}};
    const auto verify = [&](const Store& store, std::uint8_t salt) {
        const auto row = store.read_exact(key);
        const auto expected = make_record({workflow, 1, std::nullopt}, salt);
        const auto head = store.head(authority);
        require(row.status == Read::Found && row.record &&
            row.record->envelope.canonical_payload == expected.canonical_payload &&
            head.head && head.head->next_sequence == 1 &&
            store.lookup_commit(proposal.id).status == Read::NotFound,
            "reconnected record profile changed or returned another profile's data");
    };
    if (verify_only) {
        Store b(beta, Mode::ExistingOnly), a(alpha, Mode::ExistingOnly);
        verify(a, 65);
        verify(b, 66);
        require(a.append_batch(proposal) == Write::Committed && b.append_batch(proposal) == Write::Committed,
            "fresh writers did not admit the reconnect probe");
        return;
    }

    Store a(alpha, Mode::CreateOnly), b(beta, Mode::CreateOnly);
    require(a.append_batch(write_batch(a, "seed", 65)) == Write::Committed &&
        b.append_batch(write_batch(b, "seed", 66)) == Write::Committed, "reconnect seed failed");
    const auto connection = alpha.context->connection();
    connection->connect();
    verify(a, 65);
    verify(b, 66);
    connection->disconnect();
    connection->connect();
    Store fresh_b(beta, Mode::ExistingOnly), fresh_a(alpha, Mode::ExistingOnly);
    verify(fresh_a, 65);
    verify(fresh_b, 66);
    const auto before_a = profile_snapshot(alpha), before_b = profile_snapshot(beta);
    for (auto* stale : {&a, &b}) {
        const auto row = stale->read_exact(key);
        require(!row.record && (row.status == Read::Unavailable || row.status == Read::IncompatibleProfile),
            "stale record reader did not refuse access");
        const auto status = stale->append_batch(proposal);
        require(status == Write::Unavailable || status == Write::IncompatibleProfile,
            "stale record writer did not refuse access before commit");
    }
    verify(fresh_a, 65);
    verify(fresh_b, 66);
    require(profile_snapshot(alpha) == before_a && profile_snapshot(beta) == before_b,
        "stale operation modified a record profile");
}

int child(const std::filesystem::path& root, std::string_view mode) {
    if (mode == "reconnect" || mode == "verify-reconnect") {
        reconnect_profiles(root, mode == "verify-reconnect");
        return 0;
    }
    auto opt = options(root / "child.mdbx");
    if (mode == "snapshot") {
        std::cout << profile_snapshot(opt) << '\n';
        return 0;
    }
    if (mode == "incompatible") {
        profile_refusal(opt, Mode::ExistingOnly, ex::RecordProfileRefusal::Incompatible);
        return 0;
    }
    if (mode == "already-exists") {
        profile_refusal(opt, Mode::CreateOnly, ex::RecordProfileRefusal::AlreadyExists);
        return 0;
    }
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
            const auto proposed = initial_batch(name);
            require(found.commit && found.commit->ordered_records.size() == proposed.appends.size() &&
                std::equal(found.commit->expected_heads.begin(), found.commit->expected_heads.end(),
                    proposed.expected_heads.begin(), proposed.expected_heads.end(),
                    [](const auto& a, const auto& b) {
                        return a.stream == b.stream && a.next_sequence == b.next_sequence && a.last_digest == b.last_digest;
                    }) && found.commit->publication_ordinal == 1,
                "partial or different child commit");
            for (std::size_t i = 0; i < proposed.appends.size(); ++i) {
                const auto& original = proposed.appends[i];
                const auto saved = db.read_exact(original.ref);
                require(found.commit->ordered_records[i] == original.ref && saved.record &&
                    saved.record->envelope.canonical_payload == original.canonical_payload &&
                    saved.record->envelope.content_digest == original.content_digest &&
                    saved.record->envelope.predecessor == original.predecessor &&
                    saved.record->membership.record_index == i &&
                    saved.record->membership.record_count == proposed.appends.size(),
                    "fresh process did not reconcile the exact original append");
            }
            ++count;
        }
        require(count <= 1, "two writers won same expected heads");
        const auto head = db.head(workflow);
        require(head.head && head.head->next_sequence == (count ? 3 : 1), "partial process mutation");
        const auto report = db.recover_journal({opt.identity, {workflow, attempt, authority}});
        require(report.status == Recover::Complete && report.evidence &&
            report.evidence->committed_batches == count && report.evidence->committed_records == count * 3 &&
            static_cast<bool>(report.evidence->anchor) == (count != 0), "fresh process recovery coverage differs");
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
        proposal = initial_batch(mode == "writer-b" ? "b" : "a");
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
    {
        const auto conformance_options = options(root / "conformance.mdbx");
        ex::MdbxDurableRecordStore conformance(conformance_options, Mode::CreateOnly);
        am::test::check_record_store_conformance(conformance, scope, conformance_options.identity);
    }
    parity(root);
    deleted_rows(root);
    malformed_rows(root);
    inconsistent_sealed_rows(root);
    historical_guard_evidence(root);
    verified_payload_reads(root);
    recovery_audit(root);
    recovery_orphan_and_ordinal_controls(root);
    recovery_retained_counter(root);
    charge_conformance(root);
    profile_open_refusals(root);
    indeterminate_acknowledgment(root);
    native_broken_commit(root);
    bounded_refusals(root);
    concurrent_snapshot(root);
    reader_exhaustion(root);
    const auto check_empty = [](const auto& opt, ex::RecordProfileRefusal reason) {
        const auto empty = profile_snapshot(opt);
        profile_refusal(opt, Mode::CreateOnly, reason);
        require(profile_snapshot(opt) == empty, "refused initialization created profile tables");
    };
    check_empty(options(root / "capacity.mdbx", 18), ex::RecordProfileRefusal::Capacity);
    check_empty(options(root / "geometry.mdbx", 32, 256), ex::RecordProfileRefusal::Incompatible);
    ex::MdbxDurableRecordStore exact(options(root / "minimum.mdbx", 19), Mode::CreateOnly);
    return 0;
} catch (const std::exception& error) {
    std::cerr << "MDBX durable record test: " << error.what() << '\n';
    return 1;
}
