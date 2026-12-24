#include "StdAfx.h"
#include "ai/monsters/bloodsucker/bloodsucker_vampire_execute.h"
#include "ai/monsters/state_monster.h"
#include "bloodsucker.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "Actor.h"
#include "xrEngine/CameraBase.h"
#include "HUDManager.h"

static constexpr u32 vampire_hold_time = 4000; // ms
static constexpr float vampire_hit_impulse = 40.f;
static constexpr float vampire_from = 0.5f; // m
static constexpr float vampire_until = 1.f; // m

CStateBloodsuckerVampireExecute::CStateBloodsuckerVampireExecute(CBaseMonster* monster)
    : inherited(monster), object(static_cast<CAI_Bloodsucker*>(monster))
{
}

void CStateBloodsuckerVampireExecute::initialize()
{
    inherited::initialize();

    object->CControlledActor::install();

    look_head();

    m_action = eActionPrepare;
    time_vampire_started = 0;

    object->set_visibility_state(CAI_Bloodsucker::full_visibility);

    object->m_hits_before_vampire = 0;
    object->m_sufficient_hits_before_vampire_random = Random.randI(-1, 2);

    HUD().SetRenderable(false);
    if (Actor())
    {
        NET_Packet P;
        Actor()->u_EventGen(P, GEG_PLAYER_WEAPON_HIDE_STATE, Actor()->ID());
        P.w_u16(INV_STATE_BLOCK_ALL);
        P.w_u8(u8(true));
        Actor()->u_EventSend(P);

        Actor()->set_inventory_disabled(true);
    }

    m_effector_activated = false;
}

void CStateBloodsuckerVampireExecute::execute()
{
    if (!object->CControlledActor::is_turning() && !m_effector_activated)
    {
        object->ActivateVampireEffector();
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
    float const vampire_dist = object->get_vampire_distance();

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
    HUD().SetRenderable(true);
    // Reached from net_Destroy -> critical_finalize, where the actor may already be gone; the
    // state cleanup still has to run.
    if (!Actor())
        return;
    NET_Packet P;

    Actor()->u_EventGen(P, GEG_PLAYER_WEAPON_HIDE_STATE, Actor()->ID());
    P.w_u16(INV_STATE_BLOCK_ALL);
    P.w_u8(u8(false));
    Actor()->u_EventSend(P);
}

void CStateBloodsuckerVampireExecute::cleanup()
{
    if (Actor())
        Actor()->set_inventory_disabled(false);

    if (object->com_man().ta_is_active())
        object->com_man().ta_deactivate();

    if (object->CControlledActor::is_controlling())
        object->CControlledActor::release();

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

    if (!object->done_enough_hits_before_vampire())
        return false;

    u32 const vertex_id = ai().level_graph().check_position_in_direction(
        object->ai_location().level_vertex_id(), object->Position(), enemy->Position());
    if (!ai().level_graph().valid_vertex_id(vertex_id))
        return false;

    if (!object->MeleeChecker.can_start_melee(enemy))
        return false;

    if (!object->control().direction().is_face_target(enemy, PI_DIV_2))
        return false;

    if (!object->WantVampire())
        return false;

    if (!smart_cast<CActor const*>(enemy))
        return false;

    if (object->CControlledActor::is_controlling())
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
    object->com_man().ta_activate(object->anim_triple_vampire);
    time_vampire_started = Device.dwTimeGlobal;

    object->sound().play(CAI_Bloodsucker::eVampireGrasp);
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

    object->sound().play(CAI_Bloodsucker::eVampireSucking);

    if (time_vampire_started + vampire_hold_time < Device.dwTimeGlobal)
    {
        m_action = eActionFire;
    }
}

void CStateBloodsuckerVampireExecute::execute_vampire_hit()
{
    object->com_man().ta_pointbreak();
    object->sound().play(CAI_Bloodsucker::eVampireHit);
    object->SatisfyVampire();
}

void CStateBloodsuckerVampireExecute::look_head()
{
    IKinematics* pK = smart_cast<IKinematics*>(object->Visual());
    Fmatrix bone_transform = pK->LL_GetTransform(pK->LL_BoneID("bip01_head"));

    Fmatrix global_transform;
    global_transform.mul_43(object->XFORM(), bone_transform);

    object->CControlledActor::look_point(global_transform.c);
}
