////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_combat_planner.cpp
//	Created 	: 25.03.2004
//  Modified 	: 27.09.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker combat planner
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/stalker_combat_planner.h"
#include "creature/stalker_combat_actions.h"
#include "creature/stalker_danger_property_evaluators.h"
#include "base/stalker_decision_space.h"
#include "creature/stalker_property_evaluators.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/ai/stalker/ai_stalker_impl.h"
#include "object/script_game_object.h"
#include "object/GameObject.h"
#include "creature/cover_point.h"
#include "creature/memory_manager.h"
#include "object/visual_memory_manager.h"
#include "creature/enemy_manager.h"
#include "creature/danger_manager.h"
#include "creature/sound_player.h"
#include "creature/agent_manager.h"
#include "creature/agent_member_manager.h"
#include "creature/member_order.h"
#include "base/ai/stalker/ai_stalker_space.h"
#include "creature/stalker_planner.h"
#include "creature/stalker_kill_wounded_planner.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "creature/stalker_get_distance_planner.h"
#include "creature/stalker_low_cover_planner.h"
#include "creature/stalker_search_planner.h"
#include "creature/smart_cover_evaluators.h"
#include "item/Inventory.h"
#include "item/WeaponMagazined.h"
#include "creature/da_ai_ids.h"
#include "creature/da_ai_knowledge.h"
#include "creature/da_ai_comms.h"
#include "creature/da_ai_tactics.h"
#include "creature/da_ai_morale.h"
#include "creature/da_ai_search.h"
#include "creature/action_base.h"
#include "creature/action_planner.h"
#include "creature/action_planner_action.h"
#include "base/ai_monster_space.h"
#include "creature/CustomMonster.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "creature/movement_manager.h"
#include "creature/object_handler.h"
#include "base/property_storage.h"
#include "creature/stalker_base_action.h"
#include "xrAICore/Components/problem_solver.h"
#include "base/inventory_space.h"
#include "creature/stalker_data.h"

using namespace StalkerSpace;
using namespace StalkerDecisionSpace;

CStalkerCombatPlanner::CStalkerCombatPlanner(CAI_Stalker* object, LPCSTR action_name) : inherited(object, action_name)
{
}

CStalkerCombatPlanner::~CStalkerCombatPlanner()
{
    CAI_Stalker::on_best_cover_changed_delegate temp;
    temp = MakeDelegate<&CStalkerCombatPlanner::on_best_cover_changed>(this);
    object().unsubscribe_on_best_cover_changed(temp);
}

void CStalkerCombatPlanner::on_best_cover_changed(const CCoverPoint* new_cover, const CCoverPoint* old_cover)
{
    CScriptActionPlanner::m_storage.set_property(eWorldPropertyInCover, false);
    CScriptActionPlanner::m_storage.set_property(eWorldPropertyLookedOut, false);
    CScriptActionPlanner::m_storage.set_property(eWorldPropertyPositionHolded, false);
    CScriptActionPlanner::m_storage.set_property(eWorldPropertyEnemyDetoured, false);
}

void CStalkerCombatPlanner::setup(CAI_Stalker* object, CPropertyStorage* storage)
{
    inherited::setup(object, storage);
    inherited_planner::m_use_log = true;
    inherited_action::m_use_log = true;
    CScriptActionPlanner::m_storage.set_property(eWorldPropertyInCover, false);
    CScriptActionPlanner::m_storage.set_property(eWorldPropertyLookedOut, false);
    CScriptActionPlanner::m_storage.set_property(eWorldPropertyPositionHolded, false);
    CScriptActionPlanner::m_storage.set_property(eWorldPropertyEnemyDetoured, false);
    CScriptActionPlanner::m_storage.set_property(eWorldPropertyUseSuddenness, true);
    CScriptActionPlanner::m_storage.set_property(eWorldPropertyUseCrouchToLookOut, true);
    CScriptActionPlanner::m_storage.set_property(eWorldPropertyKilledWounded, false);
    CScriptActionPlanner::m_storage.set_property(eWorldPropertyStartedToThrowGrenade, false);

    this->object().brain().CStalkerPlanner::m_storage.set_property(eWorldPropertyCriticallyWounded, false);

    clear();
    add_evaluators();
    add_actions();

    CAI_Stalker::on_best_cover_changed_delegate temp;
    temp = MakeDelegate<&CStalkerCombatPlanner::on_best_cover_changed>(this);
    this->object().subscribe_on_best_cover_changed(temp);

    object->movement().property_storage(storage);
}

void CStalkerCombatPlanner::execute() { inherited::execute(); }
void CStalkerCombatPlanner::update()
{
    inherited::update();

    object().react_on_grenades();
    object().react_on_member_death();

}

