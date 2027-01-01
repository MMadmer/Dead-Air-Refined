#include "StdAfx.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "base/ai_space.h"
#include "object/CharacterPhysicsSupport.h"
#include "creature/ai/monsters/ai_monster_squad_manager.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "xrAICore/Navigation/level_graph.h"
#include "creature/cover_evaluators.h"
#include "creature/sound_player.h"
#include "creature/ai/monsters/brains.h"
#include "creature/ai/monsters/monster_brain.h"
#include "creature/ai/monsters/controlled_entity.h"
#include "creature/ai/monsters/anomaly_detector.h"
#include "creature/ai/monsters/monster_cover_manager.h"
#include "creature/ai/monsters/monster_home.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "object/Level.h"
#include "alife/xrServer.h"
#include "item/inventory_item.h"
#include "alife/xrServer_Objects_ALife.h"
#include "creature/ai/monsters/ai_monster_squad.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/control_movement_base.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/creature_kind.h"
#include "base/ai/monsters/monster_velocity_space.h"
#include "creature/ai/monsters/anti_aim_ability.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/control_animation.h"
#include "creature/ai/monsters/control_com_defs.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_manager_custom.h"
#include "creature/ai/monsters/creature_part.h"
#include "creature/ai/monsters/creature_traits.h"
#include "creature/ai/monsters/melee_checker.h"
#include "creature/ai/monsters/monster_aura.h"
#include "creature/ai/monsters/monster_corpse_manager.h"
#include "creature/ai/monsters/monster_corpse_memory.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_enemy_memory.h"
#include "creature/ai/monsters/monster_hit_memory.h"
#include "creature/ai/monsters/monster_morale.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/monsters/monster_sound_memory.h"
#include "creature/ai/monsters/state.h"
#include "object/creature_drive.h"
#include "creature/CustomMonster.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "item/InventoryOwner.h"
#include "creature/movement_manager.h"
#include "object/script_entity.h"
#include "creature/steering_behaviour.h"
#include "player/step_manager.h"
#include "alife/xrServer_Object_Base.h"
#include "creature/ai/monsters/monster_voice.h"
#include "xrCore/Tuning.h"
#include "creature/ai/monsters/monsters_feeling.h"

namespace
{
struct MonstersRules
{
    float melee_rotation_factor, hit_fraction;
    shared_str anti_aim_motion;
    void Read(const Tuning::Section& in)
    {
        in(melee_rotation_factor, "melee_rotation_factor");
        in(hit_fraction, "hit_fraction");
        in(anti_aim_motion, "anti_aim_motion");
    }
};
const Tuning::Table<MonstersRules> g_monsters{"engine_monsters"};

struct RunAttackRules
{
    float far_radius, prepare_radius, prepare_time, attack_radius, update_side_period, prediction_factor,
        max_go_close_time;
    shared_str motion_left, motion_right;
    void Read(const Tuning::Section& in)
    {
        in(far_radius, "far_radius");
        in(prepare_radius, "prepare_radius");
        in(prepare_time, "prepare_time");
        in(attack_radius, "attack_radius");
        in(update_side_period, "update_side_period");
        in(prediction_factor, "prediction_factor");
        in(max_go_close_time, "max_go_close_time");
        in(motion_left, "motion_left");
        in(motion_right, "motion_right");
    }
};
const Tuning::Table<RunAttackRules> g_run_attack{"engine_monsters_run_attack"};
} // namespace

