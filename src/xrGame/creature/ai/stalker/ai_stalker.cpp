////////////////////////////////////////////////////////////////////////////
//	Module 		: ai_stalker.cpp
//	Created 	: 25.02.2003
//  Modified 	: 25.02.2003
//	Author		: Dmitriy Iassenev
//	Description : AI Behaviour for monster "Stalker"
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "object/frame_systems.h"
#include "item/Weapon.h"
#include "base/Hit.h"
#include "object/PHDestroyable.h"
#include "object/CharacterPhysicsSupport.h"
#include "xrAICore/Navigation/game_level_cross_table.h"
#include "xrAICore/Navigation/game_graph.h"
#include "item/Inventory.h"
#include "object/PHMovementControl.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "creature/cover_evaluators.h"
#include "xrEngine/xr_level_controller.h"
#include "Include/xrRender/Kinematics.h"
#include "creature/stalker_animation_manager.h"
#include "creature/stalker_planner.h"
#include "creature/detail_path_manager.h"
#include "creature/agent_manager.h"
#include "creature/object_handler_planner.h"
#include "base/object_handler_space.h"
#include "creature/memory_manager.h"
#include "creature/sight_manager.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrAICore/Navigation/ai_object_location_impl.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "object/EntityCondition.h"
#include "xrScriptEngine/script_engine.hpp"
#include "creature/ai/stalker/ai_stalker_impl.h"
#include "creature/ai/stalker/stalker_held_body.h"
#include "creature/sound_player.h"
#include "creature/stalker_sound_data.h"
#include "creature/stalker_sound_data_visitor.h"
#include "base/ai/stalker/ai_stalker_space.h"
#include "base/mt_config.h"
#include "player/EffectorShot.h"
#include "object/visual_memory_manager.h"
#include "object/BoneProtections.h"
#include "base/stalker_decision_space.h"
#include "creature/agent_member_manager.h"
#include "alife/location_manager.h"
#include "level/da_ai.h"
#include "creature/da_ai_comms.h" // [ai:comms] hook
#include "base/ai_monster_space.h"
#include "base/ai_space.h"
#include "alife/ai_trace.h"
#include "item/attachment_owner.h"
#include "object/creature_drive.h"
#include "creature/creature_pose.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "base/hit_immunity.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "item/item_list.h"
#include "object/Level.h"
#include "creature/movement_manager.h"
#include "object/PhysicsShellHolder.h"
#include "base/property_storage.h"
#include "level/restricted_object.h"
#include "object/script_entity.h"
#include "object/seats/SeatOccupant.h"
#include "creature/sight_action.h"
#include "base/sight_manager_space.h"
#include "creature/smart_cover.h"
#include "creature/smart_cover_loophole.h"
#include "creature/sound_user_data_visitor.h"
#include "creature/stalker_movement_manager_base.h"
#include "creature/stalker_movement_params.h"
#include "object/visual_memory_params.h"
#include "xrEngine/Feel_Touch.h"
#include "xrEngine/Frame/WorkQueue.h"
#include "xrEngine/IGame_Level.h"
#include "alife/alife_movement_manager_holder.h"
#include "base/character_definitions.h"
#include "base/character_info_defs.h"
#include "base/xrMessages.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_ALife.h"
#include "object/script_game_object.h"

using namespace StalkerSpace;

extern int g_AI_inactive_time;

CAI_Stalker::CAI_Stalker()
    : m_sniper_update_rate(false), m_sniper_fire_mode(false), m_take_items_enabled(true), m_death_sound_enabled(true)
{
    m_sound_user_data_visitor = nullptr;
    m_movement_manager = nullptr;
    m_group_behaviour = true;
    m_boneHitProtection = nullptr;
    m_wounded = false;
    m_debug_planner = nullptr;
    m_registered_in_combat_on_migration = false;
}

CAI_Stalker::~CAI_Stalker()
{
    xr_delete(m_pPhysics_support);
    xr_delete(m_animation_manager);
    xr_delete(m_brain);
    xr_delete(m_sight_manager);
    xr_delete(m_weapon_shot_effector);
    xr_delete(m_sound_user_data_visitor);
}

void CAI_Stalker::debug_planner(const script_planner* planner) { m_debug_planner = planner; }

void CAI_Stalker::reinit()
{
    m_best_item_frame = u32(-1);
    CObjectHandler::reinit(this);
    sight().reinit();
    CCustomMonster::reinit();
    animation().reinit();

    //загрузка спецевической звуковой схемы для сталкера согласно его персонажу
    sound().sound_prefix(Character().voice.c_str());

    LoadSounds(cNameSect().c_str());

    m_best_item_to_kill = nullptr;
    m_best_item_value = 0.f;
    m_best_ammo = nullptr;
    m_best_found_item_to_kill = nullptr;
    m_best_found_ammo = nullptr;
    m_item_actuality = false;

    m_ce_close = xr_new<CCoverEvaluatorCloseToEnemy>(&movement().restrictions());
    m_ce_far = xr_new<CCoverEvaluatorFarFromEnemy>(&movement().restrictions());
    m_ce_best = xr_new<CCoverEvaluatorBest>(&movement().restrictions());
    m_ce_angle = xr_new<CCoverEvaluatorAngle>(&movement().restrictions());
    m_ce_safe = xr_new<CCoverEvaluatorSafe>(&movement().restrictions());
    m_ce_ambush = xr_new<CCoverEvaluatorAmbush>(&movement().restrictions());

    m_ce_close->set_inertia(3000);
    m_ce_far->set_inertia(3000);
    m_ce_best->set_inertia(1000);
    m_ce_angle->set_inertia(5000);
    m_ce_safe->set_inertia(1000);
    m_ce_ambush->set_inertia(3000);

    m_can_kill_enemy = false;
    m_can_kill_member = false;
    m_pick_distance = 0.f;
    m_pick_frame_id = 0;

    m_weapon_shot_random_seed = s32(Level().timeServer());

    m_best_cover = nullptr;
    m_best_cover_actual = false;
    m_best_cover_value = flt_max;

    m_throw_actual = false;
    m_computed_object_position = Fvector().set(flt_max, flt_max, flt_max);
    m_computed_object_direction = Fvector().set(flt_max, flt_max, flt_max);

    m_throw_target_position = Fvector().set(flt_max, flt_max, flt_max);
    m_throw_ignore_object = nullptr;

    m_throw_position = Fvector().set(flt_max, flt_max, flt_max);
    m_throw_velocity = Fvector().set(flt_max, flt_max, flt_max);

    m_throw_collide_position = Fvector().set(flt_max, flt_max, flt_max);
    m_throw_enabled = false;

    m_last_throw_time = 0;

    m_can_throw_grenades = true;
    m_throw_time_interval = 20000;

    brain().CStalkerPlanner::m_storage.set_property(StalkerDecisionSpace::eWorldPropertyCriticallyWounded, false);

    {
        m_critical_wound_weights.clear();
        LPCSTR weights = Character().critical_wound_weights.c_str();
        string16 temp;
        for (int i = 0, n = _GetItemCount(weights); i < n; ++i)
            m_critical_wound_weights.push_back((float)atof(_GetItem(weights, i, temp)));
    }

    m_update_rotation_on_frame = false;
}

