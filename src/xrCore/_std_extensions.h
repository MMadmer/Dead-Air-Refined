#pragma once
#ifndef _STD_EXT_internal
#define _STD_EXT_internal

#include <bit>
#include <charconv>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <float.h>
#include <math.h>
#include <string_view>

#include "xrCommon/math_funcs_inline.h"
//#include "xr_token.h"

#ifdef abs
#undef abs
#endif

#ifdef _MIN
#undef _MIN
#endif

#ifdef _MAX
#undef _MAX
#endif

#ifdef min
#undef min
#endif

#ifdef max
#undef max
#endif

// generic
template <class T>
IC T _min(T a, T b)
{
    return a < b ? a : b;
}
template <class T>
IC T _max(T a, T b)
{
    return a > b ? a : b;
}
template <class T>
IC T _sqr(T a)
{
    return a * a;
}

// Zero or a normal number: no infinity, no NaN and nothing too small to keep its precision.
constexpr bool _valid(const float x) noexcept
{
    const u32 bits = std::bit_cast<u32>(x) & 0x7FFFFFFF, exponent = bits & 0x7F800000;
    return exponent ? exponent != 0x7F800000 : !bits;
}
constexpr bool _valid(const double x) noexcept
{
    const u64 bits = std::bit_cast<u64>(x) & 0x7FFFFFFFFFFFFFFF, exponent = bits & 0x7FF0000000000000;
    return exponent ? exponent != 0x7FF0000000000000 : !bits;
}

// XXX: "magic" specializations, that really require profiling to see if they are worth this effort.
// int8
IC s8 _abs(s8 x) { return (x >= 0) ? x : s8(-x); }
IC s8 _min(s8 x, s8 y) { return y + ((x - y) & ((x - y) >> (sizeof(s8) * 8 - 1))); }
IC s8 _max(s8 x, s8 y) { return x - ((x - y) & ((x - y) >> (sizeof(s8) * 8 - 1))); }
// unsigned int8
IC u8 _abs(u8 x) { return x; }
// int16
IC s16 _abs(s16 x) { return (x >= 0) ? x : s16(-x); }
IC s16 _min(s16 x, s16 y) { return y + ((x - y) & ((x - y) >> (sizeof(s16) * 8 - 1))); }
IC s16 _max(s16 x, s16 y) { return x - ((x - y) & ((x - y) >> (sizeof(s16) * 8 - 1))); }
// unsigned int16
IC u16 _abs(u16 x) { return x; }
// int32
IC s32 _abs(s32 x) { return (x >= 0) ? x : s32(-x); }
IC s32 _min(s32 x, s32 y) { return y + ((x - y) & ((x - y) >> (sizeof(s32) * 8 - 1))); }
IC s32 _max(s32 x, s32 y) { return x - ((x - y) & ((x - y) >> (sizeof(s32) * 8 - 1))); }
// int64
IC s64 _abs(s64 x) { return (x >= 0) ? x : s64(-x); }
IC s64 _min(s64 x, s64 y) { return y + ((x - y) & ((x - y) >> (sizeof(s64) * 8 - 1))); }
IC s64 _max(s64 x, s64 y) { return x - ((x - y) & ((x - y) >> (sizeof(s64) * 8 - 1))); }

// string management

// return pointer to ".ext"
IC char* strext(const char* S) { return (char*)strrchr(S, '.'); }
IC size_t xr_strlen(const char* S) { return strlen(S); }

// Without the case of Latin letters; a letter of a text page is a byte like any other.
#ifdef _MSC_VER
inline int xr_stricmp(pcstr a, pcstr b) { return _stricmp(a, b); }
inline int xr_strnicmp(pcstr a, pcstr b, size_t count) { return _strnicmp(a, b, count); }
#else
inline int xr_stricmp(pcstr a, pcstr b) { return strcasecmp(a, b); }
inline int xr_strnicmp(pcstr a, pcstr b, size_t count) { return strncasecmp(a, b, count); }
#endif

// A text goes into a place whole or not at all: the first half of a path or of a name means something else. What does not
// fit is a failure that leaves the place empty.
int text_does_not_fit(pstr destination, size_t size, pcstr function);

inline int xr_strcpy(pstr destination, const size_t size, pcstr source)
{
    const size_t length = source ? std::strlen(source) : size;
    if (length >= size)
        return text_does_not_fit(destination, size, "xr_strcpy");
    std::memmove(destination, source, length + 1);
    return 0;
}

inline int xr_strcat(pstr destination, const size_t size, pcstr source)
{
    const size_t at = std::strlen(destination), length = source ? std::strlen(source) : size;
    if (at + length >= size)
        return text_does_not_fit(destination, size, "xr_strcat");
    std::memmove(destination + at, source, length + 1);
    return 0;
}

// The first `count` letters, or fewer: what does not fit is cut.
inline void xr_strncpy(pstr destination, const size_t size, pcstr source, const size_t count)
{
    if (!size)
        return;
    const size_t length = strnlen(source, count < size ? count : size - 1);
    std::memmove(destination, source, length);
    destination[length] = 0;
}

// The number of the letters; -1 for a text that does not fit.
inline int xr_sprintf(pstr destination, const size_t size, pcstr format_string, ...)
{
    va_list args;
    va_start(args, format_string);
    const int length = std::vsnprintf(destination, size, format_string, args);
    va_end(args);
    return length >= 0 && static_cast<size_t>(length) < size ? length : text_does_not_fit(destination, size, "xr_sprintf");
}

template <size_t count>
inline int xr_sprintf(char (&destination)[count], pcstr format_string, ...)
{
    va_list args;
    va_start(args, format_string);
    const int length = std::vsnprintf(destination, count, format_string, args);
    va_end(args);
    return length >= 0 && static_cast<size_t>(length) < count ? length : text_does_not_fit(destination, count, "xr_sprintf");
}

template <size_t count>
inline int xr_strcpy(char (&destination)[count], pcstr source)
{
    return xr_strcpy(destination, count, source);
}

template <size_t count>
inline int xr_strcat(char (&destination)[count], pcstr source)
{
    return xr_strcat(destination, count, source);
}

// A number by its digits, with a minus in the system of ten alone.
template <size_t count>
pstr xr_itoa(const int value, char (&destination)[count], const int base)
{
    const auto end = base == 10 ? std::to_chars(destination, destination + count - 1, value) :
                                  std::to_chars(destination, destination + count - 1, static_cast<u32>(value), base);
    if (end.ec != std::errc())
        text_does_not_fit(destination, count, "xr_itoa");
    else
        *end.ptr = 0;
    return destination;
}

inline void MemFill32(void* dst, u32 value, size_t dstSize)
{
    u32* ptr = static_cast<u32*>(dst);
    u32* end = ptr + dstSize;
    while (ptr != end)
        *ptr++ = value;
}

// source: https://stackoverflow.com/a/46711735
constexpr u32 strhash(const std::string_view data) noexcept
{
    uint32_t hash = 5385;
    for (const auto& e : data)
        hash = ((hash << 5) + hash) + e;
    return hash;
}

constexpr u32 operator""_hash(char const* p, size_t size) { return strhash({ p, size }); }

char* timestamp(string64& dest);

extern u32 crc32(const void* P, u32 len);
extern u32 crc32(const void* P, u32 len, u32 starting_crc);
extern u32 path_crc32(const char* path, u32 len); // ignores '/' and '\'

#endif // _STD_EXT_internal
