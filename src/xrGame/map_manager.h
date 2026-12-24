// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "GameTaskDefs.h"
#include "map_location_list.h"
#include "map_route.h"
#include "map_spot_style.h"

#include <array>

class CInventoryOwner;
class CMapLocationWrapper;

// The marks on the player's maps. They belong to the simulation, which saves them; what they look like and which of
// them are still due is worked out here, on the main thread. Everybody but the maps knows a location by its name.
class CMapManager final : public CUIResetNotifier
{
public:
    CMapManager();
    ~CMapManager() override;

    void Update();

    MapLocationList& Locations();
    CMapLocation* Find(MapLocationId id) { return Locations().Find(id); }
    CMapLocation* GetMapLocation(const shared_str& type, u16 object_id) { return Locations().Find(type, object_id); }
    bool HasMapLocation(const shared_str& type, u16 object_id) { return GetMapLocation(type, object_id) != nullptr; }

    MapLocationId AddMapLocation(const shared_str& type, u16 object_id);
    // Marks somebody by what he is to the player; the mark there is lives on.
    MapLocationId AddRelationLocation(CInventoryOwner* person);

    void RemoveMapLocation(MapLocationId id);
    void RemoveMapLocation(const shared_str& type, u16 object_id);
    void RemoveMapLocationByObjectID(u16 object_id);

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

    void OnUIReset() override;
    // The look a module's PDA layout gives the map spots: an <xms-patch> of map_spots.xml, applied
    // now and whenever the file is read again. Empty leaves the stock spots.
    void SetSpotPatch(pcstr patch, pcstr owner_id);

    MapSpotStyles& Styles() { return m_styles; }
    MapRoutes& Routes() { return m_routes; }

private:
    MapLocationId Add(CMapLocation location);

    CMapLocationWrapper* m_locations_wrapper;
    MapLocationList* m_locations{};
    MapSpotStyles m_styles;
    MapRoutes m_routes;
    Pointed m_pointed;
    bool m_pointers_known{};
};
