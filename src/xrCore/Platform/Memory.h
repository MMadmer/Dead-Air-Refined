// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xr_types.h"

#include <cstddef>

// The pages of the process.
namespace Platform
{
// Addresses with nothing behind them. Null when the system has none left.
[[nodiscard]] void* reserve_pages(size_t bytes);
// Puts zeroed memory behind a part of them. What is there already stays.
[[nodiscard]] bool commit_pages(void* at, size_t bytes);
// Takes the memory back; the addresses stay reserved.
void decommit_pages(void* at, size_t bytes);
// Closes committed pages to writing and lets the processor run what stands in them.
[[nodiscard]] bool make_code(void* pages, size_t bytes);
// Gives everything back that one reserve_pages answered, of the same size.
void release_pages(void* pages, size_t bytes);

struct AddressSpace
{
    size_t free{};
    size_t largest_free{};
    size_t reserved{};
    size_t committed{};
    size_t mapped{}; // of the committed, what files are behind
};
// Walks every region of the process: for a log, not for a frame.
[[nodiscard]] AddressSpace address_space();

struct MemoryUse
{
    size_t own{};      // what no other process shares
    size_t resident{}; // what is in the physical memory now
};
[[nodiscard]] MemoryUse memory_use();

// Of the physical memory: what may be taken without putting anything out on the disk. 0 when the system does not say.
[[nodiscard]] size_t available_memory();

// Lets go of the physical memory of what the process has not touched lately.
void trim_memory();
} // namespace Platform
