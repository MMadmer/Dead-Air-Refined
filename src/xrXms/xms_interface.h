// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a module adds to the interface by lines of its mod.ltx: rows of the menu of a thing, boosters with a name of their own,
// places of the inventory. The line of the table says the one thing a row cannot be without, the section of its name the rest.
// Contract: docs/dead-air/MODDING.md.
#pragma once

#include "xms_core.h"
#include "xrCore/Tuning.h"

#include <array>
#include <span>

namespace XMS
{
// The words of `kinds`: the filters over the bag, in their order.
inline constexpr std::array<pcstr, 6> ThingKinds{"weapons", "armour", "food", "medicine", "artefacts", "misc"};

// Which things a row is about. What is left out asks nothing; a thing has to pass what is not.
struct ThingFilter
{
    xr_string sections; // masks of `*` and `?` through commas
    xr_string kinds;    // ThingKinds through commas

    [[nodiscard]] bool empty() const { return sections.empty() && kinds.empty(); }
    [[nodiscard]] bool Takes(pcstr section, pcstr kind) const;
    // The first word of `kinds` that is none; empty: there is no such.
    [[nodiscard]] xr_string StrangeKind() const;
};

// [item_menu] <name> = <script>.<function>, [item_menu.<name>]
struct ItemMenuRow
{
    xr_string module, name;
    xr_string action;  // <script>.<function>
    xr_string caption; // text or the id of a string
    xr_string when;    // <script>.<function>: whether the row is there, or its caption
    ThingFilter what;
};

// configs\engine\module_boosters.ltx
struct UsualBooster
{
    float lasts;
    Fvector2 lasts_limits;
    xr_string icon;

    void Read(const Tuning::Section& in)
    {
        in(lasts, "lasts");
        in(lasts_limits, "lasts_limits", EPS, flt_max);
        in(icon, "icon");
    }
};
extern const Tuning::Table<UsualBooster> g_usual_booster;

// [boosters] <name> = <real seconds>, [booster.<name>]. The name is the whole game's.
struct BoosterRow
{
    xr_string module, name;
    float seconds{g_usual_booster->lasts};
    xr_string icon{g_usual_booster->icon}; // a pictogram of the interface or a texture
    xr_string caption;                     // text or the id of a string
    // What a medicine gives meanwhile, by the keys a medicine has in the configs; the game knows them.
    xr_vector<std::pair<xr_string, float>> gives;
};

// [inventory_places] <name> = <slot>, [inventory_place.<name>]
struct PlaceRow
{
    // The slots nothing of the game lies in; a place over one of them may take things that are made for another.
    static constexpr u16 FirstFree = 16, LastFree = 28;
    // And those of the game that its window does not show: the PDA, the torch, the artefact in the hands.
    static constexpr std::array<u16, 3> Hidden{8, 10, 11};

    xr_string module, name;
    u16 slot{};
    ThingFilter what; // beside the things made for the slot

    [[nodiscard]] static bool Free(u32 slot) { return slot >= FirstFree && slot <= LastFree; }
};

struct InterfaceRows
{
    xr_vector<ItemMenuRow> item_menu;
    xr_vector<BoosterRow> boosters;
    xr_vector<PlaceRow> places;
};

// Adds the rows of one mod.ltx. What is wrong in it is a line of the log, and the row or the key goes as if it was not there.
void ReadInterfaceRows(pcstr module, std::span<const IniRecord> records, InterfaceRows& rows);
// Of every enabled module in the load order, read with the first question.
const InterfaceRows& Interface();
} // namespace XMS
