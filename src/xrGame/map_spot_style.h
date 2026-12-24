// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCommon/xr_vector.h"
#include "xrCore/_flags.h"
#include "xrCore/_vector2.h"
#include "xrCore/xrstring.h"

class XMLDocument;

// What a node of map_spots.xml makes a window of.
enum class MapSpotKind : u8
{
    Plain,
    MiniMap, // tells the storeys apart
    Complex, // with icons around it and a timer
};

struct MapSpotNode
{
    shared_str path;
    MapSpotKind kind{};
};

// The windows of one location on one map, by their nodes.
struct MapSpotLook
{
    static constexpr u16 Nothing{u16(-1)};

    u16 spot{Nothing};
    u16 pointer{Nothing};
    u16 border{Nothing}; // while its pointer is on: the task the player follows
    u16 border_inactive{Nothing};
};

// What map_spots.xml says of a type of map locations.
struct MapSpotStyle
{
    shared_str type;
    shared_str hint;
    Fvector2 size{}; // of the spot of the level map
    MapSpotLook level;
    MapSpotLook mini;
    MapSpotLook complex; // takes the place of the spot of the level map
    flags32 flags{}; // CMapLocation's, every location of the type gets them
    u32 ttl{}; // milliseconds a location lives, 0 - as long as its object

    bool IsBlank() const
    {
        return level.spot == MapSpotLook::Nothing && mini.spot == MapSpotLook::Nothing &&
            complex.spot == MapSpotLook::Nothing;
    }
};

// The types of map locations, each read from map_spots.xml once, when the first location of it is made.
class MapSpotStyles
{
public:
    // map_spots.xml for this screen, which stays where it is until another one is given; `width_scale` is what a width
    // is multiplied by there. The types that are known are read again and keep their numbers.
    void Read(const XMLDocument& map_spots, float width_scale);

    // The number of a type.
    u16 Find(const shared_str& type);
    const MapSpotStyle& operator[](u16 style) const { return m_styles[style]; }
    const MapSpotNode& Node(u16 node) const { return m_nodes[node]; }

    // Another number after every reading of the file: a window made before it is of the past.
    u32 Revision() const { return m_revision; }

private:
    MapSpotStyle StyleOf(const shared_str& type);
    MapSpotLook ReadLook(pcstr path, MapSpotKind kind, pcstr default_border);
    u16 FindNode(const shared_str& path, MapSpotKind kind);

    const XMLDocument* m_xml{};
    xr_vector<MapSpotStyle> m_styles;
    xr_vector<MapSpotNode> m_nodes;
    float m_width_scale{1.f};
    u32 m_revision{};
};
