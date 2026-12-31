// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Things and people of the game as windows show them.
#pragma once

#include "object/condition/Vitals.h"
#include "xrInterface/Model/ItemDetails.h"
#include "xrInterface/Model/Items.h"
#include "xrInterface/Model/Person.h"

class CInventoryItem;

// Of a thing in the game: with what hangs on it, what is left of it and what it lies in one cell with.
ui::ItemView item_view(CInventoryItem& item);
// Of any thing of the section, as if new; it has no number.
ui::ItemView item_view(const shared_str& section);
// Of anybody by his number; of nobody when there is no such one.
ui::PersonView person_view(u16 id);

// The thing the details of an item tell of: what lies in a container, when it is of one kind; else the item itself.
CInventoryItem& told_by(CInventoryItem& item);

namespace sources
{
// What a medicine of the kind does with the value of the configs; none: the player is not told of the kind.
std::optional<ui::ItemFact> boost_fact(EBoostParams type, float value);
// Which sections are shown by their models, read anew from the configs: when a level begins.
void read_item_pictures();
// Parts the stacks larger than their sections allow (max_stack): the things of the lower numbers fill the first cells.
void limit_stacks(xr_vector<ui::ItemView>& things);
} // namespace sources
