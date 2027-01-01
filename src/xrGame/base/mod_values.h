// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the script of a module gives to a native function of a Part (base/ModApi.h), read without an error of Lua.
#pragma once

#include "xrScriptEngine/script_engine.hpp"

#include <optional>
#include <set>
#include <string>
#include <string_view>

namespace ModValues
{
// Nothing for what is no string, an empty one, or one longer than that.
std::optional<std::string_view> Text(lua_State* L, int at, size_t longest = 128);
// Nothing for what is no number, or no finite one.
std::optional<float> Number(lua_State* L, int at);
// { a, b, c }
std::optional<Fvector> Three(lua_State* L, int at);

// What was given wrong, a line of the log each. Every text is told once in a state of Lua: a module asks every frame.
class Complaints
{
public:
    static constexpr size_t most = 64;

    explicit Complaints(pcstr part) : m_part(part) {}
    void Tell(std::string_view owner, std::string_view what);
    void Clear() { m_told.clear(); }

private:
    pcstr m_part;
    std::set<std::string> m_told;
};
} // namespace ModValues
