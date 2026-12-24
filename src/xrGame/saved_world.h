// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// `.scop`, the packed world of a save (docs/dead-air/SAVE_COMPATIBILITY.md): three numbers and one LZO stream. The file of
// a protected save says at its end which save it is and what the stream sums to.
#pragma once

#include "xrCore/xr_types.h"

#include <array>
#include <span>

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

// What a file begins with whose stream holds a world of this size.
[[nodiscard]] std::array<u32, 3> header(u32 size);
// False: no save, the save of an older game, or a protected one that was changed.
[[nodiscard]] bool open(std::span<const u8> file, Packed& world);
// `out` holds `world.size` bytes. False: the stream is broken or holds another number of them.
[[nodiscard]] bool unpack(const Packed& world, u8* out);
// True when the file holds a world to its last byte.
[[nodiscard]] bool whole(std::span<const u8> file);

// How much of a file is needed for the first `bytes` of its world, and those: how many there are, 0 when the file is none.
[[nodiscard]] constexpr size_t start_of_file(size_t bytes) { return kHeaderSize + bytes + bytes / 16 + 64 + 3; }
[[nodiscard]] size_t unpack_start(std::span<const u8> file, std::span<u8> out);
} // namespace SavedWorld
