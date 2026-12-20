#pragma once
#ifndef AGENT_MEMORY_HEADER_TOOLS_SEARCH_SERVING_SCREEN_GATHER_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_TOOLS_SEARCH_SERVING_SCREEN_GATHER_HPP_INCLUDED

#include "screen.hpp"
#include <windows.h>
#include <intrin.h>

namespace screen {
// Gather visits a set of dense fixture IDs in key order. Only use the
// bitmap if it fits within the byte size of a second ID list. Keep the
// original route order intact for the independent prefix check.
inline void gather_order(const std::vector<Id>& source, std::vector<Id>& sorted,
                         std::vector<std::uint64_t>& bits, Id n) {
    const auto words = n/64u + (n%64u != 0);
    if (words*2 > source.size()) {
        sorted = source;
        std::sort(sorted.begin(), sorted.end());
        return;
    }
    bits.assign(words, 0);
    for (Id i : source) {
        require(i < n, "foreign gather ID");
        bits[i/64] |= std::uint64_t{1} << (i%64);
    }
    sorted.clear();
    sorted.reserve(source.size());
    for (Id i = 0; i < words; ++i) {
        for (auto v = bits[i]; v; v &= v-1) {
            DWORD pos;
            BitScanForward64(&pos, v);
            sorted.push_back(i*64+pos);
        }
    }
    require(sorted.size() == source.size(), "duplicate gather ID");
}
} // namespace screen
#endif
