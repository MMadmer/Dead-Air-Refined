// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the sources take of Microsoft's C library, included before each of them.
#pragma once

#ifdef __cplusplus
#include <alloca.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <iterator>
#include <locale>
#include <string>

#define UNREFERENCED_PARAMETER(parameter) ((void)(parameter))
#define _countof(array) std::size(array)

constexpr size_t _TRUNCATE = SIZE_MAX;

inline int wcscpy_s(wchar_t* const target, const size_t size, const wchar_t* const source)
{
    const size_t length = std::min(std::wcslen(source), size - 1);
    std::wmemcpy(target, source, length);
    target[length] = 0;
    return 0;
}

template <size_t Size>
int wcscpy_s(wchar_t (&target)[Size], const wchar_t* const source)
{
    return wcscpy_s(target, Size, source);
}

inline int strncpy_s(char* const target, const size_t size, const char* const source, const size_t count)
{
    const size_t length = std::min({std::strlen(source), size - 1, count});
    std::memcpy(target, source, length);
    target[length] = 0;
    return 0;
}

inline int strcpy_s(char* const target, const size_t size, const char* const source)
{
    return strncpy_s(target, size, source, _TRUNCATE);
}

inline int wcstombs_s(size_t* const converted, char* const target, const size_t size, const wchar_t* const source, const size_t count)
{
    const size_t length = std::wcstombs(target, source, std::min(size - 1, count));
    const size_t written = length == SIZE_MAX ? 0 : length;
    target[written] = 0;
    if (converted)
        *converted = written + 1;
    return 0;
}

#define sprintf_s snprintf

// A string of a wide format is wide there, and is so here with its length named.
__attribute__((noinline)) inline int swprintf_s(wchar_t* const target, const size_t size, const wchar_t* const format, ...)
{
    std::wstring own(format);
    for (size_t at = 0; (at = own.find(L"%s", at)) != std::wstring::npos; at += 3)
        own.replace(at, 2, L"%ls");
    va_list arguments;
    va_start(arguments, format);
    const int written = std::vswprintf(target, size, own.c_str(), arguments);
    va_end(arguments);
    return written;
}
#endif