void CBaseMonster::Load(LPCSTR section)
{
    m_section = section;
    m_kind = &creature_kind(m_species, m_section);
    EnemyMemory.init_external(this, m_kind->traits.remembers);
    // load parameters from ".ltx" file
    inherited::Load(section);

    m_head_bone_name = READ_IF_EXISTS(pSettings, r_string, section, "bone_head", usual_head_bone());
    m_left_eye_bone_name = READ_IF_EXISTS(pSettings, r_string, section, "bone_eye_left", 0);
    m_right_eye_bone_name = READ_IF_EXISTS(pSettings, r_string, section, "bone_eye_right", 0);

    m_enemy_cover_evaluator = xr_new<CCoverEvaluatorFarFromEnemy>(&movement().restrictions());
    m_cover_evaluator_close_point = xr_new<CCoverEvaluatorCloseToEnemy>(&movement().restrictions());

    MeleeChecker.load(section);
    Morale.load(section);

    m_pPhysics_support->in_Load(section);

    SetfHealth((float)pSettings->r_u32(section, "Health"));

    if (kind().traits.controllable)
        m_controlled = xr_make_unique<CControlledEntity>(*this);

    settings_load(section);

    for (const CreatureParts::Kind* const part : kind().traits.parts)
        m_parts.push_back(part->make(*this));

    Brain = Brains::make(kind().traits.mind, *this);
    Brain->load(section);

    com_man().take(kind().moves, section);
    control().load(section);
    anim().take(kind().motions, section, !pSettings->line_exist(section, "is_no_fx"));

    m_anomaly_detector->load(section);
    CoverMan->load();

    m_rank = (pSettings->line_exist(section, "rank")) ? int(pSettings->r_u32(section, "rank")) : 0;

    m_melee_rotation_factor =
        READ_IF_EXISTS(pSettings, r_float, section, "Melee_Rotation_Factor", g_monsters->melee_rotation_factor);
    berserk_always = !!READ_IF_EXISTS(pSettings, r_bool, section, "berserk_always", false);

    m_feel_enemy_who_just_hit_max_distance = READ_IF_EXISTS(
        pSettings, r_float, section, "feel_enemy_who_just_hit_max_distance", g_monsters_feeling->just_hit);

    m_feel_enemy_max_distance =
        READ_IF_EXISTS(pSettings, r_float, section, "feel_enemy_max_distance", g_monsters_feeling->at_hand);

    m_feel_enemy_who_made_sound_max_distance = READ_IF_EXISTS(
        pSettings, r_float, section, "feel_enemy_who_made_sound_max_distance", g_monsters_feeling->made_sound);

    const pcstr knowledge = READ_IF_EXISTS(pSettings, r_string, section, "knowledge", "omniscient");
    m_omniscient = xr_strcmp(knowledge, "belief") != 0;
    if (m_omniscient && xr_strcmp(knowledge, "omniscient") != 0)
        Msg("! [%s] knowledge = %s: it is either omniscient or belief", section, knowledge);

    //------------------------------------
    // Steering Behaviour
    //------------------------------------
    float separate_factor = READ_IF_EXISTS(pSettings, r_float, section, "separate_factor", 0.f);
    float separate_range = READ_IF_EXISTS(pSettings, r_float, section, "separate_range", 0.f);

    if ((separate_factor > 0.0001f) && (separate_range > 0.01f))
    {
        m_steer_manager = xr_new<steering_behaviour::manager>();

        m_grouping_behaviour = xr_new<squad_grouping_behaviour>(
            this, Fvector3().set(0.f, 0.f, 0.f), Fvector3().set(0.f, separate_factor, 0.f), separate_range);

        get_steer_manager()->add(xr_new<steering_behaviour::grouping>(m_grouping_behaviour));
    }

    //------------------------------------
    // Auras
    //------------------------------------

    m_psy_aura.load_from_ini(pSettings, section);
    m_radiation_aura.load_from_ini(pSettings, section, true);
    m_fire_aura.load_from_ini(pSettings, section);
    m_base_aura.load_from_ini(pSettings, section);

    //------------------------------------
    // Protections
    //------------------------------------
    has_protections_sect = pSettings->line_exist(section, "protections_sect");
    m_fSkinArmor = 0.f;
    m_fHitFracMonster = g_monsters->hit_fraction;

    if (has_protections_sect)
    {
        const auto protections_sect = pSettings->r_string(section, "protections_sect");
        m_fSkinArmor = pSettings->read_if_exists<float>(protections_sect, "skin_armor", 0.f);
        m_fHitFracMonster =
            pSettings->read_if_exists<float>(protections_sect, "hit_fraction_monster", g_monsters->hit_fraction);
    }

    m_force_anti_aim = false;

    for (const auto& part : m_parts)
        part->load(section);
}

