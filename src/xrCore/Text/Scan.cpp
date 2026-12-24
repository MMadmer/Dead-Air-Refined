// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "Scan.h"

#include <charconv>

namespace ScanParts
{
namespace
{
constexpr bool is_blank(const char letter) { return letter == ' ' || (letter >= '\t' && letter <= '\r'); }

void pass_blanks(Cursor& cursor)
{
    while (cursor.at != cursor.end && is_blank(*cursor.at))
        ++cursor.at;
}

// std::from_chars knows no plus.
bool pass_plus(Cursor& cursor)
{
    pass_blanks(cursor);
    if (cursor.at == cursor.end || *cursor.at != '+')
        return true;
    ++cursor.at;
    return cursor.at != cursor.end && *cursor.at != '-';
}

template <typename Real>
bool take_real(Cursor& cursor, Real& value)
{
    if (!pass_plus(cursor))
        return false;
    const auto [stop, failure] = std::from_chars(cursor.at, cursor.end, value);
    if (failure == std::errc::invalid_argument)
        return false;
    // Beyond what the type holds: nothing for the smallest, endless for the greatest.
    if (failure == std::errc::result_out_of_range)
    {
        const std::string number(cursor.at, stop);
        value = static_cast<Real>(std::strtod(number.c_str(), nullptr));
    }
    cursor.at = stop;
    ++cursor.read;
    return true;
}

void put(const std::string_view from, const pstr to, const size_t size)
{
    const size_t length = std::min(from.size(), size - 1);
    std::copy_n(from.data(), length, to);
    to[length] = 0;
}
} // namespace

bool take(Cursor& cursor, float& value) { return take_real(cursor, value); }
bool take(Cursor& cursor, double& value) { return take_real(cursor, value); }

bool take_integer(Cursor& cursor, const int base, Magnitude& read)
{
    if (!pass_plus(cursor))
        return false;
    pcstr at = cursor.at;
    read.negative = at != cursor.end && *at == '-';
    at += read.negative;
    if (base == 16 && cursor.end - at > 2 && at[0] == '0' && (at[1] == 'x' || at[1] == 'X'))
        at += 2;
    const auto [stop, failure] = std::from_chars(at, cursor.end, read.value, base);
    if (failure == std::errc::invalid_argument)
        return false;
    if (failure == std::errc::result_out_of_range)
        read.value = type_max<u64>;
    cursor.at = stop;
    ++cursor.read;
    return true;
}

bool take_word(Cursor& cursor, const pstr word, const size_t size)
{
    pass_blanks(cursor);
    const pcstr end = std::find_if(cursor.at, cursor.end, is_blank);
    if (end == cursor.at)
        return false;
    put({cursor.at, end}, word, size);
    cursor.at = end;
    ++cursor.read;
    return true;
}

bool take(Cursor& cursor, const Until& part)
{
    const std::string_view ends = part.ends;
    const pcstr end = std::find_if(cursor.at, cursor.end, [&](const char letter) { return ends.contains(letter); });
    if (end == cursor.at)
        return false;
    put({cursor.at, end}, part.text, part.size);
    cursor.at = end;
    ++cursor.read;
    return true;
}

bool take_literal(Cursor& cursor, const std::string_view literal)
{
    for (const char letter : literal)
    {
        if (is_blank(letter))
            pass_blanks(cursor);
        else if (cursor.at == cursor.end || *cursor.at != letter)
            return false;
        else
            ++cursor.at;
    }
    return true;
}
} // namespace ScanParts
