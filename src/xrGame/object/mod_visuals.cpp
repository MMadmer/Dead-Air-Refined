// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "object/mod_visuals.h"

#include "base/mod_values.h"
#include "object/GameObject.h"
#include "object/Level.h"
#include "xrEngine/xr_object_list.h"

#include <algorithm>
#include <format>

namespace ModVisuals
{
namespace
{
constexpr float full_turn = 360.f;

ModValues::Complaints s_complaints{"xms.visuals"};

// By the id a script gives.
CGameObject* object_at(lua_State* const L, const int at)
{
    const auto id = ModValues::Number(L, at);
    if (!g_pGameLevel || !id || *id < 0.f || *id >= float(u16(-1)))
        return nullptr;
    CGameObject* const object = smart_cast<CGameObject*>(Level().Objects.net_Find(u16(*id)));
    return object && !object->getDestroy() ? object : nullptr;
}

shared_str shared(const std::string_view text) { return shared_str(std::string(text).c_str()); }

// (id, owner, visual, bone | nil, { pos, rot, scale, shadow } | nil) -> the number of it | nil
int hang(lua_State* const L)
{
    const auto owner = ModValues::Text(L, 2);
    const auto refuse = [&](const std::string_view why) {
        s_complaints.Tell(owner.value_or("?"), why);
        return 0;
    };
    if (!owner)
        return refuse("attach: the owner is the id of the module, a string");
    const auto asked = ModValues::Text(L, 3);
    const auto name = asked ? ModelName(*asked) : std::nullopt;
    if (!name)
        return refuse("attach: the model is a path within the folder of the models, as in the sections of the configs");

    CGameObject* const object = object_at(L, 1);
    IRenderVisual* const body = object ? object->Visual() : nullptr;
    if (!body)
        return refuse(std::format("attach: {} has no object of the level to hang on, or one that is not seen", *name));

    AttachedVisuals::Look look;
    look.visual = name->c_str();
    if (!lua_isnoneornil(L, 4))
    {
        const auto bone = ModValues::Text(L, 4);
        if (!bone)
            return refuse("attach: the bone is a string");
        string256 lower;
        xr_strcpy(lower, std::string(*bone).c_str());
        look.bone = xr_strlwr(lower);
        IKinematics* const bones = body->dcast_PKinematics();
        if (!bones || bones->LL_BoneID(look.bone) == BI_NONE)
            return refuse(std::format("attach: {} has no bone {}", object->cNameVisual().c_str(), lower));
    }
    ReadPlace(L, 5, look, [&](const std::string_view what) { s_complaints.Tell(*owner, what); });

    string_path file;
    if (!FS.exist(file, "$game_meshes$", name->c_str(), ".ogf"))
        return refuse(std::format("attach: there is no model {}", *name));
    const u32 number = object->make_attached_visuals().Hang(shared(*owner), look);
    if (!number)
        return refuse(std::format("attach: {} is not taken, an object has {} models at most", *name, g_hung_models->most));
    lua_pushnumber(L, number);
    return 1;
}

// (id, number) -> whether it was there
int take_off(lua_State* const L)
{
    const CGameObject* const object = object_at(L, 1);
    AttachedVisuals* const attached = object ? object->attached_visuals() : nullptr;
    lua_pushboolean(L, attached && lua_type(L, 2) == LUA_TNUMBER && attached->Remove(u32(lua_tonumber(L, 2))));
    return 1;
}

// (id, owner)
int clear(lua_State* const L)
{
    const CGameObject* const object = object_at(L, 1);
    AttachedVisuals* const attached = object ? object->attached_visuals() : nullptr;
    if (const auto owner = ModValues::Text(L, 2); owner && attached)
        attached->RemoveOf(shared(*owner));
    return 0;
}

void bind(lua_State* const L)
{
    s_complaints.Clear();
    lua_register(L, "xms_native_visual_hang", &hang);
    lua_register(L, "xms_native_visual_take_off", &take_off);
    lua_register(L, "xms_native_visuals_clear", &clear);
}

constexpr pcstr lua = R"lua(
xms.visuals_api = 1
local hang, take_off, clear = xms_native_visual_hang, xms_native_visual_take_off, xms_native_visuals_clear

local function id(object) return object:id() end
local function id_of(object)
    if type(object) == "number" then return object end
    local ok, number = pcall(id, object)
    return ok and number or nil
end

local function axes(v) return { v.x, v.y, v.z } end
local function plain(v)
    if type(v) ~= "userdata" then return v end
    local ok, three = pcall(axes, v)
    return ok and three or false
end

local attached = {}
attached.__index = attached
function attached:remove() return take_off(self.object, self.number) end

local visuals = {}
function visuals.attach(object, owner, visual, bone, place)
    if type(place) == "table" then
        place = { pos = plain(place.pos), rot = plain(place.rot), scale = place.scale, shadow = place.shadow }
    end
    local on = id_of(object)
    local number = hang(on, owner, visual, bone, place)
    return number and setmetatable({ object = on, number = number }, attached) or nil
end
function visuals.clear(object, owner) clear(id_of(object), owner) end
xms.visuals = visuals
)lua";
} // namespace