void CBaseMonster::PostLoad(LPCSTR section)
{
    //------------------------------------
    // Atack On Move (AOM) Parameters
    //------------------------------------
    attack_on_move_params_t& aom = m_attack_on_move_params;

    aom.enabled = (READ_IF_EXISTS(pSettings, r_bool, section, "aom_enabled", FALSE)) != 0;
    const RunAttackRules& usual = *g_run_attack;
    aom.far_radius = READ_IF_EXISTS(pSettings, r_float, section, "aom_far_radius", usual.far_radius);
    aom.attack_radius = READ_IF_EXISTS(pSettings, r_float, section, "aom_attack_radius", usual.attack_radius);
    aom.update_side_period =
        READ_IF_EXISTS(pSettings, r_float, section, "aom_update_side_period", usual.update_side_period);
    aom.prediction_factor =
        READ_IF_EXISTS(pSettings, r_float, section, "aom_prediction_factor", usual.prediction_factor);
    aom.prepare_time = READ_IF_EXISTS(pSettings, r_float, section, "aom_prepare_time", usual.prepare_time);
    aom.prepare_radius = READ_IF_EXISTS(pSettings, r_float, section, "aom_prepare_radius", usual.prepare_radius);
    aom.max_go_close_time =
        READ_IF_EXISTS(pSettings, r_float, section, "aom_max_go_close_time", usual.max_go_close_time);

    if (aom.enabled)
    {
        SVelocityParam& velocity_run = move().get_velocity(MonsterMovement::eVelocityParameterRunNormal);

        pcstr attack_on_move_anim_l =
            READ_IF_EXISTS(pSettings, r_string, section, "aom_animation_left", usual.motion_left.c_str());
        anim().AddAnim(eAnimAttackOnRunLeft, attack_on_move_anim_l, -1, &velocity_run, PS_STAND);
        pcstr attack_on_move_anim_r =
            READ_IF_EXISTS(pSettings, r_string, section, "aom_animation_right", usual.motion_right.c_str());
        anim().AddAnim(eAnimAttackOnRunRight, attack_on_move_anim_r, -1, &velocity_run, PS_STAND);
    }

    //------------------------------------
    // Anti-Aim ability
    //------------------------------------
    if (pSettings->line_exist(section, "anti_aim_effectors"))
    {
        SVelocityParam& velocity_stand = move().get_velocity(MonsterMovement::eVelocityParameterStand);

        m_anti_aim = xr_new<anti_aim_ability>(this);
        control().add(m_anti_aim, ControlCom::eAntiAim);

        pcstr anti_aim_animation =
            READ_IF_EXISTS(pSettings, r_string, section, "anti_aim_animation", g_monsters->anti_aim_motion.c_str());
        anim().AddAnim(eAnimAntiAimAbility, anti_aim_animation, -1, &velocity_stand, PS_STAND);
        m_anti_aim->load_from_ini(pSettings, section);
    }
}

steering_behaviour::manager* CBaseMonster::get_steer_manager()
{
    VERIFY(m_steer_manager);
    return m_steer_manager;
}

// if sound is absent just do not load that one
#define LOAD_SOUND(sound_name, _type, _prior, _mask, _int_type)                                                     \
    if (pSettings->line_exist(section, sound_name))                                                                 \
        sound().add(pSettings->r_string(section, sound_name), g_monster_voice->variants, _type, _prior, u32(_mask), \
            _int_type, m_head_bone_name);

