// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The rows of words a monster's choices are written in: "<priority>, <word>, <word>...", the same in the data of the
// engine (configs\engine) and in a config of a module, and the lists such rows are kept in.
#pragma once

#include "xrCore/Tuning.h"
#include "xrNet/Text.h"

#include <algorithm>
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

// The rows of a section, in the order of their names. It holds what they point to.
struct Written
{
    xr_vector<Row> rows;

    pcstr keep(std::string_view text);
    void add(pcstr name, pcstr words);
    void Read(const Tuning::Section& in);

private:
    xr_vector<shared_str> m_kept;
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

// Cuts the part before `separator` off the text.
std::string_view next(std::string_view& text, char separator);
xr_string sentence(pcstr before, std::string_view word, pcstr after);
// "on" or "off"; a mistake otherwise.
bool switched(std::string_view words, bool& value, xr_string& mistake);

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

    std::span<const Item> items() const { return m_items; }
};
} // namespace RowText
