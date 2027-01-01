// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "pch.hpp"

#include "ground_search.h"

#include "Navigation/ground_space.h"
#include "Navigation/level_graph.h"

void CGroundSearch::begin(const Nav::Query& query)
{
    m_query = query;
    m_stage = Stage::Nodes;
    m_plans = 0;
    m_record.begin(query, 0);
}

Nav::Outcome CGroundSearch::go_on(const u32 from, u32& visits, xr_vector<u32>& way)
{
    m_query.from = from;
    const CLevelGraph& graph = m_space.graph();
    const Nav::Outcome outcome = m_record.slice(graph, from, [&] {
        return m_stage == Stage::Nodes ? look(visits, way) : m_stage == Stage::Plan ? plan(visits) : find_legs(visits, way);
    });
    if (outcome == Nav::Outcome::More)
        visits = 0;
    else
        m_record.end(graph, m_answer, outcome == Nav::Outcome::Found ? &way : nullptr);
    return outcome;
}

Nav::Outcome CGroundSearch::end(const Answer answer)
{
    m_answer = answer;
    return answer == Answer::Found ? Nav::Outcome::Found : Nav::Outcome::NoWay;
}

// With a part of a slice it may end before the goal; then a whole one looks again before anything is planned.
Nav::Outcome CGroundSearch::look(u32& visits, xr_vector<u32>& way)
{
    if (!m_space.may_lead(m_query))
        return end(Answer::Apart);
    const auto [found, seen] = m_space.look(m_query, visits, way);
    m_record.saw(seen);
    if (!found && seen >= visits)
    {
        if (visits >= Nav::g_ground_ways->slice)
            m_stage = Stage::Plan;
        return Nav::Outcome::More;
    }
    visits -= _min(visits, seen);
    return end(found ? Answer::Found : Answer::NoWay);
}

Nav::Outcome CGroundSearch::plan(const u32 visits)
{
    if (visits < Nav::g_ground_ways->slice)
        return Nav::Outcome::More;
    if (m_plans++ >= Nav::g_ground_ways->plans)
        return end(Answer::GivenUp);

    const CLevelGraph& graph = m_space.graph();
    if (!graph.pieces().find(graph.access_mask(), m_query.from, m_query.to, m_query.links, m_plan))
        return end(Answer::NoPlan);
    m_left = u32(m_plan.legs.size());
    m_found.clear();
    m_stage = Stage::Legs;
    return Nav::Outcome::More;
}

Nav::Outcome CGroundSearch::find_legs(u32& visits, xr_vector<u32>& way)
{
    while (m_left)
    {
        const LevelGraph::SLongWay::SLeg& leg = m_plan.legs[m_left - 1];
        if (leg.nodes > visits && visits < Nav::g_ground_ways->slice)
            return Nav::Outcome::More;
        const u32 from = m_left == 1 ? m_query.from : leg.from;
        const auto [found, seen] = m_space.look_along(m_plan, m_left - 1, from, m_query.links, m_clusters, m_leg);
        m_record.saw(seen);
        visits -= _min(visits, seen);
        if (!found)
        {
            m_stage = Stage::Plan;
            return Nav::Outcome::More;
        }
        m_found.insert(m_found.end(), m_leg.rbegin(), m_leg.rend());
        --m_left;
    }
    way.assign(m_found.rbegin(), m_found.rend());
    return end(Answer::Found);
}
