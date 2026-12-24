// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// `.scop`, the packed world of a save (docs/dead-air/SAVE_COMPATIBILITY.md): three numbers and one LZO stream. The file of
// a protected save says at its end which save it is and what the stream sums to.
#pragma once

#include "xrCommon/xr_vector.h"
#include "xrCore/xr_types.h"

#include <memory>
#include <optional>
#include <span>
#include <string>

namespace SavedWorld
{
inline constexpr size_t kMaxSize = size_t{512} * 1024 * 1024;
inline constexpr size_t kHeaderSize = 3 * sizeof(u32);

struct Packed
{
    std::span<const u8> stream;
    size_t size{}; // of the world the stream holds
    u64 saveId{}; // 0 when the file does not say it
    bool protectedEnd{};
};

struct File
{
    std::unique_ptr<u8[]> bytes;
    size_t size{};

    operator std::span<const u8>() const { return {bytes.get(), size}; }
};
// The file of a world, which is not empty and no larger than the largest.
[[nodiscard]] File pack(std::span<const u8> world);
// Whether a file holds exactly this world.
[[nodiscard]] bool holds(std::span<const u8> file, std::span<const u8> world);

// False: no save, the save of an older game, or a protected one that was changed.
[[nodiscard]] bool open(std::span<const u8> file, Packed& world);
// `out` holds `world.size` bytes. False: the stream is broken or holds another number of them.
[[nodiscard]] bool unpack(const Packed& world, u8* out);
// True when the file holds a world to its last byte.
[[nodiscard]] bool whole(std::span<const u8> file);
// The spawn file that an unpacked world is of. None: the world lacks a part no load goes without, or its objects do not end
// where that part does. The stream sums to nothing, so that damage may unpack as well as a world does.
[[nodiscard]] std::optional<std::string> spawn_of(std::span<const u8> world);

// What a list of saves says of one: all of it lies at the start of the world, before the hundreds of other objects.
struct Start
{
    u64 time{}; // of the game
    std::string spawn; // the file its places are of
    xr_vector<u8> actor; // his record, as the registry of the objects reads it
};
// Unpacks no more of the world than that. None: the file is no save, or its world is not one.
[[nodiscard]] std::optional<Start> read_start(std::span<const u8> file);
// The first bytes of the world, as many as `out` takes: how many there are, 0 when the file is no save or is broken there.
[[nodiscard]] size_t unpack_start(std::span<const u8> file, std::span<u8> out);
} // namespace SavedWorld