void CBaseMonster::reload(LPCSTR section)
{
    CCustomMonster::reload(section);
    CStepManager::reload(section);
    CInventoryOwner::reload(section);
    movement().reload(section);

    // load base sounds
    LOAD_SOUND("sound_idle", SOUND_TYPE_MONSTER_TALKING, g_monster_voice->idle, MonsterSound::eBaseChannel,
        MonsterSound::eMonsterSoundIdle);
    LOAD_SOUND("sound_distant_idle", SOUND_TYPE_MONSTER_TALKING, g_monster_voice->distant_idle,
        MonsterSound::eBaseChannel, MonsterSound::eMonsterSoundIdleDistant);
    LOAD_SOUND("sound_eat", SOUND_TYPE_MONSTER_TALKING, g_monster_voice->eat, MonsterSound::eBaseChannel,
        MonsterSound::eMonsterSoundEat);
    LOAD_SOUND("sound_aggressive", SOUND_TYPE_MONSTER_ATTACKING, g_monster_voice->aggressive,
        MonsterSound::eBaseChannel, MonsterSound::eMonsterSoundAggressive);
    LOAD_SOUND("sound_attack_hit", SOUND_TYPE_MONSTER_ATTACKING, g_monster_voice->attack_hit,
        MonsterSound::eCaptureAllChannels, MonsterSound::eMonsterSoundAttackHit);
    LOAD_SOUND("sound_take_damage", SOUND_TYPE_MONSTER_INJURING, g_monster_voice->take_damage,
        MonsterSound::eCaptureAllChannels, MonsterSound::eMonsterSoundTakeDamage);
    LOAD_SOUND("sound_strike", SOUND_TYPE_MONSTER_ATTACKING, g_monster_voice->strike,
        MonsterSound::eChannelIndependent, MonsterSound::eMonsterSoundStrike);
    LOAD_SOUND("sound_die", SOUND_TYPE_MONSTER_DYING, g_monster_voice->die,
        MonsterSound::eCaptureAllChannels, MonsterSound::eMonsterSoundDie);
    LOAD_SOUND("sound_die_in_anomaly", SOUND_TYPE_MONSTER_DYING, g_monster_voice->die_in_anomaly,
        MonsterSound::eCaptureAllChannels, MonsterSound::eMonsterSoundDieInAnomaly);
    LOAD_SOUND("sound_threaten", SOUND_TYPE_MONSTER_ATTACKING, g_monster_voice->threaten,
        MonsterSound::eBaseChannel, MonsterSound::eMonsterSoundThreaten);
    LOAD_SOUND("sound_steal", SOUND_TYPE_MONSTER_STEP, g_monster_voice->steal, MonsterSound::eBaseChannel,
        MonsterSound::eMonsterSoundSteal);
    LOAD_SOUND("sound_panic", SOUND_TYPE_MONSTER_STEP, g_monster_voice->panic, MonsterSound::eBaseChannel,
        MonsterSound::eMonsterSoundPanic);

    control().reload(section);

    // load monster type
    m_monster_type = eMonsterTypeUniversal;
    if (pSettings->line_exist(section, "monster_type"))
    {
        if (xr_strcmp(pSettings->r_string(section, "monster_type"), "indoor") == 0)
            m_monster_type = eMonsterTypeIndoor;
        else if (xr_strcmp(pSettings->r_string(section, "monster_type"), "outdoor") == 0)
            m_monster_type = eMonsterTypeOutdoor;
    }

    Home->load("home");

    // save panic_threshold
    m_default_panic_threshold = m_panic_threshold;

    for (const auto& part : m_parts)
        part->reload();
}

void CBaseMonster::reinit()
{
    inherited::reinit();
    CInventoryOwner::reinit();

    EnemyMemory.clear();
    SoundMemory.clear();
    CorpseMemory.clear();
    HitMemory.clear();

    EnemyMan.reinit();
    CorpseMan.reinit();

    Brain->reinit();

    Morale.reinit();

    m_bDamaged = false;
    m_bAngry = false;
    m_bAggressive = false;
    m_bSleep = false;
    m_bRunTurnLeft = false;
    m_bRunTurnRight = false;

    state_invisible = false;

    m_force_real_speed = false;
    m_script_processing_active = false;

    if (m_controlled)
        m_controlled->on_reinit();

    ignore_collision_hit = false;
    m_bumps_lightly_until = 0;

    control().reinit();
    com_man().load_moves(cNameSect());
    control().animation().learn_strikes();

    m_anomaly_detector->reinit();

    m_skip_transfer_enemy = false;

    MeleeChecker.init_attack();
    MeleeChecker.learn_reach();

    time_berserk_start = 0;

    m_prev_sound_type = MonsterSound::eMonsterSoundIdle;

    m_offset_from_leader_chosen_tick = 0;
    m_offset_from_leader = Fvector().set(0.f, 0.f, 0.f);

    m_action_target_node = u32(-1);

    m_first_tick_enemy_inaccessible = 0;
    m_last_tick_enemy_inaccessible = 0;
    m_first_tick_object_not_at_home = 0;

    anim().clear_override_animation();

    for (const auto& part : m_parts)
        part->reinit();
}

