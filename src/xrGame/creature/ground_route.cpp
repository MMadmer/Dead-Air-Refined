// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ground_route.h"

#include "base/ai_space.h"
#include "alife/ai_trace.h"
#include "object/creature_drive.h"
#include "creature/CustomMonster.h"
#include "creature/detail_path_manager.h"
#include "object/frame_systems.h"
#include "level/level_path_manager.h"
#include "creature/movement_manager.h"
#include "level/restricted_object.h"

#include "xrAICore/Navigation/ai_object_location.h"
#include "xrAICore/Navigation/level_graph.h"
#include "base/ai_monster_space.h"
#include "object/GameObject.h"
#include "xrNav/Profile.h"

namespace
{
constexpr u32 VisitsAtOnce = 2048; // the game thread may see: half a millisecond
}

CGroundRoute::CGroundRoute(CMovementManager& movement, const Nav::Patience& patience)
    : Agent(GameFrame::paths, patience), m_movement(movement), m_search(movement.profile().space->make_search())
{
}

void CGroundRoute::seek(const Question& question, const bool at_once)
{
    if (question.from != m_question.from || question.to != m_question.to)
        forget_failures();
    m_question = question;
    m_goal_changes = m_movement.level_path().changes();
    m_whole = true;
    start(at_once);
}

void CGroundRoute::go_on(const bool at_once)
{
    m_whole = false;
    start(at_once);
}

void CGroundRoute::start(const bool at_once)
{
    if (at_once)
    {
        m_visits = VisitsAtOnce;
        const Nav::Outcome outcome = find(true);
        if (outcome == Nav::Outcome::More)
        {
            carry_on(&m_movement.object());
            return;
        }
        count(outcome != Nav::Outcome::NoWay, Device.dwTimeGlobal);
        answer(outcome);
    }
    else if (ask(&m_movement.object(), Device.dwTimeGlobal) && m_whole)
        AiTrace::put(AiTrace::Event::PathAsked, m_movement.object().ID(), m_question.from, m_question.to);
}

void CGroundRoute::drop()
{
    give_up();
    forget_failures();
}

void CGroundRoute::drop_line()
{
    if (!m_whole)
        give_up();
}

void CGroundRoute::forget_unreachable()
{
    m_unreachable_from = u32(-1);
    m_unreachable_to = u32(-1);
}

Nav::Outcome CGroundRoute::solve(const bool begins)
{
    m_visits = Nav::Search::Slice;
    return find(begins);
}

Nav::Outcome CGroundRoute::find(const bool begins)
{
    if (begins)
    {
        m_searching = false;
        m_found = true;
        m_drawn = false;
        m_kept = false;
    }
    else if (const u32 here = m_movement.object().ai_location().level_vertex_id(); ai().level_graph().valid_vertex_id(here))
        m_question.from = here;

    DetailPathManager::SDetailPathWish& wish = m_builder.wish();
    wish = m_movement.detail().wish();
    wish.m_start_position = m_movement.object().Position();
    wish.m_start_direction.setHP(-m_movement.m_body.current.yaw, 0);
    if (m_whole)
    {
        if (!m_movement.find_way(*this, begins))
            return Nav::Outcome::More;
    }
    else
        draw(m_movement.level_path().path(), m_movement.level_path().intermediate_index() + 1);

    if (!m_found)
        return Nav::Outcome::NoWay;
    return line().m_failed ? Nav::Outcome::Unfit : Nav::Outcome::Found;
}

Nav::Outcome CGroundRoute::search()
{
    const Nav::Outcome outcome = find_nodes();
    if (outcome == Nav::Outcome::More)
        return outcome;
    m_found = outcome == Nav::Outcome::Found;
    AiTrace::put(AiTrace::Event::PathBuilt, m_movement.object().ID(), m_question.to, u32(m_nodes.size()), !m_found);
    if (m_found)
        draw(m_nodes, 0);
    return outcome;
}

bool CGroundRoute::own_way() const { return m_movement.object().drive().finds_own_way(); }

