// Standalone research target only. Never link these counters to the library.
#include <agent_memory/infrastructure/mdbx/MdbxPersistentLexicalCandidateAdapter.hpp>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <new>
#include <stdexcept>
#include <vector>

namespace {
struct Cost {
    std::size_t calls = 0, bytes = 0, largest = 0;
};
thread_local Cost* active = nullptr;
thread_local Cost methods[4];

void* allocate(std::size_t n) {
    auto* p = std::malloc(n ? n : 1);
    if(!p) throw std::bad_alloc();
    if(active) {
        ++active->calls;
        active->bytes += n;
        active->largest = std::max(n, active->largest);
    }
    return p;
}
} // namespace

void* operator new(std::size_t n) { return allocate(n); }
void* operator new[](std::size_t n) { return allocate(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace selected_cost {

void begin(std::size_t method) {
    methods[method] = {};
    active = &methods[method];
}

void finish() { active = nullptr; }

void report(const std::vector<agent_memory::PersistentLexicalCandidate>& hits, std::size_t q) {
    using Clock = std::chrono::steady_clock;
    // Simulate post-verification eligibility. Remove the leader and each
    // seventh hit; reconstruct numeric input order. No CAS speedup implied.
    std::vector<std::size_t> admitted;
    for(std::size_t i = 0; i < hits.size(); ++i)
        if(i % 7) admitted.push_back(i);
    const auto oracle = admitted;
    const auto before = [&](std::size_t a, std::size_t b) {
        const auto& x = hits[a].identity;
        const auto& y = hits[b].identity;
        return x.score == y.score ? x.knowledge_unit_id < y.knowledge_unit_id : x.score > y.score;
    };
    std::sort(admitted.begin(), admitted.end(), [&](std::size_t a, std::size_t b) {
        return hits[a].identity.knowledge_unit_id < hits[b].identity.knowledge_unit_id;
    });
    std::cout << q << ' ' << hits.size() << ' ' << admitted.size();
    for(const auto& cost : methods)
        std::cout << ' ' << cost.calls << ' ' << cost.bytes << ' ' << cost.largest;
    for(std::size_t k : {1U, 10U, 100U}) {
        const auto n = std::min(k, admitted.size());
        double us[2]{};
        for(unsigned pass = 0; pass < 6; ++pass) {
            const bool partial = (q + pass) % 2;
            auto list = admitted;
            const auto start = Clock::now();
            if(partial) std::partial_sort(list.begin(), list.begin() + n, list.end(), before);
            else std::sort(list.begin(), list.end(), before);
            us[partial] += std::chrono::duration<double, std::micro>(Clock::now()-start).count();
            if(!std::equal(oracle.begin(), oracle.begin()+n, list.begin()))
                throw std::runtime_error("late top-K mismatch");
        }
        std::cout << ' ' << us[0]/3 << ' ' << us[1]/3;
    }
    std::cout << '\n';
}

} // namespace selected_cost
