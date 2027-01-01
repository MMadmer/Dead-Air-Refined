// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "script/mod_events_script.h"

#include "base/ModEvents.h"
#include "script/callback_names.h"
#include "xrEngine/IGame_Persistent.h"

namespace
{
// () -> { every event of the engine }
int event_names(lua_State* const L)
{
    lua_newtable(L);
    int count = 0;
    ModEvents::Hands::Names([&](const pcstr name) {
        lua_pushstring(L, name);
        lua_rawseti(L, -2, ++count);
    });
    return 1;
}

// () -> the table of the names of RegisterScriptCallback, with those of the engine in it | nil
int callback_names(lua_State* const L)
{
    // The first state of Lua is made before the console and the settings of the player are there, and runs no game.
    if (!g_pGamePersistent || !CallbackNames::Push(L))
        return 0;
    const int table = lua_gettop(L);
    ModEvents::Hands::Names([&](const pcstr name) { CallbackNames::Add(L, table, name); });
    return 1;
}

int event_heard(lua_State* const L)
{
    lua_pushboolean(L, ModEvents::Hands::Listen(luaL_checkstring(L, 1)));
    return 1;
}

// The dispatcher, once in a state: a module that could give another one would speak for the engine.
int events_to(lua_State* const L)
{
    luaL_checktype(L, 1, LUA_TFUNCTION);
    lua_settop(L, 1);
    ModEvents::Hands::Enter(L, luaL_ref(L, LUA_REGISTRYINDEX));
    return 0;
}

void bind(lua_State* const L)
{
    lua_register(L, "xms_native_event_names", &event_names);
    lua_register(L, "xms_native_callback_names", &callback_names);
    lua_register(L, "xms_native_event_heard", &event_heard);
    lua_register(L, "xms_native_events_to", &events_to);
}

constexpr pcstr lua = R"lua(
xms.events_api = 1
local log = xms_native_log
local heard = xms_native_event_heard
local names = xms_native_callback_names() or {} -- of RegisterScriptCallback
local handlers = {}                             -- name -> { entry, ... } in the order they are called in
local bridges = {}                              -- name of the game's scripts -> what brings it here
local engine, stock = {}, {}
for _, name in ipairs(xms_native_event_names()) do engine[name] = true end
for name in pairs(names) do stock[name] = true end

local DEPTH = 8 -- an event that is sent by what hears it
local depth = 0

local function place_of(fn)
    local info = debug.getinfo(fn, "S")
    return info and (info.short_src .. ":" .. tostring(info.linedefined)) or "?"
end

-- false: refused
local function call(entry, name, ...)
    local ok, answer = pcall(entry.fn, ...)
    if not ok then
        if not entry.failed then
            entry.failed = true
            local said, text = pcall(tostring, answer)
            log("! xms.events: " .. name .. " in " .. entry.where .. ": " .. (said and text or "an error without a text"))
        end
        return true
    end
    if answer ~= false then return true end
    if not entry.refused then
        entry.refused = true
        log("xms.events: " .. name .. " is refused by " .. entry.where)
    end
    return false
end

local function call_here(name, ...)
    local list = handlers[name]
    if not list then return true end
    for i = 1, #list do
        local entry = list[i]
        if not entry.gone and not call(entry, name, ...) then return false end
    end
    return true
end

-- A global of a mod older than the events, that hands the name on to the classic mods itself: the engine leaves them to it.
local hands_on = { npc_on_before_hit = "CAI_Stalker__BeforeHitCallback" }

local classic = {} -- function or userdata -> entry
local function call_classic(name, ...)
    local list = names[name]
    if not list or (hands_on[name] and rawget(_G, hands_on[name]) ~= nil) then return true end
    local now = {}
    for listener in pairs(list) do
        if listener ~= bridges[name] then now[#now + 1] = listener end
    end
    for i = 1, #now do
        local listener = now[i]
        local entry = classic[listener]
        if not entry then
            local fn = listener
            if type(fn) ~= "function" then
                fn = function(event, ...) if listener[event] then return listener[event](listener, ...) end end
            end
            entry = { fn = fn, where = type(listener) == "function" and place_of(listener) or "an object of a script" }
            classic[listener] = entry
        end
        local allowed
        if entry.fn == listener then allowed = call(entry, name, ...) else allowed = call(entry, name, name, ...) end
        if not allowed then return false end
    end
    return true
end

local function deliver(name, ...)
    if depth >= DEPTH then
        log("! xms.events: " .. name .. " is sent from within itself more than " .. DEPTH .. " times")
        return true
    end
    depth = depth + 1
    local allowed = call_here(name, ...) and call_classic(name, ...)
    depth = depth - 1
    return allowed
end

xms_native_events_to(deliver)
xms_native_events_to = nil

-- A classic mod listens to the engine by RegisterScriptCallback: the table of the name says so.
for name in pairs(engine) do
    local list = names[name]
    if list then
        if next(list) ~= nil then heard(name) end
        setmetatable(list, { __newindex = function(t, key, value) rawset(t, key, value) heard(name) end })
    end
end

local function reach(name)
    if engine[name] then
        heard(name)
    elseif names[name] and not bridges[name] then
        bridges[name] = function(...) call_here(name, ...) end
        names[name][bridges[name]] = true
    end
end

local function of_module(name) return type(name) == "string" and string.find(name, "^[%w_%-]+%.[%w_%.]+$") ~= nil end

xms.events = {}

-- fn(...) is called when it happens; false from it refuses what may be refused. A lower opts.priority is called earlier.
-- Returns a handle with :remove().
function xms.events.on(name, fn, opts)
    if type(name) ~= "string" or type(fn) ~= "function" then
        log("! xms.events.on: a name and a function are needed")
        return nil
    end
    local entry = { fn = fn, priority = tonumber(opts and opts.priority) or 0, where = place_of(fn) }
    -- a list that is being gone through stays as it is
    local list = {}
    for _, other in ipairs(handlers[name] or {}) do list[#list + 1] = other end
    local slot = #list + 1
    for i = 1, #list do
        if list[i].priority > entry.priority then slot = i break end
    end
    table.insert(list, slot, entry)
    handlers[name] = list
    reach(name)
    return { remove = function() xms.events.off(name, fn) end }
end

function xms.events.off(name, fn)
    local list = {}
    for _, other in ipairs(handlers[name] or {}) do
        if other.fn == fn then other.gone = true else list[#list + 1] = other end
    end
    handlers[name] = #list > 0 and list or nil
end

local function may_send(name)
    if of_module(name) and not engine[name] and not stock[name] then return true end
    log("! xms.events.send: [" .. tostring(name) .. "] is no name of a module: <module>.<event>")
    return false
end

function xms.events.send(name, ...) if may_send(name) then deliver(name, ...) end end
-- false: somebody refused
function xms.events.ask(name, ...) return not may_send(name) or deliver(name, ...) end

-- A name for RegisterScriptCallback and SendScriptCallback, as AddScriptCallback of Anomaly makes one.
function xms.events.declare(name)
    if type(name) ~= "string" or name == "" then return end
    if not names[name] then names[name] = {} end
    if handlers[name] then reach(name) end
end

-- () -> { the events the engine tells }
xms.events.names = xms_native_event_names
)lua";
} // namespace

const ModApi::Part ModApi::events{"events", &bind, lua};