bool CBaseMonster::net_Spawn(CSE_Abstract* DC)
{
    if (!inherited::net_Spawn(DC))
        return (FALSE);

    CSE_Abstract* e = (CSE_Abstract*)(DC);
    R_ASSERT2(ai().get_level_graph() && ai().get_cross_table() && ai().level_graph().level_id() != GameGraph::_LEVEL_ID(-1),
        "There is no AI-Map, level graph, cross table, or graph is not compiled into the game graph!");
    monster_squad().register_member(this);
    settings_overrides();

    CInventoryOwner::SetMonsterCommunity();

    if (GetScriptControl())
    {
        m_control_manager->animation().reset_data();
        ProcessScripts();
    }
    m_pPhysics_support->in_NetSpawn(e);
    drive().spawned();

    control().update_frame();
    control().update_schedule();

    for (const auto& part : m_parts)
        part->on_spawn(*e);

    return (TRUE);
}

void CBaseMonster::net_Destroy()
{
    for (const auto& part : m_parts)
        part->on_destroy();

    // функция должена быть вызвана перед inherited
    if (m_controlled)
        m_controlled->on_destroy();
    if (Brain)
        Brain->critical_finalize();

    inherited::net_Destroy();
    CInventoryOwner::net_Destroy();

    m_pPhysics_support->in_NetDestroy();

    monster_squad().remove_member(this);
}

#define READ_SETTINGS(var, name, method, ltx, section) \
    {                                                  \
        if (ltx == pSettings)                          \
            var = ltx->method(section, name);          \
        else if (ltx->line_exist(section, name))       \
            var = ltx->method(section, name);          \
    \
}

void CBaseMonster::settings_read(CInifile const* ini, LPCSTR section, SMonsterSettings& data)
{
    READ_SETTINGS(data.m_fSoundThreshold, "SoundThreshold", r_float, ini, section);

    if (kind().traits.charges)
    {
        READ_SETTINGS(data.m_run_attack_path_dist, "RunAttack_PathDistance", r_float, ini, section);
        READ_SETTINGS(data.m_run_attack_start_dist, "RunAttack_StartDistance", r_float, ini, section);
    }

    READ_SETTINGS(data.m_dwDayTimeBegin, "DayTime_Begin", r_u32, ini, section);
    READ_SETTINGS(data.m_dwDayTimeEnd, "DayTime_End", r_u32, ini, section);

    READ_SETTINGS(data.m_fDistToCorpse, "distance_to_corpse", r_float, ini, section);
    READ_SETTINGS(data.satiety_threshold, "satiety_threshold", r_float, ini, section);

    READ_SETTINGS(data.m_fDamagedThreshold, "DamagedThreshold", r_float, ini, section);

    READ_SETTINGS(data.m_dwIdleSndDelay, "idle_sound_delay", r_u32, ini, section);
    READ_SETTINGS(data.m_dwEatSndDelay, "eat_sound_delay", r_u32, ini, section);
    READ_SETTINGS(data.m_dwAttackSndDelay, "attack_sound_delay", r_u32, ini, section);

    READ_SETTINGS(data.m_dwDistantIdleSndDelay, "distant_idle_sound_delay", r_u32, ini, section);
    READ_SETTINGS(data.m_fDistantIdleSndRange, "distant_idle_sound_range", r_float, ini, section);

    READ_SETTINGS(data.m_fEatFreq, "eat_freq", r_float, ini, section);
    READ_SETTINGS(data.m_fEatSlice, "eat_slice", r_float, ini, section);
    READ_SETTINGS(data.m_fEatSliceWeight, "eat_slice_weight", r_float, ini, section);

    READ_SETTINGS(data.m_legs_number, "LegsCount", r_u8, ini, section);
    READ_SETTINGS(data.m_max_hear_dist, "max_hear_dist", r_float, ini, section);

    // Load attack postprocess
    if (ini->line_exist(section, "attack_effector"))
    {
        LPCSTR ppi_section = ini->r_string(section, "attack_effector");
        SPPInfo& ppi = data.m_attack_effector.ppi;

        READ_SETTINGS(ppi.duality.h, "duality_h", r_float, ini, ppi_section);
        READ_SETTINGS(ppi.duality.v, "duality_v", r_float, ini, ppi_section);
        READ_SETTINGS(ppi.gray, "gray", r_float, ini, ppi_section);
        READ_SETTINGS(ppi.blur, "blur", r_float, ini, ppi_section);
        READ_SETTINGS(ppi.noise.intensity, "noise_intensity", r_float, ini, ppi_section);
        READ_SETTINGS(ppi.noise.grain, "noise_grain", r_float, ini, ppi_section);
        READ_SETTINGS(ppi.noise.fps, "noise_fps", r_float, ini, ppi_section);

        VERIFY(!fis_zero(ppi.noise.fps));

        if (ini->line_exist(ppi_section, "color_base"))
            scan(ini->r_string(ppi_section, "color_base"), ppi.color_base.r, ',', ppi.color_base.g, ',', ppi.color_base.b);
        if (ini->line_exist(ppi_section, "color_gray"))
            scan(ini->r_string(ppi_section, "color_gray"), ppi.color_gray.r, ',', ppi.color_gray.g, ',', ppi.color_gray.b);
        if (ini->line_exist(ppi_section, "color_add"))
            scan(ini->r_string(ppi_section, "color_add"), ppi.color_add.r, ',', ppi.color_add.g, ',', ppi.color_add.b);

        READ_SETTINGS(data.m_attack_effector.time, "time", r_float, ini, ppi_section);
        READ_SETTINGS(data.m_attack_effector.time_attack, "time_attack", r_float, ini, ppi_section);
        READ_SETTINGS(data.m_attack_effector.time_release, "time_release", r_float, ini, ppi_section);

        READ_SETTINGS(data.m_attack_effector.ce_time, "ce_time", r_float, ini, ppi_section);
        READ_SETTINGS(data.m_attack_effector.ce_amplitude, "ce_amplitude", r_float, ini, ppi_section);
        READ_SETTINGS(data.m_attack_effector.ce_period_number, "ce_period_number", r_float, ini, ppi_section);
        READ_SETTINGS(data.m_attack_effector.ce_power, "ce_power", r_float, ini, ppi_section);
    }
}

