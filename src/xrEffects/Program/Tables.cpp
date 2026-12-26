// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Tables.h"

#include "xrCore/Platform/Memory.h"

#include <atomic>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>

namespace effects::tables
{
namespace
{
constexpr size_t step = 1u << 20; // bytes made ready at once

struct Store
{
    float* numbers = static_cast<float*>(Platform::reserve_pages(room * sizeof(float)));
    size_t ready = 0;
    std::atomic<u32> used = 0;
    std::mutex lock;
    std::unordered_map<std::string, u32> places;
};
Store& store()
{
    static Store all;
    return all;
}
} // namespace

u32 put(const std::span<const float> table)
{
    Store& all = store();
    const std::scoped_lock hold(all.lock);
    const std::string contents(reinterpret_cast<const char*>(table.data()), table.size_bytes());
    if (const auto known = all.places.find(contents); known != all.places.end())
        return known->second;
    const u32 at = all.used;
    R_ASSERT2(at + table.size() <= room, "The curves of the effects take more than their room");
    while (all.ready < (at + table.size()) * sizeof(float))
    {
        R_ASSERT2(Platform::commit_pages(reinterpret_cast<char*>(all.numbers) + all.ready, step), "No memory for the curves of the effects");
        all.ready += step;
    }
    std::memcpy(all.numbers + at, table.data(), table.size_bytes());
    all.places.emplace(contents, at);
    all.used = at + u32(table.size());
    return at;
}

const float* begin() { return store().numbers; }
u32 size() { return store().used; }
} // namespace effects::tables