std::optional<std::string> ModelName(const std::string_view name)
{
    if (name.empty() || name.size() > 200 || name.find("..") != name.npos || name.find(':') != name.npos)
        return {};
    std::string plain;
    for (const char c : name)
        plain += c == '/' ? '\\' : c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c;
    if (plain.ends_with(".ogf"))
        plain.resize(plain.size() - 4);
    if (plain.empty() || plain.front() == '\\')
        return {};
    return plain;
}

void ReadPlace(lua_State* const L, const int at, AttachedVisuals::Look& look, const std::function<void(std::string_view)>& wrong)
{
    if (lua_isnoneornil(L, at))
        return;
    if (lua_type(L, at) != LUA_TTABLE)
        return wrong("attach: the place is a table { pos, rot, scale, shadow }");

    const auto three = [&](const pcstr key, const float most) {
        Fvector value{};
        lua_getfield(L, at, key);
        if (!lua_isnil(L, -1))
        {
            if (const auto given = ModValues::Three(L, lua_gettop(L)))
            {
                bool within = true;
                for (int i = 0; i < 3; ++i)
                {
                    const float number = (*given)[i];
                    value[i] = std::clamp(number, -most, most);
                    within = within && value[i] == number;
                }
                if (!within)
                    wrong(std::format("attach: {} is from {} to {}", key, -most, most));
            }
            else
                wrong(std::format("attach: {} is three finite numbers", key));
        }
        lua_pop(L, 1);
        return value;
    };
    const Fvector pos = three("pos", g_hung_models->farthest), turn = three("rot", full_turn);

    const float smallest = g_hung_models->smallest, largest = g_hung_models->largest;
    float scale = 1.f;
    lua_getfield(L, at, "scale");
    if (!lua_isnil(L, -1))
    {
        const auto given = ModValues::Number(L, -1);
        scale = std::clamp(given.value_or(1.f), smallest, largest);
        if (given != scale)
            wrong(std::format("attach: scale is a number from {} to {}", smallest, largest));
    }
    lua_pop(L, 1);

    lua_getfield(L, at, "shadow");
    look.shadow = lua_isnil(L, -1) || lua_toboolean(L, -1);
    lua_pop(L, 1);

    Fmatrix size;
    size.scale(scale, scale, scale);
    look.offset.setHPB(deg2rad(turn.x), deg2rad(turn.y), deg2rad(turn.z));
    look.offset.c.set(pos);
    look.offset.mulB_43(size);
}
} // namespace ModVisuals

const ModApi::Part ModApi::visuals{"visuals", &ModVisuals::bind, ModVisuals::lua};
