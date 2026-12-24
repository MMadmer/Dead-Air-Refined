// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "saved_world.h"

#include "alife_space.h"
#include "xrCore/Compression/rt_compressor_prefix.h"
#include "xrCore/net_utils.h"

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

bool has_end(const std::span<const u8> file)
{
    return file.size() >= kHeaderSize + kEndSize && number_at<u32>(file, file.size() - kEndSize) == kEndMark;
}

// Goes over the first bytes of a world. What reaches past them is not there, and `needed` says how many it takes.
class Walk
{
public:
    explicit Walk(const std::span<const u8> world) : m_world(world) {}

    [[nodiscard]] size_t needed() const { return m_needed; }

    // The chunk of this number among those that lie from `at` to `end`: where its bytes begin and end. The chunks of a world
    // are not packed one by one, and what says so of itself is damaged.
    struct Place
    {
        size_t begin{};
        size_t end{};
        explicit operator bool() const { return end; }
        [[nodiscard]] size_t size() const { return end - begin; }
    };
    Place chunk(const u32 number, size_t at, const size_t end)
    {
        constexpr size_t kHead = 2 * sizeof(u32);
        while (at + kHead <= end && has(at + kHead))
        {
            const Place place{at + kHead, at + kHead + number_at<u32>(m_world, at + sizeof(u32))};
            if (place.end > end)
                break;
            const u32 type = number_at<u32>(m_world, at);
            if ((type & ~CFS_CompressMark) == number)
                return type == number ? place : Place{};
            at = place.end;
        }
        return {};
    }
    bool has(const size_t end)
    {
        if (end <= m_world.size())
            return true;
        m_needed = end;
        return false;
    }

    // The name at the start of the spawn file's chunk, whose place this is.
    [[nodiscard]] std::string name(const Place& spawn) const
    {
        const auto* const text = reinterpret_cast<const char*>(m_world.data() + spawn.begin);
        return {text, strnlen(text, spawn.end - spawn.begin)};
    }

private:
    std::span<const u8> m_world;
    size_t m_needed{};
};

// With `needed` set there may be a start in more of the world.
std::optional<Start> find_start(const std::span<const u8> world, const size_t size, size_t& needed)
{
    Walk walk(world);
    const auto found = [&]() -> std::optional<Start> {
        Start start;
        const Walk::Place time = walk.chunk(GAME_TIME_CHUNK_DATA, 0, size);
        if (time.size() < sizeof(start.time) || !walk.has(time.end))
            return std::nullopt;
        start.time = number_at<u64>(world, time.begin);

        const Walk::Place spawns = walk.chunk(SPAWN_CHUNK_DATA, 0, size);
        const Walk::Place spawn = spawns ? walk.chunk(0, spawns.begin, spawns.end) : Walk::Place{};
        if (!spawn || !walk.has(spawn.end))
            return std::nullopt;
        start.spawn = walk.name(spawn);

        // The count, then the actor: a size and the bytes of his spawn, and the same of his update.
        const Walk::Place objects = walk.chunk(OBJECT_CHUNK_DATA, 0, size);
        const size_t actor = objects.begin + sizeof(u32);
        size_t end = actor;
        for (u32 packet = 0; objects && packet < 2; ++packet)
        {
            if (end + sizeof(u16) > objects.end || !walk.has(end + sizeof(u16)))
                return std::nullopt;
            end += sizeof(u16) + number_at<u16>(world, end);
        }
        if (!objects || end > objects.end || !walk.has(end))
            return std::nullopt;
        start.actor.assign(world.data() + actor, world.data() + end);
        return start;
    };
    std::optional<Start> start = found();
    needed = start ? 0 : walk.needed();
    return start;
}
} // namespace

File pack(const std::span<const u8> world)
{
    const u32 size = static_cast<u32>(world.size());
    const u32 header[]{kMark, ALIFE_VERSION, size};
    static_assert(sizeof(header) == kHeaderSize);
    const size_t room = rtc_csize(size);
    File file{std::make_unique_for_overwrite<u8[]>(kHeaderSize + room)};
    std::memcpy(file.bytes.get(), header, kHeaderSize);
    file.size = kHeaderSize + rtc_compress(file.bytes.get() + kHeaderSize, room, world.data(), size);
    return file;
}

