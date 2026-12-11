#include <agent_memory/index/Thq4IntervalAdcInternal.hpp>

#include <iostream>
#include <vector>

int main() {
    using Adc = agent_memory::detail::Thq4IntervalAdc;
    const Adc adc(std::vector<Adc::Thresholds>(5, {-1, 0, 1}));
    // Independent wire input. Ordinals are 0, 1, 2, 3, 2.
    const agent_memory::ByteBuffer codes{0xe4, 0x02};
    const auto costs = adc.prepare({1, 0, 3, 0, -1});
    const auto scores = Adc::score(costs, {codes.data(), codes.size()}, 1, 2);
    if(!scores || scores->size() != 1) return 2;
    std::cout << "mixed=" << scores->front() << " expected=10\n";
    // Squared distances are 4, 0, 4, 1, 1.
    return scores->front() == 10 ? 0 : 1;
}
