// Measures individual C++ allocation requests in an isolated single-thread test.
#include <agent_memory/infrastructure/mdbx/MdbxStorageIdentityMapping.hpp>
#include <mdbx_containers/common.hpp>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <new>
#include <stdexcept>
#include <utility>

namespace {
thread_local bool recording = false;
thread_local std::size_t largest = 0;
}
void* operator new(std::size_t n) {
    if (recording && largest < n) largest = n;
    if (auto* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

int main(int argc, char** argv) {
    using namespace agent_memory;
    if (argc != 2) throw std::invalid_argument("supply a new directory");
    auto root = std::filesystem::absolute(argv[1]);
    if (!std::filesystem::create_directory(root)) throw std::runtime_error("expected new directory");
    for (const auto count : {64, 1024, 8192}) {
        MdbxStorageIdentityMappingOptions opts;
        opts.context = MdbxStorageContext::open((root / std::to_string(count)).string());
        MdbxStorageIdentityMapping m(opts);
        const DocumentId target("D0");
        {
            auto t = opts.context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
            for (int i = 0; i < count; ++i)
                (void)m.ensure_document_in_transaction(DocumentId("D" + std::to_string(i)), t);
            t.commit();
        }
        largest = 0;
        recording = true;
        const auto ok = m.retire_document(target);
        recording = false;
        if (!ok) throw std::runtime_error("retirement failed");
        std::cout << "documents=" << count << " matching_blocks=0 largest_new=" << largest
                  << " row_size=" << sizeof(std::pair<std::string, std::string>) << '\n';
    }
}
