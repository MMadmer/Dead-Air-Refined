// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/Memory.h"

#include "ProcessMemory.h"

#include <psapi.h>

#include <algorithm>

namespace Platform
{
void* reserve_pages(const size_t bytes) { return VirtualAlloc(nullptr, bytes, MEM_RESERVE, PAGE_NOACCESS); }
bool commit_pages(void* at, const size_t bytes) { return !bytes || VirtualAlloc(at, bytes, MEM_COMMIT, PAGE_READWRITE); }

void decommit_pages(void* at, const size_t bytes)
{
#pragma warning(suppress : 6250) // the addresses stay reserved
    VirtualFree(at, bytes, MEM_DECOMMIT);
}

bool make_code(void* pages, const size_t bytes)
{
    DWORD before;
    return VirtualProtect(pages, bytes, PAGE_EXECUTE_READ, &before) && FlushInstructionCache(GetCurrentProcess(), pages, bytes);
}

void release_pages(void* pages, size_t /*bytes*/)
{
    if (pages)
        VirtualFree(pages, 0, MEM_RELEASE);
}

AddressSpace address_space_of(const HANDLE process)
{
    AddressSpace result;
    MEMORY_BASIC_INFORMATION region{};
    for (const u8* at = nullptr; VirtualQueryEx(process, at, &region, sizeof(region));)
    {
        switch (region.State)
        {
        case MEM_FREE:
            result.free += region.RegionSize;
            result.largest_free = std::max(result.largest_free, region.RegionSize);
            break;
        case MEM_RESERVE: result.reserved += region.RegionSize; break;
        case MEM_COMMIT:
            result.committed += region.RegionSize;
            if (region.Type == MEM_MAPPED)
                result.mapped += region.RegionSize;
            break;
        }
        const u8* const next = static_cast<const u8*>(region.BaseAddress) + region.RegionSize;
        if (next <= at)
            break;
        at = next;
    }
    return result;
}

MemoryUse memory_use_of(const HANDLE process)
{
    PROCESS_MEMORY_COUNTERS_EX counters{sizeof(counters)};
    if (!GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters)))
        return {};
    return {counters.PrivateUsage, counters.WorkingSetSize};
}

AddressSpace address_space() { return address_space_of(GetCurrentProcess()); }
MemoryUse memory_use() { return memory_use_of(GetCurrentProcess()); }

size_t available_memory()
{
    MEMORYSTATUSEX status{sizeof(status)};
    return GlobalMemoryStatusEx(&status) ? size_t(status.ullAvailPhys) : 0;
}

void trim_memory() { SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1)); }
} // namespace Platform
