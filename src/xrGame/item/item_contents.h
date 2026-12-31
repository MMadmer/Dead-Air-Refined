// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "base/inventory_space.h"
#include "xrCore/xrstring.h"

class CInventoryItem;
class CSE_Abstract;
class ItemDef;
struct GameEvent;

// What lies inside an item that holds items; no other item has one. The events of ownership that come to the item's
// object move the things in and out. A thing inside sleeps as in a rucksack: it is not drawn and has no body.
class ItemContents
{
public:
    explicit ItemContents(CInventoryItem& container) : m_container(container) {}
    ItemContents(const ItemContents&) = delete;
    ItemContents& operator=(const ItemContents&) = delete;

    // In the order they were put in.
    [[nodiscard]] const TIItemContainer& items() const { return m_items; }
    [[nodiscard]] float weight() const;
    [[nodiscard]] u32 cost() const;
    // Something inside works from the belt the container hangs on.
    [[nodiscard]] bool works_on_belt() const;
    // Whose icon the container has now.
    [[nodiscard]] const ItemDef& look() const;

    void event(const GameEvent& event);
    // The thing lies inside and does no more, whatever becomes of its object: that is for whoever moves it.
    void hold(CInventoryItem& thing);
    void forget(CInventoryItem& thing);
    // The container is destroyed.
    void clear();

    // The model the object of the entity is made with.
    pcstr first_model(const CSE_Abstract& entity, pcstr own);
    // Somebody has the container now that lay in the world.
    void container_taken();

private:
    void take(CInventoryItem& thing);
    void give(CInventoryItem& thing, bool just_before_destroy, bool dont_create_shell);
    void dress();
    [[nodiscard]] shared_str filled_look() const;

    CInventoryItem& m_container;
    TIItemContainer m_items;
    shared_str m_own_model; // while the container has the other one
    bool m_undressed{}; // the model waits for the container to be taken
};
