#pragma once
#ifndef AGENT_MEMORY_HEADER_TOOLS_SEARCH_SERVING_SCREEN_COUNTERS_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_TOOLS_SEARCH_SERVING_SCREEN_COUNTERS_HPP_INCLUDED

#include "screen.hpp"
#include <windows.h>
#include <psapi.h>
#include <pdh.h>
#include <pdhmsg.h>

namespace screen {
// OS physical-disk counters include all users of the selected disk. They
// are deliberately not labelled as process-attributed or per-file bytes.
struct Disk {
    PDH_HQUERY query{};
    PDH_HCOUNTER bytes{}, reads{};

    explicit Disk(const std::string& instance) {
        if (instance.empty()) return;
        const auto prefix = std::string("\\PhysicalDisk(")+instance+")\\";
        require(PdhOpenQueryA(nullptr,0,&query) == ERROR_SUCCESS, "disk query");
        auto add = [&](const char* suffix, PDH_HCOUNTER* value) {
            require(PdhAddEnglishCounterA(query,(prefix+suffix).c_str(),0,value) == ERROR_SUCCESS,
                    "disk counter");
        };
        add("Disk Read Bytes/sec",&bytes);
        add("Disk Reads/sec",&reads);
    }

    std::array<LONGLONG,2> sample() {
        if (!query) return {};
        require(PdhCollectQueryData(query) == ERROR_SUCCESS, "disk data");
        auto value = [](PDH_HCOUNTER c) {
            PDH_RAW_COUNTER counter{};
            require(PdhGetRawCounterValue(c,nullptr,&counter) == ERROR_SUCCESS &&
                    (counter.CStatus == PDH_CSTATUS_VALID_DATA || counter.CStatus == PDH_CSTATUS_NEW_DATA),
                    "disk unavailable");
            return counter.FirstValue;
        };
        return {value(bytes),value(reads)};
    }

    ~Disk() { if (query) PdhCloseQuery(query); }
};

struct Counters {
    PROCESS_MEMORY_COUNTERS_EX mem{};
    IO_COUNTERS io{};
    FILETIME user{}, kernel{};

    Counters() {
        auto handle = GetCurrentProcess();
        FILETIME created{}, exit{};
        require(GetProcessMemoryInfo(handle, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&mem),
                                     sizeof(mem)) && GetProcessIoCounters(handle, &io) &&
                GetThreadTimes(GetCurrentThread(), &created, &exit, &kernel, &user), "counters");
    }

    std::uint64_t time() const {
        auto ticks = [](FILETIME t) {
            return (std::uint64_t(t.dwHighDateTime)<<32) + t.dwLowDateTime;
        };
        return ticks(user)+ticks(kernel);
    }
    Json delta(const Counters& before) const {
        return {{"process_read",io.ReadTransferCount-before.io.ReadTransferCount},
                {"process_write",io.WriteTransferCount-before.io.WriteTransferCount},
                {"faults",mem.PageFaultCount-before.mem.PageFaultCount},
                {"private",mem.PrivateUsage}, {"working_set",mem.WorkingSetSize},
                {"peak_ws",mem.PeakWorkingSetSize}, {"thread_cpu_us",(time()-before.time())/10}};
    }
};
} // namespace screen
#endif
