// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "ProcessMemory.h"

#include <malloc.h>
#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstring>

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

bool make_code(void* pages, const size_t bytes)
{
    const Pages code(pages, bytes);
    return mprotect(code.first, code.bytes, PROT_READ | PROT_EXEC) == 0;
}

void release_pages(void* pages, const size_t bytes)
{
    if (pages)
        munmap(pages, bytes);
}

void visit_ranges(const pcstr process, void (*const visit)(const MappedRange&, void*), void* const context)
{
    char path[64];
    std::snprintf(path, sizeof(path), "%s/maps", process);
    std::FILE* const map = std::fopen(path, "r");
    if (!map)
        return;
    char line[PATH_MAX + 128];
    while (std::fgets(line, sizeof(line), map))
    {
        MappedRange range;
        char rights[5];
        int name = 0;
        if (std::sscanf(line, "%zx-%zx %4s %zx %*x:%*x %lu %n", &range.from, &range.to, rights, &range.offset, &range.node, &name) != 5)
            continue;
        range.readable = rights[0] == 'r';
        range.writable = rights[1] == 'w';
        range.executable = rights[2] == 'x';
        line[std::strcspn(line, "\n")] = 0;
        range.name = line + name;
        visit(range, context);
    }
    std::fclose(map);
}

AddressSpace address_space_of(const pcstr process)
{
    AddressSpace result;
    constexpr size_t end_of_space = size_t{1} << 47;
    size_t last = 0;
    const auto unused = [&](const size_t until) {
        const size_t hole = until > last ? until - last : 0;
        result.free += hole;
        result.largest_free = std::max(result.largest_free, hole);
    };
    visit_ranges(process, [&](const MappedRange& range) {
        if (range.from >= end_of_space)
            return;
        unused(range.from);
        last = range.to;
        const size_t size = range.to - range.from;
        (range.readable || range.writable || range.executable ? result.committed : result.reserved) += size;
        if (range.node)
            result.mapped += size;
    });
    if (last)
        unused(end_of_space);
    return result;
}

MemoryUse memory_use_of(const pcstr process)
{
    MemoryUse result;
    char path[64];
    std::snprintf(path, sizeof(path), "%s/statm", process);
    if (std::FILE* const file = std::fopen(path, "r"))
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

AddressSpace address_space() { return address_space_of("/proc/self"); }
MemoryUse memory_use() { return memory_use_of("/proc/self"); }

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
