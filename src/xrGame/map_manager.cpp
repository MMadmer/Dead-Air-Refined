// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "map_manager.h"

#include "Actor.h"
#include "GameObject.h"
#include "GametaskManager.h"
#include "InventoryOwner.h"
#include "Level.h"
#include "alife_registry_wrappers.h"
#include "xrEngine/game_object_space.h"
#include "relation_registry.h"
#include "xrServer.h"

#include "xrScriptEngine/script_callback_ex.h"

CMapManager::CMapManager() : m_locations_wrapper(xr_new<CMapLocationWrapper>())
{
    m_locations_wrapper->registry().init(1);
}

CMapManager::~CMapManager() { xr_delete(m_locations_wrapper); }

MapLocationList& CMapManager::Locations()
{
    if (!m_locations)
    {
        m_locations = &m_locations_wrapper->registry().objects();
        for (CMapLocation& location : *m_locations)
            location.Restore(m_styles);
    }
    return *m_locations;
}

void CMapManager::Update()
{
    Locations().RemoveIf([&, now = Device.dwTimeGlobal](CMapLocation& location) {
        if (location.Refresh(m_styles, now))
            return false;
        Level().GameTaskManager().MapLocationRelcase(location.Id());
        return true;
    });
}

MapLocationId CMapManager::Add(CMapLocation location)
{
    location.Wear(m_styles);
    location.EnableSpot();
    return Locations().Add(std::move(location));
}

MapLocationId CMapManager::AddMapLocation(const shared_str& type, const u16 object_id)
{
    const MapLocationId id = Add({type, object_id});
    if (g_actor)
        Actor()->callback(GameObject::eMapLocationAdded)(type.c_str(), object_id);
    return id;
}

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

void CMapManager::RemoveMapLocation(const MapLocationId id)
{
    if (!Find(id))
        return;
    Level().GameTaskManager().MapLocationRelcase(id);
    Locations().Remove(id);
}

void CMapManager::RemoveMapLocation(const shared_str& type, const u16 object_id)
{
    if (const CMapLocation* location = GetMapLocation(type, object_id))
        RemoveMapLocation(location->Id());
}

void CMapManager::RemoveMapLocationByObjectID(const u16 object_id)
{
    while (const CMapLocation* location = Locations().FindOf(object_id, [](const CMapLocation&) { return true; }))
        RemoveMapLocation(location->Id());
}

void CMapManager::PointTo(const Pointed& locations)
{
    if (m_pointers_known && m_pointed == locations)
        return;

    DisableAllPointers();
    for (const MapLocationId id : locations)
    {
        if (CMapLocation* location = Find(id))
            location->EnablePointer();
    }
    m_pointed = locations;
    m_pointers_known = true;
}

void CMapManager::DisableAllPointers()
{
    for (CMapLocation& location : Locations())
        location.DisablePointer();
    m_pointers_known = false;
}

void CMapManager::OnSpotsRead(const XMLDocument& map_spots, const float width_scale)
{
    m_styles.Read(map_spots, width_scale);
    // Those nobody has asked for yet are given their types when somebody does.
    if (!m_locations)
        return;
    for (CMapLocation& location : *m_locations)
        location.Wear(m_styles);
}
