// Give this probe a fresh temporary directory. Retain only the printed status pairs.
#include <agent_memory/infrastructure/mdbx/MdbxDurableRecordStore.hpp>
#include <mdbx_containers/common.hpp>
#include <iostream>
#include <stdexcept>

namespace am = agent_memory;
namespace ex = am::experimental;
using Mutation = am::RecordMutationStatus;
using Read = am::RecordReadStatus;
const am::ScopeId scope{"s"};
const am::RecordStreamId stream{scope, "t"};

const char* label(Mutation result) {
    if (result == Mutation::ResourceLimit) return "ResourceLimit";
    if (result == Mutation::Committed) return "Committed";
    throw std::runtime_error("unexpected result");
}
am::RecordBatch proposal(unsigned guards) {
    const am::ByteBuffer bytes{0};
    const auto digest = am::digest_record_payload({"p", 1}, {bytes.data(), bytes.size()});
    am::RecordBatch request{{scope, "b"}, {{stream, 1, {}}}, {{{stream, 1}, digest, bytes, {}}}};
    for (unsigned i = 1; i < guards; ++i)
        request.expected_heads.push_back({{scope, "guard" + std::to_string(i)}, 1, {}});
    return request;
}
void compare_receipts(am::IDurableRecordStore& store, const am::RecordBatch& request) {
    if (store.append_batch(request) != Mutation::Committed) throw std::runtime_error("append");
    am::RecordReadLimits larger;
    const auto pin = store.capture_frontier();
    if (pin.status != Read::Found || !pin.frontier) throw std::runtime_error("pin");
    for (unsigned count : {64u, 65u}) {
        larger.max_items = count;
        auto receipt = store.lookup_commit(request.id, larger, &*pin.frontier);
        if (receipt.status == Read::Found && receipt.commit && receipt.commit->expected_heads.size() == 64)
            std::cout << ' ' << count << "=Found";
        else if (receipt.status == Read::BudgetExhausted && !receipt.commit)
            std::cout << ' ' << count << "=BudgetExhausted";
        else throw std::runtime_error("receipt");
    }
}
void scale(const std::string& directory) {
    mdbxc::Config cfg;
    cfg.pathname = directory + "/scale";
    cfg.no_subdir = true;
    cfg.relative_to_exe = false;
    cfg.page_size = 4096;
    cfg.max_dbs = 32;
    ex::MdbxDurableRecordOptions options;
    options.context = am::MdbxStorageContext::attach(mdbxc::Connection::create(cfg));
    options.table_prefix = "fixture";
    options.identity = {{"fixture", "localhost", "tests", "record-store", std::nullopt,
                         {std::uint64_t{1}}}, {21}};
    options.limits.scope = scope;
    options.max_guard_rows = 512;
    ex::MdbxDurableRecordStore store(options, ex::RecordProfileOpenMode::CreateOnly);
    am::RecordStreamHead head{stream, 1, {}};
    std::size_t prefix = 0, copies = 0;
    for (unsigned i = 1; i <= 256; ++i) {
        const am::ByteBuffer payload(i % 2 ? 730 : 1049, 0);
        const auto digest = am::digest_record_payload({"p", 1}, {payload.data(), payload.size()});
        am::RecordBatch request{{scope, "batch-" + std::to_string(i)}, {head}, {{{stream, i}, digest, payload, head.last_digest}}};
        const auto result = store.append_batch(request);
        if (result == Mutation::ResourceLimit) {
            std::cout << "first refusal at batch " << i << '\n';
            return;
        }
        if (result != Mutation::Committed) throw std::runtime_error("scale");
        copies += prefix;
        prefix += payload.size();
        head = {stream, i + 1, digest};
        if (i == 32 || i == 64 || i == 128 || i == 254) {
            am::RecordReadLimits limits;
            limits.max_work_items = 2 * i + 4;
            if (store.head(stream, limits).status != Read::Found) throw std::runtime_error("exact head work");
            --limits.max_work_items;
            if (store.head(stream, limits).status != Read::BudgetExhausted) throw std::runtime_error("short head work");
            std::cout << i << " records, payload bytes=" << prefix << ", modeled cumulative prefix copies="
                      << copies << ", head work items=" << limits.max_work_items + 1 << '\n';
        }
    }
}
int main(int argc, char** argv) {
    if (argc != 2) return 2;
    scale(argv[1]);
    unsigned id = 0;
    for (const std::string option : {"batch", "retained", "receipt"}) {
        for (const unsigned limit : {310u, 311u, 318u, 319u}) {
            mdbxc::Config cfg;
            cfg.pathname = std::string(argv[1]) + "/run" + std::to_string(++id);
            cfg.no_subdir = true;
            cfg.relative_to_exe = false;
            cfg.page_size = 4096;
            cfg.max_dbs = 32;
            ex::MdbxDurableRecordOptions options;
            options.context = am::MdbxStorageContext::attach(mdbxc::Connection::create(cfg));
            options.table_prefix = "fixture";
            options.identity = {{"fixture", "localhost", "tests", "record-store", std::nullopt,
                                 {std::uint64_t{1}}}, {}};
            options.identity.incarnation.back() = static_cast<std::uint8_t>(id);
            options.limits.scope = scope;
            if (option == "batch") options.limits.max_batch_bytes = limit;
            if (option == "retained") options.limits.max_retained_bytes = limit;
            auto reference = options.limits;
            reference.identity = options.identity;
            reference.identity->incarnation.front() = 1;
            am::InMemoryDurableRecordStore r1(reference);
            ex::MdbxDurableRecordStore r2(options, ex::RecordProfileOpenMode::CreateOnly);
            if (option == "receipt") {
                const auto request = proposal(64);
                std::cout << "receipt R1";
                compare_receipts(r1, request);
                std::cout << " R2";
                compare_receipts(r2, request);
                std::cout << '\n';
                break;
            }
            const auto request = proposal(1);
            std::cout << option << ' ' << limit << " R1=" << label(r1.append_batch(request))
                      << " R2=" << label(r2.append_batch(request)) << '\n';
        }
    }
}
