////////////////////////////////////////////////////////////////////////////
//	Module 		: game_graph_space.h
//	Created 	: 18.02.2003
//  Modified 	: 11.12.2004
//	Author		: Dmitriy Iassenev
//	Description : Game graph namespace
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrCommon/xr_vector.h"
#include "xrCore/FixedVector.h"
#include "Common/GUID.hpp"

class CGameGraph;

namespace GameGraph
{
using _GRAPH_ID = u16;
using _LEVEL_ID = u8;
using _LOCATION_ID = u8;

enum
{
    LOCATION_TYPE_COUNT = 4,
    LOCATION_COUNT = (u32(1) << (8 * sizeof(_LOCATION_ID))),
};

class
    SLevel
{
    shared_str m_name;
    Fvector m_offset;
    _LEVEL_ID m_id;
    shared_str m_section;
    xrGUID m_guid;

public:
    IC const shared_str& name() const { return (m_name); }
    IC const Fvector& offset() const { return (m_offset); }
    IC const _LEVEL_ID& id() const { return (m_id); }
    IC const shared_str& section() const { return (m_section); }
    IC const xrGUID& guid() const { return (m_guid); }
    IC void load(IReader* reader);
    IC void save(IWriter* writer);

    friend class ::CGameGraph;
};

// The levels by their id. Scripts walk it, so an element is a real pair.
class LEVEL_MAP
{
public:
    using value_type = std::pair<_LEVEL_ID, SLevel>;
    using const_iterator = xr_vector<value_type>::const_iterator;
    using iterator = xr_vector<value_type>::iterator;

    [[nodiscard]] iterator begin() { return m_items.begin(); }
    [[nodiscard]] iterator end() { return m_items.end(); }
    [[nodiscard]] const_iterator begin() const { return m_items.begin(); }
    [[nodiscard]] const_iterator end() const { return m_items.end(); }
    [[nodiscard]] size_t size() const { return m_items.size(); }
    void clear() { m_items.clear(); }

    [[nodiscard]] const_iterator find(const _LEVEL_ID id) const
    {
        const auto it = std::ranges::lower_bound(m_items, id, {}, &value_type::first);
        return it != m_items.end() && it->first == id ? it : m_items.end();
    }

    // A second level of one id takes the place of the first.
    void add(const _LEVEL_ID id, const SLevel& level)
    {
        const auto it = std::ranges::lower_bound(m_items, id, {}, &value_type::first);
        if (it != m_items.end() && it->first == id)
            it->second = level;
        else
            m_items.emplace(it, id, level);
    }

private:
    xr_vector<value_type> m_items;
};

#pragma pack(push, 1)
class
    CEdge
{
    _GRAPH_ID m_vertex_id;
    float m_path_distance;

public:
    IC const _GRAPH_ID& vertex_id() const;
    IC const float& distance() const;
};
class CGameVertex
{
private:
    Fvector tLocalPoint;
    Fvector tGlobalPoint;
    u32 tLevelID : 8;
    u32 tNodeID : 24;
    u8 tVertexTypes[LOCATION_TYPE_COUNT];
    u32 dwEdgeOffset;
    u32 dwPointOffset;
    u8 tNeighbourCount;
    u8 tDeathPointCount;

public:
    IC const Fvector& level_point() const;
    IC const Fvector& game_point() const;
    IC _LEVEL_ID level_id() const;
    IC u32 level_vertex_id() const;
    IC const u8* vertex_type() const;
    IC const u8& edge_count() const;
    IC const u32& edge_offset() const;
    IC const u8& death_point_count() const;
    IC const u32& death_point_offset() const;
    friend class ::CGameGraph;
};
class CHeader
{
private:
    u8 m_version;
    _GRAPH_ID m_vertex_count;
    u32 m_edge_count;
    u32 m_death_point_count;
    xrGUID m_guid;
    LEVEL_MAP m_levels;

public:
    IC const u8& version() const;
    IC _LEVEL_ID level_count() const;
    IC const _GRAPH_ID& vertex_count() const;
    IC const u32& edge_count() const;
    IC const u32& death_point_count() const;
    IC const xrGUID& guid() const;
    IC const LEVEL_MAP& levels() const;
    IC bool level_exist(const _LEVEL_ID& id) const;
    IC bool level_exist(pcstr level_name) const;
    IC const SLevel& level(const _LEVEL_ID& id) const;
    IC const SLevel& level(LPCSTR level_name) const;
    IC const SLevel* level(LPCSTR level_name, bool) const;
    IC void load(IReader* reader);
    IC void save(IWriter* reader);
    friend class ::CGameGraph;
};
#pragma pack(pop)

class
    CLevelPoint
{
    Fvector tPoint;
    u32 tNodeID;
    float fDistance;

public:
    IC const Fvector& level_point() const { return (tPoint); }
    IC u32 level_vertex_id() const { return (tNodeID); }
    IC float distance() const { return (fDistance); }
};

struct STerrainPlace
{
    svector<_LOCATION_ID, LOCATION_TYPE_COUNT> tMask;
};

using TERRAIN_VECTOR = xr_vector<STerrainPlace>;
}
