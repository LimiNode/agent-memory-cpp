#pragma once
#ifndef AGENT_MEMORY_HEADER_TOOLS_SEARCH_SERVING_SCREEN_COMPACT_MAPPING_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_TOOLS_SEARCH_SERVING_SCREEN_COMPACT_MAPPING_HPP_INCLUDED

#include "blocks.hpp"

namespace screen::compact {
namespace {
// Obtain mapping statistics without retaining a borrowed row address in
// the application. The mapping base is only passed to the OS here.
Json pages(const Blocks& db) {
    Meter m;
    std::size_t valid=0,all=0;
    db.store.pinned(m,[&](const Pin* pin) {
        db.read(*pin,m,0,{0},[&](std::size_t,const Byte* src,Id,Id) {
            MEMORY_BASIC_INFORMATION meta;
            require(VirtualQuery(src,&meta,sizeof(meta)) && meta.Type==MEM_MAPPED,"wrong mapping");
            SYSTEM_INFO sys{};
            GetSystemInfo(&sys);
            auto first=reinterpret_cast<std::uintptr_t>(meta.AllocationBase);
            auto size=fs::file_size(db.file);
            all=(size+sys.dwPageSize-1)/sys.dwPageSize;
            std::vector<PSAPI_WORKING_SET_EX_INFORMATION> slots(4096);
            for(std::size_t pos=0; pos<all; pos+=slots.size()) {
                auto k=std::min(all-pos,slots.size());
                for(std::size_t i=0; i<k; ++i)
                    slots[i].VirtualAddress=reinterpret_cast<void*>(first+(pos+i)*sys.dwPageSize);
                require(QueryWorkingSetEx(GetCurrentProcess(),slots.data(),DWORD(k*sizeof(slots[0]))),
                        "mapping residency query");
                for(std::size_t i=0; i<k; ++i) valid+=slots[i].VirtualAttributes.Valid;
            }
        });
    });
    return {{"mapped_valid",valid},{"mapped_pages",all}};
}

void limit_ws(std::size_t limit) {
    if(!limit) return;
    SIZE_T low{},high{};
    DWORD flags{};
    auto h=GetCurrentProcess();
    require(limit>=(8u<<20) && SetProcessWorkingSetSizeEx(h,1<<20,limit,QUOTA_LIMITS_HARDWS_MAX_ENABLE)
            && GetProcessWorkingSetSizeEx(h,&low,&high,&flags) && high==limit &&
            (flags&QUOTA_LIMITS_HARDWS_MAX_ENABLE),"cannot limit working set");
}
} // namespace
} // namespace screen::compact
#endif
