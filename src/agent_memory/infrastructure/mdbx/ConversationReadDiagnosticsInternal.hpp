#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_CONVERSATION_READ_DIAGNOSTICS_INTERNAL_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_CONVERSATION_READ_DIAGNOSTICS_INTERNAL_HPP_INCLUDED

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>

namespace agent_memory::detail::conversation_durable {

// Private qualification only. Reservations are not measured heap/RSS. Nested
// scopes partition exclusive time; diagnostic runs are not serving-gate runs.
enum class CurrentReadPhase {
    Setup, RowLookup, RowValidation, FrameDecode, Fold, CachePromotion, Output,
    CursorLifetime, CursorSeek, RevisionGet, GenerationLookup, Digest,
    PhysicalFraming, RevisionFraming, FrameCopy, GenerationValidation, Count
};
struct CurrentReadWork final {
    std::uint64_t physical_rows = 0;
    std::uint64_t raw_bytes = 0;
    std::uint64_t frame_decodes = 0;
    std::uint64_t decoded_bytes = 0;
    std::uint64_t peak_live_bytes = 0;
    std::uint64_t transaction_nanoseconds = 0;
    std::uint64_t cached_live_bytes = 0;
    std::array<std::uint64_t, static_cast<std::size_t>(CurrentReadPhase::Count)> phase_nanoseconds{};
    std::uint64_t phase_clock_reads = 0;
    std::uint64_t digest_calls = 0;
    std::uint64_t cursor_set_range = 0, cursor_prev = 0, cursor_last = 0;
    std::uint64_t discarded_seek_results = 0;
    // Logical integrity-bound preimage bytes, including prehashed prefixes.
    // Not a count of actual bytes re-fed to SHA or compressed blocks.
    std::uint64_t digest_bytes = 0;
    bool cache_hit = false;
};

class CurrentPhaseProfile final {
public:
    CurrentPhaseProfile(CurrentReadWork& report, bool enabled) noexcept : m_report(report), m_enabled(enabled) {
        if(m_enabled) m_start = now();
    }
    ~CurrentPhaseProfile() { if(m_enabled) enter(m_phase); }
    CurrentReadPhase enter(CurrentReadPhase phase) noexcept {
        const auto previous = m_phase;
        if(m_enabled) {
            const auto end = now();
            m_report.phase_nanoseconds[static_cast<std::size_t>(previous)] += static_cast<std::uint64_t>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(end - m_start).count());
            m_start = end;
        }
        m_phase = phase;
        return previous;
    }
    void digest(std::uint64_t bytes) noexcept {
        ++m_report.digest_calls;
        m_report.digest_bytes += bytes;
    }
private:
    std::chrono::steady_clock::time_point now() noexcept {
        ++m_report.phase_clock_reads;
        return std::chrono::steady_clock::now();
    }
    CurrentReadWork& m_report;
    bool m_enabled;
    CurrentReadPhase m_phase = CurrentReadPhase::Setup;
    std::chrono::steady_clock::time_point m_start{};
};
struct CurrentPhaseScope final {
    CurrentPhaseProfile* profile;
    CurrentReadPhase previous;
    CurrentPhaseScope(CurrentPhaseProfile* input, CurrentReadPhase phase) noexcept : profile(input),
        previous(input ? input->enter(phase) : phase) {}
    ~CurrentPhaseScope() { if(profile) profile->enter(previous); }
};

} // namespace agent_memory::detail::conversation_durable
#endif
