// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "alife/map_location.h"
#include "interface/map_spot.h"
#include "level/map_spot_style.h"
#include "xrEngine/device.h"
#include "xrUICore/XML/xrUIXmlParser.h"

class CMapManager;
class CUICustomMap;

// map_spots.xml for this screen: the maps make their windows of it, and the locations have their types from it. It is read
// again when the interface is another one.
class MapSpotsFile final : public CUIResetNotifier
{
public:
    explicit MapSpotsFile(CMapManager& manager);

    void OnUIReset() override { Read(); }
    // The look a module's PDA layout gives the spots: an <xms-patch>, laid over the file now and whenever it is read
    // again. Empty leaves the file alone.
    void SetPatch(pcstr patch, pcstr owner_id);

    CUIXml& Xml() { return m_xml; }

private:
    void Read();

    CMapManager& m_manager;
    CUIXml m_xml;
    xr_string m_patch;
    xr_string m_patch_owner;
};

// The windows of the map locations on one map: a spot, the border around it and the pointer to it when it is past the
// edge. They are the only children of the map and stand in the order of the locations. What is shown stays where it is
// from frame to frame; a window that has nothing to show waits for the next location of the same look.
class MapSpotsView
{
public:
    enum class Kind : u8
    {
        MiniMap, // of the level the player is on, with the ways to the others
        LevelMap, // of any level, its spots follow the zoom
    };

    MapSpotsView(CUICustomMap& map, Kind kind) : m_map(map), m_kind(kind) {}
    ~MapSpotsView();

    // Brings the windows to what the locations are now.
    void Update(float zoom = 1.f);
    // The size of the spots that follow the zoom, after their animations had their say.
    void Scale(float zoom);
    void Clear();

private:
    // The windows made of one node of map_spots.xml.
    struct Pool
    {
        xr_vector<CMapSpot*> free;
        Frect box; // of a window at 0, 0
        Fvector2 scale_bounds;
        bool scales;
        bool is_measured{};
    };

    struct Shown
    {
        CMapSpot* window;
        u32 location; // its number
        MapSpotRole role;
        u16 node;

        std::pair<u32, MapSpotRole> Place() const { return {location, role}; }
    };

    void Show(CMapLocation& location);
    void ShowHere(CMapLocation& location, const MapSpotLook& look);
    void ShowWayOut(CMapLocation& location, u16 pointer);
    void ShowPointer(const CMapLocation& location, u16 node, const Fvector2& target);
    const MapSpotLook* LookOf(const CMapLocation& location) const;
    bool IsFollowed(const CMapLocation& location) const;

    // The box of a window of the node on the map, false when it is not to be seen at this zoom.
    bool BoxOf(u16 node, const Fvector2& position, Frect& box);
    CMapSpot& Take(const CMapLocation& location, MapSpotRole role, u16 node);
    void Release(const Shown& shown);
    void Finish();
    CMapSpot* Make(u16 node) const;
    Pool& PoolOf(u16 node);
    void DeletePools();

    CUICustomMap& m_map;
    xr_vector<Pool> m_pools; // by the node
    xr_vector<Shown> m_shown; // in the order they are drawn
    xr_vector<Shown> m_next;
    size_t m_passed{}; // of m_shown, by the pass that makes m_next
    std::array<MapLocationId, 2> m_followed; // the locations of the tasks the player follows
    float m_zoom{1.f};
    u32 m_revision{};
    Kind m_kind;
    bool m_is_reordered{};
};
