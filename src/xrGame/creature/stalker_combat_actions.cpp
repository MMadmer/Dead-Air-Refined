////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_combat_actions.cpp
//	Created 	: 25.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker combat action classes
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/stalker_combat_actions.h"
#include "creature/da_ai_morale.h"
#include "creature/da_ai_knowledge.h"
#include "creature/da_ai_senses.h"
#include "creature/da_ai_tactics.h"
#include "creature/da_ai_search.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "object/GameObject.h"
#include "base/stalker_decision_space.h"
#include "item/Inventory.h"
#include "creature/cover_evaluators.h"
#include "creature/cover_point.h"
#include "creature/cover_manager.h"
#include "creature/stalker_movement_restriction.h"
#include "base/movement_manager_space.h"
#include "base/detail_path_manager_space.h"
#include "creature/memory_manager.h"
#include "creature/enemy_manager.h"
#include "object/visual_memory_manager.h"
#include "creature/sight_manager.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "creature/sound_player.h"
#include "creature/stalker_planner.h"
#include "creature/agent_member_manager.h"
#include "creature/agent_location_manager.h"
#include "creature/danger_cover_location.h"
#include "base/ai/stalker/ai_stalker_space.h"
#include "creature/danger_manager.h"
#include "creature/detail_path_manager.h"
#include "item/WeaponMagazined.h"
#include "creature/action_base.h"
#include "creature/action_script_base.h"
#include "creature/agent_manager.h"
#include "base/ai_space.h"
#include "creature/CustomMonster.h"
#include "creature/danger_object.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "creature/member_order.h"
#include "base/memory_space.h"
#include "creature/movement_manager.h"
#include "creature/object_handler.h"
#include "base/property_storage.h"
#include "creature/setup_manager.h"
#include "creature/sight_action.h"
#include "creature/sight_control_action.h"
#include "base/sight_manager_space.h"
#include "creature/stalker_base_action.h"
#include "creature/stalker_movement_manager_base.h"
#include "creature/stalker_movement_params.h"
#include "creature/stalker_data.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/ObjectRef.h"

namespace
{
// configs\engine\stalker_combat.ltx, milliseconds and metres
struct FightData
{
    u32 watches_way, watches_enemy;
    float flees_to, flees_around, flees_farther_around;
    u16 flees_cost;
    float walks_from, stands_over, at_cover, covers_mate_within;
    u32 other_posture_after, looks_out_for;
    float sees_ahead, sees_all, looks_along_within;
    u32 waits_in_smart_cover;

    void Read(const Tuning::Section& in)
    {
        in(watches_way, "watches_way");
        in(watches_enemy, "watches_enemy");
        in(flees_to, "flees_to");
        in(flees_around, "flees_around", 0.f);
        in(flees_farther_around, "flees_farther_around", 0.f);
        in(flees_cost, "flees_cost");
        in(walks_from, "walks_from");
        in(stands_over, "stands_over");
        in(at_cover, "at_cover");
        in(covers_mate_within, "covers_mate_within");
        in(other_posture_after, "other_posture_after");
        in(looks_out_for, "looks_out_for");
        in(sees_ahead, "sees_ahead", EPS);
        in(sees_all, "sees_all");
        in(looks_along_within, "looks_along_within");
        in(waits_in_smart_cover, "waits_in_smart_cover");
    }
};
const Tuning::Table<FightData> g_fight{"engine_stalker_fight"};

struct OtherFloorData
{
    u32 unseen_for;
    float apart, looks_at;

    void Read(const Tuning::Section& in)
    {
        in(unseen_for, "unseen_for");
        in(apart, "apart");
        in(looks_at, "looks_at");
    }
};
const Tuning::Table<OtherFloorData> g_other_floor{"engine_stalker_other_floor"};

struct SneakData
{
    float runs_from, walks_from, fires_within;

    void Read(const Tuning::Section& in)
    {
        in(runs_from, "runs_from");
        in(walks_from, "walks_from");
        in(fires_within, "fires_within");
    }
};
const Tuning::Table<SneakData> g_sneak{"engine_stalker_sneak"};

// configs\engine\stalker_grenade.ltx, radians
struct ThrowAimData
{
    float looks_within, faces_within;

    void Read(const Tuning::Section& in)
    {
        in(looks_within, "looks_within");
        in(faces_within, "faces_within");
        looks_within = deg2rad(looks_within);
        faces_within = deg2rad(faces_within);
    }
};
const Tuning::Table<ThrowAimData> g_throw_aim{"engine_stalker_throw_aim"};
} // namespace

using namespace StalkerSpace;
using namespace StalkerDecisionSpace;

using _edge_value_type = CStalkerActionBase::edge_value_type;

//////////////////////////////////////////////////////////////////////////
// CStalkerActionGetItemToKill
//////////////////////////////////////////////////////////////////////////

