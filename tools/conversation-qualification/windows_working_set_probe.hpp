#pragma once
#ifndef AGENT_MEMORY_HEADER_TOOLS_CONVERSATION_QUALIFICATION_WINDOWS_WORKING_SET_PROBE_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_TOOLS_CONVERSATION_QUALIFICATION_WINDOWS_WORKING_SET_PROBE_HPP_INCLUDED

// Qualification-only Windows resident-page accounting. No storage or backend API.
#if defined(_WIN32)
#include <windows.h>
#include <psapi.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace agent_memory::qualification {

struct WorkingSetSnapshot final {
    std::uint64_t resident_bytes = 0, database_resident_bytes = 0;
    std::uint64_t private_committed_bytes = 0, private_peak_committed_bytes = 0;
    std::uint64_t process_peak_resident_bytes = 0, duration_nanoseconds = 0;
    [[nodiscard]] std::uint64_t non_database_bytes() const noexcept {
        return resident_bytes - database_resident_bytes;
    }
};

class WorkingSetProbe final {
public:
    explicit WorkingSetProbe(const std::string& database_path)
        : m_storage(1 + kMaxResidentPages), m_residency(4096) {
        SYSTEM_INFO system{};
        GetSystemInfo(&system);
        m_page_bytes = system.dwPageSize;
        const auto path = std::filesystem::absolute(database_path).wstring();
        const auto file = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if(file == INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot identify database file for resident accounting");
        std::vector<wchar_t> filename(32768);
        const auto length = GetFinalPathNameByHandleW(file, filename.data(), static_cast<DWORD>(filename.size()),
            FILE_NAME_NORMALIZED | VOLUME_NAME_NT);
        CloseHandle(file);
        if(!length || length >= filename.size()) throw std::runtime_error("Cannot resolve database NT filename");
        const std::wstring database_name(filename.data(), length);
        auto address = reinterpret_cast<std::uintptr_t>(system.lpMinimumApplicationAddress);
        const auto maximum = reinterpret_cast<std::uintptr_t>(system.lpMaximumApplicationAddress);
        while(address <= maximum) {
            MEMORY_BASIC_INFORMATION region{};
            if(VirtualQuery(reinterpret_cast<void*>(address), &region, sizeof(region)) != sizeof(region)) break;
            const auto begin = reinterpret_cast<std::uintptr_t>(region.BaseAddress);
            const auto end = begin + region.RegionSize;
            if(end <= address) throw std::runtime_error("Invalid virtual-memory region extent");
            if(region.State == MEM_COMMIT && region.Type == MEM_MAPPED) {
                const auto mapped_length = GetMappedFileNameW(GetCurrentProcess(), region.BaseAddress,
                    filename.data(), static_cast<DWORD>(filename.size()));
                if(mapped_length < filename.size()) filename[mapped_length] = L'\0';
                if(mapped_length && mapped_length < filename.size() &&
                    _wcsicmp(database_name.c_str(), filename.data()) == 0) {
                    m_database_regions.push_back({begin, end});
                    m_database_mapping_bytes += region.RegionSize;
                }
            }
            address = end;
        }
        if(m_database_regions.empty()) throw std::runtime_error("No exact database mapped-file region found");
    }

    [[nodiscard]] WorkingSetSnapshot sample() {
        const auto start = std::chrono::steady_clock::now();
        auto* info = reinterpret_cast<PSAPI_WORKING_SET_INFORMATION*>(m_storage.data());
        // A fixed, pre-touched 1 MiB buffer covers up to 512 MiB resident on
        // 4 KiB-page Windows. Overflow refuses evidence instead of reallocating.
        if(!QueryWorkingSet(GetCurrentProcess(), info,
            static_cast<DWORD>(m_storage.size() * sizeof(m_storage.front()))))
            throw std::runtime_error("QueryWorkingSet failed or exceeded the fixed resident-page buffer");
        if(info->NumberOfEntries > kMaxResidentPages) throw std::runtime_error("Resident-page buffer overflow");
        WorkingSetSnapshot result;
        result.resident_bytes = info->NumberOfEntries * m_page_bytes;
        for(std::size_t i = 0; i < info->NumberOfEntries; ++i) {
            const auto address = static_cast<std::uintptr_t>(info->WorkingSetInfo[i].VirtualPage) * m_page_bytes;
            for(const auto& region : m_database_regions) {
                if(address >= region.first && address < region.second) {
                    result.database_resident_bytes += m_page_bytes;
                    break;
                }
            }
        }
        PROCESS_MEMORY_COUNTERS_EX counters{};
        if(!GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
            sizeof(counters))) throw std::runtime_error("Private-commit/working-set counters unavailable");
        result.private_committed_bytes = counters.PrivateUsage;
        result.private_peak_committed_bytes = counters.PeakPagefileUsage;
        result.process_peak_resident_bytes = counters.PeakWorkingSetSize;
        result.duration_nanoseconds = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now() - start).count());
        return result;
    }

    // Independent point-in-time cross-check: count ONLY valid pages in the
    // database mapping, never its virtual extent or the physical file length.
    [[nodiscard]] std::uint64_t database_resident_bytes_ex() {
        std::uint64_t result = 0;
        for(const auto& region : m_database_regions) {
            auto address = region.first;
            while(address < region.second) {
                std::size_t count = 0;
                while(count < m_residency.size() && address < region.second) {
                    m_residency[count] = {};
                    m_residency[count++].VirtualAddress = reinterpret_cast<void*>(address);
                    address += m_page_bytes;
                }
                if(!QueryWorkingSetEx(GetCurrentProcess(), m_residency.data(),
                    static_cast<DWORD>(count * sizeof(m_residency.front()))))
                    throw std::runtime_error("QueryWorkingSetEx database residency cross-check failed");
                for(std::size_t i = 0; i < count; ++i)
                    if(m_residency[i].VirtualAttributes.Valid) result += m_page_bytes;
            }
        }
        return result;
    }
    [[nodiscard]] std::uint64_t database_mapping_bytes() const noexcept { return m_database_mapping_bytes; }
    [[nodiscard]] std::uint64_t probe_buffer_bytes() const noexcept {
        return m_storage.size() * sizeof(m_storage.front()) + m_residency.size() * sizeof(m_residency.front());
    }
