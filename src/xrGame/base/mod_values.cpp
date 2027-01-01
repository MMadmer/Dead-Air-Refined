// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "base/mod_values.h"

#include <format>

namespace ModValues
{
std::optional<std::string_view> Text(lua_State* const L, const int at, const size_t longest)
{
    if (lua_type(L, at) != LUA_TSTRING)
        return {};
    size_t length = 0;
    const pcstr text = lua_tolstring(L, at, &length);
    if (!length || length > longest)
        return {};
    return std::string_view(text, length);
}

std::optional<float> Number(lua_State* const L, const int at)
{
    if (lua_type(L, at) != LUA_TNUMBER)
        return {};
    const float number = float(lua_tonumber(L, at));
    return std::isfinite(number) ? std::optional(number) : std::nullopt;
}

std::optional<Fvector> Three(lua_State* const L, const int at)
{
    if (lua_type(L, at) != LUA_TTABLE)
        return {};
    Fvector three{};
    for (int i = 0; i < 3; ++i)
    {
        lua_rawgeti(L, at, i + 1);
        const auto number = Number(L, -1);
        lua_pop(L, 1);
        if (!number)
            return {};
        three[i] = *number;
    }
    return three;
}

void Complaints::Tell(const std::string_view owner, const std::string_view what)
{
    if (m_told.size() >= most || !m_told.insert(std::format("{}: {}", owner, what)).second)
        return;
    Msg("! %s: %.*s: %.*s", m_part, int(owner.size()), owner.data(), int(what.size()), what.data());
    if (m_told.size() == most)
        Msg("! %s: these are %zu complaints, the rest is not told", m_part, most);
}
} // namespace ModValues
