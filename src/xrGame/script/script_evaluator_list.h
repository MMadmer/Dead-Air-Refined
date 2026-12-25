// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrAICore/Components/evaluator_list.h"
#include "creature/property_evaluator.h"

struct lua_State;
class CScriptGameObject;
template <typename _object_type>
class CPropertyEvaluator;

// Evaluators written in Lua that follow one another are asked in one call of the script engine.
template <>
class CEvaluatorList<CPropertyEvaluator<CScriptGameObject>>
{
    using Evaluator = CPropertyEvaluator<CScriptGameObject>;

    struct Item
    {
        Evaluator* evaluator;
        bool expected;
    };
    struct Run
    {
        u32 count;
        int slot; // of its first evaluator in the script's list, 0 for the engine's evaluators
    };
    xr_vector<Item> m_items;
    xr_vector<Run> m_runs;

    // The script's list: an evaluator, its answer, the next evaluator and so on; at 0 the slot being asked.
    lua_State* m_lua{};
    int m_list{};
    int m_next_slot{1};

    bool scripts_hold(const Item* items, const Run& run) const;

public:
    CEvaluatorList() = default;
    ~CEvaluatorList() { reset(); }
    CEvaluatorList(const CEvaluatorList&) = delete;
    CEvaluatorList& operator=(const CEvaluatorList&) = delete;

    void reset(size_t capacity = 0);
    void add(Evaluator* evaluator, bool expected);
    size_t size() const { return m_items.size(); }
    bool hold() const;
};
