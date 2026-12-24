// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// The small parts of the texts that servers, authors and the programs themselves write: a word without the blanks around
// it, a word in whatever case, a number.

#include <algorithm>
#include <charconv>
#include <string>
#include <string_view>

namespace Net
{
// A line break is no blank unless the caller says so: who checks one line has to see a second one.
constexpr std::string_view Trim(std::string_view text, std::string_view blanks = " \t\r")
{
    const std::size_t first = text.find_first_not_of(blanks);
    return first == std::string_view::npos ? text.substr(0, 0) : text.substr(first, text.find_last_not_of(blanks) - first + 1);
}

// Of the Latin letters alone, whatever the page of the text is.
constexpr char Lower(char letter) { return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter - 'A' + 'a') : letter; }

inline std::string Lowered(std::string_view text)
{
    std::string lowered(text);
    std::ranges::transform(lowered, lowered.begin(), Lower);
    return lowered;
}

constexpr bool SameWord(std::string_view a, std::string_view b) { return std::ranges::equal(a, b, {}, Lower, Lower); }

// The whole text is the number, without a sign for one that has none; anything else leaves `number` as it is.
template <typename Number>
bool ReadNumber(std::string_view text, Number& number)
{
    Number read{};
    const char* const end = text.data() + text.size();
    const auto [stop, failure] = std::from_chars(text.data(), end, read);
    if (failure != std::errc{} || stop != end)
        return false;
    number = read;
    return true;
}
} // namespace Net
