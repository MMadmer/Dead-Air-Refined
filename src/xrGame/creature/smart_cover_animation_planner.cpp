////////////////////////////////////////////////////////////////////////////
//	Module 		: smart_cover_animation_planner.h
//	Created 	: 04.09.2007
//	Author		: Alexander Dudin
//	Description : Smart cover planner class
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/smart_cover_animation_planner.h"
#include "object/script_game_object.h"
#include "object/GameObject.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/ai/stalker/ai_stalker_impl.h"
#include "creature/stalker_property_evaluators.h"
#include "creature/smart_cover_planner_actions.h"
#include "creature/smart_cover_loophole_planner_actions.h"
#include "base/Hit.h"
#include "creature/smart_cover_planner_target_selector.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "base/property_storage.h"
#include "creature/smart_cover_evaluators.h"
#include "xrEngine/game_object_space.h"
#include "creature/action_planner.h"
#include "creature/action_planner_action.h"
#include "player/Actor.h"
#include "base/ai_debug.h"
#include "base/ai_monster_space.h"
#include "object/Entity.h"
#include "creature/stalker_movement_manager_base.h"
#include "xrAICore/Components/problem_solver.h"
#include "creature/smart_cover_data.h"

namespace smart_cover
{
using namespace StalkerDecisionSpace;

animation_planner::animation_planner(CAI_Stalker* object, LPCSTR action_name) : inherited()
{
}

animation_planner::~animation_planner() {}
void animation_planner::setup(CAI_Stalker* object, CPropertyStorage* storage)
{
    inherited::setup(object);

    add_evaluators();
    add_actions();

    object->movement().target_selector().setup(this, storage);
}

void animation_planner::target(StalkerDecisionSpace::EWorldProperties const& world_property)
{
    m_target.clear();
    m_target.add_condition(CWorldProperty(world_property, true));
    set_target_state(m_target);
}

void animation_planner::update() { inherited::update(); }
void animation_planner::initialize()
{
    using HitCallback = CAI_Stalker::HitCallback;

    HitCallback hit_callback;
    hit_callback = MakeDelegate<&animation_planner::hit_callback>(this);
    object().hit_callback(hit_callback);

    m_head_speed = object().movement().m_head.speed;

    m_storage.set_property(eWorldPropertyLookedOut, false);
    m_storage.set_property(eWorldPropertyReadyToIdle, true);
    m_storage.set_property(eWorldPropertyReadyToLookout, false);
    m_storage.set_property(eWorldPropertyReadyToFire, false);
    m_storage.set_property(eWorldPropertyReadyToFireNoLookout, false);

    if (!target_state().conditions().empty())
        return;

    target(eWorldPropertyLookedOut);
}

void animation_planner::finalize()
{
    inherited::finalize();

    if (object().movement().target_selector().initialized())
        object().movement().target_selector().finalize();

    object().movement().m_head.speed = m_head_speed;
    m_initialized = false;
    using HitCallback = CAI_Stalker::HitCallback;
    object().hit_callback(HitCallback());
}

void animation_planner::add_evaluators()
{
    add_evaluator(
        eWorldPropertySmartCoverEntered, xr_new<evaluators::cover_entered_evaluator>(m_object, "smart cover entered"));
    add_evaluator(
        eWorldPropertySmartCoverActual, xr_new<evaluators::cover_actual_evaluator>(m_object, "smart cover actual"));
    add_evaluator(
        eWorldPropertyReadyToKill, xr_new<CStalkerPropertyEvaluatorReadyToKillSmartCover>(
            m_object, "ready to kill", g_smart_cover->rounds_to_look_out));
    add_evaluator(eWorldPropertyLookedOut, xr_new<CStalkerPropertyEvaluatorConst>(false, "looked out"));
    add_evaluator(
        eWorldPropertyLoopholeActual, xr_new<evaluators::loophole_actual_evaluator>(m_object, "loophole actual"));
    add_evaluator(eWorldPropertyExitSmartCover, xr_new<CStalkerPropertyEvaluatorConst>(false, "exit smart cover"));
    add_evaluator(eWorldPropertyLoopholeIdle, xr_new<CStalkerPropertyEvaluatorConst>(false, "loophole idle"));
    add_evaluator(eWorldPropertyLoopholeFire, xr_new<CStalkerPropertyEvaluatorConst>(false, "loophole fire"));
    add_evaluator(
        eWorldPropertyLoopholeFireNoLookout, xr_new<CStalkerPropertyEvaluatorConst>(false, "loophole fire no lookout"));
    add_evaluator(eWorldPropertyReadyToIdle, xr_new<CStalkerPropertyEvaluatorMember>((CPropertyStorage*)nullptr,
        eWorldPropertyReadyToIdle, true, true, "ready to idle"));
    add_evaluator(eWorldPropertyReadyToLookout, xr_new<CStalkerPropertyEvaluatorMember>((CPropertyStorage*)nullptr,
        eWorldPropertyReadyToLookout, true, true, "ready to lookout"));
    add_evaluator(eWorldPropertyReadyToFire, xr_new<CStalkerPropertyEvaluatorMember>((CPropertyStorage*)nullptr,
        eWorldPropertyReadyToFire, true, true, "ready to fire"));
    add_evaluator(eWorldPropertyReadyToFireNoLookout,
        xr_new<CStalkerPropertyEvaluatorMember>(
            (CPropertyStorage*)nullptr, eWorldPropertyReadyToFireNoLookout, true, true, "ready to fire_no_lookout"));
    add_evaluator(
        eWorldPropertyLoopholeExitable, xr_new<evaluators::loophole_exitable_evaluator>(m_object, "loophole exitable"));
    add_evaluator(eWorldPropertyLoopholeCanExitWithAnimation,
        xr_new<evaluators::can_exit_loophole_with_animation>(m_object, "can exit loophole with animation"));
}

void animation_planner::add_actions()
{
    action_base* action;

    action = xr_new<change_loophole>(m_object, "change loophole");
    add_condition(action, eWorldPropertySmartCoverEntered, true);
    add_condition(action, eWorldPropertyLoopholeActual, false);
    add_condition(action, eWorldPropertyReadyToIdle, true);
    add_condition(action, eWorldPropertyLoopholeCanExitWithAnimation, true);
    add_effect(action, eWorldPropertyLoopholeActual, true);
    add_effect(action, eWorldPropertyLoopholeExitable, true);
    add_operator(eWorldOperatorChangeLoophole, action);

    action = xr_new<non_animated_change_loophole>(m_object, "non-animated change loophole");
    add_condition(action, eWorldPropertySmartCoverEntered, true);
    add_condition(action, eWorldPropertyLoopholeActual, false);
    add_condition(action, eWorldPropertyReadyToIdle, true);
    add_condition(action, eWorldPropertyLoopholeCanExitWithAnimation, false);
    add_effect(action, eWorldPropertyLoopholeActual, true);
    add_effect(action, eWorldPropertyLoopholeExitable, true);
    add_operator(eWorldOperatorGoToLoophole, action);

    action = xr_new<exit>(m_object, "exit cover");
    add_condition(action, eWorldPropertySmartCoverEntered, true);
    add_condition(action, eWorldPropertyLoopholeExitable, true);
    add_condition(action, eWorldPropertyLoopholeCanExitWithAnimation, false);
    add_condition(action, eWorldPropertyReadyToIdle, true);
    add_effect(action, eWorldPropertySmartCoverActual, true);
    add_operator(eWorldOperatorExitSmartCover, action);

    action = xr_new<change_loophole>(m_object, "animated exit");
    add_condition(action, eWorldPropertySmartCoverEntered, true);
    add_condition(action, eWorldPropertyReadyToIdle, true);
    add_condition(action, eWorldPropertyLoopholeExitable, true);
    add_condition(action, eWorldPropertyLoopholeCanExitWithAnimation, true);
    add_effect(action, eWorldPropertySmartCoverActual, true);
    add_operator(eWorldOperatorSmartCoverExit, action);

    action = xr_new<loophole_action_no_sight>(m_object, "idle");
    add_condition(action, eWorldPropertySmartCoverActual, true);
    add_condition(action, eWorldPropertySmartCoverEntered, true);
    add_condition(action, eWorldPropertyLoopholeActual, true);
    add_condition(action, eWorldPropertyReadyToKill, true);
    add_condition(action, eWorldPropertyLoopholeIdle, false);
    add_condition(action, eWorldPropertyReadyToIdle, true);
    add_effect(action, eWorldPropertyLoopholeIdle, true);
    add_operator(eWorldOperatorSmartCoverIdle, action);

    action = xr_new<loophole_lookout>(m_object, "lookout");
    add_condition(action, eWorldPropertySmartCoverActual, true);
    add_condition(action, eWorldPropertySmartCoverEntered, true);
    add_condition(action, eWorldPropertyLoopholeActual, true);
    add_condition(action, eWorldPropertyReadyToKill, true);
    add_condition(action, eWorldPropertyLookedOut, false);
    add_condition(action, eWorldPropertyReadyToLookout, true);
    add_effect(action, eWorldPropertyLookedOut, true);
    add_operator(eWorldOperatorSmartCoverLookout, action);

    action = xr_new<loophole_fire>(m_object, "fire");
    add_condition(action, eWorldPropertySmartCoverActual, true);
    add_condition(action, eWorldPropertySmartCoverEntered, true);
    add_condition(action, eWorldPropertyLoopholeActual, true);
    add_condition(action, eWorldPropertyReadyToKill, true);
    add_condition(action, eWorldPropertyLoopholeFire, false);
    add_condition(action, eWorldPropertyReadyToFire, true);
    add_effect(action, eWorldPropertyLoopholeFire, true);
    add_operator(eWorldOperatorSmartCoverFire, action);

    action = xr_new<loophole_reload>(m_object, "reload");
    add_condition(action, eWorldPropertySmartCoverActual, true);
    add_condition(action, eWorldPropertySmartCoverEntered, true);
    add_condition(action, eWorldPropertyLoopholeActual, true);
    add_condition(action, eWorldPropertyReadyToKill, false);
    add_condition(action, eWorldPropertyReadyToIdle, true);
    add_effect(action, eWorldPropertyReadyToKill, true);
    add_operator(eWorldOperatorSmartCoverReload, action);

    action = xr_new<loophole_fire>(m_object, "fire_no_lookout");
    add_condition(action, eWorldPropertySmartCoverActual, true);
    add_condition(action, eWorldPropertySmartCoverEntered, true);
    add_condition(action, eWorldPropertyLoopholeActual, true);
    add_condition(action, eWorldPropertyReadyToKill, true);
    add_condition(action, eWorldPropertyLoopholeFireNoLookout, false);
    add_condition(action, eWorldPropertyReadyToFireNoLookout, true);
    add_effect(action, eWorldPropertyLoopholeFireNoLookout, true);
    add_operator(eWorldOperatorSmartCoverFireNoLookout, action);

    action = xr_new<idle_2_lookout_transition>(
        m_object, "idle_2_lookout", "idle", "lookout", eWorldPropertyReadyToIdle, eWorldPropertyReadyToLookout, this);
    add_condition(action, eWorldPropertySmartCoverActual, true);
    add_condition(action, eWorldPropertySmartCoverEntered, true);
    add_condition(action, eWorldPropertyLoopholeActual, true);
    add_condition(action, eWorldPropertyReadyToIdle, true);
    add_condition(action, eWorldPropertyReadyToLookout, false);
    add_condition(action, eWorldPropertyReadyToKill, true);
    add_effect(action, eWorldPropertyReadyToLookout, true);
    add_effect(action, eWorldPropertyReadyToIdle, false);
    add_operator(eWorldOperatorSmartCoverIdle2Lookout, action);

    action = xr_new<lookout_2_idle_transition>(
        m_object, "lookout_2_idle", "lookout", "idle", eWorldPropertyReadyToLookout, eWorldPropertyReadyToIdle, this);
    add_condition(action, eWorldPropertySmartCoverEntered, true);
    add_condition(action, eWorldPropertyReadyToLookout, true);
    add_condition(action, eWorldPropertyReadyToIdle, false);
    add_effect(action, eWorldPropertyReadyToIdle, true);
    add_effect(action, eWorldPropertyReadyToLookout, false);
    add_operator(eWorldOperatorSmartCoverLookout2Idle, action);

    action = xr_new<idle_2_fire_transition>(
        m_object, "idle_2_fire", "idle", "fire", eWorldPropertyReadyToIdle, eWorldPropertyReadyToFire, this, true);
    add_condition(action, eWorldPropertySmartCoverActual, true);
    add_condition(action, eWorldPropertySmartCoverEntered, true);
    add_condition(action, eWorldPropertyLoopholeActual, true);
    add_condition(action, eWorldPropertyReadyToIdle, true);
    add_condition(action, eWorldPropertyReadyToFire, false);
    add_condition(action, eWorldPropertyReadyToKill, true);
    add_effect(action, eWorldPropertyReadyToFire, true);
    add_effect(action, eWorldPropertyReadyToIdle, false);
    add_operator(eWorldOperatorSmartCoverIdle2Fire, action);

    action = xr_new<fire_2_idle_transition>(
        m_object, "fire_2_idle", "fire", "idle", eWorldPropertyReadyToFire, eWorldPropertyReadyToIdle, this);
    add_condition(action, eWorldPropertySmartCoverEntered, true);
    add_condition(action, eWorldPropertyReadyToFire, true);
    add_condition(action, eWorldPropertyReadyToIdle, false);
    add_effect(action, eWorldPropertyReadyToIdle, true);
    add_effect(action, eWorldPropertyReadyToFire, false);
    add_operator(eWorldOperatorSmartCoverFire2Idle, action);

    action = xr_new<idle_2_fire_transition>(m_object, "idle_2_fire_no_lookout", "idle", "fire_no_lookout",
        eWorldPropertyReadyToIdle, eWorldPropertyReadyToFireNoLookout, this, true);
    add_condition(action, eWorldPropertySmartCoverActual, true);
    add_condition(action, eWorldPropertySmartCoverEntered, true);
    add_condition(action, eWorldPropertyLoopholeActual, true);
    add_condition(action, eWorldPropertyReadyToIdle, true);
    add_condition(action, eWorldPropertyReadyToFireNoLookout, false);
    add_condition(action, eWorldPropertyReadyToKill, true);
    add_effect(action, eWorldPropertyReadyToFireNoLookout, true);
    add_effect(action, eWorldPropertyReadyToIdle, false);
    add_operator(eWorldOperatorSmartCoverIdle2FireNoLookout, action);

    action = xr_new<fire_2_idle_transition>(m_object, "fire_no_lookout_2_idle", "fire_no_lookout", "idle",
        eWorldPropertyReadyToFireNoLookout, eWorldPropertyReadyToIdle, this);
    add_condition(action, eWorldPropertySmartCoverEntered, true);
    add_condition(action, eWorldPropertyReadyToFireNoLookout, true);
    add_condition(action, eWorldPropertyReadyToIdle, false);
    add_effect(action, eWorldPropertyReadyToIdle, true);
    add_effect(action, eWorldPropertyReadyToFireNoLookout, false);
    add_operator(eWorldOperatorSmartCoverFireNoLookout2Idle, action);
}

bool animation_planner::hit_callback(SHit const* hit)
{
    m_time_object_hit = Device.dwTimeGlobal;

    if (hit->who && smart_cast<CActor*>(hit->who) && psAI_Flags.test(aiIgnoreActor))
        return (false);

    if (!object().g_Alive())
        return (false);

    if (const auto& listener = object().callback(GameObject::eHit))
        listener(m_object->lua_game_object(), hit->damage(), hit->direction(), CGameObject::lua_game_object(hit->who),
            hit->boneID);

    return (false);
}

pcstr animation_planner::object_name() const { return ("animation_planner"); }
} // namespace smart_cover
