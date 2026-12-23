// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCommon/xr_vector.h"

// The evaluators a solution rests on and what each answered, in the order of the conditions. An evaluator class that
// can be asked several at a time brings a specialization of its own.
template <typename _evaluator>
class CEvaluatorList
{
    struct Item
    {
        _evaluator* evaluator;
        bool expected;
    };
    xr_vector<Item> m_items;

public:
    void reset(size_t capacity = 0)
    {
        m_items.clear();
        m_items.reserve(capacity);
    }

    void add(_evaluator* evaluator, bool expected) { m_items.push_back({evaluator, expected}); }
    size_t size() const { return m_items.size(); }

    // Asks one after another, up to the first that answers otherwise.
    bool hold() const
    {
        for (const Item& item : m_items)
        {
            if (item.evaluator->evaluate() != item.expected)
                return false;
        }
        return true;
    }
};
