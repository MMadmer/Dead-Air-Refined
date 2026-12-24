// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The rows of words a monster's choices are written in: "<priority>, <word>, <word>...", the same in the tables of the
// engine and in a config, and the lists such rows are kept in.
#pragma once

#include <algorithm>
#include <charconv>
#include <functional>
#include <span>
#include <string_view>

namespace RowText
{
struct Row
{
    pcstr name;
    pcstr words;
};

// What a reader says of a row: it is not one of its rows, it was taken, or a mistake of its author stands in it.
enum class Reading : u8
{
    Foreign,
    Taken,
    Mistaken,
};

// The words of a row that is taken out.
inline constexpr std::string_view off = "off";

std::string_view trimmed(std::string_view text);
// Cuts the part before `separator` off the text.
std::string_view next(std::string_view& text, char separator);
xr_string sentence(pcstr before, std::string_view word, pcstr after);
// "on" or "off"; a mistake otherwise.
bool switched(std::string_view words, bool& value, xr_string& mistake);

template <class Number>
bool number_of(std::string_view text, Number& number)
{
    Number read;
    const char* const end = text.data() + text.size();
    const auto [stop, error] = std::from_chars(text.data(), end, read);
    if (error != std::errc{} || stop != end)
        return false;
    number = read;
    return true;
}

// Named rows as they were read, the greatest priority first, equals in the order they came.
template <class Item>
class Ranked
{
    xr_vector<Item> m_items;

public:
    // In place of the one of the same name if there is one.
    void put(Item&& item)
    {
        remove(item.name.c_str());
        const auto place = std::ranges::upper_bound(m_items, item.priority, std::greater<>{}, &Item::priority);
        m_items.insert(place, std::move(item));
    }

    void remove(std::string_view name)
    {
        std::erase_if(m_items, [name](const Item& item) { return name == item.name.c_str(); });
    }

    std::span<Item> items() { return m_items; }
    std::span<const Item> items() const { return m_items; }
};
} // namespace RowText