bool holds(const std::span<const u8> file, const std::span<const u8> world)
{
    Packed packed;
    if (!open(file, packed) || packed.size != world.size())
        return false;
    const auto unpacked = std::make_unique_for_overwrite<u8[]>(packed.size);
    return unpack(packed, unpacked.get()) && !std::memcmp(unpacked.get(), world.data(), world.size());
}

bool open(const std::span<const u8> file, Packed& world)
{
    world = {};
    if (!begins_a_save(file))
        return false;

    const u32 said = number_at<u32>(file, 2 * sizeof(u32));
    world.size = said & ~kProtected;
    world.stream = file.subspan(kHeaderSize);
    if (has_end(file))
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

std::optional<std::string> spawn_of(const std::span<const u8> world)
{
    Walk walk(world);
    const Walk::Place version = walk.chunk(ALIFE_CHUNK_DATA, 0, world.size());
    const Walk::Place spawns = walk.chunk(SPAWN_CHUNK_DATA, 0, world.size());
    const Walk::Place spawn = spawns ? walk.chunk(0, spawns.begin, spawns.end) : Walk::Place{};
    const Walk::Place objects = walk.chunk(OBJECT_CHUNK_DATA, 0, world.size());
    const Walk::Place time = walk.chunk(GAME_TIME_CHUNK_DATA, 0, world.size());
    const Walk::Place registries = walk.chunk(REGISTRY_CHUNK_DATA, 0, world.size());
    if (version.size() < sizeof(u32) || number_at<u32>(world, version.begin) < ALIFE_VERSION || !spawn.size() ||
        !time.size() || !registries.size() || objects.size() < sizeof(u32))
        return std::nullopt;

    // The count of the objects, the actor among them; for each a size and the bytes of its spawn, and the same of its
    // update.
    std::span<const u8> left = world.subspan(objects.begin, objects.size());
    u64 packets = u64{2} * number_at<u32>(left, 0);
    if (!packets)
        return std::nullopt;
    for (left = left.subspan(sizeof(u32)); packets; --packets)
    {
        const size_t size = left.size() < sizeof(u16) ? NET_PacketSizeLimit : number_at<u16>(left, 0);
        if (size >= NET_PacketSizeLimit || left.size() < sizeof(u16) + size)
            return std::nullopt;
        left = left.subspan(sizeof(u16) + size);
    }
    return left.empty() ? std::optional(walk.name(spawn)) : std::nullopt;
}

size_t unpack_start(const std::span<const u8> file, std::span<u8> out)
{
    if (!begins_a_save(file))
        return 0;
    const size_t size = number_at<u32>(file, 2 * sizeof(u32)) & ~kProtected;
    if (!size || size > kMaxSize)
        return 0;
    out = out.first(std::min(out.size(), size));
    const size_t stream = file.size() - kHeaderSize - (has_end(file) ? kEndSize : 0);
    return rtc_decompress_prefix(out.data(), out.size(), file.data() + kHeaderSize, stream);
}

std::optional<Start> read_start(const std::span<const u8> file)
{
    if (!begins_a_save(file))
        return std::nullopt;
    const size_t size = number_at<u32>(file, 2 * sizeof(u32)) & ~kProtected;
    // The places of the spawn file lie before the objects, two numbers for each.
    constexpr size_t kStep = 512 * 1024;
    for (size_t wanted = kStep;;)
    {
        wanted = std::min(wanted, size);
        const auto world = std::make_unique_for_overwrite<u8[]>(wanted);
        if (unpack_start(file, {world.get(), wanted}) != wanted)
            return std::nullopt;
        size_t needed = 0;
        if (std::optional<Start> start = find_start({world.get(), wanted}, size, needed))
            return start;
        if (needed <= wanted || needed > size)
            return std::nullopt;
        wanted = std::max(needed + kStep, 2 * wanted);
    }
}
} // namespace SavedWorld
