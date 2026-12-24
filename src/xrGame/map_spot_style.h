// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrUICore/XML/xrUIXmlParser.h"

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
    MapSpotStyles();

    // The number of a type; it stays the same when the file is read again.
    u16 Find(const shared_str& type);
    const MapSpotStyle& operator[](u16 style) const { return m_styles[style]; }
    const MapSpotNode& Node(u16 node) const { return m_nodes[node]; }
    CUIXml& Xml() { return m_xml; }

    // Another number after every reading of the file: a window made before it is of the past.
    u32 Revision() const { return m_revision; }
    void Reread();

    // An <xms-patch> of map_spots.xml, laid over the file at every reading; empty leaves the file alone. Answers
    // whether it is another one.
    bool SetPatch(pcstr patch, pcstr owner_id);

private:
    void Load();
    MapSpotStyle Read(const shared_str& type);
    MapSpotLook ReadLook(pcstr path, MapSpotKind kind, pcstr default_border);
    u16 FindNode(const shared_str& path, MapSpotKind kind);

    CUIXml m_xml;
    xr_vector<MapSpotStyle> m_styles;
    xr_vector<MapSpotNode> m_nodes;
    xr_string m_patch;
    xr_string m_patch_owner;
    u32 m_revision{};
};
