#include <adelia/durable/file_store.hpp>
#include <agent_memory/storage/DurableRecordStore.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace am = agent_memory;
namespace d1 = adelia::durable;

const am::ScopeId scope{"adelia-r3-fixture/source-01"};
const d1::DurableStreamId authority{"authority"};
const d1::DurableStreamId workflow{"workflow"};
const d1::DurableStreamId attempt{"provider-attempt"};
const d1::DurableBatchId seed_id{"authority-seed"};
const d1::DurableBatchId transition_id{"transition-01"};
const adelia::CanonicalDigestProfile authority_profile{"sample-authority", 1, "sha-256", 1};
const adelia::CanonicalDigestProfile workflow_profile{"sample-workflow", 1, "sha-256", 1};
const adelia::CanonicalDigestProfile opaque_profile{"sample-unknown-owner-profile", 53, "sha-256", 1};

constexpr std::size_t max_members = 16;
constexpr std::size_t max_payload_bytes = 16U * 1024U;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template <typename T>
T value(adelia::Result<T> result, const char* message) {
    require(static_cast<bool>(result), message);
    return std::move(result.value());
}

d1::DurableRecordEnvelope record(
    const d1::DurableStreamId& stream, adelia::Sequence sequence,
    const adelia::CanonicalDigestProfile& profile, std::string bytes,
    std::optional<adelia::QualifiedDigest> previous = {}) {
    auto digest = value(adelia::digest_canonical_bytes(profile, bytes), "D1 digest failed");
    return {stream, sequence, profile, std::move(digest), std::move(bytes), std::move(previous)};
}

d1::DurableBatch seed() {
    return {seed_id, {{authority, 1, {}}},
        {record(authority, 1, authority_profile, "observed authority epoch 1")}};
}

d1::DurableBatch transition() {
    const auto verified_seed = seed();
    const auto initial = record(workflow, 1, workflow_profile, "work-item-01 running");
    return {transition_id,
        {{workflow, 1, {}}, {attempt, 1, {}},
         {authority, 2, verified_seed.appends.front().qualified_content_digest}},
        {initial, record(attempt, 1, opaque_profile, std::string{"\x00\x80\xff", 3}),
         record(workflow, 2, workflow_profile, "attempt evidence recorded",
                initial.qualified_content_digest)}};
}

struct SelectedBatch final {
    // A caller's selection is not evidence that these guards were committed.
    d1::DurableBatchId id;
    std::vector<d1::ExpectedStreamHead> guards;
    std::vector<d1::ReadRequest> members;
};

SelectedBatch select(const d1::DurableBatch& proposed) {
    SelectedBatch selection{proposed.batch_id, proposed.expected_heads, {}};
    for (const auto& member : proposed.appends)
        selection.members.push_back({member.stream_id, member.stream_sequence});
    return selection;
}

std::uint8_t hex_digit(char digit) {
    // Called only for a valid lowercase hex digest.
    return static_cast<std::uint8_t>(digit <= '9' ? digit - '0' : digit - 'a' + 10);
}

am::QualifiedRecordDigest digest(const adelia::QualifiedDigest& source) {
    require(source.valid() && source.profile.algorithm_id == "sha-256" &&
            source.profile.algorithm_revision == 1, "unsupported D1 digest qualification");
    am::QualifiedRecordDigest out{{source.profile.canonical_profile_id,
        source.profile.canonical_profile_revision}, am::RecordDigestAlgorithm::Sha256V1, {}};
    for (std::size_t i = 0; i < out.bytes.size(); ++i)
        out.bytes[i] = static_cast<std::uint8_t>((hex_digit(source.value_hex[2 * i]) << 4) |
                                                 hex_digit(source.value_hex[2 * i + 1]));
    return out;
}

std::optional<am::QualifiedRecordDigest> digest(const std::optional<adelia::QualifiedDigest>& source) {
    if (!source) return std::nullopt;
    return digest(*source);
}

bool same_record(const am::RecordEnvelope& a, const am::RecordEnvelope& b) {
    return a.ref == b.ref && a.content_digest == b.content_digest &&
        a.predecessor == b.predecessor && a.canonical_payload == b.canonical_payload;
}

