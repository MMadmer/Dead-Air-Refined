// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Common/Compiler.inl"
#include "xrCore/xr_types.h"

#include <cstring>
#include <string_view>

// A hash of bytes for tables in memory: a multiplication for every 16 bytes, folded, in the manner of wyhash. What it
// answers is never written anywhere.
[[nodiscard]] inline u64 xr_hash_bytes(const void* data, size_t size) noexcept
{
    constexpr u64 K0 = 0xa0761d6478bd642full, K1 = 0xe7037ed1a0b428dbull, K2 = 0x8ebc6af09c88c6e3ull;
    const auto read = [](const u8* at, const size_t count) {
        u64 value = 0;
        std::memcpy(&value, at, count);
        return value;
    };
    const auto mix = [](const u64 a, const u64 b) {
#ifdef _MSC_VER
        u64 high;
        const u64 low = _umul128(a, b, &high);
        return low ^ high;
#else
        const auto product = static_cast<unsigned __int128>(a) * b;
        return static_cast<u64>(product) ^ static_cast<u64>(product >> 64);
#endif
    };

    const u8* bytes = static_cast<const u8*>(data);
    u64 hash = K0 ^ size;
    size_t left = size;
    for (; left > 16; left -= 16, bytes += 16)
        hash = mix(read(bytes, 8) ^ K1, read(bytes + 8, 8) ^ hash);

    u64 a = 0, b = 0;
    if (left >= 8)
    {
        a = read(bytes, 8);
        b = read(bytes + left - 8, 8);
    }
    else if (left >= 4)
    {
        a = read(bytes, 4);
        b = read(bytes + left - 4, 4);
    }
    else if (left)
        a = u64(bytes[0]) << 16 | u64(bytes[left / 2]) << 8 | bytes[left - 1];
    return mix(K2 ^ size, mix(a ^ K1, b ^ hash));
}

[[nodiscard]] inline u64 xr_hash_string(const std::string_view text) noexcept
{
    return xr_hash_bytes(text.data(), text.size());
}

// The hash of a table keyed by strings that is asked with any text (beside std::equal_to<>).
struct xr_string_hash
{
    using is_transparent = void;
    [[nodiscard]] size_t operator()(const std::string_view text) const noexcept { return xr_hash_string(text); }
};
