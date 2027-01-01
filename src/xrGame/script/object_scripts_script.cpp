// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "script/object_scripts_script.h"

#include "object/parts/script_part.h"

namespace
{
// The dispatcher, once in a state: a module that could give another one would stand between the objects and all the rest.
int objects_to(lua_State* const L)
{
    luaL_checktype(L, 1, LUA_TFUNCTION);
    lua_settop(L, 1);
    Parts::Script::Enter(L, luaL_ref(L, LUA_REGISTRYINDEX));
    return 0;
}

void bind(lua_State* const L) { lua_register(L, "xms_native_objects_to", &objects_to); }

constexpr pcstr lua = R"lua(
xms.objects_api = 1
xms.classes_api = 1 -- [classes] of mod.ltx (run/module_classes.cpp)
local log = xms_native_log
local BITS = { think = 1, hit = 2, can_be_taken = 4 } -- Parts::Script::Moment
local REFUSES = 8
local FAILURES = 3    -- of one table at one object, and it is switched off there
local DEPTH = 8       -- a hit that is dealt by what answers a hit
local LONGEST = 60000 -- milliseconds between two turns of think
local here = {}       -- id of an object -> what its tables have there, in the order of the section
local said = {}
local depth = 0

local function say(key, text)
    if said[key] then return end
    said[key] = true
    log("! xms.objects: " .. text)
end

-- The script is loaded when it is first asked for. (What is global is no table of the script.)
local function methods_of(name)
    local script, key = string.match(name, "^([%w_]+)%.([%w_]+)$")
    local space = script and _G[script]
    local found = type(space) == "table" and rawget(space, key)
    return type(found) == "table" and found or nil
end

local function field(self, key) return self[key] end
local function read(one, key)
    local ok, value = pcall(field, one.self, key)
    return ok and value or nil
end

local function run(self, moment, ...)
    local fn = self[moment]
    if type(fn) == "function" then return fn(self, ...) end
end

-- What the method answers; nil as well when there is none, or when it fails.
local function call(list, one, moment, ...)
    if one.off then return nil end
    local ok, answer = pcall(run, one.self, moment, ...)
    if ok then return answer end
    say(one.name .. ":" .. moment, one.name .. ":" .. moment .. " at [" .. list.section .. "]: " .. tostring(answer))
    one.failures = one.failures + 1
    if one.failures >= FAILURES then
        one.off, list.stale = true, true
        say(one.name, one.name .. " has failed " .. FAILURES .. " times at one [" .. list.section ..
            "] and is switched off there; of the next ones nothing is said")
    end
    return nil
end

local function mask_of(list)
    local mask = 0
    for moment, bit in pairs(BITS) do
        for i = 1, #list do
            if not list[i].off and type(read(list[i], moment)) == "function" then
                mask = mask + bit
                break
            end
        end
    end
    return mask
end

local function period_of(list, one)
    local period = read(one, "period")
    if period == nil then return 0 end
    if type(period) == "number" and period >= 0 then return math.min(period, LONGEST) end
    say(one.name .. ".period", "[" .. list.section .. "] " .. one.name .. ".period: milliseconds are meant, 0 to " .. LONGEST)
    return 0
end

local function spawned(id, object, section, names)
    local list = { section = section }
    for name in string.gmatch(names, "%S+") do
        local ok, methods = pcall(methods_of, name)
        if ok and methods then
            local self = setmetatable({ object = object, id = id, section = section }, { __index = methods })
            list[#list + 1] = { name = name, self = self, failures = 0, waited = 0 }
        else
            say(name .. "?", "[" .. section .. "] part_scripts: there is no table [" .. name .. "]")
        end
    end
    here[id] = #list > 0 and list or nil
    for i = 1, #list do call(list, list[i], "spawned") end
    for i = 1, #list do list[i].period = period_of(list, list[i]) end
    list.stale, list.mask = nil, mask_of(list)
    return list.mask
end

local function leaving(id, list)
    for i = 1, #list do call(list, list[i], "leaving") end
    here[id] = nil
    for i = 1, #list do list[i].self.object = nil end
    return 0
end

local function think(list, dt)
    for i = 1, #list do
        local one = list[i]
        one.waited = one.waited + dt
        if one.waited >= one.period then
            local waited = one.waited
            one.waited = 0
            call(list, one, "think", waited)
        end
    end
end

local function told(list, moment, ...)
    if moment == "think" then think(list, ...) return false end
    local refuses = false
    for i = 1, #list do
        if call(list, list[i], moment, ...) == false then refuses = moment == "can_be_taken" end
    end
    return refuses
end

xms_native_objects_to(function(moment, id, ...)
    if moment == "spawned" then return spawned(id, ...) end
    local list = here[id]
    if not list then return 0 end
    if moment == "leaving" then return leaving(id, list) end
    -- (Somebody's own spawned() may deal a hit before the rest is ready.)
    if not list.mask then return 0 end
    if depth >= DEPTH then
        say("depth", moment .. " at [" .. list.section .. "] comes out of itself more than " .. DEPTH .. " times")
        return list.mask
    end
    depth = depth + 1
    local refuses = told(list, moment, ...)
    depth = depth - 1
    if list.stale then list.stale, list.mask = nil, mask_of(list) end
    return refuses and list.mask + REFUSES or list.mask
end)
xms_native_objects_to = nil

xms.objects = {}

-- What the table has at an object that is there, given by itself or by its id; nil when it has nothing there.
function xms.objects.script(object, name)
    local id = type(object) == "number" and object or object and object:id()
    for _, one in ipairs(id and here[id] or {}) do
        if one.name == name and not one.off then return one.self end
    end
    return nil
end
)lua";
} // namespace

const ModApi::Part ModApi::objects{"objects", &bind, lua};
