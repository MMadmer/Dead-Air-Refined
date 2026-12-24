// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "pch.hpp"

#include "ground_space.h"

#include "Navigation/graph_engine.h"
#include "Navigation/ground_search.h"
#include "Navigation/level_graph.h"
#include "Navigation/path_query_log.h"
#include "xrAICore/AISpaceBase.hpp"

const CLevelGraph& CGroundSpace::graph() const { return m_ai.level_graph(); }

bool CGroundSpace::may_lead(const Nav::Query& query) const
{
    const CLevelGraph& graph = this->graph();
    const bool valid = graph.valid_vertex_id(query.from) && graph.valid_vertex_id(query.to);
    VERIFY2(valid, make_string("from: %u, to: %u", query.from, query.to));
    if (!valid)
        return false;
    return (query.links && !graph.links().empty()) || !graph.pieces().apart(query.from, query.to);
}

CGroundSpace::Look CGroundSpace::look(const Nav::Query& query, const u32 visits, xr_vector<u32>& way) const
{
    CGraphEngine& engine = m_ai.graph_engine();
    const GraphEngineSpace::CBaseParameters plain{type_max<float>, u32(-1), visits};
    bool found;
    if (query.links)
    {
        GraphEngineSpace::CLinkedPathParameters linked{query.links};
        static_cast<GraphEngineSpace::CBaseParameters&>(linked) = plain;
        found = engine.search(graph(), query.from, query.to, &way, linked);
    }
    else
        found = engine.search(graph(), query.from, query.to, &way, plain);
    return {found, engine.algorithm().data_storage().get_visited_node_count()};
}

CGroundSpace::Look CGroundSpace::look_along(const LevelGraph::SLongWay& plan, const u32 leg, const u32 from, const u32 links,
    xr_vector<bool>& clusters, xr_vector<u32>& way) const
{
    const CLevelGraph& graph = this->graph();
    const LevelGraph::CPieces& pieces = graph.pieces();
    const LevelGraph::SLongWay::SLeg& bounds = plan.legs[leg];
    clusters.assign(pieces.cluster_count(), false);
    for (u32 i = bounds.first; i < bounds.end; ++i)
        clusters[plan.clusters[i]] = true;
    if (const u32 here = pieces.cluster_of(from); here < clusters.size())
        clusters[here] = true;

    CGraphEngine& engine = m_ai.graph_engine();
    const bool found = engine.search(graph, from, bounds.to, &way, GraphEngineSpace::CConfinedPathParameters{links, pieces, clusters});
    return {found, engine.algorithm().data_storage().get_visited_node_count()};
}

bool CGroundSpace::search(const Nav::Query& query, const u32 visits, xr_vector<u32>& way) const
{
    using PathQueryLog::Answer;
    PathQueryLog::Record record;
    record.begin(query, visits);
    Answer answer = Answer::Apart;
    const Nav::Outcome outcome = record.slice(graph(), query.from, [&] {
        if (may_lead(query))
        {
            const auto [found, seen] = look(query, visits, way);
            record.saw(seen);
            answer = found ? Answer::Found : seen < visits ? Answer::NoWay : Answer::GivenUp;
        }
        return answer == Answer::Found ? Nav::Outcome::Found : Nav::Outcome::NoWay;
    });
    const bool found = outcome == Nav::Outcome::Found;
    record.end(graph(), answer, found ? &way : nullptr);
    return found;
}

std::unique_ptr<Nav::Search> CGroundSpace::make_search() const { return std::make_unique<CGroundSearch>(*this); }