bool same_committed_batch(const am::IDurableRecordStore& store,
                          const am::RecordCommit& found, const am::RecordBatch& expected) {
    if (!(found.batch == expected.id) || found.ordered_records.size() != expected.appends.size() ||
        found.expected_heads.size() != expected.expected_heads.size()) return false;
    for (std::size_t i = 0; i < found.expected_heads.size(); ++i) {
        const auto& a = found.expected_heads[i];
        const auto& b = expected.expected_heads[i];
        if (!(a.stream == b.stream) || a.next_sequence != b.next_sequence ||
            !(a.last_digest == b.last_digest)) return false;
    }
    for (std::size_t i = 0; i < expected.appends.size(); ++i) {
        if (!(found.ordered_records[i] == expected.appends[i].ref)) return false;
        const auto exact = store.read_exact(found.ordered_records[i]);
        if (exact.status != am::RecordReadStatus::Found || !exact.record ||
            !same_record(exact.record->envelope, expected.appends[i])) return false;
        const auto& membership = exact.record->membership;
        if (!(membership.batch == expected.id) || membership.record_index != i ||
            membership.record_count != expected.appends.size()) return false;
    }
    return true;
}

bool matches_retained_proposal(
    const SelectedBatch& selection, const d1::DurableBatch& retained_original
) {
    if (selection.id != retained_original.batch_id || selection.members.empty() ||
        selection.members.size() > max_members || selection.guards.size() > max_members ||
        selection.members.size() != retained_original.appends.size() ||
        selection.guards.size() != retained_original.expected_heads.size()) return false;
    for (std::size_t i = 0; i < selection.guards.size(); ++i) {
        const auto& supplied = selection.guards[i];
        const auto& retained = retained_original.expected_heads[i];
        if (supplied.stream_id != retained.stream_id || supplied.next_sequence != retained.next_sequence ||
            !(digest(supplied.last_digest) == digest(retained.last_digest))) return false;
    }
    return true;
}

std::optional<am::RecordBatch> collect(const d1::LocalFileDurableStore& store,
                                      const SelectedBatch& selection,
                                      const d1::DurableBatch& retained_original) {
    // A fixture-owned original proposal models a trusted producer sidecar.
    // D1 exact reads alone do not authenticate the guard list.
    if (!matches_retained_proposal(selection, retained_original)) return std::nullopt;
    am::RecordBatch batch{{scope, retained_original.batch_id.value()}, {}, {}};
    for (const auto& guard : retained_original.expected_heads)
        batch.expected_heads.push_back(
            {{scope, guard.stream_id.value()}, guard.next_sequence, digest(guard.last_digest)});
    std::size_t charged = 0;
    for (std::size_t i = 0; i < selection.members.size(); ++i) {
        const auto& requested = selection.members[i];
        const auto read = store.read(requested);
        if (!read || read.value().status != d1::StorageReadStatus::Found ||
            !read.value().record || !read.value().batch_membership) return std::nullopt;
        const auto& item = *read.value().record;
        const auto& membership = *read.value().batch_membership;
        const auto& retained_item = retained_original.appends[i];
        if (membership.batch_id != selection.id || membership.record_index != i ||
            membership.record_count != selection.members.size() || !item.structurally_valid() ||
            item.stream_id != requested.stream_id || item.stream_sequence != requested.stream_sequence ||
            item.canonical_payload.size() > max_payload_bytes - charged ||
            item.stream_id != retained_item.stream_id || item.stream_sequence != retained_item.stream_sequence ||
            item.canonical_payload != retained_item.canonical_payload ||
            !(digest(item.qualified_content_digest) == digest(retained_item.qualified_content_digest)) ||
            !(digest(item.storage_predecessor) == digest(retained_item.storage_predecessor)))
            return std::nullopt;
        charged += item.canonical_payload.size();
        const auto* begin = reinterpret_cast<const std::uint8_t*>(item.canonical_payload.data());
        batch.appends.push_back({{{scope, item.stream_id.value()}, item.stream_sequence},
            digest(item.qualified_content_digest), am::ByteBuffer(begin, begin + item.canonical_payload.size()),
            digest(item.storage_predecessor)});
    }
    return batch;
}

