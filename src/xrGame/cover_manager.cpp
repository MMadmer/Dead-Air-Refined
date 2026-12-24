////////////////////////////////////////////////////////////////////////////
//	Module 		: cover_manager.cpp
//	Created 	: 24.03.2004
//  Modified 	: 24.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Cover manager class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"

#include "xrCore/Threading/ParallelFor.hpp"

#include "xrAICore/Navigation/level_graph.h"
#include "cover_manager.h"
#include "ai_space.h"
#include "cover_point.h"
#include "Common/object_broker.h"
#include "smart_cover.h"
#include "smart_cover_loophole.h"
#include "smart_cover_storage.h"
#include "smart_cover_object.h"

#define MIN_COVER_VALUE 16

CCoverManager::CCoverManager()
{
    m_smart_covers_storage = nullptr;
}

CCoverManager::~CCoverManager()
{
    clear();
}

IC bool CCoverManager::edge_vertex(u32 index) const
{
    CLevelGraph::CLevelVertex* v = ai().level_graph().vertex(index);
    return ((!ai().level_graph().valid_vertex_id(v->link(0)) && (v->high_cover(0) < MIN_COVER_VALUE)) ||
        (!ai().level_graph().valid_vertex_id(v->link(1)) && (v->high_cover(1) < MIN_COVER_VALUE)) ||
        (!ai().level_graph().valid_vertex_id(v->link(2)) && (v->high_cover(2) < MIN_COVER_VALUE)) ||
        (!ai().level_graph().valid_vertex_id(v->link(3)) && (v->high_cover(3) < MIN_COVER_VALUE)) ||
        (!ai().level_graph().valid_vertex_id(v->link(0)) && (v->low_cover(0) < MIN_COVER_VALUE)) ||
        (!ai().level_graph().valid_vertex_id(v->link(1)) && (v->low_cover(1) < MIN_COVER_VALUE)) ||
        (!ai().level_graph().valid_vertex_id(v->link(2)) && (v->low_cover(2) < MIN_COVER_VALUE)) ||
        (!ai().level_graph().valid_vertex_id(v->link(3)) && (v->low_cover(3) < MIN_COVER_VALUE)));
}

IC bool CCoverManager::cover(CLevelGraph::CLevelVertex* v, u32 index0, u32 index1) const
{
    return (ai().level_graph().valid_vertex_id(v->link(index0)) &&
        ai().level_graph().valid_vertex_id(ai().level_graph().vertex(v->link(index0))->link(index1)) &&
        m_temp[ai().level_graph().vertex(v->link(index0))->link(index1)]);
}

IC bool CCoverManager::critical_point(CLevelGraph::CLevelVertex* v, u32 index, u32 index0, u32 index1) const
{
    return (!ai().level_graph().valid_vertex_id(v->link(index)) &&
        (!ai().level_graph().valid_vertex_id(v->link(index0)) || !ai().level_graph().valid_vertex_id(v->link(index1)) ||
            cover(v, index0, index) || cover(v, index1, index)));
}

IC bool CCoverManager::critical_cover(u32 index) const
{
    CLevelGraph::CLevelVertex* v = ai().level_graph().vertex(index);
    return (critical_point(v, 0, 1, 3) || critical_point(v, 2, 1, 3) || critical_point(v, 1, 0, 2) ||
        critical_point(v, 3, 0, 2));
}

bool CCoverManager::edge_point(u32 index) const
{
    const CLevelGraph& graph = ai().level_graph();
    const CLevelGraph::CLevelVertex& vertex = *graph.vertex(index);
    if (graph.spare(index))
        return false;
    if (vertex.high_cover(0) + vertex.high_cover(1) + vertex.high_cover(2) + vertex.high_cover(3) ||
        vertex.low_cover(0) + vertex.low_cover(1) + vertex.low_cover(2) + vertex.low_cover(3))
        return edge_vertex(index);
    return false;
}

void CCoverManager::change(const xr_vector<CCoverPoint*>& removed, xr_vector<CCoverPoint> added)
{
    xr_vector<CCoverPoint*> points;
    points.reserve(added.size());
    if (!added.empty())
        for (CCoverPoint& point : m_points.emplace_back(std::move(added)))
            points.push_back(&point);
    m_covers.change(removed, points);
}

