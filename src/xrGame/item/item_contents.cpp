// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "item/item_contents.h"

#include "alife/container_rules.h"
#include "alife/xrServer_Object_Base.h"
#include "base/game_event.h"
#include "base/item_def.h"
#include "base/section_defs.h"
#include "base/xrMessages.h"
#include "item/Inventory.h"
#include "item/inventory_item.h"
#include "object/Level.h"
#include "object/PhysicsShellHolder.h"
#include "xrCore/xr_ini.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"

#include <algorithm>
#include <utility>

namespace
{
pcstr model_of(const shared_str& section)
{
    return section.empty() ? nullptr : pSettings->read_if_exists<pcstr>(section.c_str(), "visual", nullptr);
}
} // namespace

float ItemContents::weight() const
{
    float sum = 0.f;
    for (const CInventoryItem* const thing : m_items)
        sum += thing->Weight();
    return sum;
}

u32 ItemContents::cost() const
{
    u32 sum = 0;
    for (const CInventoryItem* const thing : m_items)
        sum += thing->Cost();
    return sum;
}

bool ItemContents::works_on_belt() const
{
    const item_container::Rules* const rules = item_container::rules(m_container.m_section_id);
    const auto worn = [](const CInventoryItem* const thing) { return thing->Belt(); };
    return rules && rules->worn && std::ranges::any_of(m_items, worn);
}

shared_str ItemContents::filled_look() const
{
    const item_container::Rules* const rules = item_container::rules(m_container.m_section_id);
    return rules ? rules->look : shared_str{};
}

const ItemDef& ItemContents::look() const
{
    const shared_str other = m_items.empty() ? shared_str{} : filled_look();
    return other.empty() ? m_container.Def() : item_defs()[other];
}

void ItemContents::event(const GameEvent& event)
{
    switch (event.type)
    {
    case GE_TRADE_BUY:
    case GE_OWNERSHIP_TAKE:
    {
        const u16 id = event.as<GameEvent::Object>().id;
        if (CInventoryItem* const thing = smart_cast<CInventoryItem*>(Level().Objects.net_Find(id)))
            take(*thing);
        else
            Msg("! [%s] cannot hold object [%u]", m_container.object().cName().c_str(), id);
    }
    break;

    case GE_TRADE_SELL:
    case GE_OWNERSHIP_REJECT:
    {
        const auto& [id, just_before_destroy, position] = event.as<GameEvent::Release>();
        const auto found = std::ranges::find(m_items, id, &CInventoryItem::object_id);
        if (found == m_items.end())
        {
            Msg("! [%s] does not hold object [%u]", m_container.object().cName().c_str(), id);
            break;
        }
        give(**found, just_before_destroy, event.type == GE_TRADE_SELL || just_before_destroy);
    }
    break;
    }
}

void ItemContents::take(CInventoryItem& thing)
{
    CPhysicsShellHolder& object = thing.object();
    object.H_SetParent(&m_container.object());
    object.processing_deactivate();

    hold(thing);
    thing.SetDropManual(FALSE);
    thing.AllowTrade();
    dress();
}

void ItemContents::give(CInventoryItem& thing, const bool just_before_destroy, const bool dont_create_shell)
{
    forget(thing);

    CPhysicsShellHolder& object = thing.object();
    object.processing_activate();
    object.SetTmpPreDestroy(just_before_destroy);
    object.H_SetParent(nullptr, dont_create_shell);

    dress();
    // The belt keeps no container with nothing left in it that works there.
    CInventoryItem* outermost = &m_container;
    while (CInventoryItem* const outer = outermost->Container())
        outermost = outer;
    CInventory* const inventory = outermost->m_pInventory;
    if (inventory && inventory->InBelt(outermost) && !outermost->Belt())
        inventory->Ruck(outermost);
}

void ItemContents::hold(CInventoryItem& thing)
{
    m_items.push_back(&thing);
    thing.m_container = &m_container;
    thing.m_ItemCurrPlace.type = eItemPlaceUndefined;
    m_container.AmountChanged();
}

void ItemContents::forget(CInventoryItem& thing)
{
    std::erase(m_items, &thing);
    thing.m_container = nullptr;
    m_container.AmountChanged();
}

void ItemContents::clear()
{
    for (CInventoryItem* const thing : m_items)
        thing->m_container = nullptr;
    m_items.clear();
}

pcstr ItemContents::first_model(const CSE_Abstract& entity, const pcstr own)
{
    const pcstr other = entity.children.empty() ? nullptr : model_of(filled_look());
    if (!other)
        return own;
    m_own_model = own;
    return other;
}

void ItemContents::container_taken()
{
    if (m_undressed)
        dress();
}

void ItemContents::dress()
{
    CPhysicsShellHolder& object = m_container.object();
    // The body of one that lies in the world is made of the bones of its model.
    m_undressed = object.PPhysicsShell() != nullptr;
    if (m_undressed)
        return;

    if (const pcstr other = m_items.empty() ? nullptr : model_of(filled_look()))
    {
        if (m_own_model.empty())
            m_own_model = object.cNameVisual();
        object.cNameVisual_set(other);
    }
    else if (!m_own_model.empty())
        object.cNameVisual_set(std::exchange(m_own_model, {}));
}
