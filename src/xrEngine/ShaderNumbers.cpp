// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "ShaderNumbers.h"

#include <array>
#include <atomic>
#include <functional>
#include <map>
#include <mutex>
#include <string>

namespace ShaderNumbers
{
namespace
{
std::mutex s_lock;
std::map<std::string, u32, std::less<>> s_slots;
std::array<std::array<std::atomic<float>, 4>, most> s_numbers{};
} // namespace

std::optional<u32> Slot(const std::string_view name)
{
    if (!IsName(name))
        return {};
    const std::scoped_lock lock(s_lock);
    if (const auto found = s_slots.find(name); found != s_slots.end())
        return found->second;
    if (s_slots.size() >= most)
        return {};
    return s_slots.emplace(name, u32(s_slots.size())).first->second;
}

void Set(const u32 slot, const Fvector4& value)
{
    VERIFY(slot < most);
    auto& number = s_numbers[slot];
    number[0].store(value.x, std::memory_order_relaxed);
    number[1].store(value.y, std::memory_order_relaxed);
    number[2].store(value.z, std::memory_order_relaxed);
    number[3].store(value.w, std::memory_order_relaxed);
}

Fvector4 Get(const u32 slot)
{
    VERIFY(slot < most);
    const auto& number = s_numbers[slot];
    return {number[0].load(std::memory_order_relaxed), number[1].load(std::memory_order_relaxed),
        number[2].load(std::memory_order_relaxed), number[3].load(std::memory_order_relaxed)};
}

void Forget()
{
    for (u32 slot = 0; slot < most; ++slot)
        Set(slot, {});
}
} // namespace ShaderNumbers
