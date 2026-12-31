// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "alife/container_rules.h"
#include "base/inventory_space.h"

class CArtefact;
class CInventory;
class CInventoryItem;

// Items that hold items (docs/dead-air/CONTAINERS.md). What lies inside is an object whose parent is the container: it
// is in no inventory, and whoever holds the container has it through the container.
namespace item_container
{
// Whether the item would go in now: the kind, the count, the weight, the size, the containers in one another.
[[nodiscard]] bool can_hold(const CInventoryItem& container, const CInventoryItem& item);

// Both move an item with the events of ownership, so it has moved with the next events of the level: the answers here
// know already. False when nothing moves: the item does not go in or somebody else has it; it lies in no container, or
// nobody holds the container.
bool put_inside(CInventoryItem& container, CInventoryItem& item);
bool take_out(CInventoryItem& item);

// What lies directly inside, in the order it was put in; empty for an item that is no container.
[[nodiscard]] const TIItemContainer& contents(const CInventoryItem& container);
// The container the item lies in, null when it lies in none.
[[nodiscard]] CInventoryItem* container_of(const CInventoryItem& item);
// The inventory the item is in, itself or through its containers; null when nobody has it.
[[nodiscard]] CInventory* carrier_of(const CInventoryItem& item);

// Everything that lies inside, however deep; the visitor answers true to end it, and so does the call.
template <typename Visitor>
bool for_each_inside(const CInventoryItem& container, Visitor&& visitor)
{
    for (CInventoryItem* item : contents(container))
    {
        if (visitor(*item) || for_each_inside(*item, visitor))
            return true;
    }
    return false;
}

// The rucksack, the containers in it, the belt and the slots, the containers there; in one step an empty container
// comes before a filled one. The name of a fused item finds a container with that item inside.
[[nodiscard]] CInventoryItem* find(const CInventory& inventory, pcstr section);

// What is left of the artefact's radiation behind the walls of its containers; its own when it lies in none.
[[nodiscard]] float shielded_radiation(const CArtefact& artefact);
} // namespace item_container