void CAI_Stalker::LoadSounds(LPCSTR section)
{
    LPCSTR head_bone_name = pSettings->r_string(section, "bone_head");
    sound().add(pSettings->r_string(section, "sound_death"), 100, SOUND_TYPE_MONSTER_DYING, 0,
        u32(eStalkerSoundMaskDie), eStalkerSoundDie, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_anomaly_death"), 100, SOUND_TYPE_MONSTER_DYING, 0,
        u32(eStalkerSoundMaskDieInAnomaly), eStalkerSoundDieInAnomaly, head_bone_name, nullptr);
    sound().add(pSettings->r_string(section, "sound_hit"), 100, SOUND_TYPE_MONSTER_INJURING, 1,
        u32(eStalkerSoundMaskInjuring), eStalkerSoundInjuring, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_friendly_fire"), 100, SOUND_TYPE_MONSTER_INJURING, 1,
        u32(eStalkerSoundMaskInjuringByFriend), eStalkerSoundInjuringByFriend, head_bone_name,
        xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_panic_human"), 100, SOUND_TYPE_MONSTER_TALKING, 2,
        u32(eStalkerSoundMaskPanicHuman), eStalkerSoundPanicHuman, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_panic_monster"), 100, SOUND_TYPE_MONSTER_TALKING, 2,
        u32(eStalkerSoundMaskPanicMonster), eStalkerSoundPanicMonster, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_grenade_alarm"), 100, SOUND_TYPE_MONSTER_TALKING, 3,
        u32(eStalkerSoundMaskGrenadeAlarm), eStalkerSoundGrenadeAlarm, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_friendly_grenade_alarm"), 100, SOUND_TYPE_MONSTER_TALKING, 3,
        u32(eStalkerSoundMaskFriendlyGrenadeAlarm), eStalkerSoundFriendlyGrenadeAlarm, head_bone_name,
        xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_tolls"), 100, SOUND_TYPE_MONSTER_TALKING, 4,
        u32(eStalkerSoundMaskTolls), eStalkerSoundTolls, head_bone_name, xr_new<CStalkerSoundData>(this));
    if (pSettings->line_exist(section, "sound_wounded"))
    {
        sound().add(pSettings->r_string(section, "sound_wounded"), 100, SOUND_TYPE_MONSTER_TALKING, 4,
            u32(eStalkerSoundMaskWounded), eStalkerSoundWounded, head_bone_name, xr_new<CStalkerSoundData>(this));
    }
    else
    {
        sound().add(pSettings->r_string(section, "sound_tolls"), 100, SOUND_TYPE_MONSTER_TALKING, 4,
            u32(eStalkerSoundMaskWounded), eStalkerSoundWounded, head_bone_name, xr_new<CStalkerSoundData>(this));
    }
    sound().add(pSettings->r_string(section, "sound_alarm"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
        u32(eStalkerSoundMaskAlarm), eStalkerSoundAlarm, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_attack_no_allies"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
        u32(eStalkerSoundMaskAttackNoAllies), eStalkerSoundAttackNoAllies, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_attack_allies_single_enemy"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
        u32(eStalkerSoundMaskAttackAlliesSingleEnemy), eStalkerSoundAttackAlliesSingleEnemy, head_bone_name,
        xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_attack_allies_several_enemies"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
        u32(eStalkerSoundMaskAttackAlliesSeveralEnemies), eStalkerSoundAttackAlliesSeveralEnemies, head_bone_name,
        xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_backup"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
        u32(eStalkerSoundMaskBackup), eStalkerSoundBackup, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_detour"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
        u32(eStalkerSoundMaskDetour), eStalkerSoundDetour, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_search1_no_allies"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
        u32(eStalkerSoundMaskSearch1NoAllies), eStalkerSoundSearch1NoAllies, head_bone_name,
        xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_search1_with_allies"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
        u32(eStalkerSoundMaskSearch1WithAllies), eStalkerSoundSearch1WithAllies, head_bone_name,
        xr_new<CStalkerSoundData>(this));
    if (pSettings->line_exist(section, "sound_enemy_lost_no_allies"))
    {
        sound().add(pSettings->r_string(section, "sound_enemy_lost_no_allies"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
            u32(eStalkerSoundMaskEnemyLostNoAllies), eStalkerSoundEnemyLostNoAllies, head_bone_name,
            xr_new<CStalkerSoundData>(this));
    }
    else
    {
        sound().add(pSettings->r_string(section, "sound_search1_no_allies"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
            u32(eStalkerSoundMaskEnemyLostNoAllies), eStalkerSoundEnemyLostNoAllies, head_bone_name,
            xr_new<CStalkerSoundData>(this));
    }
    if (pSettings->line_exist(section, "sound_enemy_lost_with_allies"))
    {
        sound().add(pSettings->r_string(section, "sound_enemy_lost_with_allies"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
            u32(eStalkerSoundMaskEnemyLostWithAllies), eStalkerSoundEnemyLostWithAllies, head_bone_name,
            xr_new<CStalkerSoundData>(this));
    }
    else
    {
        sound().add(pSettings->r_string(section, "sound_search1_with_allies"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
            u32(eStalkerSoundMaskEnemyLostWithAllies), eStalkerSoundEnemyLostWithAllies, head_bone_name,
            xr_new<CStalkerSoundData>(this));
    }
    sound().add(pSettings->r_string(section, "sound_humming"), 100, SOUND_TYPE_MONSTER_TALKING, 6,
        u32(eStalkerSoundMaskHumming), eStalkerSoundHumming, head_bone_name, nullptr);
    sound().add(pSettings->r_string(section, "sound_need_backup"), 100, SOUND_TYPE_MONSTER_TALKING, 4,
        u32(eStalkerSoundMaskNeedBackup), eStalkerSoundNeedBackup, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_running_in_danger"), 100, SOUND_TYPE_MONSTER_TALKING, 6,
        u32(eStalkerSoundMaskMovingInDanger), eStalkerSoundRunningInDanger, head_bone_name,
        xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_kill_wounded"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
        u32(eStalkerSoundMaskKillWounded), eStalkerSoundKillWounded, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_enemy_critically_wounded"), 100, SOUND_TYPE_MONSTER_TALKING, 4,
        u32(eStalkerSoundMaskEnemyCriticallyWounded), eStalkerSoundEnemyCriticallyWounded, head_bone_name,
        xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_enemy_killed_or_wounded"), 100, SOUND_TYPE_MONSTER_TALKING, 4,
        u32(eStalkerSoundMaskEnemyKilledOrWounded), eStalkerSoundEnemyKilledOrWounded, head_bone_name,
        xr_new<CStalkerSoundData>(this));
    if (pSettings->line_exist(section, "sound_throw_grenade"))
    {
        sound().add(pSettings->r_string(section, "sound_throw_grenade"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
            u32(eStalkerSoundMaskKillWounded), eStalkerSoundThrowGrenade, head_bone_name, xr_new<CStalkerSoundData>(this));
    }
    else
    {
        sound().add(pSettings->r_string(section, "sound_grenade_alarm"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
            u32(eStalkerSoundMaskKillWounded), eStalkerSoundThrowGrenade, head_bone_name, xr_new<CStalkerSoundData>(this));
    }

    // [ai:comms] begin load_sounds
    DaAi::Comms::load_sounds(*this, section);
    // [ai:comms] end load_sounds
}

void CAI_Stalker::reload(LPCSTR section)
{
    brain().setup(this);

    CCustomMonster::reload(section);
    CStepManager::reload(section);
    CObjectHandler::reload(section);
    sight().reload(section);
    movement().reload(section);

    m_disp_walk_stand = pSettings->r_float(section, "disp_walk_stand");
    m_disp_walk_crouch = pSettings->r_float(section, "disp_walk_crouch");
    m_disp_run_stand = pSettings->r_float(section, "disp_run_stand");
    m_disp_run_crouch = pSettings->r_float(section, "disp_run_crouch");
    m_disp_stand_stand = pSettings->r_float(section, "disp_stand_stand");
    m_disp_stand_crouch = pSettings->r_float(section, "disp_stand_crouch");
    m_disp_stand_stand_zoom = pSettings->r_float(section, "disp_stand_stand_zoom");
    m_disp_stand_crouch_zoom = pSettings->r_float(section, "disp_stand_crouch_zoom");

    m_can_select_weapon = true;

    LPCSTR queue_sect = READ_IF_EXISTS(pSettings, r_string, cNameSect().c_str(), "fire_queue_section", nullptr);

    if (!queue_sect || !*queue_sect || !pSettings->section_exist(queue_sect))
    {
        queue_sect = cNameSect().c_str();
    }

    const auto tryToRead = [&](pcstr lineToRead, u32 defaultValue) -> u32
    {
        const u32 value = pSettings->read_if_exists<u32>(queue_sect, lineToRead, u32(-1));
        if (value != u32(-1))
            return value;
        return defaultValue;
    };

    {
        m_pstl_min_queue_size_far = tryToRead("pstl_min_queue_size_far", 1);
        m_pstl_max_queue_size_far = tryToRead("pstl_max_queue_size_far", 1);
        m_pstl_min_queue_interval_far = tryToRead("pstl_min_queue_interval_far", 1000);
        m_pstl_max_queue_interval_far = tryToRead("pstl_max_queue_interval_far", 1250);

        m_pstl_min_queue_size_medium = tryToRead("pstl_min_queue_size_medium", 2);
        m_pstl_max_queue_size_medium = tryToRead("pstl_max_queue_size_medium", 4);
        m_pstl_min_queue_interval_medium = tryToRead("pstl_min_queue_interval_medium", 750);
        m_pstl_max_queue_interval_medium = tryToRead("pstl_max_queue_interval_medium", 1000);

        m_pstl_min_queue_size_close = tryToRead("pstl_min_queue_size_close", 3);
        m_pstl_max_queue_size_close = tryToRead("pstl_max_queue_size_close", 5);
        m_pstl_min_queue_interval_close = tryToRead("pstl_min_queue_interval_close", 500);
        m_pstl_max_queue_interval_close = tryToRead("pstl_max_queue_interval_close", 750);
    }
    {
        m_shtg_min_queue_size_far = tryToRead("shtg_min_queue_size_far", 1);
        m_shtg_max_queue_size_far = tryToRead("shtg_max_queue_size_far", 1);
        m_shtg_min_queue_interval_far = tryToRead("shtg_min_queue_interval_far", 1250);
        m_shtg_max_queue_interval_far = tryToRead("shtg_max_queue_interval_far", 1500);

        m_shtg_min_queue_size_medium = tryToRead("shtg_min_queue_size_medium", 1);
        m_shtg_max_queue_size_medium = tryToRead("shtg_max_queue_size_medium", 1);
        m_shtg_min_queue_interval_medium = tryToRead("shtg_min_queue_interval_medium", 750);
        m_shtg_max_queue_interval_medium = tryToRead("shtg_max_queue_interval_medium", 1250);

        m_shtg_min_queue_size_close = tryToRead("shtg_min_queue_size_close", 1);
        m_shtg_max_queue_size_close = tryToRead("shtg_max_queue_size_close", 1);
        m_shtg_min_queue_interval_close = tryToRead("shtg_min_queue_interval_close", 500);
        m_shtg_max_queue_interval_close = tryToRead("shtg_max_queue_interval_close", 1000);
    }
    {
        m_snp_min_queue_size_far = tryToRead("snp_min_queue_size_far", 1);
        m_snp_max_queue_size_far = tryToRead("snp_max_queue_size_far", 1);
        m_snp_min_queue_interval_far = tryToRead("snp_min_queue_interval_far", 3000);
        m_snp_max_queue_interval_far = tryToRead("snp_max_queue_interval_far", 4000);

        m_snp_min_queue_size_medium = tryToRead("snp_min_queue_size_medium", 1);
        m_snp_max_queue_size_medium = tryToRead("snp_max_queue_size_medium", 1);
        m_snp_min_queue_interval_medium = tryToRead("snp_min_queue_interval_medium", 3000);
        m_snp_max_queue_interval_medium = tryToRead("snp_max_queue_interval_medium", 4000);

        m_snp_min_queue_size_close = tryToRead("snp_min_queue_size_close", 1);
        m_snp_max_queue_size_close = tryToRead("snp_max_queue_size_close", 1);
        m_snp_min_queue_interval_close = tryToRead("snp_min_queue_interval_close", 3000);
        m_snp_max_queue_interval_close = tryToRead("snp_max_queue_interval_close", 4000);
    }
    {
        m_mchg_min_queue_size_far = tryToRead("mchg_min_queue_size_far", 1);
        m_mchg_max_queue_size_far = tryToRead("mchg_max_queue_size_far", 6);
        m_mchg_min_queue_interval_far = tryToRead("mchg_min_queue_interval_far", 500);
        m_mchg_max_queue_interval_far = tryToRead("mchg_max_queue_interval_far", 1000);

        m_mchg_min_queue_size_medium = tryToRead("mchg_min_queue_size_medium", 4);
        m_mchg_max_queue_size_medium = tryToRead("mchg_max_queue_size_medium", 6);
        m_mchg_min_queue_interval_medium = tryToRead("mchg_min_queue_interval_medium", 500);
        m_mchg_max_queue_interval_medium = tryToRead("mchg_max_queue_interval_medium", 750);

        m_mchg_min_queue_size_close = tryToRead("mchg_min_queue_size_close", 4);
        m_mchg_max_queue_size_close = tryToRead("mchg_max_queue_size_close", 10);
        m_mchg_min_queue_interval_close = tryToRead("mchg_min_queue_interval_close", 300);
        m_mchg_max_queue_interval_close = tryToRead("mchg_max_queue_interval_close", 500);
    }
    {
        const u32 min_queue_size_far = pSettings->read_if_exists<u32>(queue_sect, "weapon_min_queue_size_far", 1);
        const u32 max_queue_size_far = pSettings->read_if_exists<u32>(queue_sect, "weapon_max_queue_size_far", 6);
        const u32 min_queue_interval_far = pSettings->read_if_exists<u32>(queue_sect, "weapon_min_queue_interval_far", 500);
        const u32 max_queue_interval_far = pSettings->read_if_exists<u32>(queue_sect, "weapon_max_queue_interval_far", 1000);

        const u32 min_queue_size_medium = pSettings->read_if_exists<u32>(queue_sect, "weapon_min_queue_size_medium", 4);
        const u32 max_queue_size_medium = pSettings->read_if_exists<u32>(queue_sect, "weapon_max_queue_size_medium", 6);
        const u32 min_queue_interval_medium = pSettings->read_if_exists<u32>(queue_sect, "weapon_min_queue_interval_medium", 500);
        const u32 max_queue_interval_medium = pSettings->read_if_exists<u32>(queue_sect, "weapon_max_queue_interval_medium", 750);

        const u32 min_queue_size_close = pSettings->read_if_exists<u32>(queue_sect, "weapon_min_queue_size_close", 4);
        const u32 max_queue_size_close = pSettings->read_if_exists<u32>(queue_sect, "weapon_max_queue_size_close", 10);
        const u32 min_queue_interval_close = pSettings->read_if_exists<u32>(queue_sect, "weapon_min_queue_interval_close", 300);
        const u32 max_queue_interval_close = pSettings->read_if_exists<u32>(queue_sect, "weapon_max_queue_interval_close", 500);

        m_auto_min_queue_size_far = tryToRead("auto_min_queue_size_far", min_queue_size_far);
        m_auto_max_queue_size_far = tryToRead("auto_max_queue_size_far", max_queue_size_far);
        m_auto_min_queue_interval_far = tryToRead("auto_min_queue_interval_far", min_queue_interval_far);
        m_auto_max_queue_interval_far = tryToRead("auto_max_queue_interval_far", max_queue_interval_far);

        m_auto_min_queue_size_medium = tryToRead("auto_min_queue_size_medium", min_queue_size_medium);
        m_auto_max_queue_size_medium = tryToRead("auto_max_queue_size_medium", max_queue_size_medium);
        m_auto_min_queue_interval_medium = tryToRead("auto_min_queue_interval_medium", min_queue_interval_medium);
        m_auto_max_queue_interval_medium = tryToRead("auto_max_queue_interval_medium", max_queue_interval_medium);

        m_auto_min_queue_size_close = tryToRead("auto_min_queue_size_close", min_queue_size_close);
        m_auto_max_queue_size_close = tryToRead("auto_max_queue_size_close", max_queue_size_close);
        m_auto_min_queue_interval_close = tryToRead("auto_min_queue_interval_close", min_queue_interval_close);
        m_auto_max_queue_interval_close = tryToRead("auto_max_queue_interval_close", max_queue_interval_close);
    }

    {
        m_pstl_queue_fire_dist_med = READ_IF_EXISTS(pSettings, r_float, queue_sect, "pstl_queue_fire_dist_med", 15.0f);
        m_pstl_queue_fire_dist_far = READ_IF_EXISTS(pSettings, r_float, queue_sect, "pstl_queue_fire_dist_far", 30.0f);
    }
    {
        m_shtg_queue_fire_dist_med = READ_IF_EXISTS(pSettings, r_float, queue_sect, "shtg_queue_fire_dist_med", 15.0f);
        m_shtg_queue_fire_dist_far = READ_IF_EXISTS(pSettings, r_float, queue_sect, "shtg_queue_fire_dist_far", 30.0f);
    }
    {
        m_snp_queue_fire_dist_med = READ_IF_EXISTS(pSettings, r_float, queue_sect, "snp_queue_fire_dist_med", 15.0f);
        m_snp_queue_fire_dist_far = READ_IF_EXISTS(pSettings, r_float, queue_sect, "snp_queue_fire_dist_far", 30.0f);
    }
    {
        m_mchg_queue_fire_dist_med = READ_IF_EXISTS(pSettings, r_float, queue_sect, "mchg_queue_fire_dist_med", 15.0f);
        m_mchg_queue_fire_dist_far = READ_IF_EXISTS(pSettings, r_float, queue_sect, "mchg_queue_fire_dist_far", 30.0f);
    }
    {
        m_auto_queue_fire_dist_med = READ_IF_EXISTS(pSettings, r_float, queue_sect, "auto_queue_fire_dist_med", 15.0f);
        m_auto_queue_fire_dist_far = READ_IF_EXISTS(pSettings, r_float, queue_sect, "auto_queue_fire_dist_far", 30.0f);
    }

    da_ai_reload(*this, section);
}

void CAI_Stalker::Die(IGameObject* who)
{
    da_ai_on_death(*this, who);
    movement().on_death();

    notify_on_wounded_or_killed(who);

    SelectAnimation(XFORM().k, movement().detail().direction(), movement().speed());

    // Who has the blade in him cried out as it went in, if he could.
    if (m_death_sound_enabled && !doomed())
    {
        if (is_special_killer(who))
            sound().play(eStalkerSoundDieInAnomaly);
        else
            sound().play(eStalkerSoundDie);
    }

    m_hammer_is_clutched = m_clutched_hammer_enabled &&
        !CObjectHandler::planner().m_storage.property(ObjectHandlerSpace::eWorldPropertyStrapped) &&
        !::Random.randI(0, 2);

    inherited::Die(who);

    //запретить использование слотов в инвенторе
    inventory().SetSlotsUseful(false);

    if (inventory().GetActiveSlot() == NO_ACTIVE_SLOT)
        return;

    CInventoryItem* active_item = inventory().ActiveItem();
    if (!active_item)
        return;

    CWeapon* weapon = smart_cast<CWeapon*>(active_item);
    if (!weapon)
        return;

    {
        auto I = inventory().m_all.begin();
        auto E = inventory().m_all.end();
        for (; I != E; ++I)
        {
            if (std::find(weapon->m_ammoTypes.begin(), weapon->m_ammoTypes.end(), (*I)->object().cNameSect()) ==
                weapon->m_ammoTypes.end())
                continue;

            Level().Post({ GE_DESTROY, (*I)->object().ID() });
        }
    }
}

void CAI_Stalker::Load(LPCSTR section)
{
    CCustomMonster::Load(section);
    CObjectHandler::Load(section);
    sight().Load(section);

    // skeleton physics
    m_pPhysics_support->in_Load(section);

    m_can_select_items = !!pSettings->r_bool(section, "can_select_items");
}

bool CAI_Stalker::net_Spawn(CSE_Abstract* DC)
{
    CSE_Abstract* e = (CSE_Abstract*)(DC);
    CSE_ALifeHumanStalker* tpHuman = smart_cast<CSE_ALifeHumanStalker*>(e);
    R_ASSERT(tpHuman);

    m_group_behaviour = !!tpHuman->m_flags.test(CSE_ALifeObject::flGroupBehaviour);

    if (!CObjectHandler::net_Spawn(DC) || !inherited::net_Spawn(DC))
        return false;

    set_money(tpHuman->m_dwMoney, false);

    animation().reload();

    movement().m_head.current.yaw = movement().m_head.target.yaw = movement().m_body.current.yaw =
        movement().m_body.target.yaw = angle_normalize_signed(-tpHuman->o_torso.yaw);
    movement().m_body.current.pitch = movement().m_body.target.pitch = 0;

    if (ai().game_graph().valid_vertex_id(tpHuman->m_tGraphID))
        ai_location().game_vertex(tpHuman->m_tGraphID);

    if (ai().game_graph().valid_vertex_id(tpHuman->m_tNextGraphID) &&
        movement().restrictions().accessible(ai().game_graph().vertex(tpHuman->m_tNextGraphID)->level_point()))
        movement().set_game_dest_vertex(tpHuman->m_tNextGraphID);

    R_ASSERT2(ai().get_game_graph() && ai().get_level_graph() && ai().get_cross_table(),
        "There is no AI-Map, level graph, cross table, or graph is not compiled into the game graph!");

    setEnabled(TRUE);

    if (!Level().CurrentViewEntity())
        Level().SetEntity(this);

    if (!g_Alive())
        sound().set_sound_mask(u32(eStalkerSoundMaskDie));

    //загрузить иммунитеты из модельки сталкера
    IKinematics* pKinematics = smart_cast<IKinematics*>(Visual());
    VERIFY(pKinematics);
    CInifile* ini = pKinematics->LL_UserData();
    if (ini)
    {
        // an empty [immunities] in a mod model was a live Fatal inside r_string
        if (ini->line_exist("immunities", "immunities_sect"))
        {
            LPCSTR imm_sect = ini->r_string("immunities", "immunities_sect");
            conditions().LoadImmunities(imm_sect, pSettings);
        }

        if (ini->line_exist("bone_protection", "bones_protection_sect"))
        {
            m_boneHitProtection = xr_new<SBoneProtections>();
            m_boneHitProtection->reload(ini->r_string("bone_protection", "bones_protection_sect"), *this);
        }
    }

    //вычислить иммунета в зависимости от ранга
    static float novice_rank_immunity = pSettings->r_float("ranks_properties", "immunities_novice_k");
    static float expirienced_rank_immunity = pSettings->r_float("ranks_properties", "immunities_experienced_k");

    static float novice_rank_visibility = pSettings->r_float("ranks_properties", "visibility_novice_k");
    static float expirienced_rank_visibility = pSettings->r_float("ranks_properties", "visibility_experienced_k");

    static float novice_rank_dispersion = pSettings->r_float("ranks_properties", "dispersion_novice_k");
    static float expirienced_rank_dispersion = pSettings->r_float("ranks_properties", "dispersion_experienced_k");

    CHARACTER_RANK_VALUE rank = Rank();
    clamp(rank, 0, 100);
    float rank_k = float(rank) / 100.f;
    m_fRankImmunity = novice_rank_immunity + (expirienced_rank_immunity - novice_rank_immunity) * rank_k;
    m_fRankVisibility = novice_rank_visibility + (expirienced_rank_visibility - novice_rank_visibility) * rank_k;
    m_fRankDisperison =
        expirienced_rank_dispersion + (novice_rank_dispersion - expirienced_rank_dispersion) * (1 - rank_k);

    if (!fis_zero(Character().panic_threshold))
        m_panic_threshold = Character().panic_threshold;

    sight().setup(CSightAction(SightManager::eSightTypeCurrentDirection));

    if (Character().terrain.size())
        movement().locations().Load(Character().terrain.c_str());

    sight().update();
    Exec_Look(.001f);

    m_pPhysics_support->in_NetSpawn(e);
    // Its feet are known by now, and their steps have to be before the first one.
    animation().learn_gaits();

    da_ai_spawn(*this);
    return true;
}

void CAI_Stalker::net_Destroy()
{
    da_ai_destroy(*this);
    lose_hold();
    inherited::net_Destroy();
    CInventoryOwner::net_Destroy();
    m_pPhysics_support->in_NetDestroy();

    // XXX: task scheduler
    GameFrame::creatures.cancel<&CAI_Stalker::update_object_handler>(this);

    VERIFY(!GameFrame::creatures.holds<&CAI_Stalker::update_object_handler>(this));

    xr_delete(m_ce_close);
    xr_delete(m_ce_far);
    xr_delete(m_ce_best);
    xr_delete(m_ce_angle);
    xr_delete(m_ce_safe);
    xr_delete(m_ce_ambush);
    xr_delete(m_boneHitProtection);
}

void CAI_Stalker::net_Save(NET_Packet& P)
{
    inherited::net_Save(P);
    m_pPhysics_support->in_NetSave(P);
}

bool CAI_Stalker::net_SaveRelevant() { return (inherited::net_SaveRelevant() || (PPhysicsShell() != nullptr)); }
void CAI_Stalker::net_Export(NET_Packet& P)
{
    export_state(P);
    export_game_vertex(P);
    P.w_stringZ(GetStartDialog());
}

void CAI_Stalker::update_object_handler()
{
    if (!g_Alive())
        return;

    const AiTrace::Update update(ID(), AiTrace::Work::ObjectHandler);
    try
    {
        try
        {
            CObjectHandler::update();
        }
        catch (const std::exception& message)
        {
            Msg("! Expression \"%s\"", message.what());
            throw;
        }
        catch (...)
        {
            throw;
        }
    }
    catch (...)
    {
        CObjectHandler::set_goal(eObjectActionIdle);
        CObjectHandler::update();
    }
}

void CAI_Stalker::create_anim_mov_ctrl(const BlendRef& b, Fmatrix* start_pose, bool local_animation)
{
    inherited::create_anim_mov_ctrl(b, start_pose, local_animation);
}

void CAI_Stalker::destroy_anim_mov_ctrl()
{
    inherited::destroy_anim_mov_ctrl();

    if (!g_Alive())
        return;

    if (getDestroy())
        return;

    movement().m_head.current.yaw = movement().m_body.current.yaw;
    movement().m_head.current.pitch = movement().m_body.current.pitch;
    movement().m_head.target.yaw = movement().m_body.current.yaw;
    movement().m_head.target.pitch = movement().m_body.current.pitch;

    movement().cleanup_after_animation_selector();
    movement().update(0);
}

void CAI_Stalker::UpdateCL()
{
    const AiTrace::Update update(ID(), AiTrace::Work::Frame);
    VERIFY2(PPhysicsShell() || getEnabled(), cName().c_str());

    // Grass trampling and the wind's push on the body live in CCustomMonster::UpdateCL now -
    // the common ancestor of stalkers and mutants, so every live NPC gets both.

    if (g_Alive())
    {
        da_ai_update_cl(*this);
        if (held())
        {
            // What he has in his hands stays there.
        }
        else if (g_mt_config.test(mtObjectHandler) && CObjectHandler::planner().initialized())
        {
            VERIFY(!GameFrame::creatures.holds<&CAI_Stalker::update_object_handler>(this));
            GameFrame::creatures.add<&CAI_Stalker::update_object_handler>(this, this);
        }
        else
        {
            update_object_handler();
        }

        if (!held() && (movement().speed(character_physics_support()->movement()) > EPS_L) &&
            (eMovementTypeStand != movement().movement_type()) && (eMentalStateDanger == movement().mental_state()))
        {
            if ((eBodyStateStand == movement().body_state()) && (eMovementTypeRun == movement().movement_type()))
            {
                sound().play(eStalkerSoundRunningInDanger);
            }
            else
            {
            }
        }
    }

    inherited::UpdateCL();

    pose_held();
    m_pPhysics_support->in_UpdateCL();

    if (held())
        animation().renew_bone_turns();
    else if (g_Alive())
    {
        VERIFY(!m_pPhysicsShell);
        if (const float turned = drive().turned(client_update_fdelta()); !fis_zero(turned))
            for (MonsterSpace::SBoneRotation* part : {&movement().m_body, &movement().m_head})
            {
                part->current.yaw = angle_normalize_signed(part->current.yaw - turned);
                part->target.yaw = angle_normalize_signed(part->target.yaw - turned);
            }
        try
        {
            sight().update();
        }
        catch (...)
        {
            sight().setup(CSightAction(SightManager::eSightTypeCurrentDirection));
            sight().update();
        }

        // Who stands turns as his legs do it, and the sight turns the rest of him.
        const std::optional<float> turns_to = animation().turn_on_the_spot(client_update_fdelta());
        Exec_Look(client_update_fdelta());
        if (turns_to)
            movement().m_body.target.yaw = *turns_to;

        if (!sitting())
            CStepManager::update(false);

        if (weapon_shot_effector().IsActive())
            weapon_shot_effector().Update();

        animation().renew_bone_turns();
    }
    m_dangling.update(*this);
}

void CAI_Stalker::PHHit(SHit& H) { m_pPhysics_support->in_Hit(H, false); }
CPHDestroyable* CAI_Stalker::ph_destroyable() { return smart_cast<CPHDestroyable*>(character_physics_support()); }

void CAI_Stalker::shedule_Update(u32 DT)
{
    const AiTrace::Update update(ID(), AiTrace::Work::Schedule);
    VERIFY2(getEnabled() || PPhysicsShell(), cName().c_str());

    if (!CObjectHandler::planner().initialized())
    {
        update_object_handler();
    }
    VERIFY(_valid(Position()));
    // *** general stuff
    float dt = float(DT) / 1000.f;

    if (g_Alive())
    {
        animation().play_delayed_callbacks();

        agent_manager().update();

        // Who is held sees nobody but who holds him, and tells nobody.
        if (!held())
        {
            ask_sight();

            process_enemies();

            da_ai_pre_memory(*this, dt);

            memory().update(dt);

            da_ai_post_memory(*this, dt);
        }
    }

    CEntityAlive::shedule_Update(DT);

    {
        // here is monster AI call
        VERIFY(_valid(Position()));
        m_fTimeUpdateDelta = dt;
        Level().AIStats.Think.Begin();
        if (sitting())
            think_in_seat();
        else if (held())
        {
            // He has no time for it.
        }
        else if (GetScriptControl())
            ProcessScripts();
        else
            Think();
        m_dwLastUpdateTime = Device.dwTimeGlobal;
        Level().AIStats.Think.End();
        VERIFY(_valid(Position()));

        // Look and action streams
        float temp = conditions().health();
        if (temp > 0)
        {
            Fvector C;
            float R;
            Center(C);
            R = Radius();
            feel_touch_update(C, R);
        }
        m_pose.add(Level().timeServer(), movement().m_body.current.yaw, movement().m_head.current.pitch);
    }
    VERIFY(_valid(Position()));

    UpdateInventoryOwner(DT);

    VERIFY(_valid(Position()));
    m_pPhysics_support->in_shedule_Update(DT);
    VERIFY(_valid(Position()));
}

float CAI_Stalker::Radius() const
{
    float R = inherited::Radius();
    CWeapon* W = smart_cast<CWeapon*>(inventory().ActiveItem());
    if (W)
        R += W->Radius();
    return R;
}

void CAI_Stalker::spawn_supplies()
{
    inherited::spawn_supplies();
    CObjectHandler::spawn_supplies();
}

void CAI_Stalker::Think()
{
    u32 update_delta = Device.dwTimeGlobal - m_dwLastUpdateTime;

    //	try {
    //		try {
    brain().update(update_delta);
//		}

    if (!g_Alive())
        return;

    //	try {
    movement().update(update_delta);
//	}
}

// Nothing of the old model is good for the new one: its legs, its motions and the layers of its pose have other numbers.
void CAI_Stalker::OnChangeVisual()
{
    if (animation().has_model())
    {
        lose_hold();
        animation().leave_model();
        CStepManager::on_animation_start(MotionID(), {});
        if (Visual())
        {
            if (g_Alive() && !PPhysicsShell())
                m_pPhysics_support->in_ChangeVisual();
            CStepManager::reload(cNameSect().c_str());
            animation().reload();
            animation().learn_gaits();
        }
    }
    inherited::OnChangeVisual();
}

void CAI_Stalker::SelectAnimation(const Fvector& view, const Fvector& move, float speed)
{
    if (!Device.Paused())
        animation().update();
}

const SRotation CAI_Stalker::Orientation() const { return (movement().m_head.current); }
const MonsterSpace::SBoneRotation& CAI_Stalker::head_orientation() const { return (movement().head_orientation()); }
CMovementManager* CAI_Stalker::create_movement_manager()
{
    return (m_movement_manager = xr_new<stalker_movement_manager_smart_cover>(this));
}

CSound_UserDataVisitor* CAI_Stalker::create_sound_visitor()
{
    return (m_sound_user_data_visitor = xr_new<CStalkerSoundDataVisitor>(this));
}

CMemoryManager* CAI_Stalker::create_memory_manager() { return (xr_new<CMemoryManager>(this, create_sound_visitor())); }
IFactoryObject* CAI_Stalker::_construct()
{
    m_pPhysics_support = xr_new<CCharacterPhysicsSupport>(CCharacterPhysicsSupport::etStalker, this);
    CCustomMonster::_construct();
    CObjectHandler::_construct();
    CStepManager::_construct();

    m_actor_relation_flags.zero();
    m_animation_manager = xr_new<CStalkerAnimationManager>(this);
    m_brain = xr_new<CStalkerPlanner>();
    m_sight_manager = xr_new<CSightManager>(this);
    m_weapon_shot_effector = xr_new<CWeaponShotEffector>();

    return (this);
}

bool CAI_Stalker::use_center_to_aim() const { return (!wounded() && (movement().body_state() != eBodyStateCrouch)); }
void CAI_Stalker::UpdateCamera()
{
    float new_range = eye_range, new_fov = eye_fov;
    Fvector temp = eye_matrix.k;
    if (g_Alive())
    {
        update_range_fov(
            new_range, new_fov, memory().visual().current_state().m_max_view_distance * eye_range, eye_fov);
        if (weapon_shot_effector().IsActive())
            temp = weapon_shot_effector_direction(temp);
    }

    CameraPose view;
    view.look(temp, eye_matrix.j);
    view.position = eye_matrix.c;
    view.fov = new_fov;
    view.aspect = .75f;
    view.far_plane = new_range;
    g_pGameLevel->Cameras().update(view, this, ViewOf::Another, Rigid::Nothing);
}

bool CAI_Stalker::can_attach(const CInventoryItem* inventory_item) const
{
    return (CObjectHandler::can_attach(inventory_item));
}

void CAI_Stalker::save(NET_Packet& packet)
{
    inherited::save(packet);
    CInventoryOwner::save(packet);
    brain().save(packet);
}

void CAI_Stalker::load(IReader& packet)
{
    inherited::load(packet);
    CInventoryOwner::load(packet);
    brain().load(packet);
}

void CAI_Stalker::load_critical_wound_bones()
{
    fill_bones_body_parts("head", critical_wound_type_head);
    fill_bones_body_parts("torso", critical_wound_type_torso);
    fill_bones_body_parts("hand_left", critical_wound_type_hand_left);
    fill_bones_body_parts("hand_right", critical_wound_type_hand_right);
    fill_bones_body_parts("leg_left", critical_wound_type_leg_left);
    fill_bones_body_parts("leg_right", critical_wound_type_leg_right);
}

void CAI_Stalker::fill_bones_body_parts(LPCSTR bone_id, const ECriticalWoundType& wound_type)
{
    LPCSTR body_parts_section_id = pSettings->r_string(cNameSect(), "body_parts_section_id");
    VERIFY(body_parts_section_id);

    LPCSTR body_part_section_id = pSettings->r_string(body_parts_section_id, bone_id);
    VERIFY(body_part_section_id);

    IKinematics* kinematics = smart_cast<IKinematics*>(Visual());
    VERIFY(kinematics);

    CInifile::Sect& body_part_section = pSettings->r_section(body_part_section_id);
    auto I = body_part_section.Data.cbegin();
    auto E = body_part_section.Data.cend();
    for (; I != E; ++I)
        m_bones_body_parts.insert_or_assign(kinematics->LL_BoneID((*I).first), u32(wound_type));
}

void CAI_Stalker::on_before_change_team()
{
    m_registered_in_combat_on_migration = agent_manager().member().registered_in_combat(this);
}

void CAI_Stalker::on_after_change_team()
{
    if (!m_registered_in_combat_on_migration)
        return;

    agent_manager().member().register_in_combat(this);
}

float CAI_Stalker::shedule_Scale() const
{
    if (!sniper_update_rate())
        return (inherited::shedule_Scale());

    return (0.f);
}

void CAI_Stalker::aim_bone_id(shared_str const& bone_id)
{
    m_aim_bone_id = bone_id;
}

shared_str const& CAI_Stalker::aim_bone_id() const { return (m_aim_bone_id); }
void aim_target(shared_str const& aim_bone_id, Fvector& result, const CGameObject* object)
{
    IKinematics* kinematics = smart_cast<IKinematics*>(object->Visual());
    VERIFY(kinematics);

    u16 bone_id = kinematics->LL_BoneID(aim_bone_id);
    VERIFY2(bone_id != BI_NONE, make_string("Cannot find bone %s", bone_id));

    Fmatrix const& bone_matrix = kinematics->LL_GetTransform(bone_id);
    Fmatrix final;
    final.mul_43(object->XFORM(), bone_matrix);
    result = final.c;
}

void CAI_Stalker::aim_target(Fvector& result, const CGameObject* object)
{
    VERIFY(m_aim_bone_id.size());

    ::aim_target(m_aim_bone_id, result, object);
}

bool CAI_Stalker::AlwaysTheCrow()
{
    VERIFY(character_physics_support());
    return (character_physics_support()->is_interactive_motion());
}

smart_cover::cover const* CAI_Stalker::get_current_smart_cover()
{
    if (movement().current_params().cover_id() != movement().target_params().cover_id())
        return nullptr;

    return movement().current_params().cover();
}

smart_cover::loophole const* CAI_Stalker::get_current_loophole()
{
    if (movement().current_params().cover_id() != movement().target_params().cover_id())
        return nullptr;

    if (movement().current_params().cover_loophole_id() != movement().target_params().cover_loophole_id())
        return nullptr;

    return movement().current_params().cover_loophole();
}

bool CAI_Stalker::can_fire_right_now()
{
    if (!ready_to_kill())
        return false;

    VERIFY(best_weapon());
    CWeapon& best_weapon = smart_cast<CWeapon&>(*this->best_weapon());
    return best_weapon.GetAmmoElapsed() > 0;
}

bool CAI_Stalker::unlimited_ammo() { return infinite_ammo() && CObjectHandler::planner().object().g_Alive(); }

void CAI_Stalker::ResetBoneProtections(pcstr imm_sect, pcstr bone_sect)
{
    IKinematics* pKinematics = smart_cast<IKinematics*>(Visual());
    if (!pKinematics)
        return;

    CInifile* ini = pKinematics->LL_UserData();

    if (imm_sect || (ini && ini->line_exist("immunities", "immunities_sect")))
    {
        const pcstr section = imm_sect ? imm_sect : ini->r_string("immunities", "immunities_sect");
        conditions().LoadImmunities(section, pSettings);
    }

    if (bone_sect || (ini && ini->line_exist("bone_protection", "bones_protection_sect")))
    {
        const pcstr section = bone_sect ? bone_sect : ini->r_string("bone_protection", "bones_protection_sect");
        if (!m_boneHitProtection)
            m_boneHitProtection = xr_new<SBoneProtections>();
        m_boneHitProtection->reload(section, *this);
    }
}