void CBaseMonster::settings_load(LPCSTR section)
{
    SMonsterSettings data;

    settings_read(pSettings, section, data);

    u32 crc = crc32(&data, sizeof(SMonsterSettings));
    m_base_settings.create(crc, 1, &data);
}

void CBaseMonster::settings_overrides()
{
    SMonsterSettings* data;
    data = *m_base_settings;

    if (spawn_ini() && spawn_ini()->section_exist("settings_overrides"))
    {
        settings_read(spawn_ini(), "settings_overrides", (*data));
    }

    u32 crc = crc32(data, sizeof(SMonsterSettings));
    m_current_settings.create(crc, 1, data);
}

void CBaseMonster::on_before_sell(CInventoryItem* item)
{
    // since there can be only single item in the monster inventory
    CSE_Abstract* object = Level().Server->ID_to_entity(item->object().ID());
    VERIFY(object);
    CSE_ALifeObject* alife_object = smart_cast<CSE_ALifeObject*>(object);
    if (alife_object)
        alife_object->m_flags.set(CSE_ALifeObject::flCanSave, TRUE);
}

void CBaseMonster::load_critical_wound_bones()
{
    // animation does not exist - no bones loaded
    if (pSettings->line_exist(cNameSect(), "critical_wound_anim_head"))
    {
        fill_bones_body_parts("critical_wound_bones_head", critical_wound_type_head);
        m_critical_wound_anim_head = pSettings->r_string(cNameSect(), "critical_wound_anim_head");
    }

    if (pSettings->line_exist(cNameSect(), "critical_wound_anim_torso"))
    {
        fill_bones_body_parts("critical_wound_bones_torso", critical_wound_type_torso);
        m_critical_wound_anim_torso = pSettings->r_string(cNameSect(), "critical_wound_anim_torso");
    }

    if (pSettings->line_exist(cNameSect(), "critical_wound_anim_legs"))
    {
        fill_bones_body_parts("critical_wound_bones_legs", critical_wound_type_legs);
        m_critical_wound_anim_legs = pSettings->r_string(cNameSect(), "critical_wound_anim_legs");
    }
}

void CBaseMonster::fill_bones_body_parts(LPCSTR body_part, CriticalWoundType wound_type)
{
    LPCSTR body_parts_section = pSettings->r_string(cNameSect(), body_part);

    IKinematics* kinematics = smart_cast<IKinematics*>(Visual());
    VERIFY(kinematics);

    CInifile::Sect& body_part_section = pSettings->r_section(body_parts_section);
    auto I = body_part_section.Data.cbegin();
    auto E = body_part_section.Data.cend();
    for (; I != E; ++I)
        m_bones_body_parts.insert_or_assign(kinematics->LL_BoneID((*I).first), u32(wound_type));
}
