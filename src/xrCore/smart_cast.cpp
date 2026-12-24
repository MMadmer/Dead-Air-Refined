// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "Platform/System.h"
#include "smart_cast.h"

namespace smart_cast_detail
{
namespace
{
// Whether an address lies in the program itself.
bool inside(const uintptr_t address)
{
    static const auto program = Platform::program_image();
    return address - reinterpret_cast<uintptr_t>(program.data()) < program.size();
}

#ifdef _MSC_VER
// The run-time type information of the x64 compiler, as its rttidata.h has it: places are distances from the start of
// the program.
struct BaseClass
{
    s32 type;
    u32 containedBases;
    s32 place; // from the start of the complete object, or from the virtual base's when there is a base table
    s32 baseTable; // -1: the base is no virtual one
    s32 baseTableEntry;
    u32 attributes;
    s32 hierarchy;
};

struct Hierarchy
{
    u32 signature;
    u32 attributes;
    u32 count;
    s32 bases;
};

struct Locator
{
    u32 signature; // 1: x64
    u32 offset; // of the table's part in the complete object
    u32 displacement; // of the number that says how far a virtual base stands from there while the object is unfinished
    s32 type;
    s32 hierarchy;
    s32 self;
};
#endif
} // namespace

#ifdef _MSC_VER
u64 describe(const void* object, const void* answer, const std::type_info& to)
{
    const auto base = reinterpret_cast<uintptr_t>(&PROGRAM);
    const auto at = [&](int offset) { return base + u32(offset); };

    // The table is the program's own and stands first in the object: the compiler puts the class's locator before it.
    const auto table = *static_cast<const uintptr_t*>(object);
    if (!inside(table) || table % sizeof(uintptr_t))
        return 0;
    const auto* locator = reinterpret_cast<const Locator* const*>(table)[-1];
    if (!inside(reinterpret_cast<uintptr_t>(locator)) || locator->signature != 1 ||
        at(locator->self) != reinterpret_cast<uintptr_t>(locator))
        return 0;

    const u64 key = u64(table - base) << 32;
    if (!answer)
        return key | NOT_OF_TYPE;

    if (locator->displacement && locator->displacement != sizeof(s32))
        return 0;
    const bool displaced = locator->displacement != 0;
    if (displaced && static_cast<const s32*>(object)[-1])
        return 0;

    // A type that is a virtual base itself stands where the complete object puts it, and an unfinished object is laid
    // out as another one: only a plain place in the complete object is a property of the table.
    const auto complete = reinterpret_cast<uintptr_t>(object) - locator->offset;
    const auto* hierarchy = reinterpret_cast<const Hierarchy*>(at(locator->hierarchy));
    const auto* bases = reinterpret_cast<const s32*>(at(hierarchy->bases));
    for (u32 i = 0; i < hierarchy->count; ++i)
    {
        const auto* found = reinterpret_cast<const BaseClass*>(at(bases[i]));
        if (*reinterpret_cast<const std::type_info*>(at(found->type)) != to || found->baseTable != -1 ||
            complete + found->place != reinterpret_cast<uintptr_t>(answer))
            continue;
        const auto distance = static_cast<const char*>(answer) - static_cast<const char*>(object);
        return key | u32(s32(distance)) | (displaced ? FROM_VIRTUAL_BASE : 0);
    }
    return 0;
}
#else
// (The tables of the Itanium interface say where the virtual bases stand, and an object being built has tables of its own:
// every distance is a property of the table the object begins with.)
u64 describe(const void* object, const void* answer, const std::type_info&)
{
    const auto table = *static_cast<const uintptr_t*>(object);
    if (!inside(table))
        return 0;
    const u64 key = u64(table - reinterpret_cast<uintptr_t>(&PROGRAM)) << 32;
    return key | (answer ? u32(s32(static_cast<const char*>(answer) - static_cast<const char*>(object))) : NOT_OF_TYPE);
}
#endif
} // namespace smart_cast_detail
