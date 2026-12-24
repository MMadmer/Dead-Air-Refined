// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

// FNV-1a: the same number for the same bytes on every machine, whatever built the program, so files may hold it. A table
// in memory is served faster by xr_hash_bytes. What goes on from an earlier part gives the hash of that part.
inline constexpr std::uint32_t xr_fnv32_start = 2166136261u;
inline constexpr std::uint64_t xr_fnv64_start = 14695981039346656037ull;

[[nodiscard]] constexpr std::uint32_t xr_fnv32(const std::string_view bytes, std::uint32_t hash = xr_fnv32_start) noexcept
{
    for (const char byte : bytes)
        hash = (hash ^ static_cast<std::uint8_t>(byte)) * 16777619u;
    return hash;
}

[[nodiscard]] constexpr std::uint64_t xr_fnv64(const std::string_view bytes, std::uint64_t hash = xr_fnv64_start) noexcept
{
    for (const char byte : bytes)
        hash = (hash ^ static_cast<std::uint8_t>(byte)) * 1099511628211ull;
    return hash;
}

[[nodiscard]] inline std::uint32_t xr_fnv32_bytes(
    const void* data, const std::size_t size, const std::uint32_t hash = xr_fnv32_start) noexcept
{
    return xr_fnv32({static_cast<const char*>(data), size}, hash);
}

[[nodiscard]] inline std::uint64_t xr_fnv64_bytes(
    const void* data, const std::size_t size, const std::uint64_t hash = xr_fnv64_start) noexcept
{
    return xr_fnv64({static_cast<const char*>(data), size}, hash);
}
