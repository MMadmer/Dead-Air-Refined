// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

class CGameObject;
class CInventoryItem;
class CInventoryOwner;
struct SInvItemPlace;

// Whoever holds an inventory: a character, a box, a vehicle with a trunk. The inventory asks its holder what it can
// take and tells it what becomes of the items.
class IInventoryHolder
{
public:
    virtual CGameObject& holder_object() = 0;
    // Null where the items lie in a thing.
    virtual CInventoryOwner* holder_character() { return nullptr; }

    virtual float MaxCarryWeight() const = 0;
    // Takes an item whatever it weighs.
    virtual bool UnlimitedWeight() const { return false; }
    virtual bool CanPutInSlot(CInventoryItem* item, u32 slot) { return false; }

    virtual void OnItemTake(CInventoryItem* item) {}
    virtual void OnItemDrop(CInventoryItem* item, bool just_before_destroy) {}
    virtual void OnItemSlot(CInventoryItem* item, const SInvItemPlace& previous_place) {}
    virtual void OnItemBelt(CInventoryItem* item, const SInvItemPlace& previous_place) {}
    virtual void OnItemRuck(CInventoryItem* item, const SInvItemPlace& previous_place) {}
    // Once after the items of an update were dropped.
    virtual void OnItemDropUpdate() {}

protected:
    ~IInventoryHolder() = default;
};
