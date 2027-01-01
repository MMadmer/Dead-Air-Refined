////////////////////////////////////////////////////////////////////////////
//	Module 		: smart_cover_planner_target_selector.cpp
//	Created 	: 18.09.2007
//	Author		: Alexander Dudin
//	Description : Target selector for smart covers animation planner
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/smart_cover_planner_target_selector.h"
#include "creature/smart_cover_animation_planner.h"
#include "object/script_game_object.h"
#include "creature/smart_cover_planner_target_provider.h"
#include "base/stalker_decision_space.h"
#include "creature/smart_cover_evaluators.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/smart_cover_default_behaviour_planner.hpp"
#include "creature/action_base.h"
#include "creature/action_planner.h"
#include "creature/action_planner_script.h"
#include "object/GameObject.h"
#include "creature/property_evaluator_member.h"
#include "base/property_storage.h"
#include "xrAICore/Components/problem_solver.h"
#include "creature/smart_cover_data.h"

namespace smart_cover
{
using namespace StalkerDecisionSpace;

void target_selector::setup(animation_planner* object, CPropertyStorage* storage)
{
    inherited::setup(object, storage);
    CActionPlanner::m_storage.set_property(eWorldPropertyLookedOut, Random.randF() <= g_smart_cover->looks_out_first);
    CActionPlanner::m_storage.set_property(eWorldPropertyLoopholeTooMuchTimeFiring, false);
    add_evaluators();
    add_actions();

    CWorldState target;
    target.add_condition(CWorldProperty(eWorldPropertyPlannerHasTarget, true));
    set_target_state(target);
}

void target_selector::callback(callback_type const& callback) { m_script_callback = callback; }
void target_selector::update()
{
    //. think about this line
    //. probably, we should avoid this update
    //. when script callback is setup
    inherited::update();

    m_script_callback(object().object().lua_game_object());
}

void target_selector::add_evaluators()
{
    add_evaluator(eWorldPropertyLookedOut, xr_new<CPropertyEvaluatorMember<animation_planner>>((CPropertyStorage*)nullptr,
        eWorldPropertyLookedOut, true, true, "looked out"));
    add_evaluator(eWorldPropertyLoopholeTooMuchTimeFiring,
        xr_new<CPropertyEvaluatorMember<animation_planner>>(
            (CPropertyStorage*)nullptr, eWorldPropertyLoopholeTooMuchTimeFiring, true, true, "too much time firing"));
    add_evaluator(eWorldPropertyLoopholeLastHitWasLongAgo,
        xr_new<evaluators::loophole_hit_long_ago_evaluator>(
            &object(), "last hit was long ago", g_smart_cover->no_hit_for));
    add_evaluator(eWorldPropertyLoopholeCanLookout,
        xr_new<evaluators::is_action_available_evaluator>(&object(), "can lookout", "lookout"));
    add_evaluator(
        eWorldPropertyLoopholeCanFire, xr_new<evaluators::is_action_available_evaluator>(&object(), "can fire", "fire"));
    add_evaluator(eWorldPropertyLoopholeCanFireNoLookout,
        xr_new<evaluators::is_action_available_evaluator>(&object(), "can fire_no_lookout", "fire_no_lookout"));
    add_evaluator(eWorldPropertyLoopholeUseDefaultBehaviour,
        xr_new<evaluators::default_behaviour_evaluator>(&object(), "use default behaviour"));
    add_evaluator(eWorldPropertyLoopholeCanFireAtEnemy,
        xr_new<evaluators::can_fire_at_enemy_evaluator>(&object(), "can fire at enemy"));
    add_evaluator(eWorldPropertyPlannerHasTarget,
        xr_new<evaluators::loophole_planner_const_evaluator>(&object(), "loophole planner has target", false));
}

void target_selector::add_actions()
{
    CActionBase<animation_planner>* action;

    action = xr_new<target_idle>(&object(), "idle", eWorldPropertyLoopholeIdle, 0);
    add_condition(action, eWorldPropertyLoopholeTooMuchTimeFiring, true);
    add_effect(action, eWorldPropertyLoopholeTooMuchTimeFiring, false);
    add_operator(eWorldOperatorLoopholeTargetIdle, action);
    action->set_inertia_time(g_smart_cover->rests_for);

    action = xr_new<target_provider>(&object(), "lookout", eWorldPropertyLookedOut, 0);
    add_condition(action, eWorldPropertyLoopholeCanLookout, true);
    add_condition(action, eWorldPropertyLoopholeUseDefaultBehaviour, false);
    add_condition(action, eWorldPropertyLookedOut, false);
    add_condition(action, eWorldPropertyLoopholeLastHitWasLongAgo, true);
    add_condition(action, eWorldPropertyPlannerHasTarget, false);
    add_effect(action, eWorldPropertyPlannerHasTarget, true);
    add_operator(eWorldOperatorLoopholeTargetLookout, action);

    action = xr_new<target_fire>(&object(), "fire", eWorldPropertyLoopholeFire, 0);
    add_condition(action, eWorldPropertyLoopholeCanFireAtEnemy, true);
    add_condition(action, eWorldPropertyLoopholeCanFire, true);
    add_condition(action, eWorldPropertyLookedOut, true);
    add_condition(action, eWorldPropertyLoopholeLastHitWasLongAgo, true);
    add_condition(action, eWorldPropertyLoopholeTooMuchTimeFiring, false);
    add_condition(action, eWorldPropertyPlannerHasTarget, false);
    add_effect(action, eWorldPropertyPlannerHasTarget, true);
    add_operator(eWorldOperatorLoopholeTargetFire, action);

    action = xr_new<target_fire_no_lookout>(&object(), "fire_no_lookout", eWorldPropertyLoopholeFireNoLookout, 0);
    add_condition(action, eWorldPropertyLoopholeCanFireAtEnemy, true);
    add_condition(action, eWorldPropertyLoopholeCanFireNoLookout, true);
    add_condition(action, eWorldPropertyLoopholeLastHitWasLongAgo, false);
    add_condition(action, eWorldPropertyPlannerHasTarget, false);
    add_effect(action, eWorldPropertyPlannerHasTarget, true);
    add_operator(eWorldOperatorLoopholeTargetFireNoLookout, action);

    action = xr_new<default_behaviour_planner>(&object(), "default_behaviour");
    add_condition(action, eWorldPropertyLoopholeUseDefaultBehaviour, true);
    add_condition(action, eWorldPropertyLoopholeTooMuchTimeFiring, false);
    add_condition(action, eWorldPropertyPlannerHasTarget, false);
    add_effect(action, eWorldPropertyPlannerHasTarget, true);
    add_operator(eWorldOperatorLoopholeTargetDefaultBehaviour, action);
}

pcstr target_selector::object_name() const { return ("target_selector"); }
} // namespace smart_cover