CStalkerActionGetItemToKill::CStalkerActionGetItemToKill(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionGetItemToKill::initialize()
{
    inherited::initialize();

    object().sound().remove_active_sounds(u32(eStalkerSoundMaskNoHumming));

    object().sight().setup(
        CSightAction(object().m_best_found_item_to_kill ? &object().m_best_found_item_to_kill->object() : nullptr, true));

    object().movement().set_mental_state(eMentalStateDanger);
}

void CStalkerActionGetItemToKill::finalize()
{
    inherited::finalize();

    object().sight().clear();
    object().sight().setup(CSightAction(SightManager::eSightTypePathDirection, false));

    if (!object().g_Alive())
        return;

    object().sound().set_sound_mask(0);
}

void CStalkerActionGetItemToKill::execute()
{
    inherited::execute();

    if (!object().m_best_found_item_to_kill)
        return;

    object().movement().set_level_dest_vertex(
        object().m_best_found_item_to_kill->object().ai_location().level_vertex_id());
    object().movement().set_desired_position(&object().m_best_found_item_to_kill->object().Position());
    object().movement().set_desired_direction(nullptr);
    object().movement().set_path_type(MovementManager::ePathTypeLevelPath);
    object().movement().set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    object().movement().set_body_state(
        object().movement().body_state() == eBodyStateCrouch ? eBodyStateCrouch : eBodyStateStand);
    object().movement().set_movement_type(eMovementTypeWalk);
    object().set_goal(eObjectActionIdle);
}

//////////////////////////////////////////////////////////////////////////
// CStalkerActionMakeItemKilling
//////////////////////////////////////////////////////////////////////////

CStalkerActionMakeItemKilling::CStalkerActionMakeItemKilling(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionMakeItemKilling::initialize()
{
    inherited::initialize();

    object().sound().remove_active_sounds(u32(eStalkerSoundMaskNoHumming));

    object().sight().clear();
    object().sight().add_action(eSightActionTypeWatchItem,
        xr_new<CSightControlAction>(1.f, g_fight->watches_way, CSightAction(SightManager::eSightTypePathDirection)));
    object().sight().add_action(eSightActionTypeWatchEnemy,
        xr_new<CSightControlAction>(1.f, g_fight->watches_enemy,
            CSightAction(SightManager::eSightTypePosition,
                DaAi::Know::known_position(object(), *object().memory().enemy().selected()), false)));

    object().movement().set_mental_state(eMentalStateDanger);
}

void CStalkerActionMakeItemKilling::finalize()
{
    inherited::finalize();

    object().sight().clear();
    object().sight().setup(CSightAction(SightManager::eSightTypePathDirection, false));

    if (!object().g_Alive())
        return;

    object().sound().set_sound_mask(0);
}

void CStalkerActionMakeItemKilling::execute()
{
    inherited::execute();

    if (!object().m_best_found_ammo)
        return;

    object().movement().set_level_dest_vertex(object().m_best_found_ammo->object().ai_location().level_vertex_id());
    object().movement().set_desired_position(&object().m_best_found_ammo->object().Position());
    object().movement().set_desired_direction(nullptr);
    object().movement().set_path_type(MovementManager::ePathTypeLevelPath);
    object().movement().set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    object().movement().set_body_state(eBodyStateStand);
    object().movement().set_movement_type(eMovementTypeWalk);
    object().sight().action(eSightActionTypeWatchEnemy).set_vector3d(
        DaAi::Know::known_position(object(), *object().memory().enemy().selected()));
    object().set_goal(eObjectActionIdle);
}

// [ai:morale] begin retreat_from_enemy
//////////////////////////////////////////////////////////////////////////
// CStalkerActionRetreatFromEnemy
//////////////////////////////////////////////////////////////////////////

CStalkerActionRetreatFromEnemy::CStalkerActionRetreatFromEnemy(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionRetreatFromEnemy::initialize()
{
    inherited::initialize();
    DaAi::Morale::retreat_begin(object());
}

void CStalkerActionRetreatFromEnemy::finalize()
{
    inherited::finalize();

    if (!object().g_Alive())
        return;

    DaAi::Morale::retreat_end(object());
    object().sound().set_sound_mask(0);
}

void CStalkerActionRetreatFromEnemy::execute()
{
    inherited::execute();

    if (!object().memory().enemy().selected())
        return;

    // A broken NPC leaves by its profile's style; the stock retreat runs otherwise.
    if (const DaAi::Morale::RetreatStep step = DaAi::Morale::retreat_execute(*this); step.handled)
    {
        if (step.fire)
            fire();
        else if (step.aim)
            aim_ready();
        else
            object().CObjectHandler::set_goal(eObjectActionIdle);
        if (step.panic_sound)
            play_panic_sound(0, 0, g_stalker_pauses->after_panic.most, g_stalker_pauses->after_panic.least);
        return;
    }

    object().movement().set_movement_type(eMovementTypeRun);
    object().movement().set_path_type(MovementManager::ePathTypeLevelPath);
    object().movement().set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    object().movement().set_mental_state(eMentalStatePanic);
    object().movement().set_body_state(eBodyStateStand);

    CCoverPoint const* point = nullptr;
    CMemoryInfo mem_object = object().memory().memory(object().memory().enemy().selected());
    if (mem_object.m_object)
    {
        object().m_ce_far->setup(mem_object.m_object_params.m_position, 0.f, g_fight->flees_to);
        point = ai().cover_manager().best_cover(
            object().Position(), g_fight->flees_around, *object().m_ce_far, CStalkerMovementRestrictor(m_object, true));
        if (!point)
        {
            object().m_ce_far->setup(mem_object.m_object_params.m_position, 0.f, g_fight->flees_to);
            point = ai().cover_manager().best_cover(
                object().Position(), g_fight->flees_farther_around, *object().m_ce_far,
                CStalkerMovementRestrictor(m_object, true));
        }
    }

    if (point)
    {
        object().movement().set_level_dest_vertex(point->level_vertex_id());
        object().movement().set_desired_position(&point->position());
        object().CObjectHandler::set_goal(eObjectActionIdle);
        object().sight().setup(CSightAction(SightManager::eSightTypePathDirection, false));
    }
    else
    {
        if (object().memory().visual().visible_now(object().memory().enemy().selected()))
        {
            object().movement().set_mental_state(eMentalStateDanger);
            object().sight().setup(CSightAction(object().memory().enemy().selected(), true, true));
            fire();
        }
        else
        {
            object().CObjectHandler::set_goal(eObjectActionIdle);
            object().sight().setup(CSightAction(SightManager::eSightTypeCover, true));
        }
    }

    play_panic_sound(0, 0, g_stalker_pauses->after_panic.most, g_stalker_pauses->after_panic.least);
}

_edge_value_type CStalkerActionRetreatFromEnemy::weight(
    const CSConditionState& condition0, const CSConditionState& condition1) const
{
    return (_edge_value_type(g_fight->flees_cost));
}
// [ai:morale] end retreat_from_enemy

//////////////////////////////////////////////////////////////////////////
// CStalkerActionGetReadyToKill
//////////////////////////////////////////////////////////////////////////

CStalkerActionGetReadyToKill::CStalkerActionGetReadyToKill(
    bool affect_properties, CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
    m_affect_properties = affect_properties;
}

void CStalkerActionGetReadyToKill::initialize()
{
    inherited::initialize();

    m_body_state = object().movement().body_state();

    object().movement().set_desired_direction(nullptr);
    object().movement().set_path_type(MovementManager::ePathTypeLevelPath);
    object().movement().set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    object().movement().set_nearest_accessible_position();
    object().movement().set_mental_state(eMentalStateDanger);
    object().movement().set_body_state(m_body_state);
    if (m_affect_properties)
    {
        m_storage->set_property(eWorldPropertyInCover, false);
        m_storage->set_property(eWorldPropertyLookedOut, false);
        m_storage->set_property(eWorldPropertyPositionHolded, false);
        m_storage->set_property(eWorldPropertyEnemyDetoured, false);

        m_enable_enemy_change = object().memory().enemy().enable_enemy_change();
        object().memory().enemy().enable_enemy_change(false);
    }
}

void CStalkerActionGetReadyToKill::finalize()
{
    inherited::finalize();

    if (m_affect_properties)
        object().memory().enemy().enable_enemy_change(m_enable_enemy_change);
}

void CStalkerActionGetReadyToKill::execute()
{
    inherited::execute();

    if (!object().m_best_item_to_kill)
        return;

    if (!object().memory().enemy().selected())
        return;

    // Caught in the open at close range and seen: a trained NPC readies its weapon where it stands to shoot back
    // (DaReturnFire) instead of turning its back to run for cover.
    if (m_affect_properties && DaAi::Tactics::return_fire(object()))
    {
        object().movement().set_movement_type(eMovementTypeStand);
        object().movement().set_nearest_accessible_position();
        object().sight().setup(CSightAction(object().memory().enemy().selected(), true, true));
        object().brain().affect_cover(false);
        aim_ready();
        return;
    }

    if (object().movement().detail().distance_to_target() < g_fight->walks_from)
    {
        object().movement().set_movement_type(eMovementTypeWalk);
        object().sight().setup(CSightAction(SightManager::eSightTypeCurrentDirection));
    }
    else
    {
        object().movement().set_movement_type(eMovementTypeRun);
        object().sight().setup(CSightAction(SightManager::eSightTypePathDirection));
    }

    if (object().movement().detail().distance_to_target() > g_fight->stands_over)
        object().movement().set_body_state(eBodyStateStand);
    CMemoryInfo const mem_object = object().memory().memory(object().memory().enemy().selected());
    if (mem_object.m_object)
    {
        Fvector const position = mem_object.m_object_params.m_position;
        CCoverPoint const* const point = object().best_cover(position);
        if (point)
        {
            setup_cover(*point);
            if (object().movement().path_completed() ||
                object().Position().distance_to(point->position()) < g_fight->at_cover)
            {
                object().brain().affect_cover(true);
            }
            else
            {
                object().brain().affect_cover(false);
            }
        }
        else
        {
            object().brain().affect_cover(true);
            object().movement().set_movement_type(eMovementTypeStand);
            object().movement().set_nearest_accessible_position();
        }
    }

    if (m_affect_properties)
        aim_ready();
    else
        aim_ready_force_full();

    if (object().movement().path_completed())
        object().best_cover_can_try_advance();
}

//////////////////////////////////////////////////////////////////////////
// CStalkerActionKillEnemy
//////////////////////////////////////////////////////////////////////////

CStalkerActionKillEnemy::CStalkerActionKillEnemy(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionKillEnemy::initialize()
{
    inherited::initialize();
    object().movement().set_desired_direction(nullptr);
    object().movement().set_path_type(MovementManager::ePathTypeLevelPath);
    object().movement().set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    object().movement().set_nearest_accessible_position();
    object().movement().set_mental_state(eMentalStateDanger);
    //	object().movement().set_body_state			(m_storage->property(eWorldPropertyUseCrouchToLookOut) ?
    // eBodyStateCrouch : eBodyStateStand);
    object().movement().set_movement_type(eMovementTypeStand);
    m_storage->set_property(eWorldPropertyLookedOut, false);
    m_storage->set_property(eWorldPropertyPositionHolded, false);
    m_storage->set_property(eWorldPropertyEnemyDetoured, false);
    play_attack_sound(0, 0, g_stalker_pauses->after_attack.most, g_stalker_pauses->after_attack.least);
    object().brain().affect_cover(true);
}

void CStalkerActionKillEnemy::finalize() { inherited::finalize(); }
void CStalkerActionKillEnemy::execute()
{
    inherited::execute();

    //Alundaio: Prevent Stalkers from shooting at walls for prolonged periods due to kill if not visible
    const CEntityAlive* enemy = object().memory().enemy().selected();
    if (enemy && enemy->g_Alive())
    {
        CMemoryInfo mem_object = object().memory().memory(enemy);
        if (mem_object.m_object)
            object().best_cover(mem_object.m_object_params.m_position);

        if (object().memory().visual().visible_now(enemy))
        {
            object().sight().setup(CSightAction(enemy, true, true));
            fire();
        }
        else
        {
            aim_ready();
            if (mem_object.m_object)
                object().sight().setup(CSightAction(SightManager::eSightTypePosition, mem_object.m_object_params.m_position, true));
        }
    }
    else
        object().sight().setup(CSightAction(SightManager::eSightTypePathDirection, true, true));
    //-Alundaio
}

//////////////////////////////////////////////////////////////////////////
// CStalkerActionTakeCover
//////////////////////////////////////////////////////////////////////////

CStalkerActionTakeCover::CStalkerActionTakeCover(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionTakeCover::initialize()
{
    inherited::initialize();

    m_body_state = object().movement().body_state();
    //	m_movement_type								= Random.randI(2) ? eMovementTypeRun : eMovementTypeWalk;
    // Nobody strolls to cover while standing in the open under the enemy's eyes.
    m_movement_type = DaAi::Tactics::take_cover_run(object()) ? eMovementTypeRun : eMovementTypeWalk;

    object().movement().set_desired_direction(nullptr);
    object().movement().set_path_type(MovementManager::ePathTypeLevelPath);
    object().movement().set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    object().movement().set_mental_state(eMentalStateDanger);
    object().movement().set_body_state(m_body_state);
    object().movement().set_movement_type(m_movement_type);
    m_storage->set_property(eWorldPropertyLookedOut, false);
    m_storage->set_property(eWorldPropertyPositionHolded, false);
    m_storage->set_property(eWorldPropertyEnemyDetoured, false);

    if (object().memory().enemy().selected() && object().memory().enemy().selected()->human_being())
    {
        if (object().agent_manager().member().can_cry_noninfo_phrase())
            if (DaAi::Know::known_distance(object(), *object().memory().enemy().selected()) <
                g_fight->covers_mate_within)
                if (object().memory().visual().visible_now(object().memory().enemy().selected()) &&
                    object().agent_manager().member().group_behaviour())
                    object().sound().play(eStalkerSoundBackup, 0, 0, g_stalker_pauses->after_backup.most,
                        g_stalker_pauses->after_backup.least);
    }
}

void CStalkerActionTakeCover::finalize() { inherited::finalize(); }
void CStalkerActionTakeCover::execute()
{
    inherited::execute();

    //Alundaio: verify enemy
    const CEntityAlive* enemy = object().memory().enemy().selected();
    if (!enemy)
        return;

    CMemoryInfo mem_object = object().memory().memory(enemy);
    if (!mem_object.m_object)
        return;

    if (object().movement().detail().distance_to_target() > g_fight->stands_over)
        object().movement().set_body_state(eBodyStateStand);
    else
        object().movement().set_movement_type(m_movement_type);

    Fvector position = mem_object.m_object_params.m_position;
    const CCoverPoint* point = object().best_cover(position);
    if (point)
    {
        setup_cover(*point);

        if (object().movement().path_completed() &&
            object().Position().distance_to(point->position()) < g_fight->at_cover)
            object().brain().affect_cover(true);
        else
            object().brain().affect_cover(false);
    }
    else
    {
        object().movement().set_nearest_accessible_position();
        object().brain().affect_cover(true);
    }

    if (object().movement().path_completed()) // && (object().memory().enemy().selected()->Position().distance_to_sqr(object().Position()) >= 10.f))
    {
        object().best_cover_can_try_advance();
        m_storage->set_property(eWorldPropertyInCover, true);
    }

    if (object().memory().visual().visible_now(enemy))
    {
        object().sight().setup(CSightAction(enemy, true, true));
        fire();
    }
    else
    {
        aim_ready();
        //Alundaio: Prevent stalkers from staring at floor or ceiling for this action
        u32 const level_time = object().memory().visual().visible_object_time_last_seen(mem_object.m_object);
        if (Device.dwTimeGlobal >= level_time + g_other_floor->unseen_for && _abs(
            object().Position().y - mem_object.m_object_params.m_position.y) > g_other_floor->apart)
        {
            Fvector3 Vpos = {
                mem_object.m_object_params.m_position.x, object().Position().y + g_other_floor->looks_at,
                mem_object.m_object_params.m_position.z
            };
            object().sight().setup(CSightAction(SightManager::eSightTypePosition, Vpos, true));
        }
        else
            object().sight().setup(CSightAction(SightManager::eSightTypePosition, mem_object.m_object_params.m_position,
                                                true));
    }
    //-Alundaio
}

//////////////////////////////////////////////////////////////////////////
// CStalkerActionLookOut
//////////////////////////////////////////////////////////////////////////

CStalkerActionLookOut::CStalkerActionLookOut(CAI_Stalker* object, LPCSTR action_name) : inherited(object, action_name)
{
    m_last_change_time = 0;
}

void CStalkerActionLookOut::initialize()
{
    inherited::initialize();

    // Peek discipline: a trained NPC does not show himself twice in the same stance.
    if (bool crouch{}; DaAi::Tactics::peek_stance(object(), crouch))
        m_storage->set_property(eWorldPropertyUseCrouchToLookOut, crouch);
    else if (Device.dwTimeGlobal >= m_last_change_time + g_fight->other_posture_after)
    {
        m_storage->set_property(eWorldPropertyUseCrouchToLookOut, !!Random.randI(2));
        m_last_change_time = Device.dwTimeGlobal;
    }

    object().movement().set_desired_direction(nullptr);
    object().movement().set_path_type(MovementManager::ePathTypeLevelPath);
    object().movement().set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    object().movement().set_mental_state(eMentalStateDanger);

    object().movement().set_body_state(
        m_storage->property(eWorldPropertyUseCrouchToLookOut) ? eBodyStateCrouch : eBodyStateStand);
    object().movement().set_movement_type(eMovementTypeWalk);
    object().movement().set_nearest_accessible_position();

    if (object().ready_to_detour())
        aim_ready();
    else
    {
        aim_ready_force_full();
        object().movement().set_movement_type(eMovementTypeStand);
    }

    set_inertia_time(g_fight->looks_out_for);
    object().brain().affect_cover(true);
}

float current_cover(CAI_Stalker* object)
{
    Fvector position, direction;
    position = object->eye_matrix.c;
    direction = object->eye_matrix.k;

    // Unculled: a wall seen from behind still blocks the look-out.
    collide::rq_result ray_query_result;
    BOOL result = DaAi::Sense::ray_pick(
        position, direction, g_fight->sees_ahead, collide::rqtStatic, ray_query_result, nullptr);

    if (!result)
        return (g_fight->sees_all);

    return (ray_query_result.range);
}

void CStalkerActionLookOut::finalize() { inherited::finalize(); }
void CStalkerActionLookOut::execute()
{
    inherited::execute();

    const CEntityAlive* enemy = object().memory().enemy().selected();
    if (!enemy)
        return;

    CMemoryInfo mem_object = object().memory().memory(enemy);
    if (!mem_object.m_object)
        return;

    //Alundaio: Prevent stalkers from staring at floor or ceiling for this action
    u32 const level_time = object().memory().visual().visible_object_time_last_seen(mem_object.m_object);
    if (Device.dwTimeGlobal >= level_time + g_other_floor->unseen_for && _abs(
        object().Position().y - mem_object.m_object_params.m_position.y) > g_other_floor->apart)
    {
        Fvector3 Vpos = {
            mem_object.m_object_params.m_position.x, object().Position().y + g_other_floor->looks_at,
            mem_object.m_object_params.m_position.z
        };
        object().sight().setup(CSightAction(SightManager::eSightTypePosition, Vpos, true));
    }
    else
        object().sight().setup(CSightAction(SightManager::eSightTypePosition,
                                            mem_object.m_object_params.m_position, true));

    object().best_cover(mem_object.m_object_params.m_position);
    //-Alundaio

    if (current_cover(m_object) >= g_stalker_combat->looks_out_from)
    {
        object().movement().set_nearest_accessible_position();
        m_storage->set_property(eWorldPropertyLookedOut, true);
        DaAi::Tactics::on_peek(object());
        return;
    }

    // Peek discipline: a trained NPC does not look out twice from the same spot.
    Fvector avoid_position{};
    float avoid_radius = 0.f;
    if (DaAi::Tactics::peek_avoid(object(), avoid_position, avoid_radius))
        object().m_ce_close->avoid(avoid_position, avoid_radius);

    Fvector position = mem_object.m_object_params.m_position;
    object().m_ce_close->setup(position, 0.f, g_stalker_cover->enemy_farthest, g_stalker_cover->enemy_nearest);
    const CCoverPoint* point = ai().cover_manager().best_cover(
        object().Position(), g_stalker_cover->around, *object().m_ce_close); //,CStalkerMovementRestrictor(m_object,true,false));
    if (!point || (point->position().similar(object().Position()) && object().movement().path_completed()))
    {
        object().m_ce_close->setup(position, 0.f, g_stalker_cover->enemy_farthest, g_stalker_cover->enemy_nearest);
        point = ai().cover_manager().best_cover(
            object().Position(), g_stalker_cover->farther_around, *object().m_ce_close); //,CStalkerMovementRestrictor(m_object,true,false));
    }
    object().m_ce_close->avoid(avoid_position, 0.f);

    if (point)
    {
        object().movement().set_level_dest_vertex(point->level_vertex_id());
        object().movement().set_desired_position(&point->position());
    }
    else
        object().movement().set_nearest_accessible_position();

}

//////////////////////////////////////////////////////////////////////////
// CStalkerActionHoldPosition
//////////////////////////////////////////////////////////////////////////

CStalkerActionHoldPosition::CStalkerActionHoldPosition(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionHoldPosition::initialize()
{
    inherited::initialize();
    object().movement().set_desired_direction(nullptr);
    object().movement().set_path_type(MovementManager::ePathTypeLevelPath);
    object().movement().set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    object().movement().set_nearest_accessible_position();
    object().movement().set_mental_state(eMentalStateDanger);
    object().movement().set_body_state(
        m_storage->property(eWorldPropertyUseCrouchToLookOut) ? eBodyStateCrouch : eBodyStateStand);
    object().movement().set_movement_type(eMovementTypeStand);

    aim_ready();

    set_inertia_time(DaAi::Tactics::hold_time_ms(
        object(), Random.randI(g_stalker_combat->holds.x, g_stalker_combat->holds.y)));
    object().brain().affect_cover(true);
}

void CStalkerActionHoldPosition::finalize() { inherited::finalize(); }
void CStalkerActionHoldPosition::execute()
{
    inherited::execute();

    //Alundaio: Cleaned up
    const CEntityAlive* enemy = object().memory().enemy().selected();
    if (!enemy)
        return;

    CMemoryInfo mem_object = object().memory().memory(enemy);
    if (!mem_object.m_object)
        return;

    object().best_cover(mem_object.m_object_params.m_position);

    if (current_cover(m_object) < g_stalker_combat->looks_out_from)
        m_storage->set_property(eWorldPropertyLookedOut, false);

    //Alundaio: Prevent stalkers from staring at floor or ceiling for this action
    u32 const level_time = object().memory().visual().visible_object_time_last_seen(mem_object.m_object);
    if (Device.dwTimeGlobal >= level_time + g_other_floor->unseen_for && _abs(
        object().Position().y - mem_object.m_object_params.m_position.y) > g_other_floor->apart)
    {
        Fvector3 Vpos = {
            mem_object.m_object_params.m_position.x, object().Position().y + g_other_floor->looks_at,
            mem_object.m_object_params.m_position.z
        };
        object().sight().setup(CSightAction(SightManager::eSightTypePosition, Vpos, true));
    }
    else
        object().sight().setup(CSightAction(SightManager::eSightTypePosition, mem_object.m_object_params.m_position,
                                            true));
    //-Alundaio

    // A heard reload of the enemy cuts the hold short.
    if (completed() || DaAi::Tactics::reload_push(object()))
    {
        if (object().agent_manager().member().can_detour(object()) ||
            !object().agent_manager().member().cover_detouring(object()) ||
            !fire_make_sense()
        )
        {
            m_storage->set_property(eWorldPropertyPositionHolded, true);
            m_storage->set_property(eWorldPropertyInCover, false);
        }
    }

    if (object().agent_manager().member().cover_detouring(object()) && fire_make_sense())
    {
        //		object().sound().play		(eStalkerSoundDetour,3000,3000,10000,10000);
        // The mate who needs cover asks for it; a holder covering him keeps quiet.
        if (!DaAi::Tactics::quiet_cover_fire(object()))
        {
            const auto& before = g_stalker_pauses->before_need_backup;
            const auto& after = g_stalker_pauses->after_need_backup;
            object().sound().play(eStalkerSoundNeedBackup, before.most, before.least, after.most, after.least);
        }
        // Suppression aims at the own last-seen point, never at a refreshed belief (F5).
        if (Fvector point; !DaAi::Know::sees_now(object(), enemy) && DaAi::Tactics::suppress_point(object(), point))
            object().sight().setup(CSightAction(SightManager::eSightTypePosition, point, true));
        fire();
    }
    else
        aim_ready();
    //-Alundaio
}

//////////////////////////////////////////////////////////////////////////
// CStalkerActionDetourEnemy
//////////////////////////////////////////////////////////////////////////

CStalkerActionDetourEnemy::CStalkerActionDetourEnemy(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionDetourEnemy::initialize()
{
    inherited::initialize();
    object().agent_manager().member().member(&object()).detour(true);
    object().movement().set_desired_direction(nullptr);
    object().movement().set_path_type(MovementManager::ePathTypeLevelPath);
    object().movement().set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    object().movement().set_mental_state(eMentalStateDanger);
    object().movement().set_body_state(eBodyStateStand);
    object().movement().set_movement_type(
        DaAi::Tactics::may_run(object(), true) ? eMovementTypeRun : eMovementTypeWalk);

    aim_ready();

    if (/**(Random.randF(1.f) < .8f) && **/ object().agent_manager().member().member(m_object).cover())
        object().agent_manager().location().add(
            xr_new<CDangerCoverLocation>(object().agent_manager().member().member(m_object).cover(), Device.dwTimeGlobal,
                g_stalker_danger->left_cover_for, g_stalker_danger->left_cover_around,
                object().agent_manager().member().mask(&object())));

    object().agent_manager().member().member(m_object).cover(nullptr);

//#ifndef SILENT_COMBAT
    // An ordered flanker announces its side through comms; otherwise the stock line.
    const bool announced = DaAi::Tactics::on_detour_begin(object());
    //Alundaio: Added sanity to make sure enemy exists
    if (const CEntityAlive* detour_enemy = object().memory().enemy().selected(); !announced && detour_enemy &&
        detour_enemy->human_being() && object().agent_manager().member().group_behaviour())
        object().sound().play(eStalkerSoundDetour);
//#endif
}

void CStalkerActionDetourEnemy::finalize()
{
    inherited::finalize();

    if (object().g_Alive())
    {
        object().agent_manager().member().member(&object()).detour(false);
        DaAi::Tactics::on_detour_end(object());
    }
}

void CStalkerActionDetourEnemy::execute()
{
    inherited::execute();

    const CEntityAlive* enemy = object().memory().enemy().selected();
    if (!enemy)
        return;

    CMemoryInfo mem_object = object().memory().memory(enemy);

    if (!mem_object.m_object)
        return;

    if (object().movement().path_completed())
    {
        Fvector position = mem_object.m_object_params.m_position;

        // An ordered flanker goes around the ordered side to the end of its covered route (kept until reached);
        // without a covered route it stays where it is.
        const CCoverPoint* point = nullptr;
        if (!DaAi::Tactics::flank_cover(object(), position, point))
        {
            object().m_ce_angle->setup(position, g_stalker_cover->enemy_nearest, object().ffGetRange(),
                mem_object.m_object_params.m_level_vertex_id);
            point = ai().cover_manager().best_cover(object().Position(), g_stalker_cover->around, *object().m_ce_angle,
                CStalkerMovementRestrictor(m_object, true));
            if (!point)
            {
                object().m_ce_angle->setup(position, g_stalker_cover->enemy_nearest, object().ffGetRange(),
                    mem_object.m_object_params.m_level_vertex_id);
                point = ai().cover_manager().best_cover(object().Position(), g_stalker_cover->farther_around,
                    *object().m_ce_angle, CStalkerMovementRestrictor(m_object, true));
            }
        }

        if (point)
        {
            object().movement().set_level_dest_vertex(point->level_vertex_id());
            object().movement().set_desired_position(&point->position());
        }
        else
            object().movement().set_nearest_accessible_position();

        if (object().movement().path_completed())
            m_storage->set_property(eWorldPropertyEnemyDetoured, true);
    }

    //Alundaio: Prevent stalkers from staring at floor or ceiling for this action
    u32 const level_time = object().memory().visual().visible_object_time_last_seen(mem_object.m_object);
    if (Device.dwTimeGlobal >= level_time + g_other_floor->unseen_for && _abs(
        object().Position().y - mem_object.m_object_params.m_position.y) > g_other_floor->apart)
    {
        Fvector3 Vpos = {
            mem_object.m_object_params.m_position.x, object().Position().y + g_other_floor->looks_at,
            mem_object.m_object_params.m_position.z
        };
        object().sight().setup(CSightAction(SightManager::eSightTypePosition, Vpos, true));
    }
    else
        object().sight().setup(CSightAction(SightManager::eSightTypePosition,
                                            mem_object.m_object_params.m_position, true));
    //-Alundaio
}

//////////////////////////////////////////////////////////////////////////
// CStalkerActionPostCombatWait
//////////////////////////////////////////////////////////////////////////

CStalkerActionPostCombatWait::CStalkerActionPostCombatWait(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionPostCombatWait::initialize()
{
    inherited::initialize();

    if (object().movement().current_params().cover())
        return;

    object().movement().set_movement_type(eMovementTypeRun); //Alundaio: Changed from walk to run. (eMovementTypeStand)
    EObjectAction action = eObjectActionAimReady1;
    if (m_storage->property(eWorldPropertyKilledWounded))
        action = eObjectActionIdle;

    if (object().inventory().ActiveItem() && object().best_weapon() &&
        (object().inventory().ActiveItem()->object().ID() == object().best_weapon()->object().ID()))
        object().set_goal(action, object().best_weapon());
    else
    {
        if (object().inventory().ItemFromSlot(INV_SLOT_2))
        {
            CWeaponMagazined* temp = smart_cast<CWeaponMagazined*>(object().inventory().ItemFromSlot(INV_SLOT_2));
            if (object().inventory().ActiveItem() && temp &&
                (object().inventory().ActiveItem()->object().ID() == temp->ID()))
                object().set_goal(action, object().inventory().ItemFromSlot(INV_SLOT_2));
        }
    }

    if (m_storage->property(eWorldPropertyKilledWounded))
        return;

    if (object().memory().enemy().last_enemy() &&
        object().memory().visual().visible_now(object().memory().enemy().last_enemy()))
        object().sight().setup(CSightAction(object().memory().enemy().last_enemy(), true, true));
}

void CStalkerActionPostCombatWait::execute() { inherited::execute(); }
void CStalkerActionPostCombatWait::finalize() { inherited::finalize(); }
//////////////////////////////////////////////////////////////////////////
// CStalkerActionHideFromGrenade
//////////////////////////////////////////////////////////////////////////

CStalkerActionHideFromGrenade::CStalkerActionHideFromGrenade(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionHideFromGrenade::initialize()
{
    inherited::initialize();

    m_storage->set_property(eWorldPropertyUseSuddenness, false);

    object().movement().set_desired_direction(nullptr);
    object().movement().set_path_type(MovementManager::ePathTypeLevelPath);
    object().movement().set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    object().movement().set_mental_state(eMentalStateDanger);
    object().movement().set_body_state(eBodyStateStand);
    object().movement().set_movement_type(eMovementTypeRun);
    object().m_ce_best->invalidate();

    m_storage->set_property(eWorldPropertyInCover, false);
    m_storage->set_property(eWorldPropertyLookedOut, false);
    m_storage->set_property(eWorldPropertyPositionHolded, false);
    m_storage->set_property(eWorldPropertyEnemyDetoured, false);
}

void CStalkerActionHideFromGrenade::execute()
{
    inherited::execute();

    if (!object().memory().danger().selected())
        return;

    Fvector position = object().memory().danger().selected()->position();
    const CCoverPoint* point = object().best_cover(position);
    if (point)
    {
        setup_cover(*point);
        object().movement().set_movement_type(eMovementTypeRun);
    }
    else
    {
        object().movement().set_movement_type(eMovementTypeStand);
        object().movement().set_body_state(eBodyStateCrouch);
    }

    if (!object().memory().enemy().selected())
        object().sight().setup(CSightAction(SightManager::eSightTypePathDirection, true, true));
    else
    {
        CMemoryInfo mem_object = object().memory().memory(object().memory().enemy().selected());

        if (!mem_object.m_object)
        {
            object().sight().setup(CSightAction(SightManager::eSightTypePathDirection, true, true));
            aim_ready();
        }
        else
        {
            if (!m_object->memory().visual().visible_now(object().memory().enemy().selected()))
            {
                if (position.distance_to_sqr(object().Position()) < _sqr(g_fight->looks_along_within))
                    object().sight().setup(CSightAction(SightManager::eSightTypePathDirection, true, true));
                else
                    object().sight().setup(
                        CSightAction(SightManager::eSightTypePosition, mem_object.m_object_params.m_position, true));

                aim_ready();
            }
            else
            {
                object().sight().setup(CSightAction(object().memory().enemy().selected(), true, true));
                fire();
            }
        }
    }

    if (object().movement().path_completed())
        object().movement().set_body_state(eBodyStateCrouch);
}

void CStalkerActionHideFromGrenade::finalize() { inherited::finalize(); }
//////////////////////////////////////////////////////////////////////////
// CStalkerActionSuddenAttack
//////////////////////////////////////////////////////////////////////////

CStalkerActionSuddenAttack::CStalkerActionSuddenAttack(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionSuddenAttack::initialize()
{
    inherited::initialize();

    object().movement().set_desired_direction(nullptr);
    object().movement().set_path_type(MovementManager::ePathTypeLevelPath);
    object().movement().set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    object().movement().set_mental_state(eMentalStateDanger);

    if (!object().memory().enemy().selected())
        return;

    aim_ready();
}

void CStalkerActionSuddenAttack::finalize() { inherited::finalize(); }
void CStalkerActionSuddenAttack::execute()
{
    inherited::execute();

    const CEntityAlive* enemy = object().memory().enemy().selected();
    if (!enemy)
    {
        m_storage->set_property(eWorldPropertyUseSuddenness, false);
        return;
    }

    if (smart_cast<const CCustomMonster*>(enemy))
    {
        m_storage->set_property(eWorldPropertyUseSuddenness, false);
        return;
    }

    CMemoryInfo mem_object = object().memory().memory(enemy);

    if (!mem_object.m_object)
    {
        m_storage->set_property(eWorldPropertyUseSuddenness, false);
        return;
    }

    // The ambush lost its target (search_delay_s without news): the search handover needs the sneak over, else a
    // sneaker stands at the last known position until the enemy is forgotten.
    if (DaAi::Search::contact_lost(object()))
    {
        m_storage->set_property(eWorldPropertyUseSuddenness, false);
        return;
    }

    const bool visible_now = object().memory().visual().visible_now(enemy);
    if (visible_now)
        object().sight().setup(CSightAction(enemy, true));
    else
    {
        //Alundaio: Prevent stalkers from staring at floor or ceiling for this action
        u32 const level_time = object().memory().visual().visible_object_time_last_seen(mem_object.m_object);
        if (Device.dwTimeGlobal >= level_time + g_other_floor->unseen_for &&
            _abs(object().Position().y - mem_object.m_object_params.m_position.y) > g_other_floor->apart)
        {
            const Fvector3 Vpos =
            {
                mem_object.m_object_params.m_position.x,
                object().Position().y + g_other_floor->looks_at,
                mem_object.m_object_params.m_position.z
            };
            object().sight().setup(CSightAction(SightManager::eSightTypePosition, Vpos, true));
        }
        else
            object().sight().setup(CSightAction(SightManager::eSightTypePosition,
                                                mem_object.m_object_params.m_position, true));
        //-Alundaio
    }

    // Fire on order: an undetected ambusher waits crouched and watching until the order; once it is given the squad
    // fights openly instead of sneaking up one by one.
    if (const DaAi::Tactics::Order order = DaAi::Tactics::order(object()); order != DaAi::Tactics::Order::none)
    {
        if (order == DaAi::Tactics::Order::released)
        {
            m_storage->set_property(eWorldPropertyUseSuddenness, false);
            // The order is the moment to open up: a man who has his target in sight does not wait for the next plan.
            if (visible_now)
                fire();
            return;
        }
        object().movement().set_movement_type(eMovementTypeStand);
        object().movement().set_mental_state(eMentalStateDanger);
        object().movement().set_body_state(eBodyStateCrouch);
        aim_ready();
        return;
    }

    if (object().movement().accessible(mem_object.m_object_params.m_level_vertex_id))
        object().movement().set_level_dest_vertex(mem_object.m_object_params.m_level_vertex_id);
    else
    {
        object().movement().set_nearest_accessible_position(
            ai().level_graph().vertex_position(mem_object.m_object_params.m_level_vertex_id),
            mem_object.m_object_params.m_level_vertex_id);
    }

    const float distance = object().Position().distance_to(mem_object.m_object_params.m_position);
    if (distance >= g_sneak->runs_from)
    {
        object().movement().set_body_state(eBodyStateStand);
        object().movement().set_movement_type(
            DaAi::Tactics::may_run(object()) ? eMovementTypeRun : eMovementTypeWalk);
    }
    else
    {
        if (distance >= g_sneak->walks_from)
        {
            object().movement().set_body_state(eBodyStateStand);
            object().movement().set_movement_type(eMovementTypeWalk);
        }
        else
        {
            object().movement().set_body_state(eBodyStateCrouch);
            if ((distance >= g_sneak->fires_within) || !visible_now)
                object().movement().set_movement_type(eMovementTypeRun);
            else
            {
                object().movement().set_movement_type(eMovementTypeStand);

                fire();
            }
        }
    }

    // W4: the NPC's own estimate of whether the enemy sees it, not the enemy's vision.
    if (enemy->g_Alive() && !DaAi::Know::enemy_sees_me(object(), *enemy))
        return;

    m_storage->set_property(eWorldPropertyUseSuddenness, false);
}

//////////////////////////////////////////////////////////////////////////
// CStalkerActionKillEnemyIfPlayerOnThePath
//////////////////////////////////////////////////////////////////////////

CStalkerActionKillEnemyIfPlayerOnThePath::CStalkerActionKillEnemyIfPlayerOnThePath(
    CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionKillEnemyIfPlayerOnThePath::initialize()
{
    inherited::initialize();

    object().movement().set_mental_state(eMentalStateDanger);
    object().movement().set_movement_type(eMovementTypeStand);
    object().movement().force_update(true);

    m_storage->set_property(eWorldPropertyInCover, false);
    m_storage->set_property(eWorldPropertyLookedOut, false);
    m_storage->set_property(eWorldPropertyPositionHolded, false);
    m_storage->set_property(eWorldPropertyEnemyDetoured, false);

    play_attack_sound(0, 0, g_stalker_pauses->after_attack.most, g_stalker_pauses->after_attack.least);

    object().brain().affect_cover(true);
}

void CStalkerActionKillEnemyIfPlayerOnThePath::finalize()
{
    inherited::finalize();

    object().movement().force_update(false);
}

void CStalkerActionKillEnemyIfPlayerOnThePath::execute()
{
    inherited::execute();

    //Alundaio: Sanity
    if (!object().memory().enemy().selected())
        return;
    //Alundaio: END

    object().sight().setup(CSightAction(object().memory().enemy().selected(), true, true));

    fire();

    CMemoryInfo mem_object = object().memory().memory(object().memory().enemy().selected());
    if (!mem_object.m_object)
        return;

    Fvector position = mem_object.m_object_params.m_position;
    const CCoverPoint* point = object().best_cover(position);
    if (!point)
        return;

    setup_cover(*point);
}

//////////////////////////////////////////////////////////////////////////
// CStalkerActionCriticalHit
//////////////////////////////////////////////////////////////////////////

CStalkerActionCriticalHit::CStalkerActionCriticalHit(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionCriticalHit::initialize()
{
    inherited::initialize();

    object().brain().affect_cover(false);
    object().movement().set_movement_type(eMovementTypeStand);

    if (object().inventory().ActiveItem() && object().best_weapon() && (object().inventory().ActiveItem()->object().ID() == object().best_weapon()->object().ID()))
    {
        if (object().memory().enemy().selected())
        {
            u32 min_queue_size, max_queue_size, min_queue_interval, max_queue_interval;
            float distance = DaAi::Know::known_distance(object(), *object().memory().enemy().selected());
            select_queue_params(distance, min_queue_size, max_queue_size, min_queue_interval, max_queue_interval);
            object().set_goal(eObjectActionIdle, object().best_weapon(), min_queue_size, max_queue_size,
                              min_queue_interval, max_queue_interval);
        }
        else
        {
            object().set_goal(eObjectActionIdle, object().best_weapon());
        }
    }

    object().sight().setup(CSightAction(SightManager::eSightTypeCurrentDirection, true, true));
    object().sound().play(eStalkerSoundInjuring);
}

void CStalkerActionCriticalHit::finalize()
{
    inherited::finalize();
    m_storage->set_property(eWorldPropertyCriticallyWounded, false);
}

void CStalkerActionCriticalHit::execute() { inherited::execute(); }
//////////////////////////////////////////////////////////////////////////
// CStalkerCombatActionThrowGrenade
//////////////////////////////////////////////////////////////////////////

CStalkerCombatActionThrowGrenade::CStalkerCombatActionThrowGrenade(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerCombatActionThrowGrenade::initialize()
{
    inherited::initialize();

    object().movement().set_mental_state(eMentalStateDanger);

    // The grenade slot can empty between planning and initialize.
    const CInventoryItem* grenade = object().inventory().GrenadeInSlot();
    if (!grenade)
        return;
    m_grenade_id = grenade->object().ID();

    object().movement().set_movement_type(eMovementTypeStand);
    object().movement().set_body_state(eBodyStateStand);
    object().sound().play(eStalkerSoundThrowGrenade);
    m_storage->set_property(eWorldPropertyStartedToThrowGrenade, true);
    DaAi::Tactics::on_grenade_throw(object());
}

void CStalkerCombatActionThrowGrenade::finalize()
{
    inherited::finalize();

    m_storage->set_property(eWorldPropertyStartedToThrowGrenade, false);
}

void CStalkerCombatActionThrowGrenade::execute()
{
    inherited::execute();

    const CInventoryItem* grenade = object().inventory().GrenadeInSlot();
    if (!grenade || grenade->object().ID() != m_grenade_id)
    {
        object().on_throw_completed();
        m_storage->set_property(eWorldPropertyStartedToThrowGrenade, false);
        return;
    }

    const CEntityAlive* enemy = object().memory().enemy().selected();
    if (!enemy)
    {
        m_storage->set_property(eWorldPropertyStartedToThrowGrenade, false);
        return;
    }

    CMemoryInfo mem_object = object().memory().memory(enemy);
    if (!mem_object.m_object)
    {
        m_storage->set_property(eWorldPropertyStartedToThrowGrenade, false);
        return;
    }
    u32 enemy_vertex_id;
    Fvector enemy_position;
    if (object().memory().visual().visible_now(enemy))
    {
        enemy_position = enemy->Position();
        enemy_vertex_id = enemy->ai_location().level_vertex_id();
        object().sight().setup(CSightAction(enemy, true, true));
    }
    else
    {
        enemy_position = mem_object.m_object_params.m_position;
        enemy_vertex_id = mem_object.m_object_params.m_level_vertex_id;
        object().sight().setup(
            CSightAction(SightManager::eSightTypePosition, mem_object.m_object_params.m_position, true));
    }

    Fvector const enemy_direction = Fvector().sub(enemy_position, object().Position()).normalize_safe();
    Fvector const head_direction =
        Fvector().setHP(-object().movement().m_head.current.yaw, -object().movement().m_head.current.pitch);
    float const cos_alpha = head_direction.dotproduct(enemy_direction);

    // The arm throws to where the body is turned, not the eyes.
    object().sight().face();
    if (_abs(acosf(cos_alpha)) >= g_throw_aim->looks_within ||
        (!object().sight().arms().staged() &&
            angle_difference(object().XFORM().k.getH(), enemy_direction.getH()) > g_throw_aim->faces_within))
        return;

    object().throw_target(enemy_position, enemy_vertex_id, const_cast<CEntityAlive*>(enemy));

    u32 min_queue_size, max_queue_size, min_queue_interval, max_queue_interval;
    float distance = enemy_position.distance_to(object().Position());
    select_queue_params(distance, min_queue_size, max_queue_size, min_queue_interval, max_queue_interval);
    object().CObjectHandler::set_goal(
        eObjectActionFire1, &grenade->object(), min_queue_size, max_queue_size, min_queue_interval, max_queue_interval);
}

//////////////////////////////////////////////////////////////////////////
// CStalkerCombatActionSmartCover
//////////////////////////////////////////////////////////////////////////

CStalkerCombatActionSmartCover::CStalkerCombatActionSmartCover(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name), m_check_can_kill_enemy(false)
{
}

void CStalkerCombatActionSmartCover::initialize()
{
    inherited::initialize();

    m_check_can_kill_enemy = object().movement().check_can_kill_enemy();
    object().movement().check_can_kill_enemy(true);

    object().movement().combat_behaviour(true);
}

void CStalkerCombatActionSmartCover::finalize()
{
    inherited::finalize();

    object().movement().check_can_kill_enemy(m_check_can_kill_enemy);
    object().movement().combat_behaviour(false);
}

void CStalkerCombatActionSmartCover::execute()
{
    inherited::execute();

    // just for debug purposes
    // this can be only in case when solution cannot be built
    if (!object().memory().enemy().selected())
        return;

    CMemoryInfo const mem_object = object().memory().memory(object().memory().enemy().selected());
    if (!mem_object.m_object)
        return;

    Fvector const position = mem_object.m_object_params.m_position;
    CCoverPoint const* cover = object().best_cover(position);
    if (!cover)
    {
        object().movement().set_movement_type(eMovementTypeStand);
        object().movement().set_nearest_accessible_position();
        return;
    }

    setup_cover(*cover);

    CEntityAlive const* enemy = object().memory().enemy().selected();
    if (!enemy)
        return;

    u32 const level_time = object().memory().visual().visible_object_time_last_seen(enemy);
    if (level_time + g_fight->waits_in_smart_cover >= Device.dwTimeGlobal)
        return;

    if (object().agent_manager().member().can_detour(object()) ||
        !object().agent_manager().member().cover_detouring(object()) || !fire_make_sense())
        return;

    m_storage->set_property(eWorldPropertyPositionHolded, true);
    m_storage->set_property(eWorldPropertyInCover, false);
}
