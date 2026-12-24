// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The values of a text, one after another: `scan(text, x, ',', y)` reads what "%f,%f" would, without a format that may disagree
// with the values and without a word that does not fit its place. A letter or a literal is itself, a blank in it is any blanks
// or none; the blanks before a value are passed over. A word goes on to the next blank, `until` takes any text up to one of its
// ends; both are cut to the array they are read into.
#pragma once

#include "xrCore/xr_types.h"

#include <concepts>
#include <string_view>

namespace ScanParts
{
struct Cursor
{
    pcstr at;
    pcstr end;
    int read{}; // values, not letters
};

template <typename Number>
concept Integer = std::integral<Number> && !std::same_as<Number, char>;

struct Magnitude
{
    u64 value{};
    bool negative{};
};

struct Until
{
    pcstr ends;
    pstr text;
    size_t size;
};

template <Integer Number>
struct Hex
{
    Number& number;
};

bool take(Cursor& cursor, float& value);
bool take(Cursor& cursor, double& value);
bool take_integer(Cursor& cursor, int base, Magnitude& read);
bool take_word(Cursor& cursor, pstr word, size_t size);
bool take(Cursor& cursor, const Until& part);
bool take_literal(Cursor& cursor, std::string_view literal);

// As sscanf has it, "-1" is the greatest value of a type without a sign.
template <Integer Number>
bool take(Cursor& cursor, Number& value, const int base = 10)
{
    Magnitude read;
    if (!take_integer(cursor, base, read))
        return false;
    value = static_cast<Number>(read.negative ? 0 - read.value : read.value);
    return true;
}

template <Integer Number>
bool take(Cursor& cursor, const Hex<Number>& part)
{
    return take(cursor, part.number, 16);
}

template <size_t Size>
bool take(Cursor& cursor, char (&word)[Size])
{
    return take_word(cursor, word, Size);
}

template <size_t Size>
bool take(Cursor& cursor, const char (&literal)[Size])
{
    return take_literal(cursor, {literal, Size - 1});
}

inline bool take(Cursor& cursor, const char& letter) { return take_literal(cursor, {&letter, 1}); }
} // namespace ScanParts

// How many values were read before the first that was not there.
template <typename... Parts>
int scan(const std::string_view text, Parts&&... parts)
{
    ScanParts::Cursor cursor{text.data(), text.data() + text.size()};
    (ScanParts::take(cursor, parts) && ...);
    return cursor.read;
}

template <size_t Size>
ScanParts::Until until(const pcstr ends, char (&text)[Size])
{
    return {ends, text, Size};
}

template <ScanParts::Integer Number>
ScanParts::Hex<Number> hex(Number& number)
{
    return {number};
}
