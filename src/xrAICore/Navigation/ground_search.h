// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The search for a way over the ground of a level, in slices. The first one looks node by node, and most ways are found by
// it. A goal farther than that is planned for over the pieces of the ground, which says whether a way leads there at all;
// then the legs of the plan are found node by node, from the last one to the first, for the creature walks meanwhile and
// its way begins where it has come to.
#pragma once

#include "xrAICore/Navigation/ground_pieces.h"
#include "xrAICore/Navigation/path_query_log.h"

class CGroundSpace;

class CGroundSearch final : public Nav::Search
{
public:
    explicit CGroundSearch(const CGroundSpace& space) : m_space(space) {}

    void begin(const Nav::Query& query) override;
    Nav::Outcome go_on(u32 from, u32& visits, xr_vector<u32>& way) override;

private:
    using Answer = PathQueryLog::Answer;

    enum class Stage : u8
    {
        Nodes,
        Plan,
        Legs,
    };

    // What is closed may change from slice to slice: a leg that is there no more has the way planned again, so many times at
    // most.
    static constexpr u32 Plans = 4;

    const CGroundSpace& m_space;
    Nav::Query m_query{}; // from where the creature is
    Stage m_stage{};
    u32 m_plans{}; // made
    LevelGraph::SLongWay m_plan;
    u32 m_left{}; // legs that are not found yet, the first ones
    xr_vector<u32> m_found; // the nodes of the others, the last one of the way first
    xr_vector<u32> m_leg;
    xr_vector<bool> m_clusters;
    Answer m_answer{};
    PathQueryLog::Record m_record;

    Nav::Outcome end(Answer answer);
    Nav::Outcome look(u32& visits, xr_vector<u32>& way);
    Nav::Outcome plan(u32 visits);
    Nav::Outcome find_legs(u32& visits, xr_vector<u32>& way);
};