enum class Projection { Published, AlreadyPublished, Refused };

Projection project(const d1::LocalFileDurableStore& source, const SelectedBatch& selection,
                   const d1::DurableBatch& retained_original, am::IDurableRecordStore& target) {
    const auto found = collect(source, selection, retained_original);
    if (!found) return Projection::Refused;
    const auto existing = target.lookup_commit(found->id);
    if (existing.status == am::RecordReadStatus::Found) {
        return existing.commit && same_committed_batch(target, *existing.commit, *found)
            ? Projection::AlreadyPublished : Projection::Refused;
    }
    if (existing.status != am::RecordReadStatus::NotFound) return Projection::Refused;
    return target.append_batch(*found) == am::RecordMutationStatus::Committed
        ? Projection::Published : Projection::Refused;
}

void produce(const std::filesystem::path& path) {
    require(!std::filesystem::exists(path), "fixture refuses to overwrite a D1 log");
    d1::LocalFileDurableStore source{path, {4096, 65536, true}};
    require(value(source.recover(), "D1 initialization failed").committed_batches == 0,
            "D1 fixture did not start empty");
    for (const auto& batch : {seed(), transition()})
        require(value(source.append(batch), "D1 commit failed").status == d1::MutationStatus::Committed,
                "D1 did not confirm batch");
    require(value(source.append(transition()), "D1 duplicate handling failed").status ==
            d1::MutationStatus::Conflict, "D1 duplicate acknowledged a second commit");
    auto competing = transition();
    competing.appends[1] = record(attempt, 1, opaque_profile, "different evidence");
    require(value(source.append(competing), "D1 competing batch handling failed").status ==
            d1::MutationStatus::Conflict, "D1 accepted different bytes for a committed batch ID");
}

