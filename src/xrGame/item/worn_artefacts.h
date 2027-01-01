// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "base/inventory_space.h"
#include "item/Artefact.h"
#include "item/Inventory.h"
#include "item/inventory_item.h"
#include "item/item_contents.h"

// Goes over the artefacts that work from the belt: those that hang there, and those in its containers that let what
// lies inside work (`holds_worn`).
template <typename Visitor>
void for_each_worn_artefact(const CInventory& inventory, Visitor&& visitor)
{
    const auto look_at = [&visitor](const auto& self, const CInventoryItem& item) -> void
    {
        if (const CArtefact* const artefact = smart_cast<const CArtefact*>(&item))
            visitor(*artefact);
        const ItemContents* const inside = item.Contents();
        if (!inside || !inside->works_on_belt())
            return;
        for (const CInventoryItem* const thing : inside->items())
        {
            if (thing->Belt())
                self(self, *thing);
        }
    };
    for (const CInventoryItem* const item : inventory.m_belt)
        look_at(look_at, *item);
}

// Of those the ones that act on him: an artefact that lives by a battery does while there is one in its slot.
template <typename Visitor>
void for_each_working_artefact(const CInventory& inventory, Visitor&& visitor)
{
    const bool has_battery = !!inventory.ItemFromSlot(BATTERY_SLOT);
    for_each_worn_artefact(inventory, [&](const CArtefact& artefact) {
        if (artefact.Works(has_battery))
            visitor(artefact);
    });
}
