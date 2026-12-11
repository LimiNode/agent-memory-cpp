#include <agent_memory/infrastructure/mdbx/MdbxDurableRecordStore.hpp>
#include <mdbx_containers/common.hpp>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace am = agent_memory;
namespace ex = am::experimental;
using Read = am::RecordReadStatus;
using Write = am::RecordMutationStatus;

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

const am::ScopeId scope{"r2-scale"};
const am::RecordStreamId stream{scope, "workflow"};

ex::MdbxDurableRecordOptions options(const std::filesystem::path& path,
                                     std::size_t max_records,
                                     std::size_t max_guard_rows,
                                     std::size_t payload_bytes) {
    mdbxc::Config config;
    config.pathname = path.string();
    config.max_dbs = 32;
    config.relative_to_exe = false;
    config.no_subdir = true;
    config.page_size = 4096;
    ex::MdbxDurableRecordOptions result;
    result.context = am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
    result.table_prefix = "scale";
    result.identity = am::RecordStoreIdentity{
        {"scale", "local", "qualification", "record-store", std::nullopt,
            am::ExternalObjectKey{"r2"}},
        {1}};
    result.limits.scope = scope;
    result.limits.max_streams = 2;
    result.limits.max_records = max_records;
    result.limits.max_commits = max_records;
    result.limits.max_record_bytes = payload_bytes;
    result.limits.max_batch_records = 1;
    result.limits.max_expected_heads = 1;
    result.limits.max_batch_bytes = payload_bytes + 4096;
    result.limits.max_retained_bytes = max_records * (payload_bytes + 8192);
    result.max_guard_rows = max_guard_rows;
    result.max_guard_bytes = max_guard_rows * (payload_bytes + 1024);
    return result;
}

am::RecordEnvelope make_record(const am::RecordStreamHead& head, std::uint64_t ordinal,
                               std::size_t payload_bytes) {
    am::ByteBuffer payload(payload_bytes, 0xff);
    payload[0] = static_cast<std::uint8_t>(ordinal & 0xffU);
    payload[1] = static_cast<std::uint8_t>((ordinal >> 8U) & 0xffU);
    payload[2] = 0;
    const auto digest = am::digest_record_payload({"r2-scale", 1}, {payload.data(), payload.size()});
    return {{head.stream, head.next_sequence}, digest, std::move(payload), head.last_digest};
}

struct RunResult final {
    std::size_t requested = 0;
    std::size_t committed = 0;
    std::size_t payload_bytes = 0;
    Write terminal = Write::Committed;
    double append_milliseconds = 0.0;
    double last_append_milliseconds = 0.0;
};

template <typename Probe>
std::size_t passing_budget(std::size_t upper, Probe&& probe) {
    std::size_t lower = 0;
    require(probe(upper) == Read::Found, "default work ceiling refused a scale probe");
    while (lower < upper) {
        const auto middle = lower + (upper - lower) / 2U;
        const auto candidate = probe(middle);
        require(candidate == Read::Found || candidate == Read::BudgetExhausted,
            "scale work probe encountered a status other than Found or BudgetExhausted");
        if (candidate == Read::Found) upper = middle;
        else lower = middle + 1U;
    }
    return lower;
}

