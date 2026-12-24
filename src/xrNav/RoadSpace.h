// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Where on the ground a vehicle has room: for every node of the level's graph how far it is to the nearest thing that stops
// a body of one height. A narrow and a wide one share it, each asks for the room it needs. It is known by tiles
// (TileStore.h); what they hold is a byte a node, which stays.
#pragma once

#include "TileStore.h"
#include "Vehicle.h"

#include "xrCore/xrCore.h"
#include "xrCore/_fbox.h"
#include "xrCore/_fbox2.h"
#include "xrCommon/xr_vector.h"

#include <array>
#include <optional>
#include <span>
#include <variant>

namespace Nav
{
// A node of the ground as a tile is made of them.
struct RoadNode
{
    static constexpr u32 None = u32(-1);

    u32 id;
    Fvector place;
    Fvector normal;
    std::array<u32, 4> next; // towards -x, +z, +x, -z; None where there is none

    float height(const float x, const float z) const
    {
        return place.y - (normal.x * (x - place.x) + normal.z * (z - place.z)) / normal.y;
    }
};

using RoadTriangle = std::array<Fvector, 3>;

class RoadSpace
{
public:
    static constexpr s32 Side = 32; // of a tile, in nodes
    static constexpr float Widest = 4.f; // no more than that is told apart, metres

    struct NodeRoom
    {
        u32 node;
        u8 room;
    };
    using Rooms = xr_vector<NodeRoom>;

    // The nodes of the level's graph: the middles of the first and the last of them, the side of one and their count.
    RoadSpace(const Fbox& level, float cell, u32 nodes, const RoadBody& body);
    RoadSpace(const RoadSpace&) = delete;

    const RoadBody& body() const { return m_body; }

    // ---- Asked from any thread ----

    // Metres from the middle of a node, which is at that place, to what stops the body. What is unknown is asked for by
    // asking.
    std::optional<float> room(const u32 node, const Fvector& place) const
    {
        if (const u8 known = m_rooms[node]; known != Unknown)
            return float(known) / Parts;
        m_tiles.want(tile_at(place));
        return std::nullopt;
    }
    // Grows whenever ground somebody may go by has become another.
    u32 changes() const { return m_tiles.changes(); }
    // Whether the ground in a box, by x and z, is still what it was when there had been so many changes.
    bool is_same(const Fbox2& box, u32 since) const;

    // ---- The owner's, on the game thread ----

    void take_wanted(xr_vector<u32>& tiles, const u32 most = u32(-1)) { m_tiles.take_wanted(tiles, most); }
    // The nodes and the level a tile is made of: those with their middles in the box.
    Fbox box_of(u32 tile) const;
    void adopt(u32 tile, const Rooms& rooms);
    // The nodes are others there, by x and z.
    void changed(const Fbox2& box);

    // On any thread, out of the nodes and the triangles in the tile's box.
    Rooms make(u32 tile, std::span<const RoadNode> nodes, std::span<const RoadTriangle> level) const;

    u32 known() const { return m_tiles.known(); }
    size_t memory() const { return m_rooms.size(); }

private:
    static constexpr u8 Unknown = 255;
    static constexpr float Parts = 63.f; // of a metre

    const RoadBody m_body;
    const float m_cell;
    const Fvector2 m_corner; // the middle of the first node
    const float m_lowest, m_highest; // what a body may meet
    const std::array<s32, 2> m_size; // tiles
    TileStore<std::monostate> m_tiles;
    xr_vector<u8> m_rooms;

    u32 tile_at(const Fvector& place) const;
    // Calls `visit` for the tiles a box touches while it answers true; whether it did for all.
    template <typename Visit>
    bool all_in(const Fbox2& box, const Visit& visit) const;
};
} // namespace Nav
