// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "run/module_call.h"

#include "xrCore/Text/CodePage.h"
#include "xrScriptEngine/script_engine.hpp"
#include "xrXms/xms_catalog.h"

namespace ModuleCall
{
namespace
{
// lua_pcall's message handler: the error with the Lua stack under it.
int traceback(lua_State* L)
{
    lua_pushstring(L, "debug");
    lua_rawget(L, LUA_GLOBALSINDEX);
    if (lua_istable(L, -1))
    {
        lua_pushstring(L, "traceback");
        lua_rawget(L, -2);
        if (lua_isfunction(L, -1))
        {
            lua_pushvalue(L, 1);
            lua_pushinteger(L, 2);
            lua_call(L, 2, 1);
            return 1;
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return 1;
}

// Runs under lua_pcall with [function, its arguments] on the stack. The script's table comes through the globals, whose
// autoload loads <script>.script on first use; whatever is not a function of that script is an error here, never a fatal in
// the engine's own lookup.
int call(lua_State* L)
{
    const pcstr spec = lua_tostring(L, 1);
    const pcstr dot = strchr(spec, '.');
    lua_pushlstring(L, spec, static_cast<size_t>(dot - spec));
    lua_pushvalue(L, -1);
    lua_gettable(L, LUA_GLOBALSINDEX);
    if (!lua_istable(L, -1))
        return luaL_error(L, "there is no script %s", lua_tostring(L, -2));
    // raw: a script's environment falls back to the globals, a typo must not call one of those
    lua_pushstring(L, dot + 1);
    lua_rawget(L, -2);
    if (!lua_isfunction(L, -1))
        return luaL_error(L, "%s is not a function", spec);
    lua_replace(L, 1);
    lua_pop(L, 2);
    lua_call(L, lua_gettop(L) - 1, 1);
    return 1;
}
} // namespace

Answer Run(const xr_string& function, int (*const give)(lua_State*, const void*), const void* const given)
{
    CScriptEngine* const engine = GEnv.ScriptEngine;
    lua_State* const L = engine ? engine->lua() : nullptr;
    if (!L)
        return {false, "the scripts are not loaded yet"};
    // one that runs itself through the game again stops here, not at the end of the C stack
    static u32 depth = 0;
    if (depth >= 8)
        return {false, "the functions of modules nest too deep"};

    ++depth;
    // what the module's script does is the module's, not the player's (MOD_CATALOG 9.2)
    XMS::Protect::OriginScope origin(XMS::Protect::Origin::Script);
    const int top = lua_gettop(L);
    Answer answer;
    try
    {
        lua_pushcfunction(L, traceback);
        lua_pushcfunction(L, call);
        lua_pushstring(L, function.c_str());
        const int arguments = give(L, given);
        answer.done = 0 == lua_pcall(L, 1 + arguments, 1, top + 1);
        if (!answer.done || lua_type(L, -1) == LUA_TSTRING || lua_type(L, -1) == LUA_TNUMBER)
        {
            size_t length = 0;
            const pcstr text = lua_tolstring(L, -1, &length);
            answer.text = text ? PageText({text, length}) : xr_string("the script raised an error that is not text");
        }
    }
    catch (...)
    {
        answer = {false, "it failed in the engine"};
    }
    lua_settop(L, top);
    --depth;
    return answer;
}

xr_string PageText(const std::string_view text) { return Utf8ToPage(text); }

void LogLines(const pcstr prefix, const std::string_view text)
{
    size_t start = 0;
    while (start <= text.size())
    {
        size_t end = text.find('\n', start);
        if (end == std::string_view::npos)
            end = text.size();
        xr_string line(prefix);
        for (const char c : text.substr(start, end - start))
        {
            if (c == '\t')
                line += "    ";
            else if (c != '\r')
                line += c;
        }
        if (end < text.size() || line.size() > xr_strlen(prefix))
            Log(line.c_str());
        start = end + 1;
    }
}
} // namespace ModuleCall