RunResult append_records(const std::filesystem::path& path, std::size_t requested,
                         std::size_t max_guard_rows, std::size_t payload_bytes,
                         bool probe) {
    const auto config = options(path, requested + 1, max_guard_rows, payload_bytes);
    ex::MdbxDurableRecordStore store(config, ex::RecordProfileOpenMode::CreateOnly);
    RunResult result{requested, 0, payload_bytes};
    am::RecordStreamHead head{stream, 1, std::nullopt};
    std::optional<am::RecordBatch> last_batch;
    for (std::size_t ordinal = 1; ordinal <= requested; ++ordinal) {
        am::RecordBatch batch{{scope, "batch-" + std::to_string(ordinal)}, {head},
            {make_record(head, ordinal, payload_bytes)}};
        const auto started = std::chrono::steady_clock::now();
        result.terminal = store.append_batch(batch);
        result.last_append_milliseconds = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - started).count();
        result.append_milliseconds += result.last_append_milliseconds;
        if (result.terminal != Write::Committed) break;
        ++result.committed;
        ++head.next_sequence;
        head.last_digest = batch.appends.front().content_digest;
        if (probe) last_batch = std::move(batch);
    }
    if (probe && last_batch) {
        const auto measure = [](const char* name, auto&& operation) {
            const auto start = std::chrono::steady_clock::now();
            operation();
            const auto elapsed = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - start).count();
            std::cout << "read_probe," << name << ",elapsed_ms=" << elapsed << '\n';
        };
        const auto& original = *last_batch;
        const am::RecordHistoricalFrontier historical{config.identity, original.id, result.committed};
        std::optional<am::RecordFrontier> pinned;
        measure("head", [&] {
            const auto actual = store.head(stream);
            require(actual.status == Read::Found && actual.head &&
                actual.head->next_sequence == head.next_sequence, "scale head mismatch");
        });
        measure("exact_late_record", [&] {
            const auto actual = store.read_exact(original.appends.front().ref);
            require(actual.status == Read::Found && actual.record &&
                actual.record->envelope.canonical_payload == original.appends.front().canonical_payload,
                "scale exact payload mismatch");
        });
        measure("receipt_lookup", [&] {
            const auto actual = store.lookup_commit(original.id);
            require(actual.status == Read::Found && actual.commit &&
                actual.commit->publication_ordinal == result.committed, "scale receipt mismatch");
        });
        measure("resolve_frontier", [&] {
            const auto actual = store.resolve_frontier(historical);
            require(actual.status == Read::Found && actual.frontier, "scale frontier mismatch");
            pinned = actual.frontier;
        });
        measure("paginated_history", [&] {
            auto limits = am::RecordReadLimits{};
            limits.max_items = 16;
            std::size_t expected_count = 0;
            std::uint64_t next = 1;
            do {
                const auto page = store.read_range(stream, next, *pinned, limits);
                require(page.status == Read::Partial || page.status == Read::Found,
                    "scale history page refusal");
                expected_count += page.records.size();
                require(expected_count <= result.committed, "scale history overran frontier");
                require(!page.next_sequence || *page.next_sequence > next, "scale cursor did not advance");
                next = page.next_sequence.value_or(0);
            } while (next);
            require(expected_count == result.committed, "scale history coverage mismatch");
        });
        measure("duplicate_receipt_verification", [&] {
            require(store.append_batch(original) == Write::Conflict, "scale duplicate accepted");
        });
        const auto report_budget = [](const char* name, auto&& operation) {
            const auto limits = am::RecordReadLimits{};
            const auto rows = passing_budget(limits.max_work_items, [&](std::size_t work) {
                auto input = limits;
                input.max_work_items = work;
                return operation(input);
            });
            const auto bytes = passing_budget(limits.max_work_bytes, [&](std::size_t work) {
                auto input = limits;
                input.max_work_bytes = work;
                return operation(input);
            });
            std::cout << "read_budget_threshold," << name << ",work_items=" << rows
                      << ",work_bytes=" << bytes << '\n';
        };
        report_budget("head", [&](const auto& limits) { return store.head(stream, limits).status; });
        report_budget("exact_late_record", [&](const auto& limits) {
            return store.read_exact(original.appends.front().ref, limits).status;
        });
        report_budget("receipt_lookup", [&](const auto& limits) {
            return store.lookup_commit(original.id, limits).status;
        });
    }
    return result;
}

void print_result(const char* label, const RunResult& result) {
    const char* status = "unknown";
    switch (result.terminal) {
    case Write::Committed: status = "Committed"; break;
    case Write::ResourceLimit: status = "ResourceLimit"; break;
    case Write::Conflict: status = "Conflict"; break;
    default: break;
    }
    std::cout << label << ",requested=" << result.requested
              << ",committed=" << result.committed
              << ",payload_bytes=" << result.payload_bytes
              << ",terminal=" << status
              << ",append_ms=" << result.append_milliseconds
              << ",last_append_ms=" << result.last_append_milliseconds << '\n';
}

} // namespace

int main(int argc, char** argv) try {
    require(argc == 2, "expected an isolated fixture directory");
    const std::filesystem::path root{argv[1]};

    // Characterization only: no wall-clock threshold is an acceptance gate.
    for (const auto records : std::vector<std::size_t>{32, 64, 128, 256}) {
        const auto result = append_records(root / ("scale-" + std::to_string(records) + ".mdbx"),
                                           records, 4096, 4, false);
        print_result("characterization", result);
        require(result.committed == records && result.terminal == Write::Committed,
                "retained-history run did not complete");
    }
    const auto checkpoint = append_records(root / "checkpoint-sized.mdbx", 256, 4096, 4096, true);
    print_result("synthetic_checkpoint_sensitivity", checkpoint);
    require(checkpoint.committed == checkpoint.requested, "4 KiB retained-history run did not complete");

    // The work ceiling is a semantic refusal, not a reason to increase a
    // default budget. This gives a bounded executable witness of the prefix
    // verification growth without attempting an 8k-record quadratic run.
    const auto bounded = append_records(root / "bounded.mdbx", 256, 512, 4, false);
    require(bounded.committed == 254 && bounded.terminal == Write::ResourceLimit,
            "bounded prefix verification did not refuse at its work ceiling");
    print_result("bounded_work_refusal", bounded);

    return 0;
} catch (const std::exception& error) {
    std::cerr << "r2 retained-history scale: " << error.what() << '\n';
    return 1;
}
