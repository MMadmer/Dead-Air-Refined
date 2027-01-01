// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "script/mod_weapons_script.h"

#include "base/alife_space.h"
#include "base/combat/WeaponStats.h"
#include "base/mod_values.h"
#include "item/Weapon.h"
#include "level/Level_Bullet_Manager.h"
#include "level/script_bullets.h"
#include "object/GameObject.h"
#include "object/Level.h"
#include "object/script_game_object.h"
#include "xrEngine/ObjectRef.h"

#include <format>

namespace BulletsPart
{
namespace
{
ModValues::Complaints s_complaints{"xms.bullets"};

constexpr float farthest = 10000.f;

CScriptGameObject* object_in(const luabind::object& shot, const pcstr key)
{
    const luabind::object given = shot[key];
    return luabind::object_cast_nothrow<CScriptGameObject*>(given, static_cast<CScriptGameObject*>(nullptr));
}

std::optional<Fvector> vector_in(const luabind::object& shot, const pcstr key)
{
    const luabind::object given = shot[key];
    if (luabind::type(given) != LUA_TUSERDATA)
        return {};
    const auto read = luabind::object_cast_nothrow<Fvector>(given, std::optional<Fvector>());
    return read && _valid(*read) ? read : std::nullopt;
}

pcstr text_in(const luabind::object& shot, const pcstr key)
{
    const luabind::object given = shot[key];
    return luabind::type(given) == LUA_TSTRING ? luabind::object_cast<pcstr>(given) : nullptr;
}

// A number that is left out, or is none, leaves what there is.
void take_number(const luabind::object& shot, const pcstr by, const pcstr key, float& number)
{
    const luabind::object given = shot[key];
    const int type = luabind::type(given);
    if (type == LUA_TNIL)
        return;
    const float read = type == LUA_TNUMBER ? luabind::object_cast<float>(given) : 0.f;
    if (type == LUA_TNUMBER && std::isfinite(read))
        number = read;
    else
        s_complaints.Tell(by, std::format("{} is no number", key));
}

void take_gun(ScriptShot& shot, const pcstr section)
{
    const CInifile& ini = *pSettings;
    const auto take = [&](float& number, const pcstr key) {
        const float read = ini.read_if_exists<float>(section, key, number);
        if (std::isfinite(read))
            number = read;
    };
    take(shot.speed, "bullet_speed");
    take(shot.impulse, "hit_impulse");
    take(shot.distance, "fire_distance");
    take(shot.air_resistance, "air_resistance_factor");
    take(shot.spread, "fire_dispersion_base");
    if (ini.line_exist(section, "hit_power"))
    {
        const float power = combat::read_hit_power(ini.r_string_wb(section, "hit_power").c_str())[combat::master];
        if (std::isfinite(power))
            shot.power = power;
    }
}

void take_gun(ScriptShot& shot, const CWeapon& weapon)
{
    const combat::WeaponStats& stats = weapon.Stats();
    shot.weapon = weapon.ID();
    shot.speed = stats.bullet_speed;
    shot.power = stats.hit_power[combat::master];
    shot.impulse = stats.hit_impulse;
    shot.distance = stats.distance;
    shot.air_resistance = stats.air_resistance;
    shot.spread = rad2deg(stats.dispersion);
}

// (shot, whose it is) -> its number, or a text: why it is not fired
luabind::object fire(lua_State* const L, const luabind::object& shot, const pcstr by)
{
    const auto refused = [L](const pcstr why) { return luabind::object(L, why); };

    const CScriptGameObject* const owner = object_in(shot, "owner");
    const ObjectHandle who = owner ? handle_of(&owner->object()) : ObjectHandle{};
    if (!who || !g_pGameLevel)
        return refused("owner: an object that is online is needed");
    const auto from = vector_in(shot, "from");
    if (!from || from->magnitude() > farthest)
        return refused("from: a vector is needed, a place of the level");
    const auto ahead = vector_in(shot, "dir");
    if (!ahead || ahead->magnitude() < EPS || ahead->magnitude() > farthest)
        return refused("dir: a vector of some length is needed");
    const pcstr ammo = text_in(shot, "ammo");
    if (!ammo)
        return refused("ammo: a section is needed");
    if (const pcstr flaw = ScriptBullets::flaw(ammo))
        return refused(std::format("ammo [{}]: {}", ammo, flaw).c_str());

    ScriptShot asked{.from = *from, .ahead = *ahead, .ammo = ammo, .owner = who};
    if (const pcstr gun = text_in(shot, "gun"))
    {
        if (pSettings->section_exist(gun))
            take_gun(asked, gun);
        else
            s_complaints.Tell(by, std::format("gun: there is no section [{}]", gun));
    }
    if (const CScriptGameObject* const held = object_in(shot, "weapon"))
    {
        if (const CWeapon* const weapon = smart_cast<const CWeapon*>(&held->object()))
            take_gun(asked, *weapon);
        else
            s_complaints.Tell(by, "weapon: the object is no weapon");
    }

    take_number(shot, by, "speed", asked.speed);
    take_number(shot, by, "power", asked.power);
    take_number(shot, by, "impulse", asked.impulse);
    take_number(shot, by, "distance", asked.distance);
    take_number(shot, by, "air_resistance", asked.air_resistance);
    take_number(shot, by, "spread", asked.spread);
    float count = 0.f;
    take_number(shot, by, "count", count);
    asked.count = u32(clampr(count, 0.f, float(g_script_bullets->bullets_most)));
    if (const luabind::object tracer = shot["tracer"]; luabind::type(tracer) == LUA_TBOOLEAN)
        asked.tracer = luabind::object_cast<bool>(tracer);

    const u32 number = Level().BulletManager().Scripted().fire(std::move(asked), by);
    return number ? luabind::object(L, number) : refused("too many bullets at once");
}

void bind(lua_State* const L)
{
    using namespace luabind;
    s_complaints.Clear();
    module(L)
    [
        def("xms_native_bullet_fire", &fire)
    ];
}

constexpr pcstr lua = R"lua(
xms.bullets_api = 1
xms.bullets = {}
local log = xms_native_log
local fire, getinfo = xms_native_bullet_fire, debug.getinfo

-- The module whose script asks: each has a number of bullets a second of its own.
local function asking()
    for level = 3, 16 do
        local info = getinfo(level, "S")
        if not info then break end
        local id = string.match(info.source or "", "^@mods/([^/]+)/")
        if id then return id end
    end
    return "scripts"
end

local told, count = {}, 0

-- A shot from `from` along `dir` with a round of the section `ammo`, for which `owner` answers. Returns the number of
-- the shot, which the event "bullet_hit" gives first, or nil and why there is none.
function xms.bullets.fire(shot)
    local by = asking()
    local ok, answer
    if type(shot) == "table" then
        ok, answer = pcall(fire, shot, by)
        if ok and type(answer) == "number" then return answer end
    else
        answer = "a table is needed"
    end
    answer = tostring(answer)
    local line = "! xms.bullets.fire: " .. by .. ": " .. answer
    if not told[line] and count < 64 then
        told[line], count = true, count + 1
        log(line)
    end
    return nil, answer
end
)lua";
} // namespace
} // namespace BulletsPart

const ModApi::Part ModApi::bullets{"bullets", &BulletsPart::bind, BulletsPart::lua};
