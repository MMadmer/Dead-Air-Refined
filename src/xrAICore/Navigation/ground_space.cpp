// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "pch.hpp"

#include "ground_space.h"

#include "Navigation/graph_engine.h"
#include "Navigation/level_graph.h"
#include "xrAICore/AISpaceBase.hpp"

bool CGroundSpace::search(const Nav::Query& query, xr_vector<u32>& way) const
{
    const GraphEngineSpace::CBaseParameters plain{type_max<float>, u32(-1), query.visits};
    if (!query.links)
        return m_ai.graph_engine().search(m_ai.level_graph(), query.from, query.to, &way, plain);

    GraphEngineSpace::CLinkedPathParameters linked{query.links};
    static_cast<GraphEngineSpace::CBaseParameters&>(linked) = plain;
    return m_ai.graph_engine().search(m_ai.level_graph(), query.from, query.to, &way, linked);
}
