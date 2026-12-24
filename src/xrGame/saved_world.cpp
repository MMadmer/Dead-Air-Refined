// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "saved_world.h"

#include "alife_space.h"
#include "xrCore/Compression/rt_compressor_prefix.h"

#include <algorithm>
#include <cstring>
#include <memory>

namespace SavedWorld
{
namespace
{
constexpr u32 kMark = u32(-1);
constexpr u32 kProtected = 0x80000000; // of the size
constexpr u32 kEndMark = 0x53343644;
constexpr u32 kEndVersion = 1;
constexpr size_t kEndSize = 5 * sizeof(u32) + sizeof(u64);

template <typename T>
T number_at(const std::span<const u8> file, const size_t offset)
{
    T value;
    std::memcpy(&value, file.data() + offset, sizeof(value));
    return value;
}

bool begins_a_save(const std::span<const u8> file)
{
    return file.size() > kHeaderSize && number_at<u32>(file, 0) == kMark && number_at<u32>(file, sizeof(u32)) >= ALIFE_VERSION;
}
} // namespace

std::array<u32, 3> header(const u32 size) { return {kMark, ALIFE_VERSION, size}; }

bool open(const std::span<const u8> file, Packed& world)
{
    world = {};
    if (!begins_a_save(file))
        return false;

    const u32 said = number_at<u32>(file, 2 * sizeof(u32));
    world.size = said & ~kProtected;
    world.stream = file.subspan(kHeaderSize);
    if (world.stream.size() >= kEndSize && number_at<u32>(file, file.size() - kEndSize) == kEndMark)
    {
        const std::span<const u8> end = file.last(kEndSize);
        world.stream = world.stream.first(world.stream.size() - kEndSize);
        world.saveId = number_at<u64>(end, 8);
        world.protectedEnd = true;
        if (number_at<u32>(end, 4) != kEndVersion || number_at<u32>(end, 16) != world.size ||
            number_at<u32>(end, 20) != world.stream.size() ||
            number_at<u32>(end, 24) != crc32(world.stream.data(), static_cast<u32>(world.stream.size())))
            return false;
    }
    else if (said & kProtected)
        return false;
    return !world.stream.empty() && world.size && world.size <= kMaxSize;
}

bool unpack(const Packed& world, u8* out)
{
    return rtc_decompress(out, world.size, world.stream.data(), world.stream.size()) == world.size;
}

bool whole(const std::span<const u8> file)
{
    Packed world;
    if (!open(file, world))
        return false;
    return world.protectedEnd || unpack(world, std::make_unique_for_overwrite<u8[]>(world.size).get());
}

size_t unpack_start(const std::span<const u8> file, std::span<u8> out)
{
    if (!begins_a_save(file))
        return 0;
    const size_t size = number_at<u32>(file, 2 * sizeof(u32)) & ~kProtected;
    if (!size || size > kMaxSize)
        return 0;
    out = out.first(std::min(out.size(), size));
    return rtc_decompress_prefix(out.data(), out.size(), file.data() + kHeaderSize, file.size() - kHeaderSize);
}
} // namespace SavedWorld
