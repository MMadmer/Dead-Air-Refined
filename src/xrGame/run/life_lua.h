// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Calls from the life into its own scripts (dead_air_x64_life*.script). A function that fails is said once with its
// file and line and counts as no answer.
#pragma once

#include "xrScriptEngine/script_engine.hpp"

namespace LifeLua
{
// The function "<script>.<name>" onto the stack of the game's machine; false when there is none, which is said once.
bool Open(lua_State* L, pcstr function);
// The protected call of what lies there; false when it failed, and then nothing is left on the stack.
bool Call(lua_State* L, int arguments, int results, pcstr function);

inline void Push(lua_State* L, const bool value) { lua_pushboolean(L, value); }
inline void Push(lua_State* L, const pcstr value) { value ? lua_pushstring(L, value) : lua_pushnil(L); }
inline void Push(lua_State* L, const shared_str& value) { Push(L, value.c_str()); }
template <typename Number>
    requires std::is_arithmetic_v<Number>
void Push(lua_State* L, const Number value)
{
    lua_pushnumber(L, lua_Number(value));
}

// Calls it with plain values; the results stay on the stack for the caller, who pops them. False: nothing is there.
template <typename... Arguments>
bool Ask(const pcstr function, const int results, const Arguments&... arguments)
{
    lua_State* const L = GEnv.ScriptEngine->lua();
    if (!L || !Open(L, function))
        return false;
    (Push(L, arguments), ...);
    return Call(L, int(sizeof...(arguments)), results, function);
}

template <typename... Arguments>
bool Do(const pcstr function, const Arguments&... arguments)
{
    return Ask(function, 0, arguments...);
}

// One value back; what is not of the kind asked for is the default.
template <typename... Arguments>
[[nodiscard]] bool Truth(const pcstr function, const bool otherwise, const Arguments&... arguments)
{
    if (!Ask(function, 1, arguments...))
        return otherwise;
    lua_State* const L = GEnv.ScriptEngine->lua();
    const bool value = lua_isnil(L, -1) ? otherwise : lua_toboolean(L, -1) != 0;
    lua_pop(L, 1);
    return value;
}

template <typename... Arguments>
[[nodiscard]] double Number(const pcstr function, const double otherwise, const Arguments&... arguments)
{
    if (!Ask(function, 1, arguments...))
        return otherwise;
    lua_State* const L = GEnv.ScriptEngine->lua();
    const double value = lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : otherwise;
    lua_pop(L, 1);
    return value;
}

void Forget(); // what was said once: another game begins
} // namespace LifeLua
