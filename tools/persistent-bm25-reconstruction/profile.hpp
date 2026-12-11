#pragma once
#ifndef AGENT_MEMORY_HEADER_TOOLS_PERSISTENT_BM25_RECONSTRUCTION_PROFILE_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_TOOLS_PERSISTENT_BM25_RECONSTRUCTION_PROFILE_HPP_INCLUDED

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace agent_memory::persistent_bm25_research {

using Clock = std::chrono::steady_clock;
inline std::int64_t elapsed_ns(const Clock::time_point from) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - from).count();
}

enum class Stage : std::size_t {
    FetchCopy, Decode, ValidateDecodedState, Reconstruct, PostingPrefix, Bm25, Selection, Count
};

struct Profile final {
    std::array<std::int64_t, static_cast<std::size_t>(Stage::Count)> ns{};
    std::size_t value_bytes = 0;
};

inline thread_local Profile* active_profile = nullptr;

template<bool Enabled>
class ScopedStage final {
public:
    explicit ScopedStage(const Stage stage) : stage_(stage) {
        if constexpr(Enabled) {
            profile_ = active_profile;
            if(profile_) start_ = Clock::now();
        }
    }

    ~ScopedStage() {
        if constexpr(Enabled) {
            if(profile_) profile_->ns[static_cast<std::size_t>(stage_)] += elapsed_ns(start_);
        }
    }

    ScopedStage(const ScopedStage&) = delete;
    ScopedStage& operator=(const ScopedStage&) = delete;

private:
    Stage stage_;
    Profile* profile_ = nullptr;
    Clock::time_point start_{};
};

template<bool Enabled, typename Work>
auto timed(Stage stage, Work work) {
    const ScopedStage<Enabled> timer{stage};
    return work();
}

} // namespace agent_memory::persistent_bm25_research

#endif
