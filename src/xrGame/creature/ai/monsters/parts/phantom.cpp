// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/parts/phantom.h"
#include "creature/ai/monsters/ai_monster_effector.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/parts/phantoms.h"
#include "player/Actor.h"
#include "base/ai_space.h"
#include "base/Hit.h"
#include "object/Level.h"
#include "level/restricted_object.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrAICore/Navigation/level_graph.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "creature/ai/monsters/control_direction.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_manager_custom.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/CustomMonster.h"
#include "object/GameObject.h"
#include "creature/movement_manager.h"
#include "object/ParticlesPlayer.h"
#include "xrEngine/ObjectRef.h"
#include "base/xrMessages.h"
#include "alife/xrServer_Object_Base.h"
#include "xrCore/Tuning.h"

namespace
{
struct PhantomRules
{
    float farthest, turned_within, leaps_ahead, leaps_up;
    void Read(const Tuning::Section& in)
    {
        in(farthest, "farthest");
        in(turned_within, "turned_within");
        in(leaps_ahead, "leaps_ahead");
        in(leaps_up, "leaps_up");
    }
};
const Tuning::Table<PhantomRules> g_phantom_copy{"engine_phantoms_copy"};
} // namespace

void Phantom::load(pcstr section)
{
    m_particles_appear = pSettings->read_if_exists<pcstr>(section, "particles_appear", nullptr);
    m_particles_disappear = pSettings->read_if_exists<pcstr>(section, "particles_disappear", nullptr);
    m_shakes = pSettings->line_exist(section, "appear_effector");
    if (m_shakes)
        body.load_effector(section, "appear_effector", m_shake);
}

void Phantom::on_spawn(const CSE_Abstract& server)
{
    m_master = nullptr;
    m_appeared = false;
    m_gone = false;
    const CSE_ALifeMonsterBase* const monster = smart_cast<const CSE_ALifeMonsterBase*>(&server);
    m_master_id = monster ? monster->m_spec_object_id : u16(-1);

    find_master();
    body.setVisible(false);
    body.setEnabled(false);
}

void Phantom::find_master()
{
    CBaseMonster* const monster = smart_cast<CBaseMonster*>(g_objects.find(m_master_id));
    m_master = monster ? monster->part<Phantoms>() : nullptr;
    if (!m_master)
        return;

    m_master->join(*this);
    auto& restrictions = monster->movement().restrictions();
    body.movement().restrictions().add_restrictions(
        restrictions.out_restrictions(), restrictions.in_restrictions());
}

void Phantom::think()
{
    if (!m_master)
        find_master();
    if (!m_master || m_master->master().Position().distance_to(body.Position()) > g_phantom_copy->farthest)
    {
        go();
        return;
    }
    if (m_appeared)
        return;

    body.EnemyMan.transfer_enemy(&m_master->master());
    if (!body.EnemyMan.get_enemy() ||
        body.control().direction().is_face_target(
            body.EnemyMan.known_position(), deg2rad(g_phantom_copy->turned_within)))
        appear();
}

void Phantom::appear()
{
    m_appeared = true;

    const Fvector& position = body.Position();
    Fvector target = Fvector().mad(position, body.Direction(), g_phantom_copy->leaps_ahead);
    auto& builder = body.control().path_builder();
    builder.restrictions().add_border(position, target);
    const u32 node =
        ai().level_graph().check_position_in_direction(body.ai_location().level_vertex_id(), position, target);
    builder.restrictions().remove_border();
    if (ai().level_graph().valid_vertex_id(node) && builder.accessible(node))
    {
        target.y += g_phantom_copy->leaps_up;
        body.com_man().jump(target);
    }

    body.setVisible(true);
    body.setEnabled(true);
    if (m_particles_appear)
    {
        body.CParticlesPlayer::StartParticles(
            m_particles_appear, Fvector().set(0.f, 0.1f, 0.f), body.ID());
    }

    CActor* const actor = Actor();
    if (!m_shakes || !actor || body.EnemyMan.get_enemy() != actor)
        return;
    actor->Cameras().AddCamEffector(xr_new<CMonsterEffectorHit>(
        m_shake.ce_time, m_shake.ce_amplitude, m_shake.ce_period_number, m_shake.ce_power));
    actor->Cameras().AddPPEffector(
        xr_new<CMonsterEffector>(m_shake.ppi, m_shake.time, m_shake.time_attack, m_shake.time_release));
}

// Nothing hurts it; its enemy only has to touch it.
bool Phantom::takes(const SHit& hit)
{
    if (hit.who && hit.who == body.EnemyMan.get_enemy())
        go();
    return false;
}

void Phantom::on_death() { go(); }

void Phantom::on_destroy()
{
    if (m_particles_disappear)
    {
        Fvector center;
        body.Center(center);
        body.PlayParticles(m_particles_disappear, center, Fvector().set(0.f, 1.f, 0.f));
    }
    if (m_master)
        m_master->leave(*this);
    m_master = nullptr;
    m_gone = true;
}

void Phantom::dismiss()
{
    m_master = nullptr;
    go();
}

void Phantom::go()
{
    if (m_gone)
        return;
    m_gone = true;
    if (m_master)
        m_master->leave(*this);
    m_master = nullptr;
    Level().Post({GE_DESTROY, body.ID()});
}
