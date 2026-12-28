// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What sorting and filtering know of the things themselves. The lists of stacks are data:
// configs\dead_air_x64_inventory_tools.ltx.
#pragma once

#include "xrInterface/Model/InventoryTools.h"

class CInventoryItem;

namespace inventory_tools
{
// What an item is, read from its class and its section - never from a list of names, so an item a mod adds lands where
// its data says it belongs.
EItemCategory classify(CInventoryItem& item);

struct SSortPlan
{
    xr_vector<CInventoryItem*> release; // items the merge emptied
    xr_vector<shared_str> spawn; // numbered-section items that replace a merged stack
};

// Merges partial ammo boxes, numbered-section stacks and multi-use items among `items`. Counts are rewritten at once;
// releasing and spawning is left to the caller. keep_sections never trades one section for another; merge_ammo off
// leaves the ammo alone.
SSortPlan consolidate(const xr_vector<CInventoryItem*>& items, bool keep_sections, bool merge_ammo);

// The two sections a numbered-section item splits into: vodka_3 is vodka_2 and vodka.
bool split_family(const shared_str& section, shared_str& first, shared_str& second);
} // namespace inventory_tools
