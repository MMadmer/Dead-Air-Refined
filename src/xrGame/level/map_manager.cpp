// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "level/map_manager.h"

#include "object/GameObject.h"
#include "level/GametaskManager.h"
#include "object/Level.h"
#include "alife/alife_registry_wrappers.h"
#include "xrEngine/game_object_space.h"

#include "xrScriptEngine/script_callback_ex.h"
#include "alife/alife_registry_wrapper.h"
#include "object/entity_alive.h"
#include "object/IPlayer.h"
#include "xrEngine/IGame_Level.h"

bool KindsOfMarks::Has(const MarkKind kind) const
{
    switch (kind)
    {
    case MarkKind::Treasure: return treasures;
    case MarkKind::QuestPerson: return quest_people;
    case MarkKind::SecondaryTask: return secondary_tasks;
    case MarkKind::PrimaryObject: return primary_objects;
    default: return true;
    }
}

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
    if (IPlayer* const player = the_player())
        player->body().callback(GameObject::eMapLocationAdded)(type.c_str(), object_id);
    return id;
}

CMapLocation* CMapManager::GetFreeMapLocation(const shared_str& type, const u16 object_id)
{
    return Locations().FindOf(object_id,
        [&type](const CMapLocation& location) { return location.Type() == type && location.OwnerTask().empty(); });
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
    const CMapLocation* location = GetFreeMapLocation(type, object_id);
    if (!location)
        location = GetMapLocation(type, object_id);
    if (location)
        RemoveMapLocation(location->Id());
}

void CMapManager::RemoveMapLocationByObjectID(const u16 object_id)
{
    while (const CMapLocation* location = Locations().FindOf(object_id, [](const CMapLocation&) { return true; }))
        RemoveMapLocation(location->Id());
}

void CMapManager::RestoreKinds(const KindsOfMarks& kinds)
{
    m_shown_kinds = kinds;
    // The saves before 1.7.1 put away every mark of a kind one by one.
    for (CMapLocation& location : Locations())
    {
        if (!kinds.Has(location.Kind()))
            location.EnableSpot();
    }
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
