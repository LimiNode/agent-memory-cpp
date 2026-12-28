#include <agent_memory/index/Thq4IntervalAdcInternal.hpp>

#include "../support/allocation_failure.hpp"

#include <utility>

namespace {

using Adc = agent_memory::detail::Thq4IntervalAdc;

void check(bool valid, const char* message) {
    if(!valid) throw std::runtime_error(message);
}

void expect(const Adc::Prepared& value, const Adc::Digest& id, const Adc::Digest& foreign, double cost) {
    const std::uint8_t code = 0;
    const agent_memory::ByteView row{&code, 1};
    check(!Adc::score_bound(value, foreign, row, 1, 1), "different profile accepted");
    check(Adc::score_bound(value, id, row, 1, 1) == std::vector<double>{cost}, "wrong profile or cost");
}

void test_copy_failure() {
    // Both models accept one zero byte, but it means different things.
    const Adc first({{0, 1, 2}});
    const Adc second({{2, 3, 4}, {2, 3, 4}});
    const auto a = first.profile_id({});
    const auto b = second.profile_id({});
    const auto replacement = second.prepare_bound({3, 4}, {});
    auto target = first.prepare_bound({2}, {});
    expect(target, a, b, 4);
    expect(replacement, b, a, 5);
    {
        ScopedGate gate(0);
        target = replacement;
    }
    const auto allocations = g_gate.calls;
    check(allocations > 0, "missing allocation control");
    expect(target, b, a, 5);
    for(std::size_t n = 1; n <= allocations; ++n) {
        auto prior = first.prepare_bound({2}, {});
        bool caught = false;
        try {
            ScopedGate gate(n);
            prior = replacement;
        } catch(const std::bad_alloc&) {
            caught = true;
        }
        check(caught && g_gate.has_failed && g_gate.calls == n, "did not propagate allocation failure");
        expect(prior, a, b, 4);
        expect(replacement, b, a, 5);
        prior = replacement;
        expect(prior, b, a, 5);
    }
    auto moved = std::move(target);
    expect(moved, b, a, 5);
}

} // namespace

int main() try {
    test_copy_failure();
    return EXIT_SUCCESS;
} catch(const std::exception& e) {
    std::fprintf(stderr, "THQ4 prepared copy failure: %s\n", e.what());
    return EXIT_FAILURE;
}
