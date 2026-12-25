// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "Cpu.h"

#include <array>
#include <immintrin.h>

namespace
{
// The polynomial of PKZip and Ethernet, its lowest power in the highest bit.
constexpr u32 kPolynomial = 0xEDB88320;

// What x to this power leaves when the polynomial divides it.
constexpr u32 remainder_of(u32 power)
{
    u32 value = 1u << 31;
    for (; power; --power)
        value = (value >> 1) ^ (value & 1 ? kPolynomial : 0);
    return value;
}

// [n][byte]: the checksum of the byte with n zero bytes behind it.
constexpr auto kTables = [] {
    std::array<std::array<u32, 256>, 8> tables{};
    for (u32 byte = 0; byte < 256; ++byte)
    {
        u32 value = byte;
        for (int bit = 0; bit < 8; ++bit)
            value = (value >> 1) ^ (value & 1 ? kPolynomial : 0);
        tables[0][byte] = value;
    }
    for (size_t behind = 1; behind < tables.size(); ++behind)
        for (size_t byte = 0; byte < 256; ++byte)
        {
            const u32 previous = tables[behind - 1][byte];
            tables[behind][byte] = (previous >> 8) ^ tables[0][previous & 0xff];
        }
    return tables;
}();

u32 by_tables(const u8* data, size_t size, u32 crc)
{
    for (; size >= 8; data += 8, size -= 8)
    {
        u32 words[2];
        std::memcpy(words, data, sizeof(words));
        words[0] ^= crc;
        crc = 0;
        for (int byte = 0; byte < 4; ++byte)
            crc ^= kTables[7 - byte][words[0] >> byte * 8 & 0xff] ^ kTables[3 - byte][words[1] >> byte * 8 & 0xff];
    }
    for (; size; --size)
        crc = (crc >> 8) ^ kTables[0][(crc & 0xff) ^ *data++];
    return crc;
}

// The checksum by multiplication without carries: 16 bytes of a text are replaced by what they are worth so many bits
// further on, 64 bytes at a time, until 16 are left for the tables. Takes 64 bytes and more.
constexpr size_t kFoldFrom = 64;

template <u32 Bits>
XR_TARGET("pclmul") __m128i fold(const __m128i value, const __m128i next)
{
    constexpr s64 low = s64{remainder_of(Bits + 32)} << 1, high = s64{remainder_of(Bits - 32)} << 1;
    const __m128i worth = _mm_set_epi64x(high, low);
    return _mm_xor_si128(next, _mm_xor_si128(_mm_clmulepi64_si128(value, worth, 0x00), _mm_clmulepi64_si128(value, worth, 0x11)));
}

XR_TARGET("pclmul") u32 by_folding(const u8* data, size_t size, const u32 crc)
{
    const auto load = [&](const size_t at) { return _mm_loadu_si128(reinterpret_cast<const __m128i*>(data + at)); };
    __m128i a = _mm_xor_si128(load(0), _mm_cvtsi32_si128(static_cast<int>(crc))), b = load(16), c = load(32), d = load(48);
    data += 64, size -= 64;
    for (; size >= 64; data += 64, size -= 64)
    {
        a = fold<512>(a, load(0));
        b = fold<512>(b, load(16));
        c = fold<512>(c, load(32));
        d = fold<512>(d, load(48));
    }
    a = fold<128>(fold<128>(fold<128>(a, b), c), d);
    for (; size >= 16; data += 16, size -= 16)
        a = fold<128>(a, load(0));
    u8 left[16];
    _mm_storeu_si128(reinterpret_cast<__m128i*>(left), a);
    return by_tables(data, size, by_tables(left, sizeof(left), 0));
}
} // namespace

u32 crc32(const void* P, u32 len) { return crc32(P, len, 0); }

u32 crc32(const void* P, u32 len, u32 starting_crc)
{
    const u8* const data = static_cast<const u8*>(P);
    return ~(CPU::Has().clmul && len >= kFoldFrom ? by_folding(data, len, ~starting_crc) : by_tables(data, len, ~starting_crc));
}

u32 path_crc32(const char* path, u32 len)
{
    u32 ulCRC = 0xffffffff;
    u8* buffer = (u8*)path;

    while (len--)
    {
        const u8 c = *buffer;
        if (c != '/' && c != _DELIMITER)
        {
            ulCRC = (ulCRC >> 8) ^ kTables[0][(ulCRC & 0xFF) ^ *buffer];
        }

        ++buffer;
    }

    return ulCRC ^ 0xffffffff;
}