Nav::Outcome CGroundRoute::find_nodes()
{
    const auto& [from, to, goes_on, end] = m_question;
    if (!own_way() && from == m_unreachable_from && to == m_unreachable_to)
        return Nav::Outcome::NoWay;

    // An end off the level's graph - a creature that stands off it, a goal a script set off it - is a way that is not
    // there.
    const CLevelGraph& graph = ai().level_graph();
    if (!graph.valid_vertex_id(from) || !graph.valid_vertex_id(to))
    {
        static std::atomic<u32> hits;
        if (const u32 hit = ++hits; hit <= 5 || hit % 200 == 0)
            Msg("! Level path: %s asked a path off the level graph (%u -> %u, case %u)",
                m_movement.object().cName().c_str(), from, to, hit);
        return Nav::Outcome::NoWay;
    }

    if (own_way())
    {
        m_nodes = {from, to};
        return m_movement.object().drive().leads_nowhere(to) ? Nav::Outcome::NoWay : Nav::Outcome::Found;
    }

    if (!m_visits)
        return Nav::Outcome::More;
    if (!m_searching)
        m_search->begin({from, to, m_movement.profile().links});
    const CRestrictedObject& restrictions = m_movement.restrictions();
    restrictions.add_border(from, to);
    const Nav::Outcome outcome = m_search->go_on(from, m_visits, m_nodes);
    restrictions.remove_border();
    m_searching = outcome == Nav::Outcome::More;
    if (outcome == Nav::Outcome::NoWay)
    {
        m_unreachable_from = from;
        m_unreachable_to = to;
    }
    return outcome;
}

void CGroundRoute::draw(const std::span<const u32> nodes, const u32 begin)
{
    const CLevelGraph& graph = ai().level_graph();
    m_line_end = own_way() ? u32(nodes.size()) - 1 : graph.stretch_end(nodes, begin, m_movement.profile().links);
    const bool to_the_goal = m_line_end + 1 == nodes.size();

    const DetailPathManager::SDetailPathWish& wanted = m_movement.detail().wish();
    DetailPathManager::SDetailPathWish& wish = m_builder.wish();
    wish.m_state_patrol_path = to_the_goal && m_question.goes_on;
    wish.m_use_dest_orientation = to_the_goal && wanted.m_use_dest_orientation;
    wish.m_dest_position = !to_the_goal ? graph.vertex_position(nodes[m_line_end]) :
        m_question.end                  ? *m_question.end :
                                          wanted.m_dest_position;

    if (own_way())
        m_builder.build_straight(nodes[begin], nodes[m_line_end]);
    else
        m_builder.build(&m_movement.restrictions(), nodes.subspan(begin, m_line_end + 1 - begin));
    m_drawn = true;
    AiTrace::put(AiTrace::Event::PathBuilt, m_movement.object().ID(), nodes[m_line_end], u32(line().m_path.size()),
        line().m_failed, 1);
}

void CGroundRoute::answer(const Nav::Outcome outcome)
{
    CDetailPathManager& detail = m_movement.detail();
    CLevelPathManager& level = m_movement.level_path();
    // What the scripts changed meanwhile is for the next question: it is asked, for the answer is not actual.
    const bool same_goal = level.changes() == m_goal_changes;
    const bool same_wish = detail.wish().m_changes == m_builder.wish().m_changes;
    if (m_whole)
    {
        // Of several searches the last one may find nothing: the creature goes by what the one before it drew.
        if (m_drawn && !m_kept)
            level.adopt(m_nodes, m_found, same_goal);
        else
            level.set_found(m_found, same_goal);
    }
    if (m_drawn)
    {
        if (m_found && !m_kept)
            level.set_intermediate_index(m_line_end);
        detail.set_state_patrol_path(line_goes_on());
        if (m_question.end && same_wish)
            detail.set_dest_position(*m_question.end);
        detail.adopt(m_builder.shape(), m_kept, same_wish);
        m_movement.on_build_path();
    }
    m_movement.m_path_state =
        outcome == Nav::Outcome::Found ? CMovementManager::ePathStatePathVerification : CMovementManager::ePathStateBuildLevelPath;
}
