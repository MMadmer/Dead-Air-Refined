// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "player/QuickSlots.h"

#include "base/actor_defs.h"
#include "item/Inventory.h"
#include "object/Screen.h"
#include "player/Actor.h"
#include "xrScriptEngine/script_engine.hpp"
#include "xrXms/xms_core.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <optional>
#include <span>

namespace QuickSlotsPart
{
namespace
{
static_assert(quick_slots_stock == XMS::QuickSlotsDecl::Stock && quick_slots_most == XMS::QuickSlotsDecl::Most);

size_t s_count = quick_slots_stock;
string32 s_start[quick_slots_most]{}; // what they begin a playthrough with

size_t asked_for()
{
    size_t count = quick_slots_stock;
    for (const XMS::Module& module : XMS::Modules())
    {
        if (XMS::ModuleApplies(module))
            count = std::max<size_t>(count, module.quick_slots.count);
    }
    return std::min(count, quick_slots_most);
}

bool is_kind(const pcstr section) { return xr_strlen(section) < sizeof(string32) && pSettings->section_exist(section); }

void read_start(const pcstr player)
{
    for (size_t slot = quick_slots_stock; slot < quick_slots_most; ++slot)
    {
        string32 key;
        xr_sprintf(key, "quick_item_%zu", slot + 1);
        const pcstr section = slot < s_count ? pSettings->read_if_exists<pcstr>(player, key, "") : "";
        const bool good = !section[0] || is_kind(section);
        if (!good)
            Msg("! [%s] %s: there is no section [%s]", player, key, section);
        xr_strcpy(s_start[slot], good ? section : "");
        xr_strcpy(g_quick_use_slots[slot], s_start[slot]);
    }
}

// The slot a script counts from 1; nothing: there is none such.
std::optional<size_t> slot_of(lua_State* const L)
{
    const lua_Number number = luaL_checknumber(L, 1);
    if (!std::isfinite(number) || number < 1 || number >= lua_Number(s_count + 1))
        return {};
    return size_t(number) - 1;
}

// () -> how many there are
int count(lua_State* const L)
{
    lua_pushinteger(L, lua_Integer(s_count));
    return 1;
}

// (slot) -> the section of what lies in it, how many of them the player has | nil
int get(lua_State* const L)
{
    const auto slot = slot_of(L);
    if (!slot || !g_quick_use_slots[*slot][0])
    {
        lua_pushnil(L);
        return 1;
    }
    lua_pushstring(L, g_quick_use_slots[*slot]);
    lua_pushinteger(L, g_actor ? lua_Integer(g_actor->inventory().QuickCount(g_quick_use_slots[*slot])) : 0);
    return 2;
}

// (slot, section | nil) -> whether it was taken
int set(lua_State* const L)
{
    const auto slot = slot_of(L);
    const pcstr section = luaL_optstring(L, 2, "");
    const bool taken = slot && g_actor && (!section[0] || is_kind(section));
    if (taken)
    {
        xr_strcpy(g_quick_use_slots[*slot], section);
        screen::refresh_quick_slots(*g_actor);
    }
    lua_pushboolean(L, taken);
    return 1;
}

// (slot) -> whether something was used
int use(lua_State* const L)
{
    const auto slot = slot_of(L);
    lua_pushboolean(L, slot && g_actor && g_actor->g_Alive() && g_actor->UseQuickSlot(*slot));
    return 1;
}

void bind(lua_State* const L)
{
    lua_register(L, "xms_native_quick_slot_count", &count);
    lua_register(L, "xms_native_quick_slot_get", &get);
    lua_register(L, "xms_native_quick_slot_set", &set);
    lua_register(L, "xms_native_quick_slot_use", &use);
}

constexpr pcstr lua = R"lua(
xms.quick_slots_api = 1
local set, log = xms_native_quick_slot_set, xms_native_log
xms.quick_slots = {
    count = xms_native_quick_slot_count, -- () -> how many the player has in this game
    get = xms_native_quick_slot_get,     -- (slot) -> the section of what lies in it, how many he has | nil
    use = xms_native_quick_slot_use,     -- (slot) -> whether something was used
}

-- section: nil or "" empties the slot. Whether it was taken.
function xms.quick_slots.set(slot, section)
    local taken = set(slot, section)
    if not taken then
        log("! xms.quick_slots.set: there is no slot " .. tostring(slot) .. ", no section [" .. tostring(section) .. "] or no player")
    end
    return taken
end
)lua";
} // namespace
} // namespace QuickSlotsPart

const ModApi::Part ModApi::quick_slots{"quick_slots", &QuickSlotsPart::bind, QuickSlotsPart::lua};

QuickSlots::QuickSlots(const u16 player, const pcstr section)
{
    QuickSlotsPart::s_count = QuickSlotsPart::asked_for();
    QuickSlotsPart::read_start(section);
    SaveComponents::attach(SaveComponents::QuickSlots, player, section, *this);
}

QuickSlots::~QuickSlots()
{
    SaveComponents::detach(*this);
    QuickSlotsPart::s_count = quick_slots_stock;
}

size_t QuickSlots::Count() { return QuickSlotsPart::s_count; }

void QuickSlots::save_state(SaveComponents::Writer& record) const
{
    bool changed = m_kept;
    for (size_t slot = quick_slots_stock; slot < quick_slots_most; ++slot)
        changed |= xr_strcmp(g_quick_use_slots[slot], QuickSlotsPart::s_start[slot]) != 0;
    if (!changed)
        return;
    record.write(u8(quick_slots_most - quick_slots_stock));
    for (size_t slot = quick_slots_stock; slot < quick_slots_most; ++slot)
    {
        const pcstr section = g_quick_use_slots[slot];
        const u8 length = u8(xr_strlen(section));
        record.write(length);
        record.write(std::span(reinterpret_cast<const u8*>(section), length));
    }
}

void QuickSlots::load_state(SaveComponents::Reader& record, u16 /*version*/)
{
    string32 kept[quick_slots_most]{};
    size_t slot = quick_slots_stock;
    for (u8 left = record.read<u8>(); left && record.good(); --left, ++slot)
    {
        const std::span<const u8> section = record.bytes(record.read<u8>());
        if (slot < quick_slots_most && !section.empty() && section.size() < sizeof(string32))
            std::memcpy(kept[slot], section.data(), section.size());
    }
    if (!record.good())
        return;
    for (slot = quick_slots_stock; slot < quick_slots_most; ++slot)
        xr_strcpy(g_quick_use_slots[slot], kept[slot]);
    m_kept = true;
}
