// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "creature/smart_cover_entry.h"

namespace smart_cover::detail
{
entry::entry(luabind::object table, shared_str name, xr_string place)
    : m_table(std::move(table)), m_name(std::move(name)), m_place(std::move(place))
{
}

void entry::lacks(pcstr kind, pcstr key) const { Msg("! %s has no %s [%s]", m_place.c_str(), kind, key); }

bool entry::has(pcstr key) const
{
    const luabind::object value = m_table[key];
    return (luabind::type(value) != LUA_TNIL);
}

std::optional<float> entry::number(pcstr key, float min_threshold, float max_threshold) const
{
    const luabind::object value = m_table[key];
    if (luabind::type(value) != LUA_TNUMBER)
    {
        lacks("number", key);
        return (std::nullopt);
    }

    const float result = luabind::object_cast<float>(value);
    if (result < min_threshold || result > max_threshold)
        Msg("~ %s: [%s] = %g is out of [%g, %g]", m_place.c_str(), key, result, min_threshold, max_threshold);
    return (result);
}

std::optional<Fvector> entry::vector(pcstr key) const
{
    const luabind::object value = m_table[key];
    const auto result = luabind::object_cast_nothrow<Fvector>(value, std::optional<Fvector>());
    if (!result)
        lacks("vector", key);
    return (result);
}

std::optional<Fvector> entry::direction(pcstr key) const
{
    auto result = vector(key);
    if (!result)
        return (result);

    if (result->square_magnitude() < EPS_L)
    {
        Msg("! %s: [%s] is no direction", m_place.c_str(), key);
        result->set(0.f, 0.f, 1.f);
    }
    else
        result->normalize();
    return (result);
}

shared_str entry::string(pcstr key) const
{
    const luabind::object value = m_table[key];
    if (luabind::type(value) != LUA_TSTRING)
    {
        lacks("string", key);
        return {};
    }
    return (luabind::object_cast<LPCSTR>(value));
}

std::optional<entry> entry::table(pcstr key) const
{
    const luabind::object value = m_table[key];
    if (luabind::type(value) != LUA_TTABLE)
    {
        lacks("table", key);
        return (std::nullopt);
    }
    return (entry(value, key, m_place + "." + key));
}

xr_vector<entry> entry::tables() const
{
    xr_vector<entry> result;
    for (luabind::iterator i(m_table), e; i != e; ++i)
    {
        const luabind::object key = i.key();
        const luabind::object value = *i;

        shared_str name;
        xr_string place = m_place;
        if (luabind::type(key) == LUA_TSTRING)
        {
            name = luabind::object_cast<LPCSTR>(key);
            place.append(".").append(name.c_str());
        }
        else if (luabind::type(key) == LUA_TNUMBER)
            place.append("[").append(std::to_string(luabind::object_cast<int>(key)).c_str()).append("]");

        if (luabind::type(value) == LUA_TTABLE)
            result.emplace_back(value, std::move(name), std::move(place));
        else
            Msg("! %s is no table", place.c_str());
    }
    return (result);
}

xr_vector<shared_str> entry::strings() const
{
    xr_vector<shared_str> result;
    for (luabind::iterator i(m_table), e; i != e; ++i)
    {
        const luabind::object value = *i;
        if (luabind::type(value) == LUA_TSTRING)
            result.emplace_back(luabind::object_cast<LPCSTR>(value));
        else
            Msg("! %s holds what is no string", m_place.c_str());
    }
    return (result);
}
} // namespace smart_cover::detail
