// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the things of the level offer the player who looks at them (player/Interaction.h).
#include "StdAfx.h"

#include "InventoryOwner.h"
#include "IPlayer.h"
#include "entity_alive.h"
#include "inventory_item.h"
#include "player/Interaction.h"
#include "seats/Seat.h"
#include "seats/SeatDef.h"
#include "Entity.h"
#include "GameObject.h"
#include "PhysicsShellHolder.h"

Interaction CGameObject::interaction(IPlayer& player)
{
    Interaction offer = own_interaction(player);
    if (m_sTipText)
        offer.tip = m_sTipText;
    return offer;
}

Interaction CGameObject::own_interaction(IPlayer& /*player*/)
{
    static const shared_str get_in = "car_character_use", take = "inventory_item_use";
    if (Parts::Seats* const seats = part<Parts::Seats>())
    {
        Interaction offer{Interaction::Kind::Seat, {}, seats->host().reach()};
        const Seat* const seat = seats->host().holds_together() ? seats->first_free() : nullptr;
        if (seat)
            offer.tip = seat->def().hint.empty() ? get_in : seat->def().hint;
        return offer;
    }
    if (const CInventoryItem* const item = cast_inventory_item(); item && item->CanTake())
        return {Interaction::Kind::Item, take};
    return {};
}

Interaction CEntityAlive::own_interaction(IPlayer& player)
{
    static const shared_str talk = "character_use", search = "dead_character_use",
                            search_or_drag = "dead_character_use_or_drag", closed = "dead_character_dont_use";
    CInventoryOwner* const person = cast_inventory_owner();
    if (g_Alive())
    {
        if (!person)
            return CGameObject::own_interaction(player);
        return {Interaction::Kind::Talk, person->IsTalkEnabled() ? talk : shared_str{}};
    }

    Interaction offer{Interaction::Kind::Body};
    if (person && person->deadbody_closed_status())
        offer.tip = closed;
    else if (CanBeCarried() && !player.AreHandsBusy())
        offer.tip = search_or_drag;
    else if (person)
        offer.tip = search;
    return offer;
}
