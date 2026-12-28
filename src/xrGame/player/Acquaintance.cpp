// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "player/Acquaintance.h"

#include "item/InventoryBox.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "object/entity_alive.h"
#include "object/relation_registry.h"
#include "player/Actor.h"

SceneMark who_is(CGameObject& object, const CActor& player)
{
    if (IGameObject* const root = object.H_Root(); root && root != &object)
    {
        CGameObject* const holder = smart_cast<CGameObject*>(root);
        return holder ? who_is(*holder, player) : SceneMark::None;
    }
    if (&object == &player)
        return SceneMark::None;

    if (CEntityAlive* const alive = object.cast_entity_alive())
    {
        if (!alive->g_Alive())
            return SceneMark::Thing;
        if (object.cast_base_monster())
            return SceneMark::Enemy;
        if (CInventoryOwner* const person = object.cast_inventory_owner())
        {
            switch (RELATION_REGISTRY().GetRelationType(person, &player))
            {
            case ALife::eRelationTypeEnemy:
            case ALife::eRelationTypeWorstEnemy: return SceneMark::Enemy;
            case ALife::eRelationTypeFriend: return SceneMark::Friend;
            default: return SceneMark::Neutral;
            }
        }
        return SceneMark::None;
    }
    const bool thing = object.cast_inventory_item() || smart_cast<CInventoryBox*>(&object);
    return thing ? SceneMark::Thing : SceneMark::None;
}
