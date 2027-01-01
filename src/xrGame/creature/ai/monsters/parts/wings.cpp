// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/parts/wings.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "base/Hit.h"
#include "base/ai_space.h"
#include "creature/drives/fly_drive.h"
#include "creature/drives/walk_drive.h"
#include "level/level_path_manager.h"
#include "xrAICore/Navigation/level_graph.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_path_builder.h"
#include "creature/CustomMonster.h"
#include "object/Entity.h"
#include "creature/flight.h"
#include "object/GameObject.h"
#include "creature/movement_manager.h"
#include "xrCore/Tuning.h"

namespace
{
struct WingsRules
{
    float from, lands_within, shot_from;
    void Read(const Tuning::Section& in)
    {
        in(from, "from");
        in(lands_within, "lands_within");
        in(shot_from, "shot_from");
    }
};
const Tuning::Table<WingsRules> g_wings{"engine_wings"};
} // namespace

void Wings::load(pcstr section)
{
    m_from = pSettings->read_if_exists<float>(section, "wings_from", g_wings->from);
}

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
        m_fly->come_down(way_left() < m_from * g_wings->lands_within);
}

void Wings::on_hit(const SHit& hit)
{
    if (flies() && hit.hit_type == ALife::eHitTypeFireWound)
        m_fly->flyer().dodge(Fvector().mad(body.Position(), hit.direction(), -g_wings->shot_from));
}

// A leap begins with the feet on the ground.
bool Wings::may_start(ControlCom::EControlType move)
{
    const bool leaps =
        move == ControlCom::eControlJump || move == ControlCom::eControlRotationJump || move == ControlCom::eControlRunAttack;
    return !leaps || !flies();
}