void CStalkerCombatPlanner::initialize()
{
    inherited::initialize();

    if (!m_loaded)
    {
        CScriptActionPlanner::m_storage.set_property(eWorldPropertyInCover, false);
        CScriptActionPlanner::m_storage.set_property(eWorldPropertyLookedOut, false);
        CScriptActionPlanner::m_storage.set_property(eWorldPropertyPositionHolded, false);
        CScriptActionPlanner::m_storage.set_property(eWorldPropertyEnemyDetoured, false);
        CScriptActionPlanner::m_storage.set_property(eWorldPropertyUseSuddenness, true);
        CScriptActionPlanner::m_storage.set_property(eWorldPropertyKilledWounded, false);

        object().brain().CStalkerPlanner::m_storage.set_property(eWorldPropertyCriticallyWounded, false);
    }

    CScriptActionPlanner::m_storage.set_property(eWorldPropertyStartedToThrowGrenade, false);

    object().agent_manager().member().member(m_object).cover(nullptr);
    // this is fake, should be revisited
    // we must clear path, since it can be built using eMentalStateFree velocities
    // and our new path may not be ready
    object().movement().clear_path();

    object().m_clutched_hammer_enabled = true;

    m_last_enemy_id = u16(-1);
    m_last_level_time = 0;
    m_last_wounded = false;

    if (!m_loaded && object().memory().enemy().selected())
    {
        // [ai:know] begin use_suddenness
        const CEntityAlive* enemy = object().memory().enemy().selected();
        CScriptActionPlanner::m_storage.set_property(
            eWorldPropertyUseSuddenness, !DaAi::Know::enemy_sees_me(object(), *enemy));
        // [ai:know] end use_suddenness
    }

    m_loaded = false;

    if (!object().agent_manager().member().combat_members().empty())
        CScriptActionPlanner::m_storage.set_property(eWorldPropertyUseSuddenness, false);

    //  this is possible when i enter combat when it is wait after combat stage
    //	VERIFY					(object().memory().enemy().selected());

    // [ai:comms] begin alarm
    // Contact goes out by the NPC's channels; a sneak attack keeps it quiet.
    const CEntityAlive* alarm_enemy = m_object->memory().enemy().selected();
    const u32 alarm_flags =
        CScriptActionPlanner::m_storage.property(eWorldPropertyUseSuddenness) ? DaAi::Comms::quiet : 0;
    // Contact is news only from an NPC that saw the enemy itself: entering combat on a report or a friend's alarm,
    // it went out again to every post on the level and came back as fresh news.
    if (!alarm_enemy || !DaAi::Know::seen_own_within(object(), *alarm_enemy, g_stalker_combat->fresh_contact) ||
        !DaAi::Comms::request(object(), DaAi::Comms::Kind::contact, alarm_enemy->ID(), 0, alarm_flags))
    {
        if (m_object->memory().visual().visible_now(alarm_enemy))
        {
            if (alarm_enemy->human_being())
                if (object().agent_manager().member().can_cry_noninfo_phrase())
                    if (object().agent_manager().member().members().size() > 1)
                        if (!CScriptActionPlanner::m_storage.property(eWorldPropertyUseSuddenness))
                            object().sound().play(eStalkerSoundAlarm);
        }
    }
    // [ai:comms] end alarm

    object().agent_manager().member().register_in_combat(m_object);
}

void CStalkerCombatPlanner::finalize()
{
    inherited::finalize();

    if (!object().g_Alive())
        return;

    object().memory().danger().time_line(Device.dwTimeGlobal + g_stalker_combat->danger_after);
    if (object().agent_manager().member().registered_in_combat(m_object))
        object().agent_manager().member().unregister_in_combat(m_object);

    object().m_clutched_hammer_enabled = false;

    if (object().inventory().ItemFromSlot(INV_SLOT_2))
    {
        CWeaponMagazined* temp = smart_cast<CWeaponMagazined*>(object().inventory().ItemFromSlot(INV_SLOT_2));
        if (object().inventory().ActiveItem() && temp &&
            (object().inventory().ActiveItem()->object().ID() == temp->ID()))
            object().set_goal(eObjectActionIdle, object().inventory().ItemFromSlot(INV_SLOT_2));
    }
}

