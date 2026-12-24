// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "ground_route.h"

#include "ai_space.h"
#include "ai_trace.h"
#include "CustomMonster.h"
#include "detail_path_manager.h"
#include "frame_systems.h"
#include "level_path_manager.h"
#include "movement_manager.h"
#include "restricted_object.h"

#include "xrAICore/Navigation/level_graph.h"

CGroundRoute::CGroundRoute(CMovementManager& movement, const Nav::Patience& patience)
    : Agent(GameFrame::paths, patience), m_movement(movement)
{
}

void CGroundRoute::seek(const Question& question, const bool at_once)
{
    if (question.from != m_question.from || question.to != m_question.to)
        forget_failures();
    m_question = question;
    m_whole = true;
    start(at_once);
}

void CGroundRoute::go_on(const bool goes_on, const Fvector* end, const bool at_once)
{
    CDetailPathManager& detail = m_movement.detail();
    detail.set_state_patrol_path(goes_on);
    detail.set_start_position(m_movement.object().Position());
    detail.set_start_direction(Fvector().setHP(-m_movement.m_body.current.yaw, 0));
    if (end)
        detail.set_dest_position(*end);
    m_whole = false;
    start(at_once);
}

void CGroundRoute::start(const bool at_once)
{
    if (at_once)
    {
        const Nav::Outcome outcome = solve(true);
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

Nav::Outcome CGroundRoute::solve(bool)
{
    m_found = true;
    m_drawn = false;
    m_kept = false;

    DetailPathManager::SDetailPathWish& wish = m_builder.wish();
    wish = m_movement.detail().wish();
    if (m_whole)
    {
        wish.m_state_patrol_path = m_question.goes_on;
        wish.m_start_position = m_movement.object().Position();
        wish.m_start_direction.setHP(-m_movement.m_body.current.yaw, 0);
        if (m_question.end)
            wish.m_dest_position = *m_question.end;
        m_movement.find_way(*this);
    }
    else
        draw(m_movement.level_path().path());

    if (!m_found)
        return Nav::Outcome::NoWay;
    return line().m_failed ? Nav::Outcome::Unfit : Nav::Outcome::Found;
}

bool CGroundRoute::search()
{
    m_found = find_nodes();
    AiTrace::put(AiTrace::Event::PathBuilt, m_movement.object().ID(), m_question.to, u32(m_nodes.size()), !m_found);
    if (m_found)
        draw(m_nodes);
    return m_found;
}

bool CGroundRoute::find_nodes()
{
    const auto& [from, to, goes_on, end] = m_question;
    if (from == m_unreachable_from && to == m_unreachable_to)
        return false;

    // An end off the level's graph - a creature that stands off it, a goal a script set off it - is a way that is not
    // there.
    const CLevelGraph& graph = ai().level_graph();
    if (!graph.valid_vertex_id(from) || !graph.valid_vertex_id(to))
    {
        static std::atomic<u32> hits;
        if (const u32 hit = ++hits; hit <= 5 || hit % 200 == 0)
            Msg("! Level path: %s asked a path off the level graph (%u -> %u, case %u)",
                m_movement.object().cName().c_str(), from, to, hit);
        return false;
    }

    const CRestrictedObject& restrictions = m_movement.restrictions();
    restrictions.add_border(from, to);
    const bool found = ai().ground().search({from, to}, m_nodes);
    restrictions.remove_border();
    if (!found)
    {
        m_unreachable_from = from;
        m_unreachable_to = to;
    }
    return found;
}

void CGroundRoute::draw(const std::span<const u32> nodes)
{
    m_builder.build(&m_movement.restrictions(), nodes);
    m_drawn = true;
    AiTrace::put(AiTrace::Event::PathBuilt, m_movement.object().ID(), nodes.back(), u32(line().m_path.size()), line().m_failed, 1);
}

void CGroundRoute::answer(const Nav::Outcome outcome)
{
    CDetailPathManager& detail = m_movement.detail();
    if (m_whole)
    {
        // Of several searches the last one may find nothing: the creature goes by what the one before it drew.
        if (m_drawn && !m_kept)
            m_movement.level_path().adopt(m_nodes, m_found);
        else
            m_movement.level_path().set_found(m_found);
        if (m_drawn)
        {
            detail.set_state_patrol_path(m_question.goes_on);
            if (m_question.end)
                detail.set_dest_position(*m_question.end);
        }
    }
    if (m_drawn)
    {
        detail.adopt(m_builder.shape(), m_kept);
        m_movement.on_build_path();
    }
    m_movement.m_path_state =
        outcome == Nav::Outcome::Found ? CMovementManager::ePathStatePathVerification : CMovementManager::ePathStateBuildLevelPath;
}
