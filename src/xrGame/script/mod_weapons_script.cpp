// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "script/mod_weapons_script.h"

#include "base/combat/WeaponModifiers.h"
#include "base/mod_values.h"
#include "item/Weapon.h"
#include "object/script_game_object.h"

#include <format>

namespace WeaponsPart
{
namespace
{
ModValues::Complaints s_complaints{"xms.weapons"};

CWeapon* weapon_of(const CScriptGameObject* const object)
{
    return object ? smart_cast<CWeapon*>(&object->object()) : nullptr;
}

// Of a table every pair is a change; of a section whatever an upgrade's would be read for, the rest is its author's.
combat::StatModifier changes_of(lua_State* const L, const pcstr owner, const luabind::object& from)
{
    combat::StatModifier modifier;
    const auto take = [&](const pcstr name, const pcstr text) {
        xr_string why;
        if (!modifier.add(name, text, why))
            s_complaints.Tell(owner, std::format("{} = {}: {}", name, text, why.c_str()));
    };

    if (luabind::type(from) == LUA_TSTRING)
    {
        const pcstr section = luabind::object_cast<pcstr>(from);
        if (!pSettings->section_exist(section))
        {
            s_complaints.Tell(owner, std::format("there is no section [{}]", section));
            return modifier;
        }
        for (const combat::StatKey& key : combat::stat_keys())
        {
            const pcstr text = pSettings->read_if_exists<pcstr>(section, key.name, nullptr);
            if (key.read && text && text[0])
                take(key.name, text);
        }
        return modifier;
    }

    const int top = lua_gettop(L);
    from.push(L);
    for (lua_pushnil(L); lua_next(L, -2); lua_pop(L, 1))
    {
        const bool named = lua_type(L, -2) == LUA_TSTRING;
        const pcstr name = named ? lua_tostring(L, -2) : "?";
        if (named && lua_isboolean(L, -1))
            take(name, lua_toboolean(L, -1) ? "true" : "false");
        else if (named && lua_isstring(L, -1))
            take(name, lua_tostring(L, -1));
        else
            s_complaints.Tell(owner, std::format("{}: a change is a name and a number", name));
    }
    lua_settop(L, top);
    return modifier;
}

bool modify(
    lua_State* const L, const CScriptGameObject* const object, const pcstr owner, const luabind::object& changes)
{
    CWeapon* const weapon = weapon_of(object);
    if (!weapon)
    {
        s_complaints.Tell(owner, "the object is no weapon");
        return false;
    }

    combat::StatModifier modifier = changes_of(L, owner, changes);
    if (modifier.empty())
    {
        weapon->ClearModifier(owner);
        return false;
    }
    if (weapon->SetModifier(owner, std::move(modifier)))
        return true;
    s_complaints.Tell(owner, std::format("{} others change that weapon already", combat::WeaponModifiers::most_owners));
    return false;
}

bool restore(const CScriptGameObject* const object, const pcstr owner)
{
    CWeapon* const weapon = weapon_of(object);
    return weapon && weapon->ClearModifier(owner);
}

// nil for what is no weapon and for a name that is not there
luabind::object stat(lua_State* const L, const CScriptGameObject* const object, const pcstr name)
{
    const CWeapon* const weapon = weapon_of(object);
    const combat::StatKey* const key = combat::find_stat_key(name);
    return weapon && key && key->read ? luabind::object(L, key->of(weapon->Stats())) : luabind::object();
}

luabind::object stats(lua_State* const L, const CScriptGameObject* const object)
{
    const CWeapon* const weapon = weapon_of(object);
    if (!weapon)
        return luabind::object();
    luabind::object list = luabind::newtable(L);
    for (const combat::StatKey& key : combat::stat_keys())
    {
        if (key.read)
            list[key.name] = key.of(weapon->Stats());
    }
    return list;
}

void bind(lua_State* const L)
{
    using namespace luabind;
    s_complaints.Clear();
    module(L)
    [
        def("xms_native_weapon_modify", &modify),
        def("xms_native_weapon_restore", &restore),
        def("xms_native_weapon_stat", &stat),
        def("xms_native_weapon_stats", &stats)
    ];
}

constexpr pcstr lua = R"lua(
xms.weapons_api = 1
xms.weapons = {}
local log = xms_native_log
local modify, restore = xms_native_weapon_modify, xms_native_weapon_restore
local stat, stats = xms_native_weapon_stat, xms_native_weapon_stats

local failed = {}
-- What a native function answers; nil when it cannot, and the log says so once for a function.
local function answer(name, ok, value)
    if ok then return value end
    if not failed[name] then
        failed[name] = true
        log("! xms.weapons." .. name .. ": " .. tostring(value))
    end
    return nil
end

local function named(owner) return type(owner) == "string" and owner ~= "" end

-- The changes an owner asks of a weapon, in the place of those it asked for before: { rpm = "*0.8", hit_impulse = 20 }
-- or the name of a section. True: they are in force; what was wrong in them is in the log and left out.
function xms.weapons.set_modifier(weapon, owner, changes)
    local kind = type(changes)
    if type(weapon) ~= "userdata" or not named(owner) or (kind ~= "table" and kind ~= "string") then
        return answer("set_modifier", false, "a weapon, the name of an owner and a table or a section are needed") or false
    end
    return answer("set_modifier", pcall(modify, weapon, owner, changes)) or false
end

-- True: the owner had changes on that weapon, and they are gone.
function xms.weapons.clear_modifier(weapon, owner)
    if type(weapon) ~= "userdata" or not named(owner) then
        return answer("clear_modifier", false, "a weapon and the name of an owner are needed") or false
    end
    return answer("clear_modifier", pcall(restore, weapon, owner)) or false
end

-- A number as it is now, with the upgrades and every change; nil for no weapon and for no such number.
function xms.weapons.stat(weapon, name)
    if type(weapon) ~= "userdata" or type(name) ~= "string" then return nil end
    return answer("stat", pcall(stat, weapon, name))
end

-- All of them by their names, nil for no weapon.
function xms.weapons.stats(weapon)
    if type(weapon) ~= "userdata" then return nil end
    return answer("stats", pcall(stats, weapon))
end
)lua";
} // namespace
} // namespace WeaponsPart

const ModApi::Part ModApi::weapons{"weapons", &WeaponsPart::bind, WeaponsPart::lua};
