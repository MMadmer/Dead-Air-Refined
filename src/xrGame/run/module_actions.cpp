// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "run/module_actions.h"

#include "run/module_call.h"
#include "xrEngine/AddedActions.h"
#include "xrEngine/xr_input.h"
#include "xrScriptEngine/script_engine.hpp"
#include "xrXms/xms_core.h"

namespace ModuleActions
{
namespace
{
struct Row
{
    xr_string module, name;
    xr_string function; // empty: the action is one of the game's that a module asked for, a quick slot
    bool release{};
    u32 down{}; // the keys it is held with
};
// Row by row what AddedActions has.
xr_vector<Row> s_rows;

constexpr pcstr places[bindtypes_count]{"key", "key_alt", "gamepad"};

keyboard_key* key_of(const xr_string& name, const size_t place, pcstr module, pcstr action)
{
    if (name.empty())
        return nullptr;
    keyboard_key* const key = AddedActions::KeyFor(name.c_str(), place);
    if (!key)
        Msg("! XMS: module [%s] action [%s]: [%s] is no key for %s", module, action, name.c_str(),
            place == bindtypes_count - 1 ? "the gamepad" : "the keyboard or the mouse");
    return key;
}

bool add(pcstr name, const AddedActions::Keys& keys, AddedActions::Look look, Row row)
{
    if (AddedActions::Add(name, keys, std::move(look)) == kNOTBINDED)
    {
        Msg("! XMS: module [%s] action [%s] left out - there are more than %zu of them, or the name is taken",
            row.module.c_str(), name, AddedActions::Most);
        return false;
    }
    s_rows.push_back(std::move(row));
    return true;
}

void add_actions(const XMS::Module& module)
{
    const pcstr id = module.id.c_str();
    xr_string added;
    for (const XMS::ModuleAction& action : module.actions)
    {
        if (const pcstr why = XMS::WhyRefused(id, action))
        {
            Msg("! XMS: module [%s] action [%s] refused - %s", id, action.name.c_str(), why);
            continue;
        }
        AddedActions::Keys keys{};
        for (size_t place = 0; place < bindtypes_count; ++place)
            keys[place] = key_of(action.keys[place], place, id, action.name.c_str());

        const auto or_else = [](const xr_string& text, const xr_string& other) { return text.empty() ? other : text; };
        AddedActions::Look look{or_else(action.caption, action.name), action.hint,
            or_else(action.group, or_else(module.name, module.id))};
        if (add(XMS::ActionName(id, action).c_str(), keys, std::move(look),
                {module.id, action.name, action.function, action.release}))
            added += (added.empty() ? "" : ", ") + action.name;
    }
    if (!added.empty())
        Msg("* XMS: module [%s] adds action(s): %s", id, added.c_str());
}

// As many as the module that asks for most, each with the keys of the last module that names them.
void add_quick_slots()
{
    using Slots = XMS::QuickSlotsDecl;
    u32 count = Slots::Stock;
    for (const XMS::Module& module : XMS::Modules())
    {
        if (!module.disabled)
            count = std::max(count, module.quick_slots.count);
    }
    for (u32 slot = Slots::Stock; slot < count; ++slot)
    {
        string32 name;
        xr_sprintf(name, "quick_use_%u", slot + 1);
        AddedActions::Keys keys{};
        xr_string owner;
        for (const XMS::Module& module : XMS::Modules())
        {
            if (module.disabled || module.quick_slots.count <= slot)
                continue;
            owner = module.id;
            const Slots& asked = module.quick_slots;
            if (keyboard_key* const key = key_of(asked.keys[slot], 0, module.id.c_str(), name))
                keys[0] = key;
            if (keyboard_key* const key = key_of(asked.pads[slot], bindtypes_count - 1, module.id.c_str(), name))
                keys[bindtypes_count - 1] = key;
        }
        const xr_string caption = xr_string("kb_") + name;
        add(name, keys, {caption, caption + "_hint", "kb_grp_inventory"}, {owner, name, {}});
    }
}

Row* row_of(const EGameActions action)
{
    const size_t index = size_t(action) - AddedActions::FirstId;
    return index < s_rows.size() ? &s_rows[index] : nullptr;
}

void run(const Row& row, const bool pressed)
{
    const ModuleCall::Answer answer = ModuleCall::Run(row.function, [&](lua_State* L)
    {
        lua_pushboolean(L, pressed);
        lua_pushstring(L, row.module.c_str());
        lua_pushstring(L, row.name.c_str());
        return 3;
    });
    if (answer.done)
        return;
    Msg("! action [%s] (module [%s], %s) failed:", row.name.c_str(), row.module.c_str(), row.function.c_str());
    ModuleCall::LogLines("!   ", answer.text);
}

void set(lua_State* const L, pcstr field, pcstr text)
{
    if (!text)
        return;
    lua_pushstring(L, text);
    lua_setfield(L, -2, field);
}

// { name, id, key, key_alt, gamepad, text } and of a module's { module, caption, hint, group } besides, on the top of the stack
void push_action(lua_State* const L, const game_action& action)
{
    lua_createtable(L, 0, 10);
    set(L, "name", action.action_name);
    lua_pushinteger(L, lua_Integer(action.id));
    lua_setfield(L, -2, "id");
    for (int place = 0; place < bindtypes_count; ++place)
    {
        const keyboard_key* const key = GetActionKey(action.id, place);
        set(L, places[place], key ? key->key_name : nullptr);
    }
    set(L, "text", pInput ? GetActionBinding(action.id) : nullptr);
    if (const Row* const row = row_of(action.id))
    {
        const AddedActions::Look& look = AddedActions::LookOf(size_t(action.id) - AddedActions::FirstId);
        set(L, "module", row->module.c_str());
        set(L, "caption", look.caption.c_str());
        set(L, "hint", look.hint.c_str());
        set(L, "group", look.group.c_str());
    }
}

// () -> { every action the modules have added }
int added_actions(lua_State* const L)
{
    lua_newtable(L);
    for (size_t i = 0; i < s_rows.size(); ++i)
    {
        push_action(L, AddedActions::At(i));
        lua_rawseti(L, -2, int(i + 1));
    }
    return 1;
}

// (name) -> the action, of the game's as well | nil
int action_of(lua_State* const L)
{
    const game_action* const action = ActionNameToPtr(luaL_checkstring(L, 1), true);
    if (action)
        push_action(L, *action);
    else
        lua_pushnil(L);
    return 1;
}

int action_down(lua_State* const L)
{
    const game_action* const action = AddedActions::Find(luaL_checkstring(L, 1));
    const Row* const row = action ? row_of(action->id) : nullptr;
    lua_pushboolean(L, row && row->down);
    return 1;
}

void bind(lua_State* const L)
{
    lua_register(L, "xms_native_added_actions", &added_actions);
    lua_register(L, "xms_native_action_of", &action_of);
    lua_register(L, "xms_native_action_down", &action_down);
}

constexpr pcstr lua = R"lua(
xms.actions_api = 1
local all, one, down = xms_native_added_actions, xms_native_action_of, xms_native_action_down
xms.actions = {
    list = function() return all() end,
    get = function(name) return one(tostring(name)) end,
    down = function(name) return down(tostring(name)) end,
}
)lua";
} // namespace

void Register()
{
    AddedActions::Clear();
    s_rows.clear();
    add_quick_slots();
    for (const XMS::Module& module : XMS::Modules())
    {
        if (!module.disabled)
            add_actions(module);
    }
}

bool Press(const EGameActions action)
{
    Row* const row = row_of(action);
    if (!row || row->function.empty())
        return false;
    // In a game the module is not for, its key does nothing.
    const XMS::Module* const module = XMS::FindModule(row->module.c_str());
    if (module && XMS::ModuleApplies(*module))
    {
        ++row->down;
        run(*row, true);
    }
    return true;
}

void Release(const EGameActions action)
{
    Row* const row = row_of(action);
    if (!row || !row->down || --row->down)
        return;
    if (row->release)
        run(*row, false);
}
} // namespace ModuleActions

namespace ModApi
{
const Part actions{"actions", &ModuleActions::bind, ModuleActions::lua};
}
