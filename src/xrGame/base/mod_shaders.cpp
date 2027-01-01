// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "base/mod_shaders.h"

#include "base/mod_values.h"
#include "xrEngine/ShaderNumbers.h"

#include <algorithm>
#include <format>
#include <map>

namespace ModShaders
{
namespace
{
constexpr ptrdiff_t most_of_owner = 32;
constexpr float farthest = 1e6f;

struct Held
{
    std::string owner;
    u32 slot;
};
std::map<std::string, Held, std::less<>> s_held; // by the name of the number
ModValues::Complaints s_complaints{"xms.shaders"};

// (owner, name, x [, y [, z [, w]]]) -> whether the number is taken
int set(lua_State* const L)
{
    const auto owner = ModValues::Text(L, 1);
    const auto name = ModValues::Text(L, 2);
    const auto refuse = [&](const std::string_view why) {
        s_complaints.Tell(owner.value_or("?"), why);
        lua_pushboolean(L, false);
        return 1;
    };
    if (!owner)
        return refuse("set: the owner is the id of the module, a string");
    if (!name || !ShaderNumbers::IsName(*name))
        return refuse(std::format("set: '{}' is no name, which is up to {} of a-z, 0-9 and _", name.value_or(""), ShaderNumbers::longest_name));

    Fvector4 value{};
    for (int i = 0; i < 4; ++i)
    {
        if (i && lua_isnoneornil(L, 3 + i))
            continue;
        const auto number = ModValues::Number(L, 3 + i);
        if (!number)
            return refuse(std::format("set: {} is given what is no number", *name));
        value[i] = std::clamp(*number, -farthest, farthest);
    }

    auto held = s_held.find(*name);
    if (held == s_held.end())
    {
        if (std::count_if(s_held.begin(), s_held.end(), [&](const auto& other) { return other.second.owner == *owner; }) >= most_of_owner)
            return refuse(std::format("set: {} is not taken, a module has {} numbers at most", *name, most_of_owner));
        const auto slot = ShaderNumbers::Slot(*name);
        if (!slot)
            return refuse(std::format("set: {} is not taken, there are {} numbers of all modules at most", *name, ShaderNumbers::most));
        held = s_held.emplace(*name, Held{std::string(*owner), *slot}).first;
    }
    else if (held->second.owner != *owner)
        return refuse(std::format("set: {} belongs to {}", *name, held->second.owner));
    ShaderNumbers::Set(held->second.slot, value);
    lua_pushboolean(L, true);
    return 1;
}

// (owner): its numbers are zero, and their names are free
int clear(lua_State* const L)
{
    if (const auto owner = ModValues::Text(L, 1))
        std::erase_if(s_held, [&](const auto& held) {
            const bool gone = held.second.owner == *owner;
            if (gone)
                ShaderNumbers::Set(held.second.slot, {});
            return gone;
        });
    return 0;
}

void bind(lua_State* const L)
{
    s_held.clear();
    s_complaints.Clear();
    ShaderNumbers::Forget();
    lua_register(L, "xms_native_shader_number", &set);
    lua_register(L, "xms_native_shader_numbers_clear", &clear);
}

constexpr pcstr lua = R"lua(
xms.shaders_api = 1
xms.shaders = { set = xms_native_shader_number, clear = xms_native_shader_numbers_clear }
)lua";
} // namespace
} // namespace ModShaders

const ModApi::Part ModApi::shaders{"shaders", &ModShaders::bind, ModShaders::lua};