private:
    static constexpr std::size_t kMaxResidentPages = 131072;
    std::uint64_t m_page_bytes = 0, m_database_mapping_bytes = 0;
    std::vector<ULONG_PTR> m_storage;
    std::vector<PSAPI_WORKING_SET_EX_INFORMATION> m_residency;
    std::vector<std::pair<std::uintptr_t, std::uintptr_t>> m_database_regions;
};

struct WorkingSetPhase final {
    std::uint64_t samples = 0, peak_non_database_bytes = 0;
    std::uint64_t resident_at_non_database_peak = 0, database_at_non_database_peak = 0;
    std::uint64_t checkpoint_database_resident_bytes = 0;
    std::uint64_t peak_private_committed_bytes = 0, process_peak_private_committed_bytes = 0;
    std::uint64_t process_peak_resident_bytes = 0, max_sample_nanoseconds = 0, max_sample_gap_nanoseconds = 0;
};

// Memory qualification is separate from latency evidence: this sampler adds
// CPU work and its preallocated buffers/stack are present in the measured base.
// Observed peaks are sampled, not a proof that a shorter unsampled peak is absent.
class WorkingSetMonitor final {
public:
    explicit WorkingSetMonitor(const std::string& database_path) : m_probe(database_path), m_thread([this] {
        m_ready.store(true, std::memory_order_release);
        try {
            while(!m_done.load(std::memory_order_acquire)) {
                {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    if(m_phase) record();
                }
                std::this_thread::yield();
            }
        } catch(...) { m_failed.store(true, std::memory_order_release); }
    }) {
        while(!m_ready.load(std::memory_order_acquire)) std::this_thread::yield();
        try {
            m_baseline = m_probe.sample();
            m_baseline_database_ex = m_probe.database_resident_bytes_ex();
        } catch(...) {
            m_done.store(true, std::memory_order_release);
            m_thread.join();
            throw;
        }
    }
    ~WorkingSetMonitor() {
        m_done.store(true, std::memory_order_release);
        m_thread.join();
    }
    void begin(unsigned phase) {
        std::lock_guard<std::mutex> lock(m_mutex);
        if(phase < 1 || phase > 2 || m_phase) throw std::runtime_error("Invalid memory qualification phase");
        if(m_failed.load(std::memory_order_acquire)) throw std::runtime_error("Resident-page sampler failed");
        m_last_sample = std::chrono::steady_clock::now();
        m_phase = phase;
        record();
    }
    [[nodiscard]] std::uint64_t end() {
        std::lock_guard<std::mutex> lock(m_mutex);
        if(!m_phase || m_failed.load(std::memory_order_acquire)) throw std::runtime_error("Resident-page sampler failed");
        record();
        m_phase = 0;
        return m_probe.database_resident_bytes_ex();
    }
    [[nodiscard]] const WorkingSetSnapshot& baseline() const noexcept { return m_baseline; }
    [[nodiscard]] const WorkingSetPhase& phase(unsigned phase) const { return m_phases[phase - 1]; }
    [[nodiscard]] std::uint64_t baseline_database_ex() const noexcept { return m_baseline_database_ex; }
    [[nodiscard]] std::uint64_t database_mapping_bytes() const noexcept { return m_probe.database_mapping_bytes(); }
    [[nodiscard]] std::uint64_t probe_buffer_bytes() const noexcept { return m_probe.probe_buffer_bytes(); }
private:
    void record() {
        const auto now = std::chrono::steady_clock::now();
        const auto snapshot = m_probe.sample();
        auto& result = m_phases[m_phase - 1];
        ++result.samples;
        result.checkpoint_database_resident_bytes = snapshot.database_resident_bytes;
        if(snapshot.non_database_bytes() > result.peak_non_database_bytes) {
            result.peak_non_database_bytes = snapshot.non_database_bytes();
            result.resident_at_non_database_peak = snapshot.resident_bytes;
            result.database_at_non_database_peak = snapshot.database_resident_bytes;
        }
        result.peak_private_committed_bytes = std::max(result.peak_private_committed_bytes, snapshot.private_committed_bytes);
        result.process_peak_private_committed_bytes = std::max(result.process_peak_private_committed_bytes,
            snapshot.private_peak_committed_bytes);
        result.process_peak_resident_bytes = std::max(result.process_peak_resident_bytes, snapshot.process_peak_resident_bytes);
        result.max_sample_nanoseconds = std::max(result.max_sample_nanoseconds, snapshot.duration_nanoseconds);
        result.max_sample_gap_nanoseconds = std::max(result.max_sample_gap_nanoseconds,
            static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(now - m_last_sample).count()));
        m_last_sample = now;
    }
    WorkingSetProbe m_probe;
    WorkingSetSnapshot m_baseline;
    std::uint64_t m_baseline_database_ex = 0;
    WorkingSetPhase m_phases[2];
    std::mutex m_mutex;
    std::atomic<bool> m_ready{false}, m_done{false}, m_failed{false};
    unsigned m_phase = 0;
    std::chrono::steady_clock::time_point m_last_sample;
    std::thread m_thread;
};

} // namespace agent_memory::qualification
#endif
#endif
