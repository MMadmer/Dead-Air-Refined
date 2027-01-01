// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "alife/GameTaskDefs.h"
#include "alife/map_location_list.h"
#include "object/map_route.h"
#include "level/map_spot_style.h"

#include <array>
#include "alife/map_location.h"

class CInventoryOwner;
class CMapLocationWrapper;

// Which kinds of marks the player has on his maps.
struct KindsOfMarks
{
    bool treasures{true};
    bool quest_people{true};
    bool secondary_tasks{true};
    bool primary_objects{true};

    bool Has(MarkKind kind) const;
    // A mark is seen while its kind is and while nobody put it away by itself.
    bool Show(const CMapLocation& location) const { return location.SpotEnabled() && Has(location.Kind()); }
};

// The marks on the player's maps. They belong to the simulation, which saves them; what they look like and which of
// them are still due is worked out here, on the main thread. Everybody but the maps knows a location by its name.
class CMapManager final
{
public:
    CMapManager();
    ~CMapManager();

    void Update();

    MapLocationList& Locations();
    CMapLocation* Find(MapLocationId id) { return Locations().Find(id); }
    CMapLocation* GetMapLocation(const shared_str& type, u16 object_id) { return Locations().Find(type, object_id); }
    bool HasMapLocation(const shared_str& type, u16 object_id) { return GetMapLocation(type, object_id) != nullptr; }
    // The first one that no task has put there.
    CMapLocation* GetFreeMapLocation(const shared_str& type, u16 object_id);

    MapLocationId AddMapLocation(const shared_str& type, u16 object_id);

    void RemoveMapLocation(MapLocationId id);
    // The mark of a task only when there is no free one.
    void RemoveMapLocation(const shared_str& type, u16 object_id);
    void RemoveMapLocationByObjectID(u16 object_id);

    // Kept in the save of the actor.
    const KindsOfMarks& ShownKinds() const { return m_shown_kinds; }
    void ShowKinds(const KindsOfMarks& kinds) { m_shown_kinds = kinds; }
    void RestoreKinds(const KindsOfMarks& kinds);
    bool Shows(const CMapLocation& location) const { return m_shown_kinds.Show(location); }

    // The maps point at these locations and at no others.
    using Pointed = std::array<MapLocationId, eTaskTypeCount>;
    void PointTo(const Pointed& locations);
    // For a script that switches pointers itself: they hold until the player's tasks are next looked at.
    void DisableAllPointers();
    void OnPointersSwitched() { m_pointers_known = false; }

    // The simulation is another one.
    void ResetStorage()
    {
        m_locations = nullptr;
        m_pointers_known = false;
    }

    // map_spots.xml was read, for the first time or again (MapSpotsFile): the locations follow what it says now.
    void OnSpotsRead(const XMLDocument& map_spots, float width_scale);

    const MapSpotStyles& Styles() const { return m_styles; }
    MapRoutes& Routes() { return m_routes; }

private:
    MapLocationId Add(CMapLocation location);

    CMapLocationWrapper* m_locations_wrapper;
    MapLocationList* m_locations{};
    MapSpotStyles m_styles;
    MapRoutes m_routes;
    KindsOfMarks m_shown_kinds;
    Pointed m_pointed;
    bool m_pointers_known{};
};
