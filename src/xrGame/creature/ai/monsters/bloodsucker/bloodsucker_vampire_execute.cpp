#include "StdAfx.h"
#include "creature/ai/monsters/bloodsucker/bloodsucker_vampire_execute.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/parts/vampirism.h"
#include "creature/ai/monsters/parts/veil.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "player/Actor.h"
#include "xrEngine/CameraBase.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_direction.h"
#include "creature/ai/monsters/control_direction_base.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_manager_custom.h"
#include "creature/ai/monsters/control_path_builder_base.h"
#include "creature/ai/monsters/controlled_actor.h"
#include "creature/ai/monsters/melee_checker.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "base/ai_space.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "item/HandsDirector.h"
#include "object/Screen.h"
#include "xrAICore/Navigation/ai_object_location.h"

static constexpr u32 vampire_hold_time = 4000; // ms
static constexpr float vampire_hit_impulse = 40.f;
static constexpr float vampire_from = 0.5f; // m
static constexpr float vampire_until = 1.f; // m

CStateBloodsuckerVampireExecute::CStateBloodsuckerVampireExecute(CBaseMonster* monster)
    : inherited(monster), object(monster), m_vampirism(*monster->part<Vampirism>())
{
}

void CStateBloodsuckerVampireExecute::initialize()
{
    inherited::initialize();

    m_vampirism.prey().install();

    look_head();

    m_action = eActionPrepare;
    time_vampire_started = 0;

    if (Veil* const veil = object->part<Veil>())
        veil->set(Veil::State::Seen);

    m_vampirism.seize();

    screen::show_hands(false);
    if (Actor())
    {
        m_hands.take({.owner = hands::Owner::Beast});
        Actor()->set_inventory_disabled(true);
    }

    m_effector_activated = false;
}

void CStateBloodsuckerVampireExecute::execute()
{
    if (!m_vampirism.prey().is_turning() && !m_effector_activated)
    {
        m_vampirism.show_picture();
        m_effector_activated = true;
    }

    look_head();

    switch (m_action)
    {
    case eActionPrepare:
        execute_vampire_prepare();
        m_action = eActionContinue;
        break;

    case eActionContinue: execute_vampire_continue(); break;

    case eActionFire:
        execute_vampire_hit();
        m_action = eActionWaitTripleEnd;
        break;

    case eActionWaitTripleEnd:
        if (!object->com_man().ta_is_active())
        {
            m_action = eActionCompleted;
        }

    case eActionCompleted: break;
    }

    object->dir().face_target(object->EnemyMan.known_position());

    Fvector const enemy_to_self = object->EnemyMan.known_position() - object->Position();
    float const dist_to_enemy = magnitude(enemy_to_self);
    float const vampire_dist = m_vampirism.distance();

    if (angle_between_vectors(object->Direction(), enemy_to_self) < deg2rad(20.f) && dist_to_enemy > vampire_dist)
    {
        object->set_action(ACT_RUN);
        object->anim().accel_activate(eAT_Aggressive);
        object->anim().accel_set_braking(false);

        u32 const target_vertex = object->EnemyMan.known_vertex();
        Fvector const target_pos = ai().level_graph().vertex_position(target_vertex);

        object->path().set_target_point(target_pos, target_vertex);
        object->path().set_rebuild_time(100);
        object->path().set_use_covers(false);
        object->path().set_distance_to_end(vampire_dist);
    }
    else
    {
        object->set_action(ACT_STAND_IDLE);
    }
}

void CStateBloodsuckerVampireExecute::show_hud()
{
    screen::show_hands(true);
    m_hands.give_back();
}

void CStateBloodsuckerVampireExecute::cleanup()
{
    if (Actor())
        Actor()->set_inventory_disabled(false);

    if (object->com_man().ta_is_active())
        object->com_man().ta_deactivate();

    if (m_vampirism.prey().is_controlling())
        m_vampirism.prey().release();

    show_hud();
}

void CStateBloodsuckerVampireExecute::finalize()
{
    inherited::finalize();
    cleanup();
}

void CStateBloodsuckerVampireExecute::critical_finalize()
{
    inherited::critical_finalize();
    cleanup();
}

bool CStateBloodsuckerVampireExecute::check_start_conditions()
{
    const CEntityAlive* enemy = object->EnemyMan.get_enemy();

    if (!m_vampirism.wants())
        return false;

    u32 const vertex_id = ai().level_graph().check_position_in_direction(
        object->ai_location().level_vertex_id(), object->Position(), enemy->Position());
    if (!ai().level_graph().valid_vertex_id(vertex_id))
        return false;

    if (!object->MeleeChecker.can_start_melee(enemy))
        return false;

    if (!object->control().direction().is_face_target(enemy, PI_DIV_2))
        return false;

    if (!smart_cast<CActor const*>(enemy))
        return false;

    if (m_vampirism.prey().is_controlling())
        return false;

    const CActor* actor = smart_cast<const CActor*>(enemy);

    VERIFY(actor);

    if (actor->input_external_handler_installed())
        return false;

    return true;
}

bool CStateBloodsuckerVampireExecute::check_completion() { return (m_action == eActionCompleted); }

void CStateBloodsuckerVampireExecute::execute_vampire_prepare()
{
    m_vampirism.grasp();
    time_vampire_started = Device.dwTimeGlobal;
}

void CStateBloodsuckerVampireExecute::execute_vampire_continue()
{
    const CEntityAlive* enemy = object->EnemyMan.get_enemy();

    // if (object->Position().distance_to(Actor()->Position()) > 2.f) {
    if (!object->MeleeChecker.can_start_melee(enemy))
    {
        object->com_man().ta_deactivate();
        m_action = eActionCompleted;
        return;
    }

    m_vampirism.suck();

    if (time_vampire_started + vampire_hold_time < Device.dwTimeGlobal)
    {
        m_action = eActionFire;
    }
}

void CStateBloodsuckerVampireExecute::execute_vampire_hit() { m_vampirism.bite(); }

void CStateBloodsuckerVampireExecute::look_head()
{
    m_vampirism.prey().look_point(get_head_position(object));
}
