#pragma once
#ifndef AGENT_MEMORY_HEADER_TOOLS_FLAT_V2_WRITE_PHASES_PROFILE_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_TOOLS_FLAT_V2_WRITE_PHASES_PROFILE_HPP_INCLUDED

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>

namespace agent_memory::flat_write_research {

using Clock = std::chrono::steady_clock;
inline std::int64_t elapsed_ns(const Clock::time_point from) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - from).count();
}

enum Stage : std::size_t {
    WriterOpen, FetchCopy, Decode, OldValidate, InputValidate, Replay,
    Apply, ExportDictionary, NewValidate, Serialize, Put, Commit, StageCount
};

struct Sample {
    std::array<std::int64_t, StageCount> ns{};
    std::array<std::size_t, StageCount> calls{};
    std::size_t bytes_in = 0;
    std::size_t bytes_out = 0;
    std::size_t units = 0;
    std::size_t dictionary = 0;
    std::function<void()> on_writer_open;
};

inline thread_local Sample* active = nullptr;

struct Timer final {
    explicit Timer(Stage measured) : stage(measured), sample(active) {
        if(sample) {
            started = Clock::now();
            if(stage == WriterOpen && sample->on_writer_open) sample->on_writer_open();
        }
    }

    ~Timer() {
        if(sample) {
            sample->ns[stage] += elapsed_ns(started);
            ++sample->calls[stage];
        }
    }

    const Stage stage;
    Sample* const sample;
    Clock::time_point started;
};

template<Stage Phase, typename Work>
auto timed(Work work) {
    const Timer timer{Phase};
    return work();
}

} // namespace agent_memory::flat_write_research

#endif
