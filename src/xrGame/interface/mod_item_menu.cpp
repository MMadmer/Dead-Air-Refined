// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "interface/mod_item_menu.h"

#include "object/script_game_object.h"
#include "xrCore/Tuning.h"
#include "xrScriptEngine/script_engine.hpp"
#include "xrXms/xms_interface.h"

#include <utility>

namespace
{
struct ItemMenu
{
    u32 rows_most;
    void Read(const Tuning::Section& in) { in(rows_most, "rows_most"); }
};
const Tuning::Table<ItemMenu> g_menu{"engine_item_menu"};

struct Side
{
    lua_State* state{};
    int offer{LUA_NOREF}, choose{LUA_NOREF}; // functions in its registry
    xr_vector<mod_item_menu::Row>* asked{};  // while `offer` runs
};
Side s_side;

// { { module, name, action, caption | nil, when | nil, sections, kinds }, ... }
int declared_rows(lua_State* const L)
{
    const auto put = [L](const pcstr key, const xr_string& text) {
        if (text.empty())
            return;
        lua_pushlstring(L, text.c_str(), text.size());
        lua_setfield(L, -2, key);
    };
    lua_newtable(L);
    int count = 0;
    for (const XMS::ItemMenuRow& row : XMS::Interface().item_menu)
    {
        lua_newtable(L);
        put("module", row.module);
        put("name", row.name);
        put("action", row.action);
        put("caption", row.caption);
        put("when", row.when);
        put("sections", row.what.sections);
        put("kinds", row.what.kinds);
        lua_rawseti(L, -2, ++count);
    }
    return 1;
}

// (sections, kinds, section, kind) -> whether the filter takes the thing
int thing_fits(lua_State* const L)
{
    const XMS::ThingFilter what{luaL_checkstring(L, 1), luaL_checkstring(L, 2)};
    lua_pushboolean(L, what.Takes(luaL_checkstring(L, 3), luaL_checkstring(L, 4)));
    return 1;
}

// (kinds) -> the first word that is no kind | nil
int strange_kind(lua_State* const L)
{
    const XMS::ThingFilter what{{}, luaL_checkstring(L, 1)};
    const xr_string strange = what.StrangeKind();
    if (strange.empty())
        return 0;
    lua_pushlstring(L, strange.c_str(), strange.size());
    return 1;
}

// (id, caption): a row of the thing that is asked about
int give_row(lua_State* const L)
{
    if (s_side.asked && s_side.asked->size() < g_menu->rows_most)
        s_side.asked->push_back({int(luaL_checkinteger(L, 1)), luaL_checkstring(L, 2)});
    return 0;
}

// (offer, choose), once in a state
int rows_to(lua_State* const L)
{
    luaL_checktype(L, 1, LUA_TFUNCTION);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    lua_settop(L, 2);
    s_side.choose = luaL_ref(L, LUA_REGISTRYINDEX);
    s_side.offer = luaL_ref(L, LUA_REGISTRYINDEX);
    s_side.state = L;
    return 0;
}

void bind(lua_State* const L)
{
    s_side = {};
    lua_register(L, "xms_native_item_menu_declared", &declared_rows);
    lua_register(L, "xms_native_item_menu_fits", &thing_fits);
    lua_register(L, "xms_native_item_menu_strange", &strange_kind);
    lua_register(L, "xms_native_item_menu_give", &give_row);
    lua_register(L, "xms_native_item_menu_to", &rows_to);
}

template <typename... Args>
void call(const int Side::*function, Args... args)
{
    lua_State* const L = GEnv.ScriptEngine ? GEnv.ScriptEngine->lua() : nullptr;
    if (!L || L != s_side.state || s_side.*function == LUA_NOREF)
        return;
    try
    {
        lua_rawgeti(L, LUA_REGISTRYINDEX, s_side.*function);
        const luabind::object called(luabind::from_stack(L, -1));
        lua_pop(L, 1);
        luabind::call_function<void>(called, std::move(args)...);
    }
    catch (const std::exception& error)
    {
        Msg("! XMS: xms.item_menu: %s", error.what());
    }
}

constexpr pcstr lua = R"lua(
xms.item_menu_api = 1
xms.inventory_places_api = 1 -- [inventory_places] of mod.ltx
local log = xms_native_log
local fits, strange = xms_native_item_menu_fits, xms_native_item_menu_strange
local give = xms_native_item_menu_give
local LIMIT = 256 -- rows at once
local rows = {}   -- in the order they were added in; a list that is being gone through stays as it is
local last = 0

local function failed(row, why)
    if row.failed then return end
    row.failed = true
    log("! xms.item_menu: [" .. row.name .. "] of " .. row.owner .. ": " .. tostring(why))
end

-- A function, or the name of one: the script is loaded when it is first asked for.
local function run(fn, ...)
    if type(fn) == "string" then
        local script, name = string.match(fn, "^([%w_]+)%.([%w_]+)$")
        local space = script and _G[script]
        local found = type(space) == "table" and rawget(space, name)
        if type(found) ~= "function" then error("there is no function [" .. fn .. "]", 0) end
        fn = found
    end
    return fn(...)
end

local function callable(value)
    return type(value) == "function" or type(value) == "string" and string.find(value, "^[%w_]+%.[%w_]+$") ~= nil
end

local function words(value)
    if type(value) == "table" then
        local list = {}
        for i, word in ipairs(value) do list[i] = tostring(word) end
        return table.concat(list, ",")
    end
    return type(value) == "string" and value or ""
end

local function remove(row)
    local list = {}
    for _, other in ipairs(rows) do
        if other ~= row then list[#list + 1] = other end
    end
    rows = list
end

local function add(row, owner)
    local function refuse(why)
        log("! xms.item_menu.add: " .. owner .. ": " .. why)
        return nil
    end
    if type(row) ~= "table" then return refuse("a table is needed") end
    if not callable(row.action) then return refuse("action is a function or \"<script>.<function>\"") end
    if row.when ~= nil and not callable(row.when) then return refuse("when is a function or \"<script>.<function>\"") end
    local caption = type(row.caption) == "string" and row.caption ~= "" and row.caption or nil
    if not caption and not row.when then return refuse("there is neither a caption nor a function that gives one") end
    if #rows >= LIMIT then return refuse("there are " .. LIMIT .. " rows already") end
    local kinds = words(row.kinds)
    local unknown = strange(kinds)
    if unknown then refuse("there is no kind [" .. unknown .. "]") end
    last = last + 1
    local entry = { id = last, name = tostring(row.name or last), owner = owner, action = row.action, when = row.when,
        caption = caption, sections = words(row.sections), kinds = kinds }
    local list = {}
    for i, other in ipairs(rows) do list[i] = other end
    list[#list + 1] = entry
    rows = list
    return { remove = function() remove(entry) end }
end

local function offer(section, kind, thing)
    for _, row in ipairs(rows) do
        if fits(row.sections, row.kinds, section, kind) then
            local caption = row.caption
            if row.when then
                local ok, answer = pcall(run, row.when, thing)
                if not ok then
                    failed(row, answer)
                    caption = nil
                elseif not answer then
                    caption = nil
                elseif type(answer) == "string" then
                    caption = answer
                end
            end
            if caption then give(row.id, caption) end
        end
    end
end

local function choose(id, thing, count)
    for _, row in ipairs(rows) do
        if row.id == id then
            local ok, why = pcall(run, row.action, thing, count)
            if not ok then failed(row, why) end
            return
        end
    end
end

xms_native_item_menu_to(offer, choose)
xms_native_item_menu_to, xms_native_item_menu_give = nil, nil

for _, row in ipairs(xms_native_item_menu_declared()) do add(row, "mod.ltx of " .. row.module) end

xms.item_menu = {}

-- row: caption (text or the id of a string), action(thing, count), when(thing) -> nil or false: no row, a text: its caption;
-- sections (masks), kinds; name for the log. Functions may be "<script>.<function>". Returns a handle with remove().
function xms.item_menu.add(row)
    local info = debug.getinfo(2, "Sl")
    return add(row, info and (info.short_src .. ":" .. tostring(info.currentline)) or "a script")
end
)lua";
} // namespace

const ModApi::Part ModApi::item_menu{"item_menu", &bind, lua};

namespace mod_item_menu
{
xr_vector<Row> rows(const pcstr section, const pcstr kind, CScriptGameObject* const thing)
{
    xr_vector<Row> found;
    xr_vector<Row>* const outer = std::exchange(s_side.asked, &found);
    call(&Side::offer, section, kind, thing);
    s_side.asked = outer;
    return found;
}

void choose(const int id, CScriptGameObject* const thing, const u32 count) { call(&Side::choose, id, thing, count); }
} // namespace mod_item_menu
