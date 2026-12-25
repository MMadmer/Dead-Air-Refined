// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCommon/xr_hash_map.h"
#include "xrCommon/xr_vector.h"

// Items in the order they were put in: the order scripts, windows and saves see. An item holds its number here in the
// member Number, so whether it is here and where costs no search, and a section nobody has is known at once. Lists that
// never hold one item together may share the member.
template <typename Item, u32 Item::*Number>
class ItemList
{
public:
    auto begin() const { return m_items.cbegin(); }
    auto end() const { return m_items.cend(); }
    u32 size() const { return u32(m_items.size()); }
    bool empty() const { return m_items.empty(); }
    Item* front() const { return m_items.front(); }
    Item* operator[](size_t number) const { return m_items[number]; }
    const xr_vector<Item*>& items() const { return m_items; }

    bool contains(const Item* item) const
    {
        const u32 number = item->*Number;
        return number < m_items.size() && m_items[number] == item;
    }

    // How many items of the section there are.
    u32 count(const shared_str& section) const
    {
        const auto found = m_counts.find(section);
        return found == m_counts.end() ? 0 : found->second;
    }

    // The first item of the section that the condition holds for.
    template <typename Condition>
    Item* find(const shared_str& section, Condition&& condition) const
    {
        u32 left = count(section);
        for (auto item = begin(); left; ++item)
        {
            if ((*item)->m_section_id != section)
                continue;
            if (condition(*item))
                return *item;
            --left;
        }
        return nullptr;
    }

    template <typename Visitor>
    void for_each(const shared_str& section, Visitor&& visitor) const
    {
        find(section, [&visitor](Item* item) {
            visitor(item);
            return false;
        });
    }

    void push_back(Item* item)
    {
        VERIFY(!contains(item));
        item->*Number = size();
        m_items.push_back(item);
        ++m_counts[item->m_section_id];
    }

    // False when the item is not here.
    bool erase(Item* item)
    {
        if (!contains(item))
            return false;

        m_items.erase(m_items.begin() + item->*Number);
        for (u32 number = item->*Number; number < size(); ++number)
            m_items[number]->*Number = number;

        const auto counted = m_counts.find(item->m_section_id);
        if (!--counted->second)
            m_counts.erase(counted);
        return true;
    }

    void clear()
    {
        m_items.clear();
        m_counts.clear();
    }

private:
    xr_vector<Item*> m_items;
    xr_flat_hash_map<shared_str, u32> m_counts;
};
