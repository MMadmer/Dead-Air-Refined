// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCommon/xr_vector.h"

#include <algorithm>

// Objects that are told of something in turn: the deeper first, those of one depth in the order they were added. What
// is told may add and remove objects, itself too, and start the same call again: an added one is told at the end of the
// call that is going on, a removed one is not told any more.
template <typename T>
class CallList
{
    struct Entry
    {
        T* object;
        int depth;
    };

    xr_vector<Entry> m_entries;
    u32 m_calls{};
    bool m_unsettled{};

    void Settle()
    {
        if (m_calls)
        {
            m_unsettled = true;
            return;
        }
        std::erase_if(m_entries, [](const Entry& entry) { return !entry.object; });
        std::stable_sort(m_entries.begin(), m_entries.end(),
            [](const Entry& a, const Entry& b) { return a.depth > b.depth; });
        m_unsettled = false;
    }

public:
    void Add(T* object, const int depth = 0)
    {
        VERIFY(object && !Holds(object));
        m_entries.push_back({object, depth});
        Settle();
    }

    void Remove(const T* object)
    {
        if (!Holds(object))
            return;
        for (Entry& entry : m_entries)
        {
            if (entry.object == object)
                entry.object = nullptr;
        }
        Settle();
    }

    [[nodiscard]] bool Holds(const T* object) const
    {
        return std::any_of(m_entries.begin(), m_entries.end(), [=](const Entry& entry) { return entry.object == object; });
    }

    void Clear()
    {
        for (Entry& entry : m_entries)
            entry.object = nullptr;
        Settle();
    }

    void Process()
    {
        ++m_calls;
        for (size_t i = 0; i < m_entries.size(); ++i)
        {
            if (T* object = m_entries[i].object)
                T::OnPure(object);
        }
        --m_calls;
        if (m_unsettled)
            Settle();
    }
};
