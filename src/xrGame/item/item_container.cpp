// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "item/item_container.h"

#include "alife/alife_object_registry.h"
#include "alife/alife_simulator.h"
#include "alife/held_things.h"
#include "alife/xrServer_Objects_ALife.h"
#include "alife/xrServer_Objects_ALife_Items.h"
#include "base/ai_space.h"
#include "base/game_event.h"
#include "base/item_def.h"
#include "base/section_defs.h"
#include "base/xrMessages.h"
#include "item/Artefact.h"
#include "item/Inventory.h"
#include "item/inventory_item.h"
#include "item/item_contents.h"
#include "object/Level.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"

#include <algorithm>

namespace item_container
{
namespace
{
constexpr u16 nobody = 0xffff;

// The server has moved already what the next events of the level bring: whoever moves two things in a row asks it, not
// the objects.
const CALifeObjectRegistry& world() { return ai().alife().objects(); }

CSE_ALifeDynamicObject* entity_of(const CInventoryItem& item)
{
    return ai().get_alife() ? world().object(item.object_id(), true) : nullptr;
}

CSE_ALifeDynamicObject* holder_of(const CSE_ALifeDynamicObject& thing)
{
    return thing.ID_Parent == nobody ? nullptr : world().object(thing.ID_Parent, true);
}

bool is_container(const CSE_ALifeDynamicObject& thing) { return rules(thing.s_name) != nullptr; }

template <typename Visitor>
void for_each_child(const CSE_ALifeDynamicObject& container, Visitor&& visitor)
{
    for (const u16 id : container.children)
    {
        CSE_ALifeDynamicObject* const child = world().object(id, true);
        if (child && smart_cast<CSE_ALifeInventoryItem*>(child))
            visitor(*child);
    }
}

float weight_of(const CSE_ALifeDynamicObject& thing);

float weight_inside(const CSE_ALifeDynamicObject& container)
{
    float sum = 0.f;
    for_each_child(container, [&sum](const CSE_ALifeDynamicObject& child) { sum += weight_of(child); });
    return sum;
}

float weight_of(const CSE_ALifeDynamicObject& thing)
{
    // One whose object is still to be made weighs what its section says.
    const CInventoryItem* const item = smart_cast<CInventoryItem*>(Level().Objects.net_Find(thing.ID));
    return (item ? item->OwnWeight() : item_defs()[thing.s_name].weight) + weight_inside(thing);
}

// Of the containers in one another, the thing itself counted when it is one.
u32 depth_of(const CSE_ALifeDynamicObject& thing)
{
    u32 most = 0;
    for_each_child(thing, [&most](const CSE_ALifeDynamicObject& child) { most = std::max(most, depth_of(child)); });
    return most + is_container(thing);
}

bool lies_in(const CSE_ALifeDynamicObject& thing, const CSE_ALifeDynamicObject& container)
{
    for (const CSE_ALifeDynamicObject* holder = holder_of(thing); holder; holder = holder_of(*holder))
    {
        if (holder == &container)
            return true;
    }
    return false;
}

// Without a body in the world between the two hands, as a trade has it.
void hand_over(const CSE_ALifeDynamicObject& thing, const CSE_ALifeDynamicObject& to)
{
    const u16 id = thing.ID, receiver = to.ID;
    Level().Post({ GE_TRADE_SELL, thing.ID_Parent, GameEvent::Release{ id } });
    Level().Post({ GE_TRADE_BUY, receiver, GameEvent::Object{ id } });
}

// Of an inventory's own things the first the condition holds for; an empty container comes before a filled one, for a
// filled one is asked for by what lies in it.
template <typename Condition>
CInventoryItem* find_own(const CInventory& inventory, const shared_str& section, Condition&& condition)
{
    CInventoryItem* filled = nullptr;
    CInventoryItem* const empty = inventory.m_all.find(section, [&](CInventoryItem* const item) {
        if (!condition(item))
            return false;
        if (contents(*item).empty())
            return true;
        if (!filled)
            filled = item;
        return false;
    });
    return empty ? empty : filled;
}
} // namespace

bool can_hold(const CInventoryItem& container, const CInventoryItem& item)
{
    const Rules* const own = container.Contents() ? rules(container.m_section_id) : nullptr;
    if (!own || !fits(*own, item.m_section_id))
        return false;
    const CSE_ALifeDynamicObject* const box = entity_of(container);
    const CSE_ALifeDynamicObject* const thing = entity_of(item);
    if (!box || !thing || box == thing || thing->ID_Parent == box->ID || box->children.size() >= own->count)
        return false;

    const float weight = weight_of(*thing);
    u32 depth = depth_of(*thing);
    for (const CSE_ALifeDynamicObject* outer = box; outer; outer = holder_of(*outer))
    {
        const Rules* const limits = rules(outer->s_name);
        if (!limits)
            break;
        if (outer == thing || ++depth > g_containers->depth)
            return false;
        if (limits->weight > 0.f && !lies_in(*thing, *outer) &&
            weight_inside(*outer) + weight > limits->weight + EPS_L)
            return false;
    }
    return true;
}

bool put_inside(CInventoryItem& container, CInventoryItem& item)
{
    if (!can_hold(container, item))
        return false;
    CSE_ALifeDynamicObject& box = *entity_of(container);
    CSE_ALifeDynamicObject& thing = *entity_of(item);
    if (thing.ID_Parent == nobody || &outermost_holder(world(), thing) != &outermost_holder(world(), box))
        return false;
    hand_over(thing, box);
    return true;
}

bool take_out(CInventoryItem& item)
{
    const CSE_ALifeDynamicObject* const thing = entity_of(item);
    CSE_ALifeDynamicObject* const container = thing ? holder_of(*thing) : nullptr;
    if (!container || !is_container(*container))
        return false;
    const CSE_ALifeDynamicObject& holder = outermost_holder(world(), *container);
    if (is_container(holder))
        return false;
    hand_over(*thing, holder);
    return true;
}

const TIItemContainer& contents(const CInventoryItem& container)
{
    static const TIItemContainer nothing;
    const ItemContents* const inside = container.Contents();
    return inside ? inside->items() : nothing;
}

CInventoryItem* container_of(const CInventoryItem& item) { return item.Container(); }

CInventory* carrier_of(const CInventoryItem& item)
{
    const CInventoryItem* outermost = &item;
    while (const CInventoryItem* const container = outermost->Container())
        outermost = container;
    return outermost->m_pInventory;
}

CInventoryItem* find(const CInventory& inventory, const pcstr section)
{
    if (!section || !*section)
        return nullptr;

    const shared_str wanted = section;
    shared_str item, container;
    const bool pair = split_fused(section, item, container);
    const auto is_item = [&item](const CInventoryItem* const inside) { return inside->m_section_id == item; };

    CInventoryItem* found = nullptr;
    const auto look_at = [&](CInventoryItem& thing)
    {
        const bool is_it = pair ? thing.m_section_id == container && std::ranges::any_of(contents(thing), is_item) :
                                  thing.m_section_id == wanted;
        if (is_it)
            found = &thing;
        return is_it;
    };

    for (const bool ruck : {true, false})
    {
        const auto lies_here = [&](const CInventoryItem* const thing) { return inventory.InRuck(thing) == ruck; };
        if (CInventoryItem* const own = find_own(inventory, wanted, lies_here))
            return own;
        if (!pair && !looked_into())
            continue;
        for (CInventoryItem* const thing : inventory.Filled())
        {
            if (lies_here(thing) && ((pair && look_at(*thing)) || for_each_inside(*thing, look_at)))
                return found;
        }
    }
    return nullptr;
}

float shielded_radiation(const CArtefact& artefact)
{
    float radiation = artefact.GetRadiationPower();
    for (const CInventoryItem* container = artefact.Container(); container; container = container->Container())
    {
        const Rules* const walls = rules(container->m_section_id);
        radiation = std::clamp(radiation + (walls ? walls->antirad : 0.f), 0.f, 1.f);
    }
    return radiation;
}
} // namespace item_container