void CCoverManager::update(const xr_vector<u32>& vertices)
{
    if (m_temp.empty())
        return;
    const CLevelGraph& graph = ai().level_graph();
    for (const u32 id : vertices)
        m_temp[id] = edge_point(id);
    xr_vector<CCoverPoint*> removed;
    xr_vector<CCoverPoint> added;
    for (const u32 id : vertices)
    {
        const bool is_cover = m_temp[id] && critical_cover(id);
        const Fvector position = graph.vertex_position(id);
        if (CCoverPoint* point = m_covers.cover_of_vertex(position, id))
        {
            if (is_cover && point->position().y == position.y)
                continue;
            removed.push_back(point);
        }
        if (is_cover)
            added.emplace_back(position, id);
    }
    if (!removed.empty() || !added.empty())
        change(removed, std::move(added));
}

void CCoverManager::compute_static_cover()
{
    clear();

    const CLevelGraph& graph = ai().level_graph();
    const u32 levelVertexCount = graph.header().vertex_count();
    m_covers.reset(graph.header().box(), graph.header().cell_size() * .5f);
    m_temp.resize(levelVertexCount);

    xr_parallel_for("ai: covers", TaskRange<u32>(0, levelVertexCount), [&](const TaskRange<u32>& range)
    {
        for (u32 i = range.begin(); i != range.end(); ++i)
        {
            m_temp[i] = edge_point(i);
        }
    });

    xr_vector<CCoverPoint> points;
    for (u32 i = 0; i < levelVertexCount; ++i)
        if (m_temp[i] && critical_cover(i))
            points.emplace_back(graph.vertex_position(i), i);
    points.shrink_to_fit();
    change({}, std::move(points));

    VERIFY(!m_smart_covers_storage);
    m_smart_covers_storage = xr_new<smart_cover::storage>();
}

void CCoverManager::clear()
{
    m_covers.clear();
    m_points.clear();
    m_temp.clear();
    for (Cover* cover : m_smart_covers)
        xr_delete(cover);
    m_smart_covers.clear();
    xr_delete(m_smart_covers_storage);
}

static bool name_less(smart_cover::cover const* cover, shared_str const& id)
{
    return cover->get_object().cName()._get() < id._get();
}

CCoverManager::Cover const* CCoverManager::add_smart_cover(LPCSTR table_name, smart_cover::object const& object,
    bool const& is_combat_cover, bool const& can_fire, luabind::adl::object const& loopholes)
{
    Cover* smart_cover =
        xr_new<Cover>(object, m_smart_covers_storage->description(table_name), is_combat_cover, can_fire, loopholes);

    // The nodes' covers inside of it are its own business.
    xr_vector<CCoverPoint*> inside;
    for (const smart_cover::loophole* loophole : smart_cover->loopholes())
        m_covers.nearest(smart_cover->fov_position(*loophole), object.Radius() + 1.f, [&](const CCoverTree::Cover& cover) {
            if (!cover.point->m_is_smart_cover && object.inside(cover.position))
                inside.push_back(cover.point);
        });
    CCoverPoint* const added = smart_cover;
    m_covers.change(inside, {&added, 1});

    const shared_str name = object.cName();
    m_smart_covers.insert(std::lower_bound(m_smart_covers.begin(), m_smart_covers.end(), name, name_less), smart_cover);

    return (smart_cover);
}

CCoverManager::SmartCovers::const_iterator CCoverManager::find_smart_cover(shared_str const& cover_id) const
{
    const auto found = std::lower_bound(m_smart_covers.begin(), m_smart_covers.end(), cover_id, name_less);
    return found != m_smart_covers.end() && (*found)->id()._get() == cover_id._get() ? found : m_smart_covers.end();
}

CCoverManager::Cover* CCoverManager::smart_cover(shared_str const& cover_id) const
{
    const auto found = find_smart_cover(cover_id);
    VERIFY2(found != m_smart_covers.end(), make_string("smart_cover [%s] not found", cover_id.c_str()));

    return (*found);
}

// smart_cover() dereferences end() on a miss once the VERIFY is gone, so callers that get the id
// from outside (Lua) ask this first.
bool CCoverManager::has_smart_cover(shared_str const& cover_id) const
{
    return find_smart_cover(cover_id) != m_smart_covers.end();
}
