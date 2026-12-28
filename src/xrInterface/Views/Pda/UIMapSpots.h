// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Views/Pda/map_spot.h"

class CUICustomMap;

// The windows of the marks on one map: a spot, the border around it and the pointer to it when it is past the edge. They
// are the last children of the map and stand in the order of the marks. What is shown stays where it is from frame to
// frame; a window that has nothing to show waits for the next mark of the same look. While neither the marks nor the map
// change, nothing is done.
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

    // Brings the windows to what the marks are now.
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
        u32 order; // of the mark
        MapSpotRole role;
        u16 node;

        std::pair<u32, MapSpotRole> Place() const { return {order, role}; }
    };

    // What the places of the windows were counted from.
    struct Seen
    {
        u32 marks{};
        Frect map{}, area{};
        float heading{}, zoom{};

        bool operator==(const Seen& other) const;
    };

    void ShowHere(const ui::MarkView& mark, const ui::MarkLook& look);
    void ShowPointer(const ui::MarkView& mark, u16 node, const Fvector2& target);

    // The box of a window of the node on the map, false when it is not to be seen at this zoom.
    bool BoxOf(u16 node, const Fvector2& position, Frect& box);
    CMapSpot& Take(const ui::MarkView& mark, MapSpotRole role, u16 node);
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
    Seen m_seen;
    float m_zoom{1.f};
    float m_pointer_distance{}; // to the task that is past the edge
    u32 m_looks{};
    Kind m_kind;
    bool m_is_reordered{};
};
