// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The mark on the map that shows what a person is to the player.
#include "StdAfx.h"

#include "level/map_manager.h"

#include "item/InventoryOwner.h"
#include "object/Level.h"
#include "object/entity_alive.h"
#include "alife/map_location.h"
#include "object/relation_registry.h"
#include "object/Entity.h"
#include "alife/map_location_list.h"
#include "xrEngine/IGame_Level.h"
#include "base/alife_space.h"

MapLocationId CMapManager::AddRelationLocation(CInventoryOwner* person)
{
    CInventoryOwner* viewer = smart_cast<CInventoryOwner*>(Level().CurrentViewEntity());
    const CEntityAlive* body = smart_cast<CEntityAlive*>(person);
    if (!viewer || !body)
        return {};

    const u16 object_id = person->object_id();
    ALife::ERelationType relation = RELATION_REGISTRY().GetRelationType(person, viewer);
    const shared_str& type =
        body->g_Alive() ? RELATION_REGISTRY().GetSpotName(relation) : RELATION_REGISTRY().GetDeadSpotName();

    // One of these over a person is enough whatever he was to the player when it was added: two would hide each other.
    CMapLocation* location = Locations().FindOf(object_id, &CMapLocation::IsRelation);
    if (!location)
        location = GetMapLocation(type, object_id);
    if (!location)
        return Add({type, object_id, viewer->object_id()});

    location->RestartTTL(m_styles);
    return location->Id();
}
