// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Common/Compiler.inl"
#include "xr_types.h"

#include <atomic>
#include <concepts>
#include <type_traits>
#include <typeinfo>

// smart_cast is dynamic_cast with a memory. The walk over the class hierarchy happens once for a pair of types and the
// dynamic class of the object; from then on the answer is the distance it found, kept under the address of the object's
// virtual table.
#ifdef _MSC_VER
extern "C" const char __ImageBase;
#else
extern "C" const char __executable_start;
#endif

namespace smart_cast_detail
{
// The start of the program, which its virtual tables are a part of.
#ifdef _MSC_VER
inline constexpr const char& PROGRAM = __ImageBase;
#else
inline constexpr const char& PROGRAM = __executable_start;
#endif

constexpr u32 SLOTS = 32;
// The answer of an object that is not of the type asked for.
constexpr u32 NOT_OF_TYPE = 0x80000000;
// Set in a distance measured from a virtual base: while the object is being built or destroyed that base stands
// elsewhere, by the number the compiler keeps right before it.
constexpr u32 FROM_VIRTUAL_BASE = 1;

// Table (32 bits, from the start of the program) and distance.
template <typename To, typename From>
inline std::atomic<u64> memory[SLOTS];

// What to keep of dynamic_cast's answer for the object; 0 where the distance is no property of the virtual table.
u64 describe(const void* object, const void* answer, const std::type_info& to);

template <typename To, typename From>
NO_INLINE To* walk(From* object, std::atomic<u64>& slot)
{
    To* const answer = dynamic_cast<To*>(object);
    if (const u64 entry = describe(object, answer, typeid(To)))
        slot.store(entry, std::memory_order_relaxed);
    return answer;
}

template <typename To, typename From>
FORCE_INLINE To* cast(From* object)
{
    if constexpr (std::convertible_to<From*, To*>)
        return object;
    else if constexpr (std::is_void_v<To>)
        return dynamic_cast<To*>(object);
    else
    {
        if (!object)
            return nullptr;

        const u32 table = u32(*reinterpret_cast<const uintptr_t*>(object) - reinterpret_cast<uintptr_t>(&PROGRAM));
        auto& slot = memory<std::remove_const_t<To>, std::remove_const_t<From>>[(table >> 3 ^ table >> 8) % SLOTS];
        const u64 entry = slot.load(std::memory_order_relaxed);
        if (u32(entry >> 32) == table)
        {
            const u32 distance = u32(entry);
            if (distance == NOT_OF_TYPE)
                return nullptr;
            const auto place = reinterpret_cast<uintptr_t>(object) + s32(distance & ~FROM_VIRTUAL_BASE);
            if (!(distance & FROM_VIRTUAL_BASE) || !reinterpret_cast<const s32*>(object)[-1])
                return reinterpret_cast<To*>(place);
        }
        return walk<To>(object, slot);
    }
}
} // namespace smart_cast_detail

template <typename To, typename From>
    requires std::is_pointer_v<To>
FORCE_INLINE To smart_cast(From* object)
{
    return smart_cast_detail::cast<std::remove_pointer_t<To>>(object);
}

template <typename To, typename From>
    requires std::is_lvalue_reference_v<To>
FORCE_INLINE To smart_cast(From& object)
{
    if (auto* answer = smart_cast_detail::cast<std::remove_reference_t<To>>(&object))
        return *answer;
    throw std::bad_cast();
}