void CStalkerCombatPlanner::add_evaluators()
{
    add_evaluator(eWorldPropertyPureEnemy, xr_new<CStalkerPropertyEvaluatorEnemies>(m_object, "is_there_enemies", 0));
    add_evaluator(eWorldPropertyEnemy, xr_new<CStalkerPropertyEvaluatorEnemies>(m_object, "is_there_enemies_delayed",
                                           g_stalker_combat->lasts_after, &m_last_wounded));
    add_evaluator(eWorldPropertySeeEnemy, xr_new<CStalkerPropertyEvaluatorSeeEnemy>(m_object, "see enemy"));
    add_evaluator(eWorldPropertyEnemySeeMe, DaAi::Know::make_enemy_see_me_evaluator(m_object, "enemy see me"));
    add_evaluator(eWorldPropertyItemToKill, xr_new<CStalkerPropertyEvaluatorItemToKill>(m_object, "item to kill"));
    add_evaluator(eWorldPropertyItemCanKill, xr_new<CStalkerPropertyEvaluatorItemCanKill>(m_object, "item can kill"));
    add_evaluator(
        eWorldPropertyFoundItemToKill, xr_new<CStalkerPropertyEvaluatorFoundItemToKill>(m_object, "found item to kill"));
    add_evaluator(eWorldPropertyFoundAmmo, xr_new<CStalkerPropertyEvaluatorFoundAmmo>(m_object, "found ammo"));
    add_evaluator(eWorldPropertyReadyToKill, xr_new<CStalkerPropertyEvaluatorReadyToKill>(m_object, "ready to kill"));
    add_evaluator(eWorldPropertyReadyToDetour, xr_new<CStalkerPropertyEvaluatorReadyToDetour>(m_object, "ready to detour"));
    add_evaluator(eWorldPropertyPanic, DaAi::Morale::make_panic_evaluator(m_object, "panic"));
    add_evaluator(eWorldPropertyDangerGrenade,
        xr_new<CStalkerPropertyEvaluatorGrenadeToExplode>(m_object, "is there grenade to explode"));
    add_evaluator(eWorldPropertyEnemyWounded, xr_new<CStalkerPropertyEvaluatorEnemyWounded>(m_object, "is enemy wounded"));
    add_evaluator(
        eWorldPropertyPlayerOnThePath, xr_new<CStalkerPropertyEvaluatorPlayerOnThePath>(m_object, "player on the path"));
    add_evaluator(eWorldPropertyEnemyCriticallyWounded,
        xr_new<CStalkerPropertyEvaluatorEnemyCriticallyWounded>(m_object, "enemy_critically_wounded"));
    add_evaluator(eWorldPropertyTooFarToKillEnemy, DaAi::Tactics::make_too_far_evaluator(m_object, "too far to kill"));

    add_evaluator(eWorldPropertyInCover,
        xr_new<CStalkerPropertyEvaluatorMember>((CPropertyStorage*)nullptr, eWorldPropertyInCover, true, true, "in cover"));
    add_evaluator(eWorldPropertyLookedOut,
        xr_new<CStalkerPropertyEvaluatorMember>((CPropertyStorage*)nullptr, eWorldPropertyLookedOut, true, true, "looked out"));
    add_evaluator(eWorldPropertyPositionHolded, xr_new<CStalkerPropertyEvaluatorMember>((CPropertyStorage*)nullptr,
                                                    eWorldPropertyPositionHolded, true, true, "position holded"));
    add_evaluator(eWorldPropertyEnemyDetoured, xr_new<CStalkerPropertyEvaluatorMember>((CPropertyStorage*)nullptr,
                                                   eWorldPropertyEnemyDetoured, true, true, "enemy detoured"));
    add_evaluator(eWorldPropertyUseSuddenness, xr_new<CStalkerPropertyEvaluatorMember>((CPropertyStorage*)nullptr,
                                                   eWorldPropertyUseSuddenness, true, true, "use suddenness"));
    add_evaluator(eWorldPropertyCriticallyWounded,
        xr_new<CStalkerPropertyEvaluatorMember>(&object().brain().CStalkerPlanner::m_storage,
            eWorldPropertyCriticallyWounded, true, true, "critically wounded"));
    add_evaluator(
        eWorldPropertyKilledWounded, xr_new<CStalkerPropertyEvaluatorMember>(&object().brain().CStalkerPlanner::m_storage,
                                         eWorldPropertyKilledWounded, true, true, "killed critically wounded"));

    add_evaluator(eWorldPropertyShouldThrowGrenade,
        DaAi::Tactics::make_should_throw_grenade_evaluator(m_object, "should throw grenade"));
    add_evaluator(eWorldPropertyLowCover, xr_new<CStalkerPropertyEvaluatorLowCover>(m_object, "using low cover"));

    add_evaluator(
        eWorldPropertyInSmartCover, xr_new<smart_cover::evaluators::in_cover_evaluator>(m_object, "in smart cover"));

    // Human NPC AI properties: plain evaluators (nothing in m_storage), false while their feature is off.
    add_evaluator(DaAi::Ids::prop_out_of_band, DaAi::Tactics::make_out_of_band_evaluator(m_object, "da out of band"));
    add_evaluator(
        DaAi::Ids::prop_suppress_role, DaAi::Tactics::make_suppress_role_evaluator(m_object, "da suppress role"));
    add_evaluator(DaAi::Ids::prop_should_fall_back,
        DaAi::Tactics::make_should_fall_back_evaluator(m_object, "da should fall back"));
    add_evaluator(DaAi::Ids::prop_return_fire, DaAi::Tactics::make_return_fire_evaluator(m_object, "da return fire"));
    add_evaluator(DaAi::Ids::prop_contact_lost, DaAi::Search::make_contact_lost_evaluator(m_object, "da contact lost"));
    add_evaluator(DaAi::Ids::prop_flank_role, DaAi::Tactics::make_flank_role_evaluator(m_object, "da flank role"));
}

