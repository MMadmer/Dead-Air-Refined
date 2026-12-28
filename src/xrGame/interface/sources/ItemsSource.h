// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Things and people of the game as windows show them.
#pragma once

#include "xrInterface/Model/Items.h"
#include "xrInterface/Model/Person.h"

class CInventoryItem;

// Of a thing in the game: with what hangs on it, what is left of it and what it lies in one cell with.
ui::ItemView item_view(CInventoryItem& item);
// Of any thing of the section, as if new; it has no number.
ui::ItemView item_view(const shared_str& section);
// Of anybody by his number; of nobody when there is no such one.
ui::PersonView person_view(u16 id);

namespace sources
{
// Which sections are shown by their models, read anew from the configs: when a level begins.
void read_item_pictures();
} // namespace sources
