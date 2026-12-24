// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "script_function.hpp"
#include "Include/xrAPI/xrAPI.h"

CScriptFunctionHandle::~CScriptFunctionHandle() { detach(); }

void CScriptFunctionHandle::attach(CScriptEngine& engine)
{
    lua_State* L = engine.lua();
    const cpcstr dot = strrchr(m_name, '.');
    R_ASSERT2(dot, m_name);
    lua_pushlstring(L, m_name, dot - m_name);
    m_space_key = luaL_ref(L, LUA_REGISTRYINDEX);
    lua_pushstring(L, dot + 1);
    m_function_key = luaL_ref(L, LUA_REGISTRYINDEX);
    m_no_file = false;
    m_engine = &engine;
    m_next = std::exchange(engine.m_functions, this);
}

void CScriptFunctionHandle::detach()
{
    if (!m_engine)
        return;
    luaL_unref(m_engine->lua(), LUA_REGISTRYINDEX, m_space_key);
    luaL_unref(m_engine->lua(), LUA_REGISTRYINDEX, m_function_key);
    CScriptFunctionHandle** link = &m_engine->m_functions;
    while (*link != this)
        link = &(*link)->m_next;
    *link = m_next;
    m_engine = nullptr;
}

bool CScriptFunctionHandle::push_space()
{
    lua_State* L = m_engine->lua();
    lua_rawgeti(L, LUA_REGISTRYINDEX, m_space_key);
    lua_rawget(L, LUA_GLOBALSINDEX);
    if (lua_istable(L, -1))
        return true;
    lua_pop(L, 1);
    return false;
}

bool CScriptFunctionHandle::load_space()
{
    const u32 stamp = FS.files_added();
    if (m_no_file && m_no_file_stamp == stamp)
        return false;
    const std::string space(m_name, strrchr(m_name, '.'));
    m_no_file = !m_engine->process_file_if_exists(space.c_str(), false) || !push_space();
    m_no_file_stamp = stamp;
    return !m_no_file;
}

bool CScriptFunctionHandle::find()
{
    if (!m_engine)
        attach(*GEnv.ScriptEngine);
    if (!push_space() && !load_space())
        return false;
    lua_State* L = m_engine->lua();
    lua_rawgeti(L, LUA_REGISTRYINDEX, m_function_key);
    lua_rawget(L, -2);
    const bool found = lua_isfunction(L, -1);
    if (found)
    {
        m_function.push(L);
        if (!lua_rawequal(L, -1, -2))
            m_function = luabind::object(luabind::from_stack(L, -2));
        lua_pop(L, 1);
    }
    lua_pop(L, 2);
    return found;
}
