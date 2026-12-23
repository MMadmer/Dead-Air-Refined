////////////////////////////////////////////////////////////////////////////
//	Module 		: cover_manager.h
//	Created 	: 24.03.2004
//  Modified 	: 24.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Cover manager class
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrEngine/profiler.h"
#include "cover_tree.h"

class CCoverPoint;

namespace LevelGraph
{
class CLevelVertex;
};

namespace smart_cover
{
class cover;
class storage;
class object;
};

namespace luabind
{
namespace adl
{
class object;
}
}

// Any thread may ask for covers; they are changed on the main thread, between the queries.
class CCoverManager
{
public:
    using Storage = smart_cover::storage;
    using Cover = smart_cover::cover;
    using SmartCovers = xr_vector<Cover*>;

protected:
    CCoverTree m_covers;
    xr_vector<u8> m_temp; // a byte each: several threads write it
    // The covers nodes give, those of one change in one block. One taken off the map stays here until the level ends:
    // somebody may hold it as the cover they chose.
    xr_vector<xr_vector<CCoverPoint>> m_points;
    bool edge_point(u32 index) const;

private:
    Storage* m_smart_covers_storage;
    SmartCovers m_smart_covers; // in the order of their names' addresses

protected:
    IC bool edge_vertex(u32 index) const;
    IC bool cover(LevelGraph::CLevelVertex* v, u32 index0, u32 index1) const;
    IC bool critical_point(LevelGraph::CLevelVertex* v, u32 index, u32 index0, u32 index1) const;
    IC bool critical_cover(u32 index) const;

private:
    template <typename _evaluator_type, typename _restrictor_type>
    IC bool inertia(
        Fvector const& position, float radius, _evaluator_type& evaluator, const _restrictor_type& restrictor) const;

    void change(const xr_vector<CCoverPoint*>& removed, xr_vector<CCoverPoint> added);
    SmartCovers::const_iterator find_smart_cover(shared_str const& cover_id) const;

public:
    CCoverManager();
    virtual ~CCoverManager();
    void compute_static_cover();
    // The links or the covers of these nodes changed (a voxel terrain's): their points are made anew.
    void update(const xr_vector<u32>& vertices);
    const CCoverTree& covers() const { return m_covers; }
    IC Storage* smart_covers_storage() const;
    void clear();
    // Covers farther up or down than `height` are no choice.
    template <typename _evaluator_type, typename _restrictor_type>
    IC const CCoverPoint* best_cover(const Fvector& position, float radius, _evaluator_type& evaluator,
        const _restrictor_type& restrictor, float height = 3.f) const;
    template <typename _evaluator_type>
    IC const CCoverPoint* best_cover(const Fvector& position, float radius, _evaluator_type& evaluator) const;
    IC bool operator()(const CCoverPoint*) const;
    IC float weight(const CCoverPoint*) const;
    IC void finalize(const CCoverPoint*) const;
    Cover const* add_smart_cover(LPCSTR table_name, smart_cover::object const& object, bool const& is_combat_cover,
        bool const& can_fire, luabind::adl::object const& loopholes);
    Cover* smart_cover(shared_str const& cover_id) const;
    bool has_smart_cover(shared_str const& cover_id) const;
};

#include "cover_manager_inline.h"
