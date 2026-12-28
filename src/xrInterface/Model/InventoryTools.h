// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the row over a grid of things does besides moving them: the order they lie in, what came apart put together
// again, a thing cut in two, the scripts' own buttons. The game's side is
// xrGame/interface/sources/InventoryToolsSource.cpp.
#pragma once

#include "xrInterface/Model/Items.h"

enum class EInventoryPane : u8
{
    Actor, // the player's rucksack
    Loot, // a corpse or a box
    Trader, // the trader's goods
    Count
};

// The numbers are known to scripts (set_item_filter).
enum class EItemCategory : u8
{
    All,
    Weapons, // weapons, ammunition, grenades, weapon addons
    Armour, // outfits, helmets, backpacks
    Food, // food and drink
    Medicine, // medkits, bandages, drugs, anti-radiation
    Artefacts, // artefacts and artefact containers
    Misc, // everything else
    Count
};

// The order the grids are laid out in: whenever a window fills them and whenever the player sorts. One order for every
// grid, kept in user.ltx (ui_inv_sort).
enum class EInventorySort : u8
{
    Default, // the bigger things first, the way the game always laid them out
    Type, // by EItemCategory, then the default order
    Name,
    Weight, // the heaviest first
    Price, // the dearest first
    Condition, // the best kept first
    Count
};

// ui_inv_sort: an EInventorySort
extern u32 g_inventory_sort;
// ui_inv_hotkeys: the panel of hotkeys is up whenever the menu opens
extern u32 g_inventory_hotkeys_panel;

namespace inventory_tools
{
EInventorySort sort_mode();
void set_sort_mode(EInventorySort mode);
// the string id of an order's caption
pcstr sort_mode_caption(EInventorySort mode);
// `items` in the current order; ties fall back on the default order, so equal things keep their places
void sort_items(xr_vector<ui::ItemView>& items);
} // namespace inventory_tools

namespace ui
{
struct InventoryTools final : Model
{
    // Things the game takes away now, merged into others or cut in two: they are in the game for a few frames yet, and
    // no list shows them any more.
    Field<xr_vector<u16>> leaving{*this};
    // Rises when the new things have come in place of those: the grids are laid out anew.
    Field<u32> settled{*this};

    // Each answers with nothing when it is done, with an empty string when there is nothing to say about the refusal.
    // Puts partial boxes, numbered stacks and things of several uses in what the pane shows together.
    Command<EInventoryPane> repack;
    // A box of rounds or a numbered stack in two; `across`: the second half goes to the other side of a trade or a
    // search.
    Command<u16 /*item*/, bool /*across*/> halve;
    // <module>.<function> of a script with the game's object of the thing (none: nil) and the name of the window.
    Command<const shared_str& /*function*/, u16 /*item*/, pcstr /*window*/> script;

    // Only things of one kind are compared, and no more than so many at once.
    Query<u8, u16 /*item*/> kind;
    Query<u32> most;
};
InventoryTools& inventory_tools();
} // namespace ui
