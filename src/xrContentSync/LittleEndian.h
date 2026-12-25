// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include <cstdint>

// The numbers of a packed file: the low byte first, on no particular boundary.
namespace LittleEndian
{
inline std::uint16_t ReadU16(const std::uint8_t* data) { return static_cast<std::uint16_t>(data[0] | data[1] << 8); }

inline std::uint32_t ReadU32(const std::uint8_t* data)
{
    return static_cast<std::uint32_t>(data[0]) | static_cast<std::uint32_t>(data[1]) << 8 |
        static_cast<std::uint32_t>(data[2]) << 16 | static_cast<std::uint32_t>(data[3]) << 24;
}

inline std::uint64_t ReadU64(const std::uint8_t* data)
{
    return static_cast<std::uint64_t>(ReadU32(data)) | static_cast<std::uint64_t>(ReadU32(data + 4)) << 32;
}
} // namespace LittleEndian
