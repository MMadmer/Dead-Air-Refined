// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the windows do with containers (item/item_container.h): the menu of a thing, dragging, the window of a container.
#pragma once

class CInventoryItem;
namespace ui
{
enum class Deed : u8;
}

namespace sources
{
// Of a thing moved past the window of things, for the ear (InventorySource.cpp).
void tell_deed(ui::Deed deed);
} // namespace sources

namespace containers
{
// Whether the thing goes in now, or in place of the only one that may lie there. Both are the player's.
[[nodiscard]] bool takes(const CInventoryItem& container, const CInventoryItem& item);
// False: it does not go in, or the last one is on its way yet.
bool put(CInventoryItem& container, CInventoryItem& item);
// An exchange takes two steps, the second one when the place is free: called each frame while a window is open.
void settle();
// The hands of the player as the scripts show them.
void show_filled(CInventoryItem& container);
void show_emptied();
} // namespace containers
