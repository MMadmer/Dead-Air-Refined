// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "ai/monsters/parts/wings.h"
#include "ai/monsters/basemonster/base_monster.h"
#include "Hit.h"
#include "ai_space.h"
#include "drives/fly_drive.h"
#include "drives/walk_drive.h"
#include "level_path_manager.h"
#include "xrAICore/Navigation/level_graph.h"
#include "ai/monsters/control_manager.h"
#include "ai/monsters/control_path_builder.h"
#include "CustomMonster.h"
#include "Entity.h"
#include "flight.h"
#include "GameObject.h"
#include "movement_manager.h"
#include "xrEngine/Feel_Touch.h"

void Wings::load(pcstr section) { m_from = pSettings->read_if_exists<float>(section, "wings_from", 25.f); }

void Wings::reinit()
{
    m_walk = body.drive_of<WalkDrive>();
    m_fly = body.drive_of<FlyDrive>();
}

bool Wings::flies() const { return m_fly && &body.drive() == m_fly; }

// Nothing when it stays where it is.
float Wings::way_left() const
{
    const CLevelGraph& graph = ai().level_graph();
    const CControlPathBuilder& way = body.control().path_builder();
    const u32 to = way.level_dest_vertex_id();
    if (!way.enabled() || !graph.valid_vertex_id(to))
        return 0.f;
    if (!flies() && way.level_path().failed())
        return m_from;
    return body.control().path_builder().is_moving_on_path() ?
        body.Position().distance_to_xz(graph.vertex_position(to)) :
        0.f;
}

void Wings::update()
{
    if (!m_walk || !m_fly || !body.g_Alive() || body.body_carried())
        return;
    if (!flies())
    {
        if (!body.control().is_captured_pure() && way_left() >= m_from)
            body.move_by(*m_fly);
    }
    else if (m_fly->landed())
        body.move_by(*m_walk);
    else if (!m_fly->flight()->attacks())
        m_fly->come_down(way_left() < m_from / 2.f);
}

void Wings::on_hit(const SHit& hit)
{
    constexpr float line = 10.f; // m
    if (flies() && hit.hit_type == ALife::eHitTypeFireWound)
        m_fly->flyer().dodge(Fvector().mad(body.Position(), hit.direction(), -line));
}

// A leap begins with the feet on the ground.
bool Wings::may_start(ControlCom::EControlType move)
{
    const bool leaps =
        move == ControlCom::eControlJump || move == ControlCom::eControlRotationJump || move == ControlCom::eControlRunAttack;
    return !leaps || !flies();
}
