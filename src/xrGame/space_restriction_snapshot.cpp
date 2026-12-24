// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "space_restriction_snapshot.h"

#include <algorithm>

namespace
{
u32 place_of_node(const u32 node) { return ai().level_graph().vertex(node)->position().xz(); }
} // namespace

void sort_border(xr_vector<u32>& nodes)
{
    std::sort(nodes.begin(), nodes.end());
    nodes.erase(std::unique(nodes.begin(), nodes.end()), nodes.end());
    std::sort(nodes.begin(), nodes.end(), [](const u32 a, const u32 b) { return place_of_node(a) < place_of_node(b); });
}

// ---- Several restrictors as one ----

CRestrictionSnapshot::Region::Region(const Restrictors restrictors) : m_restrictors(restrictors.begin(), restrictors.end())
{
    if (m_restrictors.empty())
        return;
    if (m_restrictors.size() == 1)
    {
        m_border = m_restrictors.front()->border();
        return;
    }

    Fbox box;
    box.invalidate();
    for (const IRestrictor* restrictor : m_restrictors)
    {
        const auto [centre, radius] = restrictor->bounds();
        box.modify(Fvector().sub(centre, radius));
        box.modify(Fvector().add(centre, radius));
    }
    box.getcenter(m_bounds.P);
    for (const IRestrictor* restrictor : m_restrictors)
    {
        const auto [centre, radius] = restrictor->bounds();
        m_bounds.R = std::max(m_bounds.R, m_bounds.P.distance_to(centre) + radius);
    }
    m_bounds.R += EPS_L;

    // The edge of one that lies within another is no edge.
    for (const IRestrictor* restrictor : m_restrictors)
        m_border.insert(m_border.end(), restrictor->border().begin(), restrictor->border().end());
    std::erase_if(m_border, [this](const u32 node) { return is_node_inside(*this, node, false); });
    sort_border(m_border);
}

bool CRestrictionSnapshot::Region::inside(const Fsphere& ball) const
{
    if (m_restrictors.size() > 1 && !m_bounds.intersect(ball))
        return false;
    return std::ranges::any_of(m_restrictors, [&](const IRestrictor* restrictor) { return restrictor->inside(ball); });
}

bool CRestrictionSnapshot::Region::on_border(const u32 node) const
{
    const auto same_place = std::ranges::equal_range(m_border, place_of_node(node), {}, place_of_node);
    return std::ranges::find(same_place, node) != same_place.end();
}

// ---- Those it may not leave and those it may not enter ----

CRestrictionSnapshot::CRestrictionSnapshot(const Restrictors out, const Restrictors in) : m_out(out), m_in(in)
{
    if (!m_out)
    {
        m_border = m_in.border();
        return;
    }
    std::ranges::copy_if(m_out.border(), std::back_inserter(m_border),
        [this](const u32 node) { return !m_in || !is_node_inside(m_in, node, false); });
    std::ranges::copy_if(m_in.border(), std::back_inserter(m_border),
        [this](const u32 node) { return is_node_inside(m_out, node, true); });
    std::ranges::sort(m_border);
    m_border.erase(std::unique(m_border.begin(), m_border.end()), m_border.end());
}

bool CRestrictionSnapshot::accessible(const Fsphere& ball) const
{
    const CLevelGraph& graph = ai().level_graph();
    if (!graph.valid_vertex_position(ball.P))
        return false;
    if ((m_out && !m_out.inside(ball)) || (m_in && m_in.inside(ball)))
        return false;

    const u32 node = graph.vertex_id(ball.P);
    if (!graph.valid_vertex_id(node))
        return !m_out;
    if (m_out.on_border(node) || m_in.on_border(node))
        return false;
    // The ground under the place as well.
    return !m_out || m_out.inside(Fsphere{{ball.P.x, graph.vertex_plane_y(node, ball.P.x, ball.P.z), ball.P.z}, EPS_L});
}

bool CRestrictionSnapshot::accessible(const u32 node, const float radius) const
{
    return (!m_out || is_node_inside(m_out, node, false, radius)) && (!m_in || !is_node_inside(m_in, node, true, radius));
}

const xr_vector<u32>& CRestrictionSnapshot::shore() const
{
    std::call_once(m_shore_is_known, [this] {
        const CLevelGraph& graph = ai().level_graph();
        std::ranges::copy_if(m_border, std::back_inserter(m_shore), [&](const u32 node) {
            CLevelGraph::const_iterator link, end;
            graph.begin(node, link, end);
            for (; link != end; ++link)
                if (const u32 next = graph.value(node, link); graph.valid_vertex_id(next) && accessible(next, EPS_L))
                    return true;
            return false;
        });
    });
    return m_shore;
}

u32 CRestrictionSnapshot::accessible_nearest(const Fvector& position, Fvector& result) const
{
    constexpr u32 none = u32(-1);
    const CLevelGraph& graph = ai().level_graph();

    u32 edge = none;
    float least = flt_max;
    for (const u32 node : shore())
        if (const float distance = graph.vertex_position(node).distance_to_sqr(position); distance < least)
        {
            least = distance;
            edge = node;
        }
    if (edge == none)
        return none;

    u32 nearest = none;
    least = flt_max;
    CLevelGraph::const_iterator link, end;
    graph.begin(edge, link, end);
    for (; link != end; ++link)
    {
        const u32 node = graph.value(edge, link);
        if (!graph.valid_vertex_id(node) || !accessible(node, EPS_L))
            continue;
        if (const float distance = graph.vertex_position(node).distance_to_sqr(position); distance < least)
        {
            least = distance;
            nearest = node;
        }
    }
    if (nearest == none)
        return none;

    const Fvector middle = graph.vertex_position(nearest);
    const float reach = graph.header().cell_size() * .5f - EPS_L;
    least = flt_max;
    const auto offer = [&](const Fvector& place) {
        if (const float distance = place.distance_to(position); distance < least)
        {
            least = distance;
            result = place;
        }
    };
    for (const float along_x : {reach, -reach})
        for (const float along_z : {reach, -reach})
        {
            const float x = middle.x + along_x, z = middle.z + along_z;
            offer({x, graph.vertex_plane_y(nearest, x, z), z});
        }
    offer(middle);
    return nearest;
}
