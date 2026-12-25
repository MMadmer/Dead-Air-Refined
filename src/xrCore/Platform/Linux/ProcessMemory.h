// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/Platform/Memory.h"

namespace Platform
{
// Of a process by its folder in /proc: zeros of one that has ended.
AddressSpace address_space_of(pcstr process);
MemoryUse memory_use_of(pcstr process);

// One stretch of the memory of a process, as /proc/<id>/maps tells it.
struct MappedRange
{
    size_t from{}, to{};
    bool readable{}, writable{}, executable{};
    size_t offset{};    // in the file
    unsigned long node{}; // of the file, 0: none is behind it
    pcstr name{};       // of the file, until the next range is read
};
void visit_ranges(pcstr process, void (*visit)(const MappedRange& range, void* context), void* context);
template <typename Visit>
void visit_ranges(const pcstr process, Visit&& visit)
{
    visit_ranges(process, [](const MappedRange& range, void* context) { (*static_cast<Visit*>(context))(range); }, &visit);
}
} // namespace Platform
