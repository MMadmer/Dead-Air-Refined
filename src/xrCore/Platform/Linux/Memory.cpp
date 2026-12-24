// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/Memory.h"

#include <malloc.h>
#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>

namespace Platform
{
void* reserve_pages(const size_t bytes)
{
    void* const pages = mmap(nullptr, bytes, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    return pages == MAP_FAILED ? nullptr : pages;
}

namespace
{
// The pages a range touches.
struct Pages
{
    void* first;
    size_t bytes;
    Pages(void* at, const size_t size)
    {
        const auto page = static_cast<uintptr_t>(sysconf(_SC_PAGESIZE));
        const auto begin = reinterpret_cast<uintptr_t>(at) & ~(page - 1);
        first = reinterpret_cast<void*>(begin);
        bytes = ((reinterpret_cast<uintptr_t>(at) + size + page - 1) & ~(page - 1)) - begin;
    }
};
} // namespace

bool commit_pages(void* at, const size_t bytes)
{
    const Pages pages(at, bytes);
    return !bytes || mprotect(pages.first, pages.bytes, PROT_READ | PROT_WRITE) == 0;
}

void decommit_pages(void* at, const size_t bytes)
{
    const Pages pages(at, bytes);
    madvise(pages.first, pages.bytes, MADV_DONTNEED);
    mprotect(pages.first, pages.bytes, PROT_NONE);
}

void release_pages(void* pages, const size_t bytes)
{
    if (pages)
        munmap(pages, bytes);
}

AddressSpace address_space()
{
    AddressSpace result;
    std::FILE* const map = std::fopen("/proc/self/maps", "r");
    if (!map)
        return result;
    constexpr size_t end_of_space = size_t{1} << 47;
    size_t last = 0;
    const auto unused = [&](const size_t until) {
        const size_t hole = until > last ? until - last : 0;
        result.free += hole;
        result.largest_free = std::max(result.largest_free, hole);
    };
    char line[1024];
    while (std::fgets(line, sizeof(line), map))
    {
        size_t from, to;
        char rights[5];
        unsigned long node;
        if (std::sscanf(line, "%zx-%zx %4s %*x %*x:%*x %lu", &from, &to, rights, &node) != 4 || from >= end_of_space)
            continue;
        unused(from);
        last = to;
        (rights[0] == '-' && rights[1] == '-' && rights[2] == '-' ? result.reserved : result.committed) += to - from;
        if (node)
            result.mapped += to - from;
    }
    unused(end_of_space);
    std::fclose(map);
    return result;
}

MemoryUse memory_use()
{
    MemoryUse result;
    if (std::FILE* const file = std::fopen("/proc/self/statm", "r"))
    {
        size_t resident, shared;
        if (std::fscanf(file, "%*u %zu %zu", &resident, &shared) == 2)
        {
            const auto page = static_cast<size_t>(sysconf(_SC_PAGESIZE));
            result = {(resident - std::min(resident, shared)) * page, resident * page};
        }
        std::fclose(file);
    }
    return result;
}

size_t available_memory()
{
    std::FILE* const file = std::fopen("/proc/meminfo", "r");
    if (!file)
        return 0;
    size_t kilobytes = 0;
    char line[256];
    while (std::fgets(line, sizeof(line), file) && std::sscanf(line, "MemAvailable: %zu", &kilobytes) != 1)
        ;
    std::fclose(file);
    return kilobytes * 1024;
}

// The system takes what lies unused by itself; what the C library keeps is all there is to give.
void trim_memory() { malloc_trim(0); }
} // namespace Platform