void CStalkerCombatPlanner::add_actions()
{
    CStalkerActionBase* action;

    action = xr_new<CStalkerActionGetItemToKill>(m_object, "get_item_to_kill");
    add_condition(action, eWorldPropertyCriticallyWounded, false);
    add_condition(action, eWorldPropertyFoundItemToKill, true);
    add_condition(action, eWorldPropertyItemToKill, false);
    add_effect(action, eWorldPropertyItemToKill, true);
    add_effect(action, eWorldPropertyItemCanKill, true);
    add_operator(eWorldOperatorGetItemToKill, action);

    action = xr_new<CStalkerActionMakeItemKilling>(m_object, "make_item_killing");
    add_condition(action, eWorldPropertyCriticallyWounded, false);
    add_condition(action, eWorldPropertyFoundAmmo, true);
    add_condition(action, eWorldPropertyItemCanKill, false);
    add_effect(action, eWorldPropertyItemCanKill, true);
    add_operator(eWorldOperatorMakeItemKilling, action);

    action = xr_new<CStalkerActionRetreatFromEnemy>(m_object, "retreat_from_enemy");
    add_effect(action, eWorldPropertyPureEnemy, false);
    add_operator(eWorldOperatorRetreatFromEnemy, action);

    action = xr_new<CStalkerActionGetReadyToKill>(true, m_object, "get_ready_to_kill");
    add_condition(action, eWorldPropertyCriticallyWounded, false);
    add_condition(action, eWorldPropertyDangerGrenade, false);
    add_condition(action, eWorldPropertyUseSuddenness, false);
    add_condition(action, eWorldPropertyItemToKill, true);
    add_condition(action, eWorldPropertyItemCanKill, true);
    add_condition(action, eWorldPropertyReadyToKill, false);
    add_condition(action, eWorldPropertyEnemyWounded, false);
    add_condition(action, eWorldPropertyPlayerOnThePath, false);
    add_condition(action, eWorldPropertyShouldThrowGrenade, false);
    add_condition(action, eWorldPropertyLowCover, false);
    add_condition(action, eWorldPropertyInSmartCover, false);
    add_effect(action, eWorldPropertyReadyToKill, true);
    add_effect(action, eWorldPropertyInCover, false);
    add_effect(action, eWorldPropertyLookedOut, false);
    add_effect(action, eWorldPropertyPositionHolded, false);
    add_effect(action, eWorldPropertyEnemyDetoured, false);
    add_operator(eWorldOperatorGetReadyToKill, action);

    action = xr_new<CStalkerActionGetReadyToKill>(false, m_object, "get_ready_to_detour");
    add_condition(action, eWorldPropertyCriticallyWounded, false);
    add_condition(action, eWorldPropertyDangerGrenade, false);
    add_condition(action, eWorldPropertyUseSuddenness, false);
    add_condition(action, eWorldPropertyInSmartCover, false);
    add_condition(action, eWorldPropertyItemToKill, true);
    add_condition(action, eWorldPropertyItemCanKill, true);
    add_condition(action, eWorldPropertyReadyToDetour, false);
    add_condition(action, eWorldPropertyEnemyWounded, false);
    add_condition(action, eWorldPropertyPlayerOnThePath, false);
    add_condition(action, eWorldPropertyLowCover, false);
    //	add_condition			(action,eWorldPropertyShouldThrowGrenade,false);
    add_effect(action, eWorldPropertyReadyToDetour, true);
    add_operator(eWorldOperatorGetReadyToDetour, action);

    action = xr_new<CStalkerActionKillEnemy>(m_object, "kill_enemy");
    add_condition(action, eWorldPropertyCriticallyWounded, false);
    add_condition(action, eWorldPropertyDangerGrenade, false);
    add_condition(action, eWorldPropertyUseSuddenness, false);
    add_condition(action, eWorldPropertyReadyToKill, true);
    add_condition(action, eWorldPropertySeeEnemy, true);
    add_condition(action, eWorldPropertyInCover, true);
    add_condition(action, eWorldPropertyInSmartCover, false);
    add_condition(action, eWorldPropertyPanic, false);
    add_condition(action, eWorldPropertyEnemyWounded, false);
    add_condition(action, eWorldPropertyLowCover, false);
    //	add_condition			(action,eWorldPropertyShouldThrowGrenade,false);
    add_condition(action, eWorldPropertyTooFarToKillEnemy, false);
    add_condition(action, DaAi::Ids::prop_should_fall_back, false);
    add_condition(action, DaAi::Ids::prop_out_of_band, false);
    add_effect(action, eWorldPropertyPureEnemy, false);
    add_effect(action, eWorldPropertyLookedOut, false);
    add_effect(action, eWorldPropertyPositionHolded, false);
    add_effect(action, eWorldPropertyEnemyDetoured, false);
    add_operator(eWorldOperatorKillEnemy, action);

    action = xr_new<CStalkerActionTakeCover>(m_object, "take_cover");
    add_condition(action, eWorldPropertyCriticallyWounded, false);
    add_condition(action, eWorldPropertyDangerGrenade, false);
    add_condition(action, eWorldPropertyUseSuddenness, false);
    add_condition(action, eWorldPropertyItemToKill, true);
    add_condition(action, eWorldPropertyItemCanKill, true);
    add_condition(action, eWorldPropertyReadyToKill, true);
    add_condition(action, eWorldPropertyInCover, false);
    add_condition(action, eWorldPropertyInSmartCover, false);
    add_condition(action, eWorldPropertyEnemyWounded, false);
    add_condition(action, eWorldPropertyPlayerOnThePath, false);
    //	add_condition			(action,eWorldPropertyTooFarToKillEnemy,false);
    add_condition(action, DaAi::Ids::prop_should_fall_back, false);
    add_effect(action, eWorldPropertyInCover, true);
    add_effect(action, eWorldPropertyLookedOut, false);
    add_effect(action, eWorldPropertyPositionHolded, false);
    add_effect(action, eWorldPropertyEnemyDetoured, false);
    add_operator(eWorldOperatorTakeCover, action);

    action = xr_new<CStalkerActionLookOut>(m_object, "look_out");
    add_condition(action, eWorldPropertyCriticallyWounded, false);
    add_condition(action, eWorldPropertyDangerGrenade, false);
    add_condition(action, eWorldPropertyUseSuddenness, false);
    add_condition(action, eWorldPropertyReadyToKill, true);
    add_condition(action, eWorldPropertyInCover, true);
    add_condition(action, eWorldPropertyInSmartCover, false);
    add_condition(action, eWorldPropertyLookedOut, false);
    add_condition(action, eWorldPropertySeeEnemy, false);
    add_condition(action, eWorldPropertyEnemyWounded, false);
    add_condition(action, eWorldPropertyPlayerOnThePath, false);
    add_condition(action, eWorldPropertyShouldThrowGrenade, false);
    add_condition(action, eWorldPropertyTooFarToKillEnemy, false);
    add_condition(action, eWorldPropertyLowCover, false);
    add_condition(action, DaAi::Ids::prop_should_fall_back, false);
    add_condition(action, DaAi::Ids::prop_out_of_band, false);
    add_condition(action, DaAi::Ids::prop_contact_lost, false);
    add_effect(action, eWorldPropertyLookedOut, true);
    add_operator(eWorldOperatorLookOut, action);

    action = xr_new<CStalkerActionHoldPosition>(m_object, "hold_position");
    add_condition(action, eWorldPropertyCriticallyWounded, false);
    add_condition(action, eWorldPropertyDangerGrenade, false);
    add_condition(action, eWorldPropertyUseSuddenness, false);
    add_condition(action, eWorldPropertyReadyToKill, true);
    add_condition(action, eWorldPropertyInCover, true);
    add_condition(action, eWorldPropertyInSmartCover, false);
    add_condition(action, eWorldPropertyLookedOut, true);
    add_condition(action, eWorldPropertySeeEnemy, false);
    add_condition(action, eWorldPropertyPositionHolded, false);
    add_condition(action, eWorldPropertyEnemyWounded, false);
    add_condition(action, eWorldPropertyPlayerOnThePath, false);
    add_condition(action, eWorldPropertyShouldThrowGrenade, false);
    add_condition(action, eWorldPropertyTooFarToKillEnemy, false);
    add_condition(action, eWorldPropertyLowCover, false);
    add_condition(action, DaAi::Ids::prop_should_fall_back, false);
    add_condition(action, DaAi::Ids::prop_out_of_band, false);
    add_condition(action, DaAi::Ids::prop_contact_lost, false);
    add_effect(action, eWorldPropertyInCover, false);
    add_effect(action, eWorldPropertyPositionHolded, true);
    add_operator(eWorldOperatorHoldPosition, action);

    action = xr_new<CStalkerActionDetourEnemy>(m_object, "detour_enemy");
    add_condition(action, eWorldPropertyCriticallyWounded, false);
    add_condition(action, eWorldPropertyDangerGrenade, false);
    add_condition(action, eWorldPropertyUseSuddenness, false);
    add_condition(action, eWorldPropertyReadyToKill, true);
    add_condition(action, eWorldPropertyReadyToDetour, true);
    add_condition(action, eWorldPropertyInCover, false);
    //	add_condition			(action,eWorldPropertyInSmartCover,		false);
    add_condition(action, eWorldPropertyEnemyDetoured, false);
    add_condition(action, eWorldPropertySeeEnemy, false);
    add_condition(action, eWorldPropertyLookedOut, true);
    add_condition(action, eWorldPropertyPositionHolded, true);
    add_condition(action, eWorldPropertyPanic, false);
    add_condition(action, eWorldPropertyEnemyWounded, false);
    add_condition(action, eWorldPropertyPlayerOnThePath, false);
    add_condition(action, eWorldPropertyShouldThrowGrenade, false);
    add_condition(action, eWorldPropertyTooFarToKillEnemy, false);
    add_condition(action, DaAi::Ids::prop_should_fall_back, false);
    add_condition(action, DaAi::Ids::prop_out_of_band, false);
    add_condition(action, DaAi::Ids::prop_contact_lost, false);
    add_condition(action, DaAi::Ids::prop_suppress_role, false);
    add_effect(action, eWorldPropertyEnemyDetoured, true);
    add_operator(eWorldOperatorDetourEnemy, action);

    {
        CStalkerSearchPlanner* action = xr_new<CStalkerSearchPlanner>(m_object, "search enemy planner");
        add_condition(action, eWorldPropertyCriticallyWounded, false);
        add_condition(action, eWorldPropertyDangerGrenade, false);
        add_condition(action, eWorldPropertyUseSuddenness, false);
        add_condition(action, eWorldPropertyReadyToKill, true);
        add_condition(action, eWorldPropertySeeEnemy, false);
        add_condition(action, eWorldPropertyInCover, false);
        add_condition(action, eWorldPropertyLookedOut, true);
        add_condition(action, eWorldPropertyPositionHolded, true);
        add_condition(action, eWorldPropertyEnemyDetoured, true);
        add_condition(action, eWorldPropertyPanic, false);
        add_condition(action, eWorldPropertyEnemyWounded, false);
        add_condition(action, eWorldPropertyPlayerOnThePath, false);
        add_condition(action, eWorldPropertyShouldThrowGrenade, false);
        add_condition(action, eWorldPropertyTooFarToKillEnemy, false);
        add_condition(action, DaAi::Ids::prop_should_fall_back, false);
        add_condition(action, DaAi::Ids::prop_out_of_band, false);
        add_condition(action, DaAi::Ids::prop_suppress_role, false);
        add_condition(action, DaAi::Ids::prop_flank_role, false);
        add_effect(action, eWorldPropertyPureEnemy, false);
        add_operator(eWorldOperatorSearchEnemy, action);
    }

    action = xr_new<CStalkerActionKillEnemy>(m_object, "kill_if_not_visible");
    add_condition(action, eWorldPropertyCriticallyWounded, false);
    add_condition(action, eWorldPropertyDangerGrenade, false);
    add_condition(action, eWorldPropertyUseSuddenness, false);
    add_condition(action, eWorldPropertyReadyToKill, true);
    add_condition(action, eWorldPropertySeeEnemy, true);
    add_condition(action, eWorldPropertyEnemySeeMe, false);
    add_condition(action, eWorldPropertyInSmartCover, false);
    add_condition(action, eWorldPropertyPanic, false);
    add_condition(action, eWorldPropertyEnemyWounded, false);
    add_condition(action, eWorldPropertyTooFarToKillEnemy, false);
    add_condition(action, DaAi::Ids::prop_out_of_band, false);
    add_condition(action, DaAi::Ids::prop_flank_role, false);
    add_effect(action, eWorldPropertyPureEnemy, false);
    add_operator(eWorldOperatorKillEnemyIfNotVisible, action);

    action = xr_new<CStalkerActionKillEnemy>(m_object, "kill_if_critically_wounded");
    add_condition(action, eWorldPropertyCriticallyWounded, false);
    add_condition(action, eWorldPropertyDangerGrenade, false);
    add_condition(action, eWorldPropertyUseSuddenness, false);
    add_condition(action, eWorldPropertyReadyToKill, true);
    add_condition(action, eWorldPropertyInSmartCover, false);
    add_condition(action, eWorldPropertySeeEnemy, true);
    add_condition(action, eWorldPropertyEnemyCriticallyWounded, true);
    add_condition(action, eWorldPropertyPanic, false);
    add_condition(action, eWorldPropertyEnemyWounded, false);
    add_condition(action, eWorldPropertyTooFarToKillEnemy, false);
    add_effect(action, eWorldPropertyPureEnemy, false);
    add_operator(eWorldOperatorKillEnemyIfCriticallyWounded, action);

    action = xr_new<CStalkerActionPostCombatWait>(m_object, "post_combat_wait");
    add_condition(action, eWorldPropertyCriticallyWounded, false);
    add_condition(action, eWorldPropertyDangerGrenade, false);
    add_condition(action, eWorldPropertyPureEnemy, false);
    add_condition(action, eWorldPropertyEnemy, true);
    add_effect(action, eWorldPropertyEnemy, false);
    add_operator(eWorldOperatorPostCombatWait, action);

    action = xr_new<CStalkerActionHideFromGrenade>(m_object, "hide from grenade");
    add_condition(action, eWorldPropertyCriticallyWounded, false);
    add_condition(action, eWorldPropertyDangerGrenade, true);
    add_effect(action, eWorldPropertyEnemy, false);
    add_effect(action, eWorldPropertyInCover, false);
    add_effect(action, eWorldPropertyLookedOut, false);
    add_effect(action, eWorldPropertyPositionHolded, false);
    add_effect(action, eWorldPropertyEnemyDetoured, false);
    add_operator(eWorldOperatorHideFromGrenade, action);

    action = xr_new<CStalkerActionSuddenAttack>(m_object, "sudden attack");
    add_condition(action, eWorldPropertyCriticallyWounded, false);
    add_condition(action, eWorldPropertyDangerGrenade, false);
    add_condition(action, eWorldPropertyUseSuddenness, true);
    add_condition(action, eWorldPropertyEnemyWounded, false);
    add_condition(action, eWorldPropertyInSmartCover, false);
	add_condition(action, eWorldPropertyEnemy, true);
    add_effect(action, eWorldPropertyEnemy, false);
    add_operator(eWorldOperatorSuddenAttack, action);

    action = xr_new<CStalkerActionKillEnemyIfPlayerOnThePath>(m_object, "kill enemy, if player is on my path");
    add_condition(action, eWorldPropertyCriticallyWounded, false);
    add_condition(action, eWorldPropertyUseSuddenness, false);
    //	add_condition			(action,eWorldPropertySeeEnemy,			true);
    add_condition(action, eWorldPropertyPanic, false);
    add_condition(action, eWorldPropertyPlayerOnThePath, true);
    add_condition(action, eWorldPropertyEnemyWounded, false);
    add_condition(action, eWorldPropertyTooFarToKillEnemy, false);
    add_effect(action, eWorldPropertyEnemy, false);
    add_effect(action, eWorldPropertyInCover, false);
    add_effect(action, eWorldPropertyLookedOut, false);
    add_effect(action, eWorldPropertyPositionHolded, false);
    add_effect(action, eWorldPropertyEnemyDetoured, false);
    add_operator(eWorldOperatorKillEnemyIfPlayerOnThePath, action);

    {
        CStalkerKillWoundedPlanner* planner = xr_new<CStalkerKillWoundedPlanner>(m_object, "kill wounded enemy");
        add_condition(planner, eWorldPropertyCriticallyWounded, false);
        add_condition(planner, eWorldPropertyDangerGrenade, false);
        add_condition(planner, eWorldPropertyEnemyWounded, true);
        add_condition(planner, eWorldPropertyEnemy, true);
        add_condition(planner, eWorldPropertyItemToKill, true);
        add_condition(planner, eWorldPropertyItemCanKill, true);
        add_effect(planner, eWorldPropertyEnemy, false);
        add_operator(eWorldOperatorKillWoundedEnemy, planner);
    }

    action = xr_new<CStalkerActionCriticalHit>(m_object, "critical hit");
    add_condition(action, eWorldPropertyCriticallyWounded, true);
    add_condition(action, eWorldPropertyPanic, false);
    add_effect(action, eWorldPropertyCriticallyWounded, false);
    add_operator(eWorldOperatorCriticallyWounded, action);

    action = xr_new<CStalkerCombatActionThrowGrenade>(m_object, "throw_grenade");
    add_condition(action, eWorldPropertyCriticallyWounded, false);
    add_condition(action, eWorldPropertyPanic, false);
    add_condition(action, eWorldPropertyEnemyWounded, false);
    add_condition(action, eWorldPropertyUseSuddenness, false);
    add_condition(action, eWorldPropertyDangerGrenade, false);
    add_condition(action, eWorldPropertyPureEnemy, true);
    add_condition(action, eWorldPropertyShouldThrowGrenade, true);
    add_condition(action, eWorldPropertyLowCover, false);
    add_effect(action, eWorldPropertyShouldThrowGrenade, false);
    add_operator(eWorldOperatorThrowGrenade, action);

    {
        CStalkerGetDistancePlanner* planner = xr_new<CStalkerGetDistancePlanner>(m_object, "get distance");
        add_condition(planner, eWorldPropertyCriticallyWounded, false);
        add_condition(planner, eWorldPropertyDangerGrenade, false);
        add_condition(planner, eWorldPropertyUseSuddenness, false);
        add_condition(planner, eWorldPropertyReadyToKill, true);
        add_condition(planner, eWorldPropertyInCover, true);
        add_condition(planner, eWorldPropertyPanic, false);
        add_condition(planner, eWorldPropertyEnemyWounded, false);
        add_condition(planner, eWorldPropertyShouldThrowGrenade, false);
        add_condition(planner, eWorldPropertyLowCover, false);
        add_condition(planner, eWorldPropertyTooFarToKillEnemy, true);
        add_condition(planner, DaAi::Ids::prop_should_fall_back, false);
        add_effect(planner, eWorldPropertyTooFarToKillEnemy, false);
        add_operator(eWorldOperatorGetDistance, planner);
    }

    {
        stalker_low_cover_planner* planner = xr_new<stalker_low_cover_planner>(m_object, "use low cover");
        add_condition(planner, eWorldPropertyCriticallyWounded, false);
        add_condition(planner, eWorldPropertyDangerGrenade, false);
        add_condition(planner, eWorldPropertyUseSuddenness, false);
        add_condition(planner, eWorldPropertyItemToKill, true);
        add_condition(planner, eWorldPropertyItemCanKill, true);
        add_condition(planner, eWorldPropertyEnemyWounded, false);
        add_condition(planner, eWorldPropertyPlayerOnThePath, false);
        add_condition(planner, eWorldPropertyInCover, true);
        add_condition(planner, eWorldPropertyLowCover, true);
        add_condition(planner, DaAi::Ids::prop_flank_role, false);
        add_effect(planner, eWorldPropertyLowCover, false);
        add_operator(eWorldOperatorLowCover, planner);
    }

    action = xr_new<CStalkerCombatActionSmartCover>(m_object, "smart_cover");
    add_condition(action, eWorldPropertyPureEnemy, true);
    add_condition(action, eWorldPropertyPanic, false);
    add_condition(action, eWorldPropertyCriticallyWounded, false);
    add_condition(action, eWorldPropertyDangerGrenade, false);
    add_condition(action, eWorldPropertyUseSuddenness, false);
    add_condition(action, eWorldPropertyItemToKill, true);
    add_condition(action, eWorldPropertyItemCanKill, true);
    add_condition(action, eWorldPropertyEnemyWounded, false);
    add_condition(action, eWorldPropertyInSmartCover, true);
    add_effect(action, eWorldPropertyInSmartCover, false);
    add_operator(eWorldOperatorInSmartCover, action);

    // Human NPC AI operators (plain actions, no storage), unreachable while their properties are false. The
    // ShouldThrowGrenade and PlayerOnThePath conditions keep the grenade flush and the path-clearing shot ahead of
    // their cheap routes to PureEnemy. The ordered suppressor takes its cover itself (no InCover condition), and
    // detour and search wait for its window (DaSuppressRole = false on them), so the stock chain cannot outbid it.
    // The ordered flanker with a covered route goes at once: one step to PureEnemy (kill_enemy weighs 4), and the other
    // one-step fights (return fire, ambush, kill if not visible) and the search wait for the order (DaFlankRole
    // = false on them).
    {
        CActionBase<CScriptGameObject>* operation =
            DaAi::Tactics::make_suppress_fire_action(m_object, "da suppress fire");
        add_condition(operation, eWorldPropertyCriticallyWounded, false);
        add_condition(operation, eWorldPropertyDangerGrenade, false);
        add_condition(operation, eWorldPropertyInSmartCover, false);
        add_condition(operation, eWorldPropertyUseSuddenness, false);
        add_condition(operation, eWorldPropertyReadyToKill, true);
        add_condition(operation, eWorldPropertySeeEnemy, false);
        add_condition(operation, eWorldPropertyPanic, false);
        add_condition(operation, eWorldPropertyEnemyWounded, false);
        add_condition(operation, eWorldPropertyPlayerOnThePath, false);
        add_condition(operation, eWorldPropertyShouldThrowGrenade, false);
        add_condition(operation, DaAi::Ids::prop_suppress_role, true);
        add_condition(operation, DaAi::Ids::prop_should_fall_back, false);
        add_effect(operation, eWorldPropertyPureEnemy, false);
        add_operator(DaAi::Ids::op_suppress_fire, operation);

        operation = DaAi::Tactics::make_fall_back_action(m_object, "da fall back");
        add_condition(operation, eWorldPropertyCriticallyWounded, false);
        add_condition(operation, eWorldPropertyDangerGrenade, false);
        add_condition(operation, eWorldPropertyInSmartCover, false);
        add_condition(operation, eWorldPropertyItemToKill, true);
        add_condition(operation, eWorldPropertyItemCanKill, true);
        add_condition(operation, DaAi::Ids::prop_should_fall_back, true);
        add_effect(operation, DaAi::Ids::prop_should_fall_back, false);
        add_effect(operation, eWorldPropertyInCover, true);
        add_effect(operation, eWorldPropertyLookedOut, false);
        add_effect(operation, eWorldPropertyPositionHolded, false);
        add_operator(DaAi::Ids::op_fall_back, operation);

        operation = DaAi::Tactics::make_hold_ambush_action(m_object, "da hold ambush");
        add_condition(operation, eWorldPropertyCriticallyWounded, false);
        add_condition(operation, eWorldPropertyDangerGrenade, false);
        add_condition(operation, eWorldPropertyInSmartCover, false);
        add_condition(operation, eWorldPropertyUseSuddenness, false);
        add_condition(operation, eWorldPropertyReadyToKill, true);
        add_condition(operation, eWorldPropertyInCover, true);
        add_condition(operation, eWorldPropertyPanic, false);
        add_condition(operation, eWorldPropertyEnemyWounded, false);
        add_condition(operation, eWorldPropertyPlayerOnThePath, false);
        add_condition(operation, eWorldPropertyShouldThrowGrenade, false);
        add_condition(operation, DaAi::Ids::prop_out_of_band, true);
        add_condition(operation, DaAi::Ids::prop_should_fall_back, false);
        add_condition(operation, DaAi::Ids::prop_flank_role, false);
        add_effect(operation, eWorldPropertyPureEnemy, false);
        add_operator(DaAi::Ids::op_hold_ambush, operation);

        // One step to PureEnemy from the open, so it beats take_cover -> kill_enemy while the exchange lasts.
        operation = DaAi::Tactics::make_return_fire_action(m_object, "da return fire");
        add_condition(operation, eWorldPropertyCriticallyWounded, false);
        add_condition(operation, eWorldPropertyDangerGrenade, false);
        add_condition(operation, eWorldPropertyInSmartCover, false);
        add_condition(operation, eWorldPropertyUseSuddenness, false);
        add_condition(operation, eWorldPropertyReadyToKill, true);
        add_condition(operation, eWorldPropertySeeEnemy, true);
        add_condition(operation, eWorldPropertyPanic, false);
        add_condition(operation, eWorldPropertyEnemyWounded, false);
        add_condition(operation, eWorldPropertyPlayerOnThePath, false);
        add_condition(operation, eWorldPropertyTooFarToKillEnemy, false);
        add_condition(operation, DaAi::Ids::prop_return_fire, true);
        add_condition(operation, DaAi::Ids::prop_out_of_band, false);
        add_condition(operation, DaAi::Ids::prop_should_fall_back, false);
        add_condition(operation, DaAi::Ids::prop_flank_role, false);
        add_effect(operation, eWorldPropertyPureEnemy, false);
        add_operator(DaAi::Ids::op_return_fire, operation);

        // The ordered flank by its covered route (the grenade flush, a wounded enemy and the fall back come first).
        operation = DaAi::Tactics::make_flank_action(m_object, "da flank");
        add_condition(operation, eWorldPropertyCriticallyWounded, false);
        add_condition(operation, eWorldPropertyDangerGrenade, false);
        add_condition(operation, eWorldPropertyInSmartCover, false);
        add_condition(operation, eWorldPropertyUseSuddenness, false);
        add_condition(operation, eWorldPropertyReadyToKill, true);
        add_condition(operation, eWorldPropertyPanic, false);
        add_condition(operation, eWorldPropertyEnemyWounded, false);
        add_condition(operation, eWorldPropertyEnemyCriticallyWounded, false);
        add_condition(operation, eWorldPropertyPlayerOnThePath, false);
        add_condition(operation, eWorldPropertyShouldThrowGrenade, false);
        add_condition(operation, DaAi::Ids::prop_flank_role, true);
        add_condition(operation, DaAi::Ids::prop_should_fall_back, false);
        add_effect(operation, eWorldPropertyPureEnemy, false);
        add_operator(DaAi::Ids::op_flank, operation);

        // Contact lost for the profile's search_delay_s: look out, hold and detour give way (DaContactLost = false on
        // them), and one step sets what the search sub-planner requires. A suppressor finishes its window first.
        operation = DaAi::Search::make_search_handover_action(m_object, "da search handover");
        add_condition(operation, eWorldPropertyCriticallyWounded, false);
        add_condition(operation, eWorldPropertyDangerGrenade, false);
        add_condition(operation, eWorldPropertyInSmartCover, false);
        add_condition(operation, eWorldPropertyUseSuddenness, false);
        add_condition(operation, eWorldPropertySeeEnemy, false);
        add_condition(operation, eWorldPropertyPanic, false);
        add_condition(operation, DaAi::Ids::prop_contact_lost, true);
        add_condition(operation, DaAi::Ids::prop_suppress_role, false);
        add_condition(operation, DaAi::Ids::prop_flank_role, false);
        add_condition(operation, DaAi::Ids::prop_should_fall_back, false);
        add_effect(operation, eWorldPropertyInCover, false);
        add_effect(operation, eWorldPropertyLookedOut, true);
        add_effect(operation, eWorldPropertyPositionHolded, true);
        add_effect(operation, eWorldPropertyEnemyDetoured, true);
        add_operator(DaAi::Ids::op_search_handover, operation);
    }
}

void CStalkerCombatPlanner::save(NET_Packet& packet) { inherited::save(packet); }
void CStalkerCombatPlanner::load(IReader& packet) { inherited::load(packet); }
