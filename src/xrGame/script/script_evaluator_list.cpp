// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "creature/script_evaluator_list.h"

#include "script/script_property_evaluator_wrapper.h"
#include "xrAICore/Components/evaluator_list.h"

namespace
{
// Gives back the function that asks the evaluators of a list from one slot to another, up to the first that answers
// otherwise, and gives back its slot. An answer is what it is in a condition of Lua: nothing is a no, a number is a yes.
constexpr char ask_list[] = R"(
return function(list, first, last)
    for slot = first, last, 2 do
        list[0] = slot
        if (not list[slot]:evaluate()) == list[slot + 1] then return slot end
    end
end)";

void push_ask_list(lua_State* L)
{
    static const char key = 0; // its address is the key
    lua_pushlightuserdata(L, const_cast<char*>(&key));
    lua_rawget(L, LUA_REGISTRYINDEX);
    if (!lua_isnil(L, -1))
        return;
    lua_pop(L, 1);
    R_ASSERT(luaL_loadbuffer(L, ask_list, sizeof(ask_list) - 1, "=evaluator_list") == 0);
    lua_call(L, 0, 1);
    lua_pushlightuserdata(L, const_cast<char*>(&key));
    lua_pushvalue(L, -2);
    lua_rawset(L, LUA_REGISTRYINDEX);
}
} // namespace

using CScriptEvaluatorList = CEvaluatorList<CScriptPropertyEvaluator>;

void CScriptEvaluatorList::reset(size_t capacity)
{
    m_items.clear();
    m_items.reserve(capacity);
    m_runs.clear();
    if (m_lua)
        luaL_unref(m_lua, LUA_REGISTRYINDEX, m_list);
    m_lua = nullptr;
    m_next_slot = 1;
}

void CScriptEvaluatorList::add(Evaluator* evaluator, bool expected)
{
    int slot = 0;
    if (const luabind::wrap_base* object = evaluator->script_object())
    {
        const luabind::wrapped_self_t& self = luabind::detail::wrap_access::ref(*object);
        lua_State* L = self.state();
        if (!m_lua)
        {
            m_lua = L;
            lua_createtable(L, int(2 * m_items.capacity()), 0);
            m_list = luaL_ref(L, LUA_REGISTRYINDEX);
        }
        slot = m_next_slot;
        m_next_slot += 2;
        lua_rawgeti(L, LUA_REGISTRYINDEX, m_list);
        self.get(L);
        lua_rawseti(L, -2, slot);
        lua_pushboolean(L, expected);
        lua_rawseti(L, -2, slot + 1);
        lua_pop(L, 1);
    }
    if (m_runs.empty() || !m_runs.back().slot != !slot)
        m_runs.push_back({0, slot});
    ++m_runs.back().count;
    m_items.push_back({evaluator, expected});
}

bool CScriptEvaluatorList::hold() const
{
    const Item* item = m_items.data();
    for (const Run& run : m_runs)
    {
        if (run.slot)
        {
            if (!scripts_hold(item, run))
                return false;
        }
        else
        {
            for (u32 index = 0; index < run.count; ++index)
            {
                if (item[index].evaluator->evaluate() != item[index].expected)
                    return false;
            }
        }
        item += run.count;
    }
    return true;
}

bool CScriptEvaluatorList::scripts_hold(const Item* items, const Run& run) const
{
    lua_State* L = m_lua;
    const int last = run.slot + 2 * int(run.count - 1);
    for (int slot = run.slot; slot <= last; slot += 2)
    {
        push_ask_list(L);
        lua_rawgeti(L, LUA_REGISTRYINDEX, m_list);
        lua_pushinteger(L, slot);
        lua_pushinteger(L, last);
        if (luabind::detail::pcall(L, 3, 1) == 0)
        {
            const bool all = lua_isnil(L, -1);
            lua_pop(L, 1);
            return all;
        }
        lua_pop(L, 1); // the message: the handler has written it to the log
        lua_rawgeti(L, LUA_REGISTRYINDEX, m_list);
        lua_rawgeti(L, -1, 0);
        slot = int(lua_tointeger(L, -1));
        lua_pop(L, 2);

        // One that raised an error is false, and the ones after it are still to be asked.
        const Item& item = items[(slot - run.slot) / 2];
        CScriptPropertyEvaluatorWrapper::report_failure(*item.evaluator);
        if (item.expected)
            return false;
    }
    return true;
}