void verify_projection(const std::filesystem::path& path) {
    d1::LocalFileDurableStore source{path, {4096, 65536, false}};
    am::InMemoryDurableRecordStore target{{scope}};
    const auto retained_first = seed();
    const auto retained_second = transition();
    const auto first = select(retained_first);
    const auto second = select(retained_second);
    require(project(source, first, retained_first, target) == Projection::Refused,
            "unavailable D1 projected an authoritative empty observation");
    require(target.lookup_commit({scope, seed_id.value()}).status == am::RecordReadStatus::NotFound,
            "unavailable source changed the target");

    const auto report = value(source.recover(), "D1 fixture recovery failed");
    require(report.status == d1::RecoveryStatus::Complete &&
            report.tail == d1::LocalFileTailDisposition::Clean &&
            report.committed_batches == 2 && report.committed_records == 4,
            "D1 recovery did not confirm the entire fixture");
    require(project(source, first, retained_first, target) == Projection::Published,
            "authority seed was not projected");

    auto incomplete = second;
    incomplete.members.pop_back();
    require(project(source, incomplete, retained_second, target) == Projection::Refused,
            "an incomplete membership was accepted");
    auto missing = second;
    missing.members.back().stream_sequence = 3;
    require(project(source, missing, retained_second, target) == Projection::Refused,
            "an absent D1 member was accepted");
    require(static_cast<bool>(collect(source, second, retained_second)),
            "omitted-guard control did not begin with valid D1 membership");
    auto omitted_guard = second;
    require(omitted_guard.guards.back().stream_id == authority, "fixture lacks its authority head");
    omitted_guard.guards.pop_back();
    require(project(source, omitted_guard, retained_second, target) == Projection::Refused,
            "valid membership alone was used to admit an incomplete original guard list");
    auto changed_guard = second;
    changed_guard.guards.back().next_sequence = 1;
    changed_guard.guards.back().last_digest.reset();
    require(project(source, changed_guard, retained_second, target) == Projection::Refused,
            "stale guard-only authority was ignored");
    require(target.lookup_commit({scope, transition_id.value()}).status == am::RecordReadStatus::NotFound &&
            target.read_exact({{scope, workflow.value()}, 1}).status == am::RecordReadStatus::NotFound,
            "refused publication left partial workflow evidence");
    require(project(source, second, retained_second, target) == Projection::Published,
            "verified D1 batch was not projected");
    require(project(source, second, retained_second, target) == Projection::AlreadyPublished,
            "verified replay was not idempotent");

    require(project(source, changed_guard, retained_second, target) == Projection::Refused,
            "replay accepted a different guard-only operand");

    am::InMemoryDurableRecordStore divergent{{scope}};
    require(project(source, first, retained_first, divergent) == Projection::Published,
            "could not prepare comparison destination");
    auto conflict = collect(source, second, retained_second);
    require(static_cast<bool>(conflict), "could not verify comparison batch");
    auto& changed_attempt = conflict->appends[1];
    changed_attempt.canonical_payload = {0x8f};
    changed_attempt.content_digest = am::digest_record_payload(changed_attempt.content_digest.profile,
        {changed_attempt.canonical_payload.data(), changed_attempt.canonical_payload.size()});
    require(divergent.append_batch(*conflict) == am::RecordMutationStatus::Committed,
            "could not prepare divergent receipt with its original batch ID");
    require(project(source, second, retained_second, divergent) == Projection::Refused,
            "replay accepted a receipt with different canonical bytes");

    const auto raw = value(source.read({attempt, 1}), "D1 opaque payload read failed");
    require(raw.status == d1::StorageReadStatus::Found && raw.record &&
            value(d1::classify_payload(*raw.record, {{workflow_profile}, {}}),
                  "D1 payload classification failed").status == d1::PayloadInterpretationStatus::Unsupported,
            "storage evidence implied semantic interpretation");
    const auto copied = target.read_exact({{scope, attempt.value()}, 1});
    require(copied.status == am::RecordReadStatus::Found && copied.record &&
            copied.record->envelope.canonical_payload == am::ByteBuffer{0x00, 0x80, 0xff} &&
            copied.record->envelope.content_digest.profile ==
                am::RecordPayloadProfile{opaque_profile.canonical_profile_id,
                                         opaque_profile.canonical_profile_revision} &&
            copied.record->membership.record_index == 1 && copied.record->membership.record_count == 3,
            "opaque D1 bytes, schema identity or original membership changed");
    am::RecordReadLimits exhausted;
    exhausted.max_work_items = 0;
    const auto refused = target.capture_frontier(exhausted);
    require(refused.status == am::RecordReadStatus::BudgetExhausted && !refused.frontier,
            "exhausted frontier capture returned an owning pin");
    const auto captured = target.capture_frontier();
    require(captured.status == am::RecordReadStatus::Found && captured.frontier,
            "projection frontier capture did not return an owning pin");
    const auto& pin = *captured.frontier;
    const auto page = target.read_range({scope, workflow.value()}, 1, pin, {1, 8192});
    require(page.status == am::RecordReadStatus::Partial && page.records.size() == 1 &&
            page.next_sequence == 2, "pinned projection page is not bounded");
    const auto tail = target.read_range({scope, workflow.value()}, *page.next_sequence, pin, {1, 8192});
    require(tail.status == am::RecordReadStatus::Found && tail.records.size() == 1 &&
            tail.records.front().membership.record_index == 2 &&
            tail.records.front().envelope.predecessor == page.records.front().envelope.content_digest &&
            !tail.next_sequence, "historical predecessor or member order changed");
}

} // namespace

int main(int argc, char** argv) try {
    require(argc == 3, "usage: fixture produce|project FIXTURE_DIR");
    const std::string_view mode = argv[1];
    const std::filesystem::path directory = argv[2];
    std::ifstream marker(directory / "projection-fixture.marker");
    std::string label;
    require(static_cast<bool>(std::getline(marker, label)) &&
            label == "agent-memory synthetic D1 history fixture",
            "fixture requires an isolated, marked scratch directory");
    const auto path = directory / "history.d1";
    if (mode == "produce") {
        produce(path);
        std::cout << "D1 committed\n";
    } else {
        require(mode == "project" && std::filesystem::is_regular_file(path), "invalid projection input");
        verify_projection(path);
        std::cout << "D1 history verified and projected\n";
    }
} catch (const std::exception& error) {
    std::cerr << "D1 projection fixture: " << error.what() << '\n';
    return 1;
}
