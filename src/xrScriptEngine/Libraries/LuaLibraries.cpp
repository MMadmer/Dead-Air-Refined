// Copyright (c) 2012, rvp
// Copyright (c) 2023, OpenXRay
// Copyright (c) 2026 Grizzly
// The names and what they do are those of the lua_extensions of rvp (BSD, see Licences.txt), which mods are written for.
#include "pch.hpp"

#include "LuaLibraries.hpp"

#include "xrCore/Platform/System.h"

#include <fstream>
#include <random>

extern "C"
{
int luaopen_lfs(lua_State* L);
int luaopen_lua_pack(lua_State* L);
int luaopen_marshal(lua_State* L);
}

namespace
{
std::mt19937 generator;

int random_in_range(const int least, const int most) { return std::uniform_int_distribution(least, most)(generator); }

int math_randomseed(lua_State* L)
{
    switch (lua_gettop(L))
    {
    case 0: generator.seed(std::random_device{}()); return 0;
    case 1: generator.seed(static_cast<u32>(luaL_checkint(L, 1))); return 0;
    }
    return luaL_error(L, "math_randomseed: wrong number of arguments");
}

int math_random(lua_State* L)
{
    switch (lua_gettop(L))
    {
    case 0: lua_pushnumber(L, std::uniform_real_distribution<float>()(generator)); return 1;
    case 1:
    {
        const int most = luaL_checkint(L, 1);
        luaL_argcheck(L, 1 <= most, 1, "interval is empty");
        lua_pushinteger(L, random_in_range(1, most));
        return 1;
    }
    case 2:
    {
        const int least = luaL_checkint(L, 1), most = luaL_checkint(L, 2);
        luaL_argcheck(L, least <= most, 2, "interval is empty");
        lua_pushinteger(L, random_in_range(least, most));
        return 1;
    }
    }
    return luaL_error(L, "wrong number of arguments");
}

template <bool Front, bool Back>
int string_trim(lua_State* L)
{
    constexpr pcstr kBlanks = " \t\n\v\f\r";
    size_t size;
    const pcstr whole = luaL_checklstring(L, 1, &size);
    std::string_view text(whole, size);
    if (Front)
        text.remove_prefix(std::min(text.find_first_not_of(kBlanks), text.size()));
    if (Back)
        text.remove_suffix(text.size() - (text.find_last_not_of(kBlanks) + 1));
    lua_pushlstring(L, text.data(), text.size());
    return 1;
}

// The first word.
int string_trim_word(lua_State* L)
{
    std::string_view text = luaL_checkstring(L, 1);
    text.remove_prefix(std::min(text.find_first_not_of(' '), text.size()));
    text = text.substr(0, text.find(' '));
    lua_pushlstring(L, text.data(), text.size());
    return 1;
}

// The keys of a table, or its values, in a list.
template <int Which>
int table_list(lua_State* L)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_newtable(L);
    const int list = lua_gettop(L);
    lua_pushnil(L);
    for (int i = 1; lua_next(L, 1); ++i)
    {
        lua_pushvalue(L, Which);
        lua_rawseti(L, list, i);
        lua_pop(L, 1);
    }
    return 1;
}

int count(lua_State* L)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    int entries = 0;
    lua_pushnil(L);
    for (; lua_next(L, 1); lua_pop(L, 1))
        ++entries;
    return entries;
}

int table_size(lua_State* L)
{
    lua_pushinteger(L, count(L));
    return 1;
}

// A key and its value; nothing for an empty table.
int table_random(lua_State* L)
{
    const int entries = count(L);
    if (!entries)
        return 0;
    lua_pushnil(L);
    for (int left = random_in_range(1, entries); lua_next(L, 1); lua_pop(L, 1))
    {
        if (!--left)
            return 2;
    }
    return 0;
}

int log_lines(lua_State* L)
{
    for (int i = 1, lines = lua_gettop(L); i <= lines; ++i)
        Log(luaL_checkstring(L, i));
    return 0;
}

// The lines of the log go into a file of the script's as well, each after its time.
int set_log(lua_State* L)
{
    static std::ofstream file;
    static string64 format;
    if (file.is_open())
        return 0;
    const int arguments = lua_gettop(L);
    if (arguments != 1 && arguments != 2)
        return luaL_error(L, "SetLog: wrong number of arguments");
    const pcstr name = luaL_checkstring(L, 1);
    xr_strcpy(format, luaL_optstring(L, 2, "[%x %X]\t"));
    file.open(name);
    if (!file.is_open())
    {
        Msg("! SetLog: cannot open the file [%s]", name);
        return 0;
    }
    SetLogCB({[](void*, pcstr line)
    {
        const std::tm now = Platform::local_time(time(nullptr));
        string128 when;
        const size_t length = std::strftime(when, std::size(when), format, &now);
        file << std::string_view(when, length) << line << std::endl;
    }, nullptr});
    return 0;
}

void add_to(lua_State* L, const pcstr library, const std::initializer_list<luaL_Reg> functions)
{
    lua_getglobal(L, library);
    for (const auto& [name, function] : functions)
    {
        lua_pushcfunction(L, function);
        lua_setfield(L, -2, name);
    }
    lua_pop(L, 1);
}

int replace_random(lua_State* L)
{
    add_to(L, LUA_MATHLIBNAME, {{"random", math_random}, {"randomseed", math_randomseed}});
    return 0;
}
} // namespace

void open_script_libraries(lua_State* L)
{
    const int top = lua_gettop(L);
    lua_register(L, "RvP", replace_random);
    // Scripts written for Anomaly ask for the library by its name.
    constexpr luaL_Reg kNothing[]{{nullptr, nullptr}};
    luaL_register(L, "lua_extensions", kNothing);

    add_to(L, LUA_STRLIBNAME, {{"trim", string_trim<true, true>}, {"trim_l", string_trim<true, false>},
        {"trim_r", string_trim<false, true>}, {"trim_w", string_trim_word}});
    add_to(L, LUA_TABLIBNAME, {{"keys", table_list<-2>}, {"values", table_list<-1>}, {"size", table_size}, {"random", table_random}});
    lua_register(L, "log123", log_lines);
    lua_register(L, "SetLog", set_log);

    luaopen_lua_pack(L);
    luaopen_marshal(L);
    luaopen_lfs(L);
    lua_settop(L, top);
}
