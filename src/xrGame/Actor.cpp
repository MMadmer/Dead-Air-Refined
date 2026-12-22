#include "pch_script.h"
#include "Actor_Flags.h"
#include "HUDManager.h"

#ifdef DEBUG
#include "PHDebug.h"
#endif // DEBUG

#include "alife_space.h"
#include "Hit.h"
#include "PHDestroyable.h"
#include "Car.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "CameraLook.h"
#include "CameraFirstEye.h"
#include "EffectorFall.h"
#include "EffectorBobbing.h"
#include "ActorEffector.h"
#include "EffectorZoomInertion.h"
#include "SleepEffector.h"
#include "character_info.h"
#include "CustomOutfit.h"
#include "ActorCondition.h"
#include "UIGameCustom.h"
#include "xrPhysics/matrix_utils.h"
#include "clsid_game.h"
#include "game_cl_base_weapon_usage_statistic.h"
#include "Grenade.h"
#include "Torch.h"

// breakpoints
#include "xrEngine/xr_input.h"
//
#include "Actor.h"
#include "ActorAnimation.h"
#include "actor_anim_defs.h"
#include "HudItem.h"
#include "ai_sounds.h"
#include "ai_space.h"
#include "alife_simulator.h"
#include "alife_object_registry.h"
#include "Bolt.h"
#include "trade.h"
#include "Inventory.h"

#include "Level.h"
#include "GamePersistent.h"
#include "game_cl_base.h"
#include "game_cl_single.h"
#include "xrMessages.h"
#include "xrCDB/Intersect.hpp"

#include "alife_registry_wrappers.h"
#include "Include/xrRender/Kinematics.h"
#include "Artefact.h"
#include "CharacterPhysicsSupport.h"
#include "material_manager.h"
#include "xrPhysics/IColisiondamageInfo.h"
#include "ui/UIMainIngameWnd.h"
#include "ui/UIArtefactPanel.h"
#include "map_manager.h"
#include "GametaskManager.h"
#include "actor_memory.h"
#include "script_game_object.h"
#include "game_object_space.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "InventoryBox.h"
#include "location_manager.h"
#include "player_hud.h"
#include "ui/UIDamageIndicator.h"
#include "da_snow_deformers.h"
#include "da_ice_game.h"
#include "da_script_cam.h"
#include "da_water_actor.h"
#include "PHMovementControl.h"
#include "xrEngine/xr_ioconsole.h"
#include "ai/monsters/basemonster/base_monster.h"

#include "Include/xrRender/UIRender.h"

#include "xrAICore/Navigation/ai_object_location.h"
#include "ui/UIMotionIcon.h"
#include "ui/UIActorMenu.h"
#include "ActorHelmet.h"
#include "ui/UIDragDropReferenceList.h"
#include "xrCore/xr_token.h"
#include "xrCommon/xr_hash_map.h"

#include "xrEngine/Rain.h"

//Alundaio
#include "script_hit.h"
//-Alundaio

//const u32 patch_frames = 50;
//const float respawn_delay = 1.f;
//const float respawn_auto = 7.f;

constexpr float default_feedback_duration = 0.2f;

namespace
{
xr_flat_hash_map<const CActor*, float> actorAdrenalineTimes;
xr_flat_hash_map<u16, SActorAdrenalineSaveState> stagedActorAdrenalineTimes;

u32 actor_section_checksum(pcstr section)
{
    return crc32(section, static_cast<u32>(xr_strlen(section)));
}

struct SprintGearFactors
{
    float weapon{};
    float outfit{};
};

// Runtime-only factors preserve the actor layout used by legacy saves and native addons.
xr_flat_hash_map<const CActor*, SprintGearFactors> actorSprintGearFactors;
xr_flat_hash_map<const CActor*, CActor::MovementTuning> actorMovementTuning;
xr_flat_hash_map<const CActor*, bool> actorKickModes;
}

extern int g_first_person_death;

string32 ACTOR_DEFS::g_quick_use_slots[4] = {};
// skeleton

Flags32 psActorFlags =
{
    AF_GODMODE_RT |
    AF_AUTOPICKUP |
    AF_RUN_BACKWARD |
    AF_IMPORTANT_SAVE |
    AF_MULTI_ITEM_PICKUP |
    AF_USE_TRACERS
};

float psLookIntensityMin  = 15.f;
float psLookIntensityMax  = 60.f;
float psLookIntensityStep = 0.7f;

float psCursorIntensityMin  = 5.f;
float psCursorIntensityMax  = 15.f;
float psCursorIntensityStep = 0.5f;

int psActorSleepTime = 1;

CActor::CActor() : CEntityAlive(), current_ik_cam_shift(0)
{
    encyclopedia_registry = xr_new<CEncyclopediaRegistryWrapper>();
    game_news_registry = xr_new<CGameNewsRegistryWrapper>();

    // Cameras
    cameras[eacFirstEye] = xr_new<CCameraFirstEye>(this);
    cameras[eacFirstEye]->Load("actor_firsteye_cam");

    if (strstr(Core.Params, "-psp"))
        psActorFlags.set(AF_PSP, TRUE);
    else
        psActorFlags.set(AF_PSP, FALSE);

    if (psActorFlags.test(AF_PSP))
    {
        cameras[eacLookAt] = xr_new<CCameraLook2>(this);
        cameras[eacLookAt]->Load("actor_look_cam_psp");
    }
    else
    {
        cameras[eacLookAt] = xr_new<CCameraLook>(this);
        cameras[eacLookAt]->Load("actor_look_cam");
    }
    cameras[eacFreeLook] = xr_new<CCameraLook>(this);
    cameras[eacFreeLook]->Load("actor_free_cam");
    cameras[eacFixedLookAt] = xr_new<CCameraFixedLook>(this);
    cameras[eacFixedLookAt]->Load("actor_look_cam");

    cam_active = eacFirstEye;
    fPrevCamPos = 0.0f;
    vPrevCamDir.set(0.f, 0.f, 1.f);
    fCurAVelocity = 0.0f;
    // эффекторы
    pCamBobbing = nullptr;

    r_torso.yaw = 0;
    r_torso.pitch = 0;
    r_torso.roll = 0;
    r_torso_tgt_roll = 0;
    r_model_yaw = 0;
    r_model_yaw_delta = 0;
    r_model_yaw_dest = 0;
    m_legs_cycle_phase = 0.f;
    m_legs_cycle_phase_time = 0;

    b_DropActivated = 0;
    f_DropPower = 0.f;

    m_fRunFactor = 2.f;
    m_fCrouchFactor = 0.2f;
    m_fClimbFactor = 1.f;
    m_fCamHeightFactor = 0.87f;

    m_fFallTime = s_fFallTime;
    m_bAnimTorsoPlayed = false;

    m_pPhysicsShell = nullptr;

    m_fFeelGrenadeRadius = 10.0f;
    m_fFeelGrenadeTime = 1.0f;

    m_holder = nullptr;
    m_holderID = u16(-1);

#ifdef DEBUG
    Device.seqRender.Add(this, REG_PRIORITY_LOW);
#endif

    //разрешить использование пояса в inventory
    inventory().SetBeltUseful(true);

    m_pPersonWeLookingAt = nullptr;
    m_pVehicleWeLookingAt = nullptr;
    m_pObjectWeLookingAt = nullptr;
    m_bPickupMode = false;

    pStatGraph = nullptr;

    m_pActorEffector = nullptr;

    SetZoomAimingMode(false);

    m_fSprintFactor = 4.f;

    // hFriendlyIndicator.create(FVF::F_LIT,RCache.Vertex.Buffer(),RCache.QuadIB);

    m_pUsableObject = nullptr;

    m_anims = xr_new<SActorMotions>();
    //Alundaio: Needed for car
    m_vehicle_anims = xr_new<SActorVehicleAnims>();
    //-Alundaio
    m_entity_condition = nullptr;
    m_iLastHitterID = u16(-1);
    m_iLastHittingWeaponID = u16(-1);
    m_statistic_manager = nullptr;
    //-----------------------------------------------------------------------------------
    m_memory = GEnv.isDedicatedServer ? nullptr : xr_new<CActorMemory>(this);
    m_bOutBorder = false;
    m_hit_probability = 1.f;
    m_feel_touch_characters = 0;
    //-----------------------------------------------------------------------------------
    m_dwILastUpdateTime = 0;

    m_location_manager = xr_new<CLocationManager>(this);
    m_block_sprint_counter = 0;

    m_disabled_hitmarks = false;
    m_inventory_disabled = false;

    // Alex ADD: for smooth crouch fix
    CurrentHeight = -1.f;
}

CActor::~CActor()
{
    drop_shadow_caster();
    m_fall_roll.active = false;
    m_fall_roll.restore_frames = -1;

    actorAdrenalineTimes.erase(this);
    actorSprintGearFactors.erase(this);
    actorMovementTuning.erase(this);
    actorKickModes.erase(this);

    xr_delete(m_location_manager);
    xr_delete(m_memory);

    xr_delete(encyclopedia_registry);
    xr_delete(game_news_registry);
#ifdef DEBUG
    Device.seqRender.Remove(this);
#endif
    // xr_delete(Weapons);
    for (auto& camera : cameras)
        xr_delete(camera);

    m_HeavyBreathSnd.destroy();
    m_BloodSnd.destroy();
    m_DangerSnd.destroy();

    xr_delete(m_pActorEffector);

    xr_delete(m_pPhysics_support);

    xr_delete(m_anims);
    //Alundaio: For car
    xr_delete(m_vehicle_anims);
    //-Alundaio
}

void CActor::reinit()
{
    EndKick();
    RequestInfiniteBoltRestock();
    character_physics_support()->movement()->CreateCharacter();
    character_physics_support()->movement()->SetPhysicsRefObject(this);
    CEntityAlive::reinit();
    CInventoryOwner::reinit();

    character_physics_support()->in_Init();
    material().reinit();

    m_pUsableObject = nullptr;
    if (!GEnv.isDedicatedServer)
        memory().reinit();

    set_input_external_handler(nullptr);
    m_time_lock_accel = 0;
}

void CActor::reload(LPCSTR section)
{
    CEntityAlive::reload(section);
    CInventoryOwner::reload(section);
    material().reload(section);
    CStepManager::reload(section);
    if (!GEnv.isDedicatedServer)
        memory().reload(section);
    m_location_manager->reload(section);
}
void set_box(LPCSTR section, CPHMovementControl& mc, u32 box_num)
{
    Fbox bb;
    Fvector vBOX_center, vBOX_size;
    // m_PhysicMovementControl: BOX
    string64 buff, buff1;
    strconcat(sizeof(buff), buff, "ph_box", xr_itoa(box_num, buff1, 10), "_center");
    vBOX_center = pSettings->r_fvector3(section, buff);
    strconcat(sizeof(buff), buff, "ph_box", xr_itoa(box_num, buff1, 10), "_size");
    vBOX_size = pSettings->r_fvector3(section, buff);
    bb.set(vBOX_center, vBOX_center);
    bb.grow(vBOX_size);
    mc.SetBox(box_num, bb);
}
void CActor::Load(LPCSTR section)
{
    // Msg						("Loading actor: %s",section);
    inherited::Load(section);
    material().Load(section);
    CInventoryOwner::Load(section);
    m_location_manager->Load(section);

    if (GameID() == eGameIDSingle)
        OnDifficultyChanged();
    //////////////////////////////////////////////////////////////////////////
    ISpatial* self = smart_cast<ISpatial*>(this);
    if (self)
    {
        self->GetSpatialData().type |= STYPE_VISIBLEFORAI;
        self->GetSpatialData().type &= ~STYPE_REACTTOSOUND;
    }
    //////////////////////////////////////////////////////////////////////////

    // m_PhysicMovementControl: General
    // m_PhysicMovementControl->SetParent		(this);

    /*
    Fbox	bb;Fvector	vBOX_center,vBOX_size;
    // m_PhysicMovementControl: BOX
    vBOX_center= pSettings->r_fvector3	(section,"ph_box2_center"	);
    vBOX_size	= pSettings->r_fvector3	(section,"ph_box2_size"		);
    bb.set	(vBOX_center,vBOX_center); bb.grow(vBOX_size);
    character_physics_support()->movement()->SetBox		(2,bb);

    // m_PhysicMovementControl: BOX
    vBOX_center= pSettings->r_fvector3	(section,"ph_box1_center"	);
    vBOX_size	= pSettings->r_fvector3	(section,"ph_box1_size"		);
    bb.set	(vBOX_center,vBOX_center); bb.grow(vBOX_size);
    character_physics_support()->movement()->SetBox		(1,bb);

    // m_PhysicMovementControl: BOX
    vBOX_center= pSettings->r_fvector3	(section,"ph_box0_center"	);
    vBOX_size	= pSettings->r_fvector3	(section,"ph_box0_size"		);
    bb.set	(vBOX_center,vBOX_center); bb.grow(vBOX_size);
    character_physics_support()->movement()->SetBox		(0,bb);
    */

    //// m_PhysicMovementControl: Foots
    // Fvector	vFOOT_center= pSettings->r_fvector3	(section,"ph_foot_center"	);
    // Fvector	vFOOT_size	= pSettings->r_fvector3	(section,"ph_foot_size"		);
    // bb.set	(vFOOT_center,vFOOT_center); bb.grow(vFOOT_size);
    ////m_PhysicMovementControl->SetFoots	(vFOOT_center,vFOOT_size);

    // m_PhysicMovementControl: Crash speed and mass
    float cs_min = pSettings->r_float(section, "ph_crash_speed_min");
    float cs_max = pSettings->r_float(section, "ph_crash_speed_max");
    float mass = pSettings->r_float(section, "ph_mass");
    character_physics_support()->movement()->SetCrashSpeeds(cs_min, cs_max);
    character_physics_support()->movement()->SetMass(mass);
    if (pSettings->line_exist(section, "stalker_restrictor_radius"))
        character_physics_support()->movement()->SetActorRestrictorRadius(
            rtStalker, pSettings->r_float(section, "stalker_restrictor_radius"));
    if (pSettings->line_exist(section, "stalker_small_restrictor_radius"))
        character_physics_support()->movement()->SetActorRestrictorRadius(
            rtStalkerSmall, pSettings->r_float(section, "stalker_small_restrictor_radius"));
    if (pSettings->line_exist(section, "medium_monster_restrictor_radius"))
        character_physics_support()->movement()->SetActorRestrictorRadius(
            rtMonsterMedium, pSettings->r_float(section, "medium_monster_restrictor_radius"));
    character_physics_support()->movement()->Load(section);

    set_box(section, *character_physics_support()->movement(), 2);
    set_box(section, *character_physics_support()->movement(), 1);
    set_box(section, *character_physics_support()->movement(), 0);

    m_fWalkAccel = pSettings->r_float(section, "walk_accel");
    m_fJumpSpeed = pSettings->r_float(section, "jump_speed");
    m_fRunFactor = pSettings->r_float(section, "run_coef");
    m_fRunBackFactor = pSettings->r_float(section, "run_back_coef");
    m_fWalkBackFactor = pSettings->r_float(section, "walk_back_coef");
    m_fCrouchFactor = pSettings->r_float(section, "crouch_coef");

    // Landing roll: two numbers, two effects. The damage reduction is the share of the peak
    // landing force a parkour roll takes off a stiff landing - 0.43, the force-plate result from
    // 0.75 m (Puddle and Maulder 2013) - applied to the loss above the threshold. The threshold
    // raise is the share by which the no-damage landing speed grows: 0.375 of ph_crash_speed_min
    // (Dead Air's 13 m/s becomes 17.9, a fall of some sixteen metres instead of nine). Scaling the
    // speed itself by (1 - 0.43) did both at once and made a roof jump free: the no-damage speed
    // went to 22.8 m/s, a 26 m drop. Duration and the forward speed profile follow the measured
    // roll: ~0.35 s of ground contact plus the rise, 2.6 m/s forward at the end of contact, some
    // two metres covered.
    m_fall_roll.damage_reduction = READ_IF_EXISTS(pSettings, r_float, section, "fall_roll_damage_reduction", 0.43f);
    clamp(m_fall_roll.damage_reduction, 0.f, 0.95f);
    m_fall_roll.threshold_raise = READ_IF_EXISTS(pSettings, r_float, section, "fall_roll_threshold_raise", 0.375f);
    clamp(m_fall_roll.threshold_raise, 0.f, 2.f);
    m_fall_roll.duration = READ_IF_EXISTS(pSettings, r_float, section, "fall_roll_time", 1.2f);
    clamp(m_fall_roll.duration, 0.3f, 3.f);
    m_fall_roll.speed_start = READ_IF_EXISTS(pSettings, r_float, section, "fall_roll_speed_start", 2.6f);
    m_fall_roll.speed_end = READ_IF_EXISTS(pSettings, r_float, section, "fall_roll_speed_end", 1.0f);
    m_fall_roll.yaw_sens = READ_IF_EXISTS(pSettings, r_float, section, "fall_roll_yaw_sensitivity", 0.25f);
    clamp(m_fall_roll.yaw_sens, 0.f, 1.f);
    // The roll's own sound (fall_roll_snd, 2D like the heavy breath): the tumble of the body
    // and the gear, played once as the roll begins. Created on first use, see StartFallRoll.
    m_fall_roll_snd_name = READ_IF_EXISTS(pSettings, r_string, section, "fall_roll_snd", "actor\\fall_roll");
    m_fClimbFactor = pSettings->r_float(section, "climb_coef");
    m_fSprintFactor = pSettings->r_float(section, "sprint_koef");
    m_fBreath = READ_IF_EXISTS(pSettings, r_float, section, "breath_koef", 0.2f);

    {
        // Optional movement tuning; absent keys keep the historical hardcoded values.
        CActor::MovementTuning tuning;
        tuning.legacy_weight_divisor =
            READ_IF_EXISTS(pSettings, r_float, section, "sprint_weight_divisor", tuning.legacy_weight_divisor);
        tuning.legacy_penalty_cap =
            READ_IF_EXISTS(pSettings, r_float, section, "sprint_weight_penalty_max", tuning.legacy_penalty_cap);
        tuning.gear_penalty_cap =
            READ_IF_EXISTS(pSettings, r_float, section, "sprint_gear_penalty_max", tuning.gear_penalty_cap);
        tuning.sprint_floor = READ_IF_EXISTS(pSettings, r_float, section, "sprint_koef_min", tuning.sprint_floor);
        tuning.overweight_rate =
            READ_IF_EXISTS(pSettings, r_float, section, "overweight_slowdown_rate", tuning.overweight_rate);
        tuning.overweight_cap =
            READ_IF_EXISTS(pSettings, r_float, section, "overweight_slowdown_max", tuning.overweight_cap);
        tuning.overweight_speed_floor =
            READ_IF_EXISTS(pSettings, r_float, section, "overweight_speed_min", tuning.overweight_speed_floor);

        // A zero divisor would divide by zero; the rest only have to stay finite and
        // non-negative. Bad values fall back to the default instead of killing the game -
        // this is mod data, and the section is re-read on every outfit change.
        const auto sane = [](float value, float fallback, bool nonzero = false) {
            if (!std::isfinite(value) || value < 0.f || (nonzero && fis_zero(value)))
                return fallback;
            return value;
        };
        tuning.legacy_weight_divisor = sane(tuning.legacy_weight_divisor, 10.f, true);
        tuning.legacy_penalty_cap = sane(tuning.legacy_penalty_cap, 0.5f);
        tuning.gear_penalty_cap = sane(tuning.gear_penalty_cap, 1.5f);
        tuning.sprint_floor = sane(tuning.sprint_floor, 0.3f);
        tuning.overweight_rate = sane(tuning.overweight_rate, 0.0015f);
        tuning.overweight_cap = sane(tuning.overweight_cap, 1.0f);
        tuning.overweight_speed_floor = sane(tuning.overweight_speed_floor, 0.3f);
        actorMovementTuning.insert_or_assign(this, tuning);
    }

    const bool hasSprintWeaponFactor = pSettings->line_exist(section, "sprint_weapon_koef");
    const bool hasSprintOutfitFactor = pSettings->line_exist(section, "sprint_outfit_koef");
    R_ASSERT3(hasSprintWeaponFactor == hasSprintOutfitFactor,
        "Sprint gear coefficients must be defined together", section);
    if (hasSprintWeaponFactor)
    {
        SprintGearFactors sprintGearFactors;
        sprintGearFactors.weapon = pSettings->r_float(section, "sprint_weapon_koef");
        sprintGearFactors.outfit = pSettings->r_float(section, "sprint_outfit_koef");
        R_ASSERT3(std::isfinite(sprintGearFactors.weapon) && sprintGearFactors.weapon >= 0.f,
            "Invalid sprint gear coefficient", "sprint_weapon_koef");
        R_ASSERT3(std::isfinite(sprintGearFactors.outfit) && sprintGearFactors.outfit >= 0.f,
            "Invalid sprint gear coefficient", "sprint_outfit_koef");
        actorSprintGearFactors.insert_or_assign(this, sprintGearFactors);
    }
    else
    {
        actorSprintGearFactors.erase(this);
    }

    m_fWalk_StrafeFactor = READ_IF_EXISTS(pSettings, r_float, section, "walk_strafe_coef", 1.0f);
    m_fRun_StrafeFactor = READ_IF_EXISTS(pSettings, r_float, section, "run_strafe_coef", 1.0f);

    m_fZoomInertion = 0.f;
    m_fRecoilCoeff = 1.f;

    m_fCamHeightFactor = pSettings->r_float(section, "camera_height_factor");
    character_physics_support()->movement()->SetJumpUpVelocity(m_fJumpSpeed);
    float AirControlParam = pSettings->r_float(section, "air_control_param");
    character_physics_support()->movement()->SetAirControlParam(AirControlParam);

    m_fPickupInfoRadius = pSettings->r_float(section, "pickup_info_radius");

    m_fFeelGrenadeRadius = pSettings->read_if_exists<float>(section, "feel_grenade_radius", 10.0f);
    m_fFeelGrenadeTime = pSettings->read_if_exists<float>(section, "feel_grenade_time", 1.0f);
    m_fFeelGrenadeTime *= 1000.0f;

    character_physics_support()->in_Load(section);

    if (!GEnv.isDedicatedServer)
    {
        string256 buf;

        cpcstr hit_snd_sect = pSettings->r_string(section, "hit_sounds");
        for (int hit_type = 0; hit_type < (int)ALife::eHitTypeMax; ++hit_type)
        {

            cpcstr hit_name = ALife::g_cafHitType2String((ALife::EHitType)hit_type);
            pcstr hit_snds = READ_IF_EXISTS(pSettings, r_string, hit_snd_sect, hit_name, "");

            // Older Dead Air configs use the regular strike sounds for physical impacts.
            if (!hit_snds[0] && hit_type == ALife::eHitTypePhysicStrike)
                hit_snds = READ_IF_EXISTS(pSettings, r_string, hit_snd_sect, "strike", "");

            const int cnt = _GetItemCount(hit_snds);
#ifndef MASTER_GOLD
            if (cnt == 0)
            {
                Msg("~ [%s] is missing sounds for type [%s]", hit_snd_sect, hit_name);
            }
#endif
            sndHit[hit_type].reserve(cnt);
            for (int i = 0; i < cnt; ++i)
            {
                sndHit[hit_type].emplace_back().create(_GetItem(hit_snds, i, buf), st_Effect, sg_SourceType);
            }
        }

        sndDie[0].create(strconcat(buf, cName().c_str(), "\\die0"), st_Effect, SOUND_TYPE_MONSTER_DYING);
        sndDie[1].create(strconcat(buf, cName().c_str(), "\\die1"), st_Effect, SOUND_TYPE_MONSTER_DYING);
        sndDie[2].create(strconcat(buf, cName().c_str(), "\\die2"), st_Effect, SOUND_TYPE_MONSTER_DYING);
        sndDie[3].create(strconcat(buf, cName().c_str(), "\\die3"), st_Effect, SOUND_TYPE_MONSTER_DYING);

        m_HeavyBreathSnd.create(
            pSettings->r_string(section, "heavy_breath_snd"), st_Effect, SOUND_TYPE_MONSTER_INJURING);
        m_BloodSnd.create(pSettings->r_string(section, "heavy_blood_snd"), st_Effect, SOUND_TYPE_MONSTER_INJURING);
        if (!pSettings->line_exist(section, "heavy_danger_snd"))
            m_DangerSnd = m_BloodSnd;
        else
        {
            m_DangerSnd.create(pSettings->r_string(section, "heavy_danger_snd"),
                st_Effect, SOUND_TYPE_MONSTER_INJURING);
        }
    }
    if (psActorFlags.test(AF_PSP))
        cam_Set(eacLookAt);
    else
        cam_Set(eacFirstEye);

    // sheduler
    shedule.t_min = shedule.t_max = 1;

    // настройки дисперсии стрельбы
    m_fDispBase = pSettings->r_float(section, "disp_base");
    m_fDispBase = deg2rad(m_fDispBase);

    m_fDispAim = pSettings->r_float(section, "disp_aim");
    m_fDispAim = deg2rad(m_fDispAim);

    m_fDispVelFactor = pSettings->r_float(section, "disp_vel_factor");
    m_fDispAccelFactor = pSettings->r_float(section, "disp_accel_factor");
    m_fDispCrouchFactor = pSettings->r_float(section, "disp_crouch_factor");
    m_fDispCrouchNoAccelFactor = pSettings->r_float(section, "disp_crouch_no_acc_factor");

    LPCSTR default_outfit = READ_IF_EXISTS(pSettings, r_string, section, "default_outfit", 0);
    SetDefaultVisualOutfit(default_outfit);

    invincibility_fire_shield_1st = READ_IF_EXISTS(pSettings, r_string, section, "Invincibility_Shield_1st", 0);
    invincibility_fire_shield_3rd = READ_IF_EXISTS(pSettings, r_string, section, "Invincibility_Shield_3rd", 0);
    //-----------------------------------------
    m_AutoPickUp_AABB =
        READ_IF_EXISTS(pSettings, r_fvector3, section, "AutoPickUp_AABB", Fvector().set(0.02f, 0.02f, 0.02f));
    m_AutoPickUp_AABB_Offset =
        READ_IF_EXISTS(pSettings, r_fvector3, section, "AutoPickUp_AABB_offs", Fvector().set(0, 0, 0));

    m_sCharacterUseAction = "character_use";
    m_sDeadCharacterUseAction = "dead_character_use";
    m_sDeadCharacterUseOrDragAction = "dead_character_use_or_drag";
    m_sDeadCharacterDontUseAction = "dead_character_dont_use";
    m_sCarCharacterUseAction = "car_character_use";
    m_sInventoryItemUseAction = "inventory_item_use";
    m_sInventoryBoxUseAction = "inventory_box_use";
    //---------------------------------------------------------------------
    m_sHeadShotParticle = READ_IF_EXISTS(pSettings, r_string, section, "HeadShotParticle", 0);
}

void CActor::PHHit(SHit& H) { m_pPhysics_support->in_Hit(H, false); }
struct playing_pred
{
    IC bool operator()(ref_sound& s) { return (nullptr != s._feedback()); }
};

void CActor::Hit(SHit* pHDS)
{
    bool b_initiated = pHDS->aim_bullet; // physics strike by poltergeist

    pHDS->aim_bullet = false;

    SHit& HDS = *pHDS;
    if (HDS.hit_type < ALife::eHitTypeBurn || HDS.hit_type >= ALife::eHitTypeMax)
    {
        string256 err;
        xr_sprintf(err, "Unknown/unregistered hit type [%d]", HDS.hit_type);
        R_ASSERT2(0, err);
    }
#ifdef DEBUG
    if (ph_dbg_draw_mask.test(phDbgCharacterControl))
    {
        DBG_OpenCashedDraw();
        Fvector to;
        to.add(Position(), Fvector().mul(HDS.dir, HDS.phys_impulse()));
        DBG_DrawLine(Position(), to, color_xrgb(124, 124, 0));
        DBG_ClosedCashedDraw(500);
    }
#endif // DEBUG

    float feedback_duration = default_feedback_duration;
    bool bPlaySound = true;
    if (!g_Alive())
        bPlaySound = false;

    if (!IsGameTypeSingle() && !GEnv.isDedicatedServer)
    {
        game_PlayerState* ps = Game().GetPlayerByGameID(ID());
        if (ps && ps->testFlag(GAME_PLAYER_FLAG_INVINCIBLE))
        {
            bPlaySound = false;
            if (Device.dwFrame != last_hit_frame && HDS.bone() != BI_NONE)
            {
                // вычислить позицию и направленность партикла
                Fmatrix pos;

                CParticlesPlayer::MakeXFORM(this, HDS.bone(), HDS.dir, HDS.p_in_bone_space, pos);

                // установить particles
                CParticlesObject* ps = nullptr;

                if (eacFirstEye == cam_active && this == Level().CurrentEntity())
                    ps = CParticlesObject::Create(invincibility_fire_shield_1st, TRUE);
                else
                    ps = CParticlesObject::Create(invincibility_fire_shield_3rd, TRUE);

                ps->UpdateParent(pos, Fvector().set(0.f, 0.f, 0.f));
                GamePersistent().ps_schedule_play(ps);
            };
        };

        last_hit_frame = Device.dwFrame;
    };

    if (!GEnv.isDedicatedServer && !sndHit[HDS.hit_type].empty() && conditions().PlayHitSound(pHDS))
    {
        ref_sound& S = sndHit[HDS.hit_type][Random.randI(sndHit[HDS.hit_type].size())];
        bool b_snd_hit_playing = sndHit[HDS.hit_type].end() !=
            std::find_if(sndHit[HDS.hit_type].begin(), sndHit[HDS.hit_type].end(), playing_pred());

        if (ALife::eHitTypeExplosion == HDS.hit_type)
        {
            if (this == Level().CurrentControlEntity())
            {
                S.set_volume(10.0f);
                if (!m_sndShockEffector)
                {
                    m_sndShockEffector = xr_new<SndShockEffector>();
                    m_sndShockEffector->Start(this, float(S.get_length_sec() * 1000.0f), HDS.damage());
                }
            }
            else
                bPlaySound = false;
        }
        if (bPlaySound && !b_snd_hit_playing)
        {
            Fvector point = Position();
            point.y += CameraHeight();
            S.play_at_pos(this, point);
        }
        if (S.get_length_sec() > default_feedback_duration)
            feedback_duration = S.get_length_sec();
    }

    float high_freq_feedback = clampr(HDS.damage(), 0.f, 1.f);
    if (high_freq_feedback < 0.01f)
        high_freq_feedback *= 100.f;
    else
        high_freq_feedback *= 10.f;

    float low_freq_feedback;
    switch (HDS.hit_type)
    {
    case ALife::eHitTypeShock:
    case ALife::eHitTypeRadiation:
        low_freq_feedback = 0.f;
        break;

    case ALife::eHitTypeBurn:
    case ALife::eHitTypeLightBurn:
    case ALife::eHitTypeChemicalBurn:
    case ALife::eHitTypeTelepatic:
        if (HDS.damage() < 0.01f)
        {
            low_freq_feedback = 0.f;
            break;
        }
        [[fallthrough]];

    default:
    {
        low_freq_feedback = clampr(HDS.phys_impulse(), 0.f, 1.f);
        if (fis_zero(low_freq_feedback))
            low_freq_feedback = high_freq_feedback;
        else if (low_freq_feedback >= 10.f)
            low_freq_feedback /= 100.f;
        else if (low_freq_feedback >= 1.f)
            low_freq_feedback /= 10.f;
        else if (low_freq_feedback >= 0.1f)
            low_freq_feedback /= 5.f;
        break;
    }
    } // switch (HDS.hit_type)

    // Feedback with low freq for a little,
    // feedback with high freq rest of the time.
    if (!GEnv.isDedicatedServer && ALife::eHitTypeExplosion == HDS.hit_type)
    {
        m_controller_feedback =
        {
            /*.high_freq    =*/ high_freq_feedback,
            /*.duration     =*/ feedback_duration,
            /*.submit_time  =*/ Device.fTimeGlobal,
            /*.update_time  =*/ Device.fTimeGlobal + default_feedback_duration,
            /*.needs_update =*/ true
        };
    }

    if (!GEnv.isDedicatedServer && !m_sndShockEffector)
    {
        pInput->Feedback(CInput::FeedbackController, low_freq_feedback, high_freq_feedback, feedback_duration);
    }

    // slow actor, only when he gets hit
    m_hit_slowmo = conditions().HitSlowmo(pHDS);

    //---------------------------------------------------------------
    if ((Level().CurrentViewEntity() == this) && !GEnv.isDedicatedServer && (HDS.hit_type == ALife::eHitTypeFireWound))
    {
        IGameObject* pLastHitter = Level().Objects.net_Find(m_iLastHitterID);
        IGameObject* pLastHittingWeapon = Level().Objects.net_Find(m_iLastHittingWeaponID);
        HitSector(pLastHitter, pLastHittingWeapon);
    }

    if ((mstate_real & mcSprint) && Level().CurrentControlEntity() == this && conditions().DisableSprint(pHDS))
    {
        bool const is_special_burn_hit_2_self = (pHDS->who == this) && (pHDS->boneID == BI_NONE) &&
            ((pHDS->hit_type == ALife::eHitTypeBurn) || (pHDS->hit_type == ALife::eHitTypeLightBurn));
        if (!is_special_burn_hit_2_self)
        {
            mstate_wishful &= ~mcSprint;
        }
    }
    // the stock hit mark is the damage indicator's when that is on
    if (!GEnv.isDedicatedServer && !m_disabled_hitmarks && !g_dar_damage_indicator)
    {
        bool b_fireWound = (pHDS->hit_type == ALife::eHitTypeFireWound || pHDS->hit_type == ALife::eHitTypeWound_2);
        b_initiated = b_initiated && (pHDS->hit_type == ALife::eHitTypeStrike);

        if (b_fireWound || b_initiated)
            HitMark(HDS.damage(), HDS.dir, HDS.who, HDS.bone(), HDS.p_in_bone_space, HDS.impulse, HDS.hit_type);
    }

    if (IsGameTypeSingle())
    {
        if (GodMode())
        {
            HDS.power = 0.0f;
            inherited::Hit(&HDS);
            return;
        }

        HDS.power = HitArtefactsOnBelt(HDS.damage(), HDS.hit_type);
        HDS.add_wound = true;
        if (g_Alive())
        {
            CScriptHit tLuaHit;

            tLuaHit.m_fPower = HDS.power;
            tLuaHit.m_fImpulse = HDS.impulse;
            tLuaHit.m_tDirection = HDS.direction();
            tLuaHit.m_tHitType = HDS.hit_type;
            tLuaHit.m_tpDraftsman = smart_cast<const CGameObject*>(HDS.who)->lua_game_object();

            luabind::functor<bool> funct;
            if (GEnv.ScriptEngine->functor("_G.CActor__BeforeHitCallback", funct))
            {
                if (!funct(smart_cast<CGameObject*>(this->lua_game_object()), &tLuaHit, HDS.boneID))
                    return;
            }

            HDS.power = tLuaHit.m_fPower;
            HDS.impulse = tLuaHit.m_fImpulse;
            HDS.dir = tLuaHit.m_tDirection;
            HDS.hit_type = (ALife::EHitType)(tLuaHit.m_tHitType);
            //HDS.who = smart_cast<CObject*>(tLuaHit.m_tpDraftsman->object());
            //HDS.whoID = tLuaHit.m_tpDraftsman->ID();

            /* AVO: send script callback*/
            callback(GameObject::eHit)(
                this->lua_game_object(),
                HDS.damage(),
                HDS.direction(),
                smart_cast<const CGameObject*>(HDS.who)->lua_game_object(),
                HDS.boneID
            );
        }
        // the health a hit takes is the condition's to apply later: what is due, before and after
        const float due = conditions().GetHealth() + conditions().PendingHealthDelta();
        inherited::Hit(&HDS);
        DamageIndicate(HDS, due - (conditions().GetHealth() + conditions().PendingHealthDelta()));
    }
    else
    {
        m_bWasBackStabbed = false;
        if (HDS.hit_type == ALife::eHitTypeWound_2 && Check_for_BackStab_Bone(HDS.bone()))
        {
            // convert impulse into local coordinate system
            Fmatrix mInvXForm;
            mInvXForm.invert(XFORM());
            Fvector vLocalDir;
            mInvXForm.transform_dir(vLocalDir, HDS.dir);
            vLocalDir.invert();

            Fvector a = {0, 0, 1};
            float res = a.dotproduct(vLocalDir);
            if (res < -0.707)
            {
                game_PlayerState* ps = Game().GetPlayerByGameID(ID());

                if (!ps || !ps->testFlag(GAME_PLAYER_FLAG_INVINCIBLE))
                    m_bWasBackStabbed = true;
            }
        };

        float hit_power = 0.0f;

        if (m_bWasBackStabbed)
            hit_power = (HDS.damage() == 0) ? 0 : 100000.0f;
        else
            hit_power = HitArtefactsOnBelt(HDS.damage(), HDS.hit_type);

        HDS.power = hit_power;
        HDS.add_wound = true;
        inherited::Hit(&HDS);

        if (OnServer() && !g_Alive() && HDS.hit_type == ALife::eHitTypeExplosion)
        {
            game_PlayerState* ps = Game().GetPlayerByGameID(ID());
            Game().m_WeaponUsageStatistic->OnExplosionKill(ps, HDS);
        }
    }
}

void CActor::DamageIndicate(const SHit& hit, float lost)
{
    // a side to show: not the actor's own (a fall), not a dose or the psy field; a hit that hurt
    if (!g_dar_damage_indicator || GEnv.isDedicatedServer || m_disabled_hitmarks || !g_Alive() || !Local() ||
        Level().CurrentEntity() != this || hit.who == this || lost <= EPS_L)
        return;
    if (hit.hit_type == ALife::eHitTypeRadiation || hit.hit_type == ALife::eHitTypeTelepatic)
        return;
    HUD().DamageMarked(Fvector(hit.dir).invert(), lost / std::max(conditions().GetMaxHealth(), EPS_L));
}

void CActor::HitMark(float P, Fvector dir, IGameObject* who_object, s16 element, Fvector position_in_bone_space,
    float impulse, ALife::EHitType hit_type_)
{
    // hit marker
    if (/*(hit_type==ALife::eHitTypeFireWound||hit_type==ALife::eHitTypeWound_2) && */
        g_Alive() && Local() && (Level().CurrentEntity() == this))
    {
        HUD().HitMarked(dir);

        CEffectorCam* ce = Cameras().GetCamEffector((ECamEffectorType)effFireHit);
        if (ce)
            return;

        int id = -1;
        Fvector cam_pos, cam_dir, cam_norm;
        cam_Active()->Get(cam_pos, cam_dir, cam_norm);
        cam_dir.normalize_safe();
        dir.normalize_safe();

        float ang_diff = angle_difference(cam_dir.getH(), dir.getH());
        Fvector cp;
        cp.crossproduct(cam_dir, dir);
        bool bUp = (cp.y > 0.0f);

        Fvector cross;
        cross.crossproduct(cam_dir, dir);
        VERIFY(ang_diff >= 0.0f && ang_diff <= PI);

        float _s1 = PI_DIV_8;
        float _s2 = _s1 + PI_DIV_4;
        float _s3 = _s2 + PI_DIV_4;
        float _s4 = _s3 + PI_DIV_4;

        if (ang_diff <= _s1)
        {
            id = 2;
        }
        else if (ang_diff > _s1 && ang_diff <= _s2)
        {
            id = (bUp) ? 5 : 7;
        }
        else if (ang_diff > _s2 && ang_diff <= _s3)
        {
            id = (bUp) ? 3 : 1;
        }
        else if (ang_diff > _s3 && ang_diff <= _s4)
        {
            id = (bUp) ? 4 : 6;
        }
        else if (ang_diff > _s4)
        {
            id = 0;
        }
        else
        {
            VERIFY(0);
        }

        string64 sect_name;
        xr_sprintf(sect_name, "effector_fire_hit_%d", id);
        AddEffector(this, effFireHit, sect_name, P * 0.001f);

    } // if hit_type
}

void CActor::HitSignal(float perc, Fvector& vLocalDir, IGameObject* who, s16 element)
{
    //AVO: get bone names from IDs
    //cpcstr bone_name = smart_cast<IKinematics*>(this->Visual())->LL_BoneName_dbg(element);
    //Msg("Bone [%d]->[%s]", element, bone_name);
    //-AVO

    if (g_Alive())
    {
        // check damage bone
        Fvector D;
        XFORM().transform_dir(D, vLocalDir);

        float yaw, pitch;
        D.getHP(yaw, pitch);
        IRenderVisual* pV = Visual();
        IKinematicsAnimated* tpKinematics = smart_cast<IKinematicsAnimated*>(pV);
        IKinematics* pK = smart_cast<IKinematics*>(pV);
        VERIFY(tpKinematics);
#pragma todo("Dima to Dima : forward-back bone impulse direction has been determined incorrectly!")
        MotionID motion_ID = m_anims->m_normal.m_damage[iFloor(pK->LL_GetBoneInstance(element).get_param(1) +
            (angle_difference(r_model_yaw + r_model_yaw_delta, yaw) <= PI_DIV_2 ? 0 : 1))];
        float power_factor = perc / 100.f;
        clamp(power_factor, 0.f, 1.f);
        VERIFY(motion_ID.valid());
        tpKinematics->PlayFX(motion_ID, power_factor);
    }
}
void start_tutorial(LPCSTR name);
void CActor::Die(IGameObject* who)
{
#ifdef DEBUG
    Msg("--- Actor [%s] dies !", this->Name());
#endif // #ifdef DEBUG
    inherited::Die(who);

    if (OnServer())
    {
        u16 I = inventory().FirstSlot();
        u16 E = inventory().LastSlot();

        for (; I <= E; ++I)
        {
            PIItem item_in_slot = inventory().ItemFromSlot(I);
            if (I == inventory().GetActiveSlot())
            {
                if (item_in_slot)
                {
                    if (IsGameTypeSingle())
                    {
                        CGrenade* grenade = smart_cast<CGrenade*>(item_in_slot);
                        if (grenade)
                            grenade->DropGrenade();
                        else
                            item_in_slot->SetDropManual(TRUE);
                    }
                    else
                    {
                        // This logic we do on a server site
                        /*
                        if ((*I).m_pIItem->object().CLS_ID != CLSID_OBJECT_W_KNIFE)
                        {
                            (*I).m_pIItem->SetDropManual(TRUE);
                        }*/
                    }
                };
                continue;
            }
            else
            {
                CCustomOutfit* pOutfit = smart_cast<CCustomOutfit*>(item_in_slot);
                if (pOutfit)
                    continue;
            };
            if (item_in_slot)
                inventory().Ruck(item_in_slot);
        };

        ///!!! чистка пояса
        TIItemContainer& l_blist = inventory().m_belt;
        while (!l_blist.empty())
            inventory().Ruck(l_blist.front());

        if (!IsGameTypeSingle())
        {
            // if we are on server and actor has PDA - destroy PDA
            for (auto& l_it : inventory().m_ruck)
            {
                if (GameID() == eGameIDArtefactHunt)
                {
                    auto pArtefact = smart_cast<CArtefact*>(l_it);
                    if (pArtefact)
                    {
                        l_it->SetDropManual(true);
                        continue;
                    }
                }

                if (l_it->object().CLS_ID == CLSID_OBJECT_PLAYERS_BAG)
                {
                    l_it->SetDropManual(true);
                    continue;
                }
            }
        }
    }

    if (!GEnv.isDedicatedServer)
    {
        sndDie[Random.randI(SND_DIE_COUNT)].play_at_pos(this, Position());

        m_HeavyBreathSnd.stop();
        m_BloodSnd.stop();
        m_DangerSnd.stop();
    }

    if (IsGameTypeSingle())
    {
        pcstr camera = READ_IF_EXISTS(pSettingsGrizzly, r_string, "gameplay", "actor_death_camera", "freelook");

        if (xr_strcmp("firsteye", camera) == 0 || g_first_person_death)
            cam_Set(eacFirstEye);
        else if (xr_strcmp("freelook", camera) == 0)
            cam_Set(eacFreeLook);
        else if (xr_strcmp("fixedlook", camera) == 0)
            cam_Set(eacFixedLookAt);

        CCustomOutfit* outfit = GetOutfit();
        xr_string corpse_visual = outfit && pSettings->line_exist(outfit->cNameSect(), "npc_visual")
            ? pSettings->r_string(outfit->cNameSect(), "npc_visual")
            : "actors\\stalker_neutral\\stalker_neutral_1";
        if (!strext(corpse_visual.c_str()))
            corpse_visual += ".ogf";
        ChangeVisual(corpse_visual.c_str());

        CurrentGameUI()->HideShownDialogs();
        start_tutorial("game_over");
    }
    else
    {
        cam_Set(eacFixedLookAt);
    }

    mstate_wishful &= ~mcAnyMove;
    mstate_real &= ~mcAnyMove;

    xr_delete(m_sndShockEffector);
}

void CActor::SwitchOutBorder(bool new_border_state)
{
    if (new_border_state)
    {
        callback(GameObject::eExitLevelBorder)(lua_game_object());
    }
    else
    {
        //.		Msg("enter level border");
        callback(GameObject::eEnterLevelBorder)(lua_game_object());
    }
    m_bOutBorder = new_border_state;
}

void CActor::g_Physics(Fvector& _accel, float jump, float dt)
{
    // Correct accel
    Fvector accel;
    accel.set(_accel);
    m_hit_slowmo -= dt;
    if (m_hit_slowmo < 0)
        m_hit_slowmo = 0.f;

    accel.mul(1.f - m_hit_slowmo);

    // The roll drives the body itself: a fixed speed in the camera's yaw direction, untouched
    // by the hit slow-down the landing has just applied (that was the standstill and the
    // "slow at low health" feel), by stamina, by the crouch factor or by the speed the player
    // arrived with. Metres per second; the movement control takes a tenth of the vector's
    // length as its velocity ceiling.
    if (m_fall_roll.active && g_Alive())
    {
        const float k = clampr(m_fall_roll.time / m_fall_roll.duration, 0.f, 1.f);
        const float speed = m_fall_roll.speed_start + (m_fall_roll.speed_end - m_fall_roll.speed_start) * k;
        Fvector dir = cameras[eacFirstEye]->vDirection;
        dir.y = 0.f;
        if (dir.square_magnitude() > EPS_S)
            dir.normalize();
        else
            dir.set(0.f, 0.f, 1.f);
        accel.mul(dir, _max(speed, 0.f) * 10.f);
    }

    if (g_Alive())
    {
        if (mstate_real & mcClimb && !cameras[eacFirstEye]->bClampYaw)
            accel.set(0.f, 0.f, 0.f);
        character_physics_support()->movement()->Calculate(accel, cameras[cam_active]->vDirection, 0, jump, dt, false);
        bool new_border_state = character_physics_support()->movement()->isOutBorder();
        if (m_bOutBorder != new_border_state && Level().CurrentControlEntity() == this)
        {
            SwitchOutBorder(new_border_state);
        }
#ifndef MASTER_GOLD
        if (!psActorFlags.test(AF_NO_CLIP))
#endif
        {
            character_physics_support()->movement()->GetPosition(Position());
        }
        character_physics_support()->movement()->bSleep = false;
    }

    if (Local() && g_Alive())
    {
        // Landing roll: jump held on touchdown and a real landing hit. Survival is judged on what
        // the ROLL costs (FallRollHealthLost through the same armour and immunity path), not on
        // the stiff landing: a fall only the tumble survives is rolled, and the roll's loss
        // replaces the stock one before the hit below is sent - one hit per landing. When even
        // the roll would kill, there is no roll and the stock hit stands.
        {
            CPHMovementControl* mc = character_physics_support()->movement();
            if (!m_fall_roll.active && !fis_zero(mc->gcontact_HealthLost) && (mstate_wishful & mcJump) &&
                !m_holder && Level().CurrentControlEntity() == this)
            {
                const float roll_loss = FallRollHealthLost(mc->GetContactSpeed());
                const float predicted =
                    conditions().PredictHealthLoss(roll_loss, mc->CollisionDamageInfo()->HitType(), mc->ContactBone());
                if (predicted < conditions().GetHealth())
                {
                    mc->gcontact_HealthLost = roll_loss;
                    mc->gcontact_Power *= 1.f - m_fall_roll.damage_reduction;
                    StartFallRoll();
                }
            }
        }

        if (character_physics_support()->movement()->gcontact_Was)
            Cameras().AddCamEffector(xr_new<CEffectorFall>(character_physics_support()->movement()->gcontact_Power));

        if (!fis_zero(character_physics_support()->movement()->gcontact_HealthLost))
        {
            VERIFY(character_physics_support());
            VERIFY(character_physics_support()->movement());
            ICollisionDamageInfo* di = character_physics_support()->movement()->CollisionDamageInfo();
            VERIFY(di);
            bool b_hit_initiated = di->GetAndResetInitiated();
            Fvector hdir;
            di->HitDir(hdir);
            SetHitInfo(this, nullptr, 0, Fvector().set(0, 0, 0), hdir);
            //				Hit
            //(m_PhysicMovementControl->gcontact_HealthLost,hdir,di->DamageInitiator(),m_PhysicMovementControl->ContactBone(),di->HitPos(),0.f,ALife::eHitTypeStrike);//s16(6
            //+ 2*::Random.randI(0,2))
            if (Level().CurrentControlEntity() == this)
            {
                SHit HDS = SHit(character_physics_support()->movement()->gcontact_HealthLost,
                    //.								0.0f,
                    hdir, di->DamageInitiator(), character_physics_support()->movement()->ContactBone(), di->HitPos(),
                    0.f, di->HitType(), 0.0f, b_hit_initiated);
                //				Hit(&HDS);

                NET_Packet l_P;
                HDS.GenHeader(GE_HIT, ID());
                HDS.whoID = di->DamageInitiator()->ID();
                HDS.weaponID = di->DamageInitiator()->ID();
                HDS.Write_Packet(l_P);

                u_EventSend(l_P);
            }
        }
    }
}
extern ENGINE_API float g_fov;

float CActor::currentFOV()
{
    float health = conditions().GetHealth();
    clamp(health, 0.0f, 1.0f);

    float adrenalineTime = 0.0f;
    const auto adrenaline = actorAdrenalineTimes.find(this);
    if (adrenaline != actorAdrenalineTimes.end())
        adrenalineTime = adrenaline->second;

    const float fovScale = (0.7f + 0.3f * health) * (1.0f + 0.01f * adrenalineTime);
    float actorFov = g_fov * fovScale;
    clamp(actorFov, 5.0f, 179.0f);

    if (!psHUD_Flags.is(HUD_WEAPON | HUD_WEAPON_RT | HUD_WEAPON_RT2))
        return actorFov;

    CWeapon* pWeapon = smart_cast<CWeapon*>(inventory().ActiveItem());

    if (eacFirstEye != cam_active || !pWeapon || !pWeapon->IsZoomed())
        return actorFov;

    const bool hasZoomTexture = pWeapon->ZoomTexture();
    const float zoomFactor = pWeapon->GetZoomFactor();

    if (hasZoomTexture && zoomFactor < 1.f)
        return actorFov;

    float baseFov = (hasZoomTexture ? 75.0f : g_fov) * fovScale;
    clamp(baseFov, 5.0f, 179.0f);
    return rad2deg(2.f * atanf(tanf(deg2rad(baseFov) * 0.5f) / zoomFactor));
}

CActor::MovementTuning CActor::GetMovementTuning() const
{
    const auto it = actorMovementTuning.find(this);
    return it != actorMovementTuning.end() ? it->second : MovementTuning{};
}

float CActor::SprintMovementFactor(const float activeItemWeight, const float weaponWeight,
    const float outfitWeight, const float runFactor) const
{
    const MovementTuning tuning = GetMovementTuning();

    const auto it = actorSprintGearFactors.find(this);
    if (it == actorSprintGearFactors.end())
    {
        // Legacy actor configs store sprint_koef as a multiplier over running speed.
        float legacyPenalty = activeItemWeight / tuning.legacy_weight_divisor;
        clamp(legacyPenalty, 0.f, tuning.legacy_penalty_cap);
        return runFactor * _max(m_fSprintFactor - legacyPenalty, tuning.sprint_floor);
    }

    float gearPenalty = weaponWeight * it->second.weapon + outfitWeight * it->second.outfit;
    clamp(gearPenalty, 0.0f, tuning.gear_penalty_cap);
    return _max(m_fSprintFactor - gearPenalty, tuning.sprint_floor);
}

void CActor::StartKick()
{
    actorKickModes.insert_or_assign(this, true);
}

void CActor::EndKick()
{
    actorKickModes.erase(this);
}

bool CActor::IsKickActive() const
{
    return actorKickModes.contains(this);
}

void CActor::SetAdrenalineTime(float time)
{
    R_ASSERT2(std::isfinite(time), "Actor adrenaline time must be finite");

    if (time <= 0.0f)
    {
        actorAdrenalineTimes.erase(this);
        return;
    }

    actorAdrenalineTimes[this] = time;
}

void CActor::CollectAdrenalineSaveState(xr_vector<SActorAdrenalineSaveState>& result)
{
    SActorAdrenalineSaveCaptureState state;
    BeginAdrenalineSaveCapture(state);
    while (!ContinueAdrenalineSaveCapture(state, flt_max))
    {
    }
    result = std::move(state.records);
}

void CActor::BeginAdrenalineSaveCapture(SActorAdrenalineSaveCaptureState& state)
{
    state = {};
    state.initialized = true;
    state.completed = !ai().get_alife() ||
        (actorAdrenalineTimes.empty() && stagedActorAdrenalineTimes.empty());
}

bool CActor::ContinueAdrenalineSaveCapture(
    SActorAdrenalineSaveCaptureState& state, float budgetMilliseconds)
{
    if (!state.initialized)
        return false;
    if (state.completed)
        return true;
    if (!(budgetMilliseconds > 0.0f))
        return false;
    if (!ai().get_alife())
    {
        state.records.clear();
        state.completed = true;
        return true;
    }

    const bool unlimitedBudget = budgetMilliseconds == flt_max;
    CTimer budgetTimer;
    if (!unlimitedBudget)
        budgetTimer.Start();

    u32 batchObjects = 0;
    while (CSE_ALifeDynamicObject* object = ai().alife().objects().next_save_extension_object(
        ESaveExtensionObjectType::Actor, state.nextObjectId))
    {
        CSE_ALifeCreatureActor* serverActor = static_cast<CSE_ALifeCreatureActor*>(object);
        const u16 objectId = serverActor->ID;

        if (objectId != u16(-1))
        {
            const u32 sectionChecksum = actor_section_checksum(serverActor->s_name.c_str());
            bool hasLiveRecord = false;
            CActor* actor = g_pGameLevel ? smart_cast<CActor*>(Level().Objects.net_Find(objectId)) : nullptr;
            if (actor)
            {
                const auto live = actorAdrenalineTimes.find(actor);
                if (live != actorAdrenalineTimes.end() && actor->ID() == objectId &&
                    actor_section_checksum(actor->cNameSect().c_str()) == sectionChecksum &&
                    std::isfinite(live->second) && live->second > 0.0f)
                {
                    state.records.push_back({sectionChecksum, live->second, objectId});
                    hasLiveRecord = true;
                }
            }

            const auto staged = stagedActorAdrenalineTimes.find(objectId);
            if (!hasLiveRecord && staged != stagedActorAdrenalineTimes.end())
            {
                const SActorAdrenalineSaveState& record = staged->second;
                if (record.sectionChecksum == sectionChecksum && std::isfinite(record.remaining) &&
                    record.remaining > 0.0f)
                {
                    state.records.push_back(record);
                }
                else
                {
                    stagedActorAdrenalineTimes.erase(staged);
                }
            }
        }

        if (!unlimitedBudget && ++batchObjects == 16)
        {
            batchObjects = 0;
            if (budgetTimer.GetElapsed_sec() * 1000.0f >= budgetMilliseconds)
                return false;
        }
    }

    state.completed = true;
    return true;
}

void CActor::StageAdrenalineSaveState(const xr_vector<SActorAdrenalineSaveState>& state)
{
    actorAdrenalineTimes.clear();
    stagedActorAdrenalineTimes.clear();
    stagedActorAdrenalineTimes.reserve(state.size());

    for (const SActorAdrenalineSaveState& record : state)
    {
        if (record.objectId == u16(-1) || !std::isfinite(record.remaining) || record.remaining <= 0.0f)
            continue;

        stagedActorAdrenalineTimes.insert_or_assign(record.objectId, record);
    }
}

void CActor::ClearAdrenalineSaveState()
{
    actorAdrenalineTimes.clear();
    stagedActorAdrenalineTimes.clear();
}

void CActor::ForgetAdrenalineSaveState(const CSE_Abstract& serverObject)
{
    stagedActorAdrenalineTimes.erase(serverObject.ID);
}

void CActor::ConsumeAdrenalineSaveState(u16 objectId)
{
    actorAdrenalineTimes.erase(this);

    const auto staged = stagedActorAdrenalineTimes.find(objectId);
    if (staged == stagedActorAdrenalineTimes.end())
        return;

    const SActorAdrenalineSaveState record = staged->second;
    stagedActorAdrenalineTimes.erase(staged);
    if (record.objectId != objectId || record.sectionChecksum != actor_section_checksum(cNameSect().c_str()) ||
        !std::isfinite(record.remaining) || record.remaining <= 0.0f)
    {
        return;
    }

    actorAdrenalineTimes[this] = record.remaining;
}

// The actor breaking the surface, and the visor drying off afterwards. Both hang off the one
// water depth the movement control keeps, so they cannot disagree with the wade state or with
// the landing damage that reads the same number.
void CActor::UpdateWaterFx()
{
    if (!g_pGamePersistent || !character_physics_support() || !character_physics_support()->movement())
        return;

    auto& env = g_pGamePersistent->Environment();
    CPHMovementControl* mc = character_physics_support()->movement();
    const SDaWaterActorCfg& cfg = da_water_actor_cfg();

    // The surface was broken this frame: one ring sized by the speed the body arrived with,
    // and the splash that goes with it. The movement control hands the speed over once, so a
    // long wade never re-fires it.
    if (const float entry = mc->ConsumeWaterEntry(); entry > cfg.entry_speed_min)
    {
        const float k =
            clampr((entry - cfg.entry_speed_min) / _max(cfg.entry_speed_max - cfg.entry_speed_min, EPS_S), 0.f, 1.f);
        Fvector at = Position();
        at.y = mc->WaterSurface();
        env.water_hit(at, cfg.entry_radius_min + (cfg.entry_radius_max - cfg.entry_radius_min) * k,
            CEnvironment::EWaterHit::ring);
        da_water_splash(at, k > 0.5f ? cfg.ps_entry_big : cfg.ps_entry);
    }

    // The visor. It wets while the head is under and drips for a while once it is out, and the
    // renderer's drop field takes this as a WETTING RATE - the water arrives as drops that then
    // run and merge, rather than as a level that steps.
    //
    // Handed over in the environment rather than through r2_lenswater_val, which the rain
    // drivers own: a head surfacing and a downpour are two different sources and the moment they
    // share one float they overwrite each other. It is the eye that gets wet, so only the entity
    // the eye belongs to may write it.
    if (Level().CurrentViewEntity() != this)
        return;

    const float head_y = Position().y + CameraHeight();
    const bool submerged = mc->WaterDepth() > 0.f && mc->WaterSurface() > head_y;
    m_water_drops += (submerged ? cfg.drops_rise : -cfg.drops_fall) * Device.fTimeDelta;
    clamp(m_water_drops, 0.f, 1.f);
    env.visor.dunk = m_water_drops;
}

void CActor::UpdateCL()
{
    // Trampling: the actor's feet press the grass around them, and the wind-motor system
    // drives the damped spring-back once we move on. Refreshed per frame while alive.
    // Strength >= 1 matters: with the arc-length correction in the grass shader it LAYS the
    // tuft flat instead of tilting it.
    //
    // Radius is NOT the reach: the shader builds a gaussian of sigma = radius * 0.55 around
    // the actor, so tufts still visibly bend out to about one sigma and a half. At the old
    // 1.2 that was a metre of flattened grass on every side - reported from the field as
    // laying down far too early, ahead and to the sides, even crouched. 0.55 puts the bend
    // inside a body's footprint (~0.45 m), where a boot can actually reach.
    if (g_Alive())
    {
        auto& env = g_pGamePersistent->Environment();
        env.wind_motor_press(Position(), 0.55f, 1.15f, true);

        // The actor's feet on the snow and in the grass, and once a frame the resting objects round
        // the camera that still need their footprint.
        da_snow_deform_entity(*this);
        da_snow_deform_frame();
        // The ice under him: weak ice cracks and breaks, a man in the water breaks a channel through it.
        da_ice_actor_update(*this);

        // Wind pushes the body too: the drag equation F = 0.5*rho*Cd*A*v^2 gives ~0.46*v^2 N
        // for a standing human - about 56 N in a real gale. Ground friction eats most of it
        // (running upwind just gets a touch heavier), but airborne - a jump, a fall - the
        // same force genuinely drifts you. Nobody gets carried away in a breeze: below a
        // stiff wind the force is single-digit newtons and the threshold skips it entirely.
        // The local wind at chest height: the gust field, the eddy, the height profile and any
        // blast ring are all in it; exposure kills it under a roof and thirds it behind a wall.
        if (env.WindSpeedMs() > 3.f && character_physics_support() && character_physics_support()->movement())
        {
            const float exposure = env.WindExposure(Position());
            if (exposure > 0.f)
            {
                Fvector wind_v = env.WindAt(Position(), 1.2f);
                const float w_ms = wind_v.magnitude();
                if (w_ms > 4.f)
                {
                    Fvector wind_f = wind_v;
                    wind_f.mul(0.46f * w_ms * exposure);
                    character_physics_support()->movement()->ApplySteadyForce(wind_f);
                }
            }
        }
    }

    UpdateWaterFx();

    if (g_Alive() && Level().CurrentViewEntity() == this)
    {
        if (CurrentGameUI() && !CurrentGameUI()->TopInputReceiver() && !m_holder)
        {
            const bool allowed = psActorFlags.test(AF_MULTI_ITEM_PICKUP);

            for (u8 i = 0; i < bindtypes_count && allowed; ++i)
            {
                const int dik = GetActionDik(kUSE, i);
                if (dik && pInput->iGetAsyncKeyState(dik))
                    m_bPickupMode = true;
            }
        }
        else
        {
            m_bPickupMode = false;
        }
    }

    UpdateInventoryOwner(Device.dwTimeDelta);
    EnsureInfiniteBoltRestock(*this);

    if (m_feel_touch_characters > 0)
    {
        for (auto& it : feel_touch)
        {
            auto sh = smart_cast<CPhysicsShellHolder*>(it);
            if (sh)
            {
                auto shcps = sh->character_physics_support();
                if (shcps)
                    shcps->movement()->UpdateObjectBox(shcps->movement()->PHCharacter());
            }
        }
    }
    if (m_holder)
        m_holder->UpdateEx(currentFOV());

    m_snd_noise -= 0.3f * Device.fTimeDelta;

    inherited::UpdateCL();
    m_pPhysics_support->in_UpdateCL();

    if (g_Alive())
        PickupModeUpdate();

    PickupModeUpdate_COD();

    SetZoomAimingMode(false);
    CWeapon* pWeapon = smart_cast<CWeapon*>(inventory().ActiveItem());

    cam_Update(float(Device.dwTimeDelta) / 1000.0f, currentFOV());

    Device.OnCameraUpdated();

    if (Level().CurrentEntity() && this->ID() == Level().CurrentEntity()->ID())
    {
        psHUD_Flags.set(HUD_CROSSHAIR_RT2, true);
        psHUD_Flags.set(HUD_DRAW_RT, true);
    }
    if (pWeapon)
    {
        if (pWeapon->IsZoomed())
        {
            SetZoomAimingMode(true);

            float zoom_inertion_factor = 1.0f;
            if (mstate_real & mcCrouch)
                zoom_inertion_factor = isActorAccelerated(mstate_real, IsZoomAimingMode()) ? 0.85f : 0.7f;

            bool holding_breath = false;
            ForAllActionKeys(kSPRINT_TOGGLE, [&](size_t, int key)
            {
                holding_breath = pInput->iGetAsyncKeyState(key);
                return holding_breath;
            });

            // Dead Air drains stamina while the sprint action steadies a zoomed weapon.
            if (holding_breath)
            {
                conditions().ChangePower(-m_fBreath * conditions().fdelta_time());
                zoom_inertion_factor *= 1.0f - conditions().GetPower();
                if (!m_sndShockEffector)
                {
                    m_sndShockEffector = xr_new<SndShockEffector>();
                    m_sndShockEffector->Start(this, -0.9f, 0.0f);
                }
            }

            CEffectorZoomInertion* S = smart_cast<CEffectorZoomInertion*>(Cameras().GetCamEffector(eCEZoom));
            if (S)
                S->SetParams(m_fZoomInertion * zoom_inertion_factor);
        }

        if (Level().CurrentEntity() && this->ID() == Level().CurrentEntity()->ID())
        {
            float fire_disp_full = pWeapon->GetFireDispersion(true, true);
            m_fdisp_controller.SetDispertion(fire_disp_full);

            fire_disp_full = m_fdisp_controller.GetCurrentDispertion();

            HUD().SetCrosshairDisp(fire_disp_full, 0.02f);
            HUD().ShowCrosshair(pWeapon->use_crosshair());
#ifdef DEBUG
            HUD().SetFirstBulletCrosshairDisp(pWeapon->GetFirstBulletDisp());
#endif

            BOOL B = !((mstate_real & mcLookout) && !IsGameTypeSingle());

            psHUD_Flags.set(HUD_WEAPON_RT, B);

            B = B && (pWeapon->show_crosshair() || cam_active != eacFirstEye);

            psHUD_Flags.set(HUD_CROSSHAIR_RT2, B);

            psHUD_Flags.set(HUD_DRAW_RT, pWeapon->show_indicators());
        }
    }
    else
    {
        if (Level().CurrentEntity() && this->ID() == Level().CurrentEntity()->ID())
        {
            HUD().SetCrosshairDisp(0.f);
            HUD().ShowCrosshair(false);
        }
    }

    UpdateDefferedMessages();

    if (g_Alive())
        CStepManager::update(this == Level().CurrentViewEntity());

    spatial.type |= STYPE_REACTTOSOUND;

    if (m_sndShockEffector)
    {
        if (this == Level().CurrentViewEntity())
        {
            m_sndShockEffector->Update();

            if (!m_sndShockEffector->InWork() || !g_Alive())
                xr_delete(m_sndShockEffector);
        }
        else
            xr_delete(m_sndShockEffector);
    }
    // Feedback with low freq for a little,
    // feedback with high freq rest of the time.
    if (m_controller_feedback.needs_update)
    {
        if (Device.fTimeGlobal >= m_controller_feedback.update_time)
        {
            const float remaining_duration = m_controller_feedback.duration - (Device.fTimeGlobal - m_controller_feedback.submit_time);

            if (remaining_duration <= EPS_L)
                m_controller_feedback = {};
            else
            {
                const float frequency_part = m_controller_feedback.high_freq / m_controller_feedback.duration;
                const float frequency = m_controller_feedback.high_freq - frequency_part;

                pInput->Feedback(CInput::FeedbackController, 0.f, frequency, remaining_duration);
                m_controller_feedback =
                {
                    /*.high_freq    =*/ frequency,
                    /*.duration     =*/ remaining_duration,
                    /*.submit_time  =*/ Device.fTimeGlobal,
                    /*.update_time  =*/ Device.fTimeGlobal + default_feedback_duration,
                    /*.needs_update =*/ true
                };
            }
        }

    }

    Fmatrix trans;
    if (cam_Active() == cam_FirstEye())
    {
        Cameras().hud_camera_Matrix(trans);
    }
    else
        Cameras().camera_Matrix(trans);

    if (IsFocused())
        g_player_hud->update(trans);
    else
        g_hud_mirror = 1.f; // no first-person hud while the view is elsewhere

    if (psActorFlags.test(AF_MULTI_ITEM_PICKUP))
        m_bPickupMode = false;

    const auto adrenaline = actorAdrenalineTimes.find(this);
    if (adrenaline != actorAdrenalineTimes.end())
    {
        adrenaline->second -= Device.fTimeDelta;
        if (adrenaline->second <= 0.0f)
            actorAdrenalineTimes.erase(adrenaline);
    }
}

float NET_Jump = 0;
void CActor::set_state_box(u32 mstate)
{
    if (mstate & mcCrouch)
    {
        if (isActorAccelerated(mstate_real, IsZoomAimingMode()))
            character_physics_support()->movement()->ActivateBox(1, true);
        else
            character_physics_support()->movement()->ActivateBox(2, true);
    }
    else
        character_physics_support()->movement()->ActivateBox(0, true);
}
void CActor::shedule_Update(u32 DT)
{
    setSVU(OnServer());
    //.	UpdateInventoryOwner			(DT);

    if (IsFocused())
    {
        BOOL bHudView = HUDview();
        if (bHudView)
        {
            CInventoryItem* pInvItem = inventory().ActiveItem();
            if (pInvItem)
            {
                CHudItem* pHudItem = smart_cast<CHudItem*>(pInvItem);
                if (pHudItem)
                {
                    if (pHudItem->IsHidden())
                    {
                        g_player_hud->detach_item(pHudItem);
                    }
                    else
                    {
                        g_player_hud->attach_item(pHudItem);
                    }
                }
            }
            else
            {
                g_player_hud->detach_item_idx(0);
                // Msg("---No active item in inventory(), item 0 detached.");
            }
        }
        else
        {
            g_player_hud->detach_all_items();
            // Msg("---No hud view found, all items detached.");
        }
    }

    if (m_holder || !getEnabled() || !Ready())
    {
        m_sDefaultObjAction = nullptr;
        inherited::shedule_Update(DT);
        return;
    }

    clamp(DT, 0u, 100u);
    float dt = float(DT) / 1000.f;

    // Check controls, create accel, prelimitary setup "mstate_real"

    //----------- for E3 -----------------------------
    //	if (Local() && (OnClient() || Level().CurrentEntity()==this))
    if (Level().CurrentControlEntity() == this && !Level().IsDemoPlay())
    //------------------------------------------------
    {
        g_cl_CheckControls(mstate_wishful, NET_SavedAccel, NET_Jump, dt);
        {
            /*
            if (mstate_real & mcJump)
            {
                NET_Packet	P;
                u_EventGen(P, GE_ACTOR_JUMPING, ID());
                P.w_sdir(NET_SavedAccel);
                P.w_float(NET_Jump);
                u_EventSend(P);
            }
            */
        }
        g_cl_Orientate(mstate_real, dt);
        g_Orientate(mstate_real, dt);

        g_Physics(NET_SavedAccel, NET_Jump, dt);

        g_cl_ValidateMState(dt, mstate_wishful);
        g_SetAnimation(mstate_real);

        // Check for game-contacts
        Fvector C;
        float R;
        // m_PhysicMovementControl->GetBoundingSphere	(C,R);

        Center(C);
        R = Radius();
        feel_touch_update(C, R);
        Feel_Grenade_Update(m_fFeelGrenadeRadius);

        // Dropping
        if (b_DropActivated)
        {
            f_DropPower += dt * 0.1f;
            clamp(f_DropPower, 0.f, 1.f);
        }
        else
        {
            f_DropPower = 0.f;
        }
        if (!Level().IsDemoPlay())
        {
            mstate_wishful &= ~mcAccel;
            mstate_wishful &= ~mcLStrafe;
            mstate_wishful &= ~mcRStrafe;
            mstate_wishful &= ~mcLLookout;
            mstate_wishful &= ~mcRLookout;
            mstate_wishful &= ~mcFwd;
            mstate_wishful &= ~mcBack;
            extern bool g_bAutoClearCrouch;
            if (g_bAutoClearCrouch)
                mstate_wishful &= ~mcCrouch;
        }
    }
    else
    {
        make_Interpolation();

        if (NET.size())
        {
            //			NET_SavedAccel = NET_Last.p_accel;
            //			mstate_real = mstate_wishful = NET_Last.mstate;

            g_sv_Orientate(mstate_real, dt);
            g_Orientate(mstate_real, dt);
            g_Physics(NET_SavedAccel, NET_Jump, dt);
            if (!m_bInInterpolation)
                g_cl_ValidateMState(dt, mstate_wishful);
            g_SetAnimation(mstate_real);

            set_state_box(NET_Last.mstate);
        }
        mstate_old = mstate_real;
    }
    if (this == Level().CurrentViewEntity())
    {
        UpdateMotionIcon(mstate_real);
    };
    NET_Jump = 0;

    inherited::shedule_Update(DT);

    //эффектор включаемый при ходьбе
    if (!pCamBobbing)
    {
        pCamBobbing = xr_new<CEffectorBobbing>();
        Cameras().AddCamEffector(pCamBobbing);
    }
    pCamBobbing->SetState(mstate_real, conditions().IsLimping(), IsZoomAimingMode());

    //звук тяжелого дыхания при уталости и хромании
    if (this == Level().CurrentControlEntity() && !GEnv.isDedicatedServer)
    {
        if (conditions().IsLimping() && g_Alive() && !psActorFlags.test(AF_GODMODE_RT))
        {
            if (!m_HeavyBreathSnd._feedback())
            {
                m_HeavyBreathSnd.play_at_pos(this, Fvector().set(0, ACTOR_HEIGHT, 0), sm_Looped | sm_2D);
            }
            else
            {
                m_HeavyBreathSnd.set_position(Fvector().set(0, ACTOR_HEIGHT, 0));
            }
        }
        else if (m_HeavyBreathSnd._feedback())
        {
            m_HeavyBreathSnd.stop();
        }

        // -------------------------------
        float bs = conditions().BleedingSpeed();
        if (bs > 0.6f)
        {
            Fvector snd_pos;
            snd_pos.set(0, ACTOR_HEIGHT, 0);
            if (!m_BloodSnd._feedback())
                m_BloodSnd.play_at_pos(this, snd_pos, sm_Looped | sm_2D);
            else
                m_BloodSnd.set_position(snd_pos);

            float v = bs + 0.25f;

            m_BloodSnd.set_volume(v);
        }
        else
        {
            if (m_BloodSnd._feedback())
                m_BloodSnd.stop();
        }

        if (!g_Alive() && m_BloodSnd._feedback())
            m_BloodSnd.stop();
        // -------------------------------
        bs = conditions().GetZoneDanger();
        if (bs > 0.1f)
        {
            Fvector snd_pos;
            snd_pos.set(0, ACTOR_HEIGHT, 0);
            if (!m_DangerSnd._feedback())
                m_DangerSnd.play_at_pos(this, snd_pos, sm_Looped | sm_2D);
            else
                m_DangerSnd.set_position(snd_pos);

            float v = bs + 0.25f;
            //			Msg( "bs            = %.2f", bs );

            m_DangerSnd.set_volume(v);
        }
        else
        {
            if (m_DangerSnd._feedback())
                m_DangerSnd.stop();
        }

        if (!g_Alive() && m_DangerSnd._feedback())
            m_DangerSnd.stop();
    }

    //если в режиме HUD, то сама модель актера не рисуется
    if (!character_physics_support()->IsRemoved())
        setVisible(!HUDview());

    //что актер видит перед собой
    collide::rq_result& RQ = HUD().GetCurrentRayQuery();

    if (!input_external_handler_installed() && RQ.O && RQ.O->getVisible() && RQ.range < 2.0f)
    {
        m_pObjectWeLookingAt = smart_cast<CGameObject*>(RQ.O);

        CGameObject* game_object = smart_cast<CGameObject*>(RQ.O);
        m_pUsableObject = game_object;
        m_pInvBoxWeLookingAt = smart_cast<CInventoryBox*>(game_object);
        m_pPersonWeLookingAt = game_object->cast_inventory_owner();
        m_pVehicleWeLookingAt = smart_cast<CHolderCustom*>(game_object);
        CEntityAlive* pEntityAlive = smart_cast<CEntityAlive*>(game_object);
        CPhysicsShellHolder* physicsObject = smart_cast<CPhysicsShellHolder*>(game_object);

        if (GameID() == eGameIDSingle)
        {
            bool handsBlocked = false;
            if (CInventoryItem* activeItem = inventory().ActiveItem())
            {
                CHudItem* hudItem = smart_cast<CHudItem*>(activeItem);
                handsBlocked = hudItem && !hudItem->IsHidden();
            }

            if (!handsBlocked)
            {
                if (CInventoryItem* detector = inventory().ItemFromSlot(DETECTOR_SLOT))
                {
                    CHudItem* hudItem = smart_cast<CHudItem*>(detector);
                    handsBlocked = hudItem && !hudItem->IsHidden();
                }
            }

            if (m_pUsableObject && m_pUsableObject->tip_text())
            {
                m_sDefaultObjAction = StringTable().translate(m_pUsableObject->tip_text());
            }
            else
            {
                if (m_pPersonWeLookingAt && pEntityAlive->g_Alive() && m_pPersonWeLookingAt->IsTalkEnabled())
                {
                    m_sDefaultObjAction = m_sCharacterUseAction;
                }
                else if (pEntityAlive && !pEntityAlive->g_Alive())
                {
                    if (m_pPersonWeLookingAt && m_pPersonWeLookingAt->deadbody_closed_status())
                    {
                        m_sDefaultObjAction = m_sDeadCharacterDontUseAction;
                    }
                    else
                    {
                        bool canDrag = physicsObject && physicsObject->ActorCanCapture() &&
                            physicsObject->m_pPhysicsShell && physicsObject->m_pPhysicsShell->isActive();
                        if (canDrag)
                        {
                            const u16 elementCount = physicsObject->m_pPhysicsShell->get_ElementsNumber();
                            for (u16 index = 0; index < elementCount; ++index)
                            {
                                if (physicsObject->m_pPhysicsShell->get_ElementByStoreOrder(index)->isFixed())
                                {
                                    canDrag = false;
                                    break;
                                }
                            }
                        }

                        if (canDrag && !handsBlocked)
                        {
                            m_sDefaultObjAction = m_sDeadCharacterUseOrDragAction;
                        }
                        else if (pEntityAlive->cast_inventory_owner())
                        {
                            m_sDefaultObjAction = m_sDeadCharacterUseAction;
                        }
                    } // m_pPersonWeLookingAt
                }
                else if (m_pVehicleWeLookingAt)
                {
                    m_sDefaultObjAction = m_pVehicleWeLookingAt->m_sUseAction ? m_pVehicleWeLookingAt->m_sUseAction : m_sCarCharacterUseAction;
                }
                else if (m_pObjectWeLookingAt && m_pObjectWeLookingAt->cast_inventory_item() &&
                    m_pObjectWeLookingAt->cast_inventory_item()->CanTake())
                {
                    m_sDefaultObjAction = m_sInventoryItemUseAction;
                }
                else
                {
                    m_sDefaultObjAction = nullptr;
                }
            }
        }
    }
    else
    {
        m_pPersonWeLookingAt = nullptr;
        m_sDefaultObjAction = nullptr;
        m_pUsableObject = nullptr;
        m_pObjectWeLookingAt = nullptr;
        m_pVehicleWeLookingAt = nullptr;
        m_pInvBoxWeLookingAt = nullptr;
    }

    //	UpdateSleep									();

    //для свойст артефактов, находящихся на поясе
    UpdateArtefactsOnBeltAndOutfit();
    m_pPhysics_support->in_shedule_Update(DT);
    Check_for_AutoPickUp();
};
#include "debug_renderer.h"
// ---- landing roll -------------------------------------------------------------------------

float CActor::FallRollHealthLost(float contact_speed) const
{
    const CPHMovementControl* mc = character_physics_support()->movement();
    // The no-damage speed moves up by the raise; above it the stock slope continues, cut by the
    // reduction - (1 - r) of what a stiff landing costs per extra metre per second. The lethal
    // speed itself is not moved. contact_speed is the movement control's, already reduced by
    // any water the fall ended in, so a roll into a pond is judged on the same landing.
    const float lo = mc->GetMinCrashSpeed();
    const float hi = mc->GetMaxCrashSpeed();
    const float lo_roll = lo * (1.f + m_fall_roll.threshold_raise);
    if (contact_speed <= lo_roll || hi <= lo)
        return 0.f;
    return (1.f - m_fall_roll.damage_reduction) * (contact_speed - lo_roll) / (hi - lo);
}

bool CActor::FallRollAllowsCommand(int cmd) const
{
    // Only what a tumbling player could still do: quit to the menu, the console, screenshots,
    // saves. Movement, weapons, inventory and use wait for the roll to end.
    switch (cmd)
    {
    case kQUIT:
    case kCONSOLE:
    case kSCREENSHOT:
    case kQUICK_SAVE:
    case kQUICK_LOAD:
    case kPAUSE:
        return true;
    default:
        return false;
    }
}

void CActor::StartFallRoll(bool debug)
{
    m_fall_roll.active = true;
    m_fall_roll.time = 0.f;
    m_fall_roll.restore_frames = -1;
    m_fall_roll.item_id = u16(-1);
    m_fall_roll.item_slot = NO_ACTIVE_SLOT;
    m_fall_roll.detector_id = u16(-1);

    // The hands empty at once, the way the climb does it: the item and the detector go to the
    // ruck through the inventory's own events and come back when the roll ends.
    NET_Packet P;
    if (PIItem item = inventory().ActiveItem())
    {
        m_fall_roll.item_id = item->object().ID();
        m_fall_roll.item_slot = inventory().GetActiveSlot();
        u_EventGen(P, GEG_PLAYER_ITEM2RUCK, ID());
        P.w_u16(m_fall_roll.item_id);
        u_EventSend(P);
    }
    if (PIItem det = inventory().ItemFromSlot(DETECTOR_SLOT))
    {
        m_fall_roll.detector_id = det->object().ID();
        u_EventGen(P, GEG_PLAYER_ITEM2RUCK, ID());
        P.w_u16(m_fall_roll.detector_id);
        u_EventSend(P);
    }

    Cameras().AddCamEffector(xr_new<CEffectorFallRoll>(m_fall_roll.duration));
    // The sound is created here, not in Load: an actor section loaded before the content
    // archives were mounted or without the sound system present kept a dead handle for good.
    if (!m_fall_roll_snd._handle())
        m_fall_roll_snd.create(m_fall_roll_snd_name.c_str(), st_Effect, sg_SourceType);
    if (m_fall_roll_snd._handle())
        m_fall_roll_snd.play(this, sm_2D);
    if (debug)
        Msg("- fall roll: sound '%s' handle %s, %u bytes, %.2f s, feedback %s", m_fall_roll_snd_name.c_str(),
            m_fall_roll_snd._handle() ? "ok" : "none", m_fall_roll_snd._handle() ? m_fall_roll_snd._handle()->bytes_total() : 0u,
            m_fall_roll_snd._handle() ? m_fall_roll_snd._handle()->length_sec() : 0.f, m_fall_roll_snd._feedback() ? "yes" : "no");
}

void CActor::UpdateFallRoll(float dt)
{
    // The item is back in its slot; two updates later it is drawn - a slot change and an
    // activation in one frame lose the draw, the climb waits the same two ticks.
    if (m_fall_roll.restore_frames >= 0 && --m_fall_roll.restore_frames < 0)
    {
        if (m_fall_roll.item_slot != NO_ACTIVE_SLOT && g_Alive() && inventory().ItemFromSlot(m_fall_roll.item_slot))
            inventory().Activate(m_fall_roll.item_slot);
        m_fall_roll.item_slot = NO_ACTIVE_SLOT;
    }
    if (!m_fall_roll.active)
        return;
    m_fall_roll.time += dt;
    if (m_fall_roll.time >= m_fall_roll.duration || !g_Alive())
        EndFallRoll();
}

void CActor::EndFallRoll()
{
    if (!m_fall_roll.active)
        return;
    m_fall_roll.active = false;
    if (!g_Alive())
        return;

    NET_Packet P;
    if (m_fall_roll.detector_id != u16(-1))
    {
        if (Level().Objects.net_Find(m_fall_roll.detector_id) && !inventory().ItemFromSlot(DETECTOR_SLOT))
        {
            u_EventGen(P, GEG_PLAYER_ITEM2SLOT, ID());
            P.w_u16(m_fall_roll.detector_id);
            P.w_u16(DETECTOR_SLOT);
            u_EventSend(P);
        }
        m_fall_roll.detector_id = u16(-1);
    }
    if (m_fall_roll.item_id != u16(-1))
    {
        if (Level().Objects.net_Find(m_fall_roll.item_id) && m_fall_roll.item_slot != NO_ACTIVE_SLOT &&
            !inventory().ItemFromSlot(m_fall_roll.item_slot))
        {
            u_EventGen(P, GEG_PLAYER_ITEM2SLOT, ID());
            P.w_u16(m_fall_roll.item_id);
            P.w_u16(m_fall_roll.item_slot);
            u_EventSend(P);
            m_fall_roll.restore_frames = 2;
        }
        else
            m_fall_roll.item_slot = NO_ACTIVE_SLOT;
        m_fall_roll.item_id = u16(-1);
    }
}

void CActor::renderable_RenderBody(u32 context_id, IRenderable* root)
{
    VERIFY(_valid(XFORM()));
    inherited::renderable_Render(context_id, root);
}

void CActor::renderable_Render(u32 context_id, IRenderable* root)
{
    renderable_RenderBody(context_id, root);
    CInventoryOwner::renderable_Render(context_id, root);
}

bool CActor::renderable_ShadowGenerate()
{
    // The hidden first-person body must not leave an orphaned world shadow.
    if (m_holder || (Level().CurrentViewEntity() == this && HUDview()))
        return FALSE;

    return inherited::renderable_ShadowGenerate();
}

void CActor::g_PerformDrop()
{
    b_DropActivated = FALSE;

    PIItem pItem = inventory().ActiveItem();
    if (!pItem)
        return;

    if (pItem->IsQuestItem())
        return;

    u16 s = inventory().GetActiveSlot();
    if (inventory().SlotIsPersistent(s))
        return;

    pItem->SetDropManual(TRUE);
}

bool CActor::use_default_throw_force()
{
    if (!g_Alive())
        return false;

    return true;
}

float CActor::missile_throw_force() { return 0.f; }

// HUD
void CActor::OnHUDDraw(u32 context_id, CCustomHUD* hud, IRenderable* root)
{
    R_ASSERT(IsFocused());
    if (!((mstate_real & mcLookout) && !IsGameTypeSingle()))
        g_player_hud->render_hud(context_id, root);
}

void CActor::RenderIndicator(Fvector dpos, float r1, float r2, const ui_shader& IndShader)
{
    if (!g_Alive())
        return;

    GEnv.UIRender->StartPrimitive(4, IUIRender::ptTriStrip, IUIRender::pttLIT);

    CBoneInstance& BI = smart_cast<IKinematics*>(Visual())->LL_GetBoneInstance(u16(m_head));
    Fmatrix M;
    smart_cast<IKinematics*>(Visual())->CalculateBones();
    M.mul(XFORM(), BI.mTransform);

    Fvector pos = M.c;
    pos.add(dpos);
    const Fvector& T = Device.vCameraTop;
    const Fvector& R = Device.vCameraRight;
    Fvector Vr, Vt;
    Vr.x = R.x * r1;
    Vr.y = R.y * r1;
    Vr.z = R.z * r1;
    Vt.x = T.x * r2;
    Vt.y = T.y * r2;
    Vt.z = T.z * r2;

    Fvector a, b, c, d;
    a.sub(Vt, Vr);
    b.add(Vt, Vr);
    c.invert(a);
    d.invert(b);

    GEnv.UIRender->PushPoint(d.x + pos.x, d.y + pos.y, d.z + pos.z, 0xffffffff, 0.f, 1.f);
    GEnv.UIRender->PushPoint(a.x + pos.x, a.y + pos.y, a.z + pos.z, 0xffffffff, 0.f, 0.f);
    GEnv.UIRender->PushPoint(c.x + pos.x, c.y + pos.y, c.z + pos.z, 0xffffffff, 1.f, 1.f);
    GEnv.UIRender->PushPoint(b.x + pos.x, b.y + pos.y, b.z + pos.z, 0xffffffff, 1.f, 0.f);
    // pv->set         (d.x+pos.x,d.y+pos.y,d.z+pos.z, 0xffffffff, 0.f,1.f);        pv++;
    // pv->set         (a.x+pos.x,a.y+pos.y,a.z+pos.z, 0xffffffff, 0.f,0.f);        pv++;
    // pv->set         (c.x+pos.x,c.y+pos.y,c.z+pos.z, 0xffffffff, 1.f,1.f);        pv++;
    // pv->set         (b.x+pos.x,b.y+pos.y,b.z+pos.z, 0xffffffff, 1.f,0.f);        pv++;
    // render
    // dwCount 				= u32(pv-pv_start);
    // RCache.Vertex.Unlock	(dwCount,hFriendlyIndicator->vb_stride);

    GEnv.UIRender->CacheSetXformWorld(Fidentity);
    // RCache.set_xform_world		(Fidentity);
    GEnv.UIRender->SetShader(*IndShader);
    // RCache.set_Shader			(IndShader);
    // RCache.set_Geometry			(hFriendlyIndicator);
    // RCache.Render	   			(D3DPT_TRIANGLESTRIP,dwOffset,0, dwCount, 0, 2);
    GEnv.UIRender->FlushPrimitive();
};

static float mid_size = 0.097f;
//static float fontsize = 15.0f;
static float upsize = 0.33f;

void CActor::RenderText(LPCSTR Text, Fvector dpos, float* pdup, u32 color)
{
    if (!g_Alive())
        return;

    CBoneInstance& BI = smart_cast<IKinematics*>(Visual())->LL_GetBoneInstance(u16(m_head));
    Fmatrix M;
    smart_cast<IKinematics*>(Visual())->CalculateBones();
    M.mul(XFORM(), BI.mTransform);
    //------------------------------------------------
    Fvector v0, v1;
    v0.set(M.c);
    v1.set(M.c);
    Fvector T = Device.vCameraTop;
    v1.add(T);

    Fvector v0r, v1r;
    Device.mFullTransform.transform(v0r, v0);
    Device.mFullTransform.transform(v1r, v1);
    float size = v1r.distance_to(v0r);
    CGameFont* pFont = UI().Font().pFontArial14;
    if (!pFont)
        return;
    //	float OldFontSize = pFont->GetHeight	();
    float delta_up = 0.0f;
    if (size < mid_size)
        delta_up = upsize;
    else
        delta_up = upsize * (mid_size / size);
    dpos.y += delta_up;
    if (size > mid_size)
        size = mid_size;
    //	float NewFontSize = size/mid_size * fontsize;
    //------------------------------------------------
    M.c.y += dpos.y;

    Fvector4 v_res;
    Device.mFullTransform.transform(v_res, M.c);

    if (v_res.z < 0 || v_res.w < 0)
        return;
    if (v_res.x < -1.f || v_res.x > 1.f || v_res.y < -1.f || v_res.y > 1.f)
        return;

    float x = (1.f + v_res.x) / 2.f * (Device.dwWidth);
    float y = (1.f - v_res.y) / 2.f * (Device.dwHeight);

    pFont->SetAligment(CGameFont::alCenter);
    pFont->SetColor(color);
    //	pFont->SetHeight	(NewFontSize);
    pFont->Out(x, y, Text);
    //-------------------------------------------------
    //	pFont->SetHeight(OldFontSize);
    *pdup = delta_up;
};

void CActor::SetPhPosition(const Fmatrix& transform)
{
    if (!m_pPhysicsShell)
    {
        character_physics_support()->movement()->SetPosition(transform.c);
    }
    // else m_phSkeleton->S
}

void CActor::ForceTransform(const Fmatrix& m)
{
    // if( !g_Alive() )
    //			return;
    // VERIFY(_valid(m));
    // XFORM().set( m );
    // if( character_physics_support()->movement()->CharacterExist() )
    //		character_physics_support()->movement()->EnableCharacter();
    // character_physics_support()->set_movement_position( m.c );
    // character_physics_support()->movement()->SetVelocity( 0, 0, 0 );

    character_physics_support()->ForceTransform(m);
    const float block_damage_time_seconds = 2.f;
    if (!IsGameTypeSingle())
        character_physics_support()->movement()->BlockDamageSet(u64(block_damage_time_seconds / fixed_step));
}

void CActor::ForceTransformAndDirection(const Fmatrix& m)
{
    Fvector xyz;
    m.getHPB(xyz);

    ForceTransform(m);
    cam_Active()->Set(-xyz.x, -xyz.y, -xyz.z);
}

//ENGINE_API extern float psHUD_FOV;
float CActor::Radius() const
{
    float R = inherited::Radius();
    CWeapon* W = smart_cast<CWeapon*>(inventory().ActiveItem());
    if (W)
        R += W->Radius();
    //if (HUDview()) R *= 1.f/psHUD_FOV;
    return R;
}

bool CActor::use_bolts() const
{
    if (!IsGameTypeSingle())
        return false;
    return CInventoryOwner::use_bolts();
};

int g_iCorpseRemove = 1;

bool CActor::NeedToDestroyObject() const
{
    if (IsGameTypeSingle())
    {
        return false;
    }
    else
    {
        if (g_Alive())
            return false;
        if (g_iCorpseRemove == -1)
            return false;
        if (g_iCorpseRemove == 0 && m_bAllowDeathRemove)
            return true;
        if (TimePassedAfterDeath() > m_dwBodyRemoveTime && m_bAllowDeathRemove)
            return true;
        else
            return false;
    }
}

ALife::_TIME_ID CActor::TimePassedAfterDeath() const
{
    if (!g_Alive())
        return Level().timeServer() - GetLevelDeathTime();
    else
        return 0;
}

void CActor::OnItemTake(CInventoryItem* inventory_item)
{
    CInventoryOwner::OnItemTake(inventory_item);
    if (OnClient())
        return;
}

void CActor::OnItemDrop(CInventoryItem* inventory_item, bool just_before_destroy)
{
    CInventoryOwner::OnItemDrop(inventory_item, just_before_destroy);

    CCustomOutfit* outfit = smart_cast<CCustomOutfit*>(inventory_item);
    if (outfit && inventory_item->m_ItemCurrPlace.type == eItemPlaceSlot)
    {
        outfit->ApplySkinModel(this, false, false);
    }

    CWeapon* weapon = smart_cast<CWeapon*>(inventory_item);
    if (weapon && inventory_item->m_ItemCurrPlace.type == eItemPlaceSlot)
    {
        weapon->OnZoomOut();
        if (weapon->GetRememberActorNVisnStatus())
            weapon->EnableActorNVisnAfterZoom();
    }

    if (!just_before_destroy && inventory_item->BaseSlot() == GRENADE_SLOT &&
        !inventory().ItemFromSlot(GRENADE_SLOT))
    {
        PIItem grenade = inventory().SameSlot(GRENADE_SLOT, inventory_item, true);

        if (grenade)
            inventory().Slot(GRENADE_SLOT, grenade, true, true);
    }

    CArtefact* artefact = smart_cast<CArtefact*>(inventory_item);
    if (artefact && artefact->m_ItemCurrPlace.type == eItemPlaceBelt)
        MoveArtefactBelt(artefact, false);
}

void CActor::OnItemDropUpdate()
{
    CInventoryOwner::OnItemDropUpdate();

    for (auto& it : inventory().m_all)
        if (it->IsInvalid() && !attached(it))
            attach(it);
}

void CActor::OnItemRuck(CInventoryItem* inventory_item, const SInvItemPlace& previous_place)
{
    CInventoryOwner::OnItemRuck(inventory_item, previous_place);

    CArtefact* artefact = smart_cast<CArtefact*>(inventory_item);
    if (artefact && previous_place.type == eItemPlaceBelt)
        MoveArtefactBelt(artefact, false);
}

void CActor::OnItemBelt(CInventoryItem* inventory_item, const SInvItemPlace& previous_place)
{
    CInventoryOwner::OnItemBelt(inventory_item, previous_place);

    CArtefact* artefact = smart_cast<CArtefact*>(inventory_item);
    if (artefact)
        MoveArtefactBelt(artefact, true);
}

void CActor::MoveArtefactBelt(const CArtefact* artefact, bool on_belt)
{
    VERIFY(artefact);

    if (on_belt)
    {
        VERIFY(m_ArtefactsOnBelt.end() == std::find(m_ArtefactsOnBelt.begin(), m_ArtefactsOnBelt.end(), artefact));
        m_ArtefactsOnBelt.push_back(artefact);
    }
    else
    {
        auto it = std::remove(m_ArtefactsOnBelt.begin(), m_ArtefactsOnBelt.end(), artefact);
        VERIFY(it != m_ArtefactsOnBelt.end());
        m_ArtefactsOnBelt.erase(it);
    }
    if (Level().CurrentViewEntity() && Level().CurrentViewEntity() == this && CurrentGameUI()->UIMainIngameWnd->UIArtefactPanel)
        CurrentGameUI()->UIMainIngameWnd->UIArtefactPanel->InitIcons(m_ArtefactsOnBelt);
}

#define ARTEFACTS_UPDATE_TIME 0.100f

void CActor::UpdateArtefactsOnBeltAndOutfit()
{
    static float update_time = 0;

    if (update_time < ARTEFACTS_UPDATE_TIME)
    {
        update_time += conditions().fdelta_time();
        return;
    }
    ApplyWornEffects(update_time);
    update_time = 0.0f;

    if (!GetOutfit() && !smart_cast<CHelmet*>(inventory().ItemFromSlot(HELMET_SLOT)) && GetNightVisionStatus())
        SwitchNightVision(false);
}

void CActor::ApplyWornEffects(float game_dt)
{
    // Keep item rates calibrated to Dead Air's normal game-time factor when the day speed changes.
    const float f_update_time = game_dt * 2.0f * conditions().GetItemEffectTimeScale();

    for (auto& it : inventory().m_belt)
    {
        const auto artefact = smart_cast<CArtefact*>(it);
        if (artefact)
        {
            const float art_cond = artefact->GetCondition();
            conditions().ChangeBleeding((artefact->m_fBleedingRestoreSpeed * art_cond) * f_update_time);
            conditions().ChangeHealth((artefact->m_fHealthRestoreSpeed * art_cond) * f_update_time);
            conditions().ChangePower((artefact->m_fPowerRestoreSpeed * art_cond) * f_update_time);
            conditions().ChangeSatiety((artefact->m_fSatietyRestoreSpeed * art_cond) * f_update_time);
            if (artefact->m_fRadiationRestoreSpeed * art_cond > 0.0f)
            {
                float val = (artefact->m_fRadiationRestoreSpeed * art_cond) - conditions().GetBoostRadiationImmunity();
                clamp(val, 0.0f, val);
                conditions().ChangeRadiation(val * f_update_time);
            }
            else
                conditions().ChangeRadiation((artefact->m_fRadiationRestoreSpeed * art_cond) * f_update_time);
        }
    }

    CCustomOutfit* outfit = GetOutfit();
    CHelmet* helmet = smart_cast<CHelmet*>(inventory().ItemFromSlot(HELMET_SLOT));
    if (helmet)
    {
        conditions().ChangeBleeding(helmet->m_fBleedingRestoreSpeed * f_update_time);
        conditions().ChangeHealth(helmet->m_fHealthRestoreSpeed * f_update_time);
        if (mstate_real & mcSprint)
            conditions().ChangePower(helmet->m_fPowerRestoreSpeed * f_update_time);
        conditions().ChangeSatiety(helmet->m_fSatietyRestoreSpeed * f_update_time);
        conditions().ChangeRadiation(helmet->m_fRadiationRestoreSpeed * f_update_time);
    }

    if (outfit)
    {
        conditions().ChangeBleeding(outfit->m_fBleedingRestoreSpeed * f_update_time);
        conditions().ChangeHealth(outfit->m_fHealthRestoreSpeed * f_update_time);
        if (mstate_real & mcSprint)
            conditions().ChangePower(outfit->m_fPowerRestoreSpeed * f_update_time);
        conditions().ChangeSatiety(outfit->m_fSatietyRestoreSpeed * f_update_time);
        conditions().ChangeRadiation(outfit->m_fRadiationRestoreSpeed * f_update_time);
    }
}

float CActor::HitArtefactsOnBelt(float hit_power, ALife::EHitType hit_type)
{
    for (auto& it : inventory().m_belt)
    {
        const auto artefact = smart_cast<CArtefact*>(it);
        if (artefact)
            hit_power -= artefact->m_ArtefactHitImmunities.AffectHit(1.0f, hit_type);
    }

    const auto slot_artefact = smart_cast<CArtefact*>(inventory().ItemFromSlot(BACKPACK_SLOT));
    if (slot_artefact)
        hit_power -= slot_artefact->m_ArtefactHitImmunities.AffectHit(1.0f, hit_type);

    clamp(hit_power, 0.0f, flt_max);

    return hit_power;
}

float CActor::GetProtection_ArtefactsOnBelt(ALife::EHitType hit_type) const
{
    float sum = 0.0f;
    for (const auto& it : inventory().m_belt)
    {
        const auto artefact = smart_cast<CArtefact*>(it);
        if (artefact)
            sum += artefact->m_ArtefactHitImmunities.AffectHit(1.0f, hit_type) * artefact->GetCondition();
    }

    const auto slot_artefact = smart_cast<CArtefact*>(inventory().ItemFromSlot(BACKPACK_SLOT));
    if (slot_artefact)
        sum += slot_artefact->m_ArtefactHitImmunities.AffectHit(1.0f, hit_type) * slot_artefact->GetCondition();

    return sum;
}

void CActor::SetZoomRndSeed(s32 Seed)
{
    if (0 != Seed)
        m_ZoomRndSeed = Seed;
    else
        m_ZoomRndSeed = s32(Level().timeServer_Async());
};

void CActor::SetShotRndSeed(s32 Seed)
{
    if (0 != Seed)
        m_ShotRndSeed = Seed;
    else
        m_ShotRndSeed = s32(Level().timeServer_Async());
};

Fvector CActor::GetMissileOffset() const
{
    return m_vMissileOffset;
}

void CActor::SetMissileOffset(const Fvector& vNewOffset)
{
    m_vMissileOffset.set(vNewOffset);
}

void CActor::spawn_supplies()
{
    inherited::spawn_supplies();
    CInventoryOwner::spawn_supplies();
}

void CActor::AnimTorsoPlayCallBack(CBlend* B)
{
    CActor* actor = (CActor*)B->CallbackParam;
    actor->m_bAnimTorsoPlayed = FALSE;
}

void CActor::UpdateMotionIcon(u32 mstate_rl)
{
    CUIMotionIcon* motion_icon = CurrentGameUI()->UIMainIngameWnd->MotionIcon();
    if (mstate_rl & mcClimb)
    {
        motion_icon->ShowState(CUIMotionIcon::stClimb);
    }
    else
    {
        if (mstate_rl & mcCrouch)
        {
            if (!isActorAccelerated(mstate_rl, IsZoomAimingMode()))
                motion_icon->ShowState(CUIMotionIcon::stCreep);
            else
                motion_icon->ShowState(CUIMotionIcon::stCrouch);
        }
        else if (mstate_rl & mcSprint)
            motion_icon->ShowState(CUIMotionIcon::stSprint);
        else if (mstate_rl & mcAnyMove && isActorAccelerated(mstate_rl, IsZoomAimingMode()))
            motion_icon->ShowState(CUIMotionIcon::stRun);
        else
            motion_icon->ShowState(CUIMotionIcon::stNormal);
    }
}

CPHDestroyable* CActor::ph_destroyable() { return smart_cast<CPHDestroyable*>(character_physics_support()); }
CEntityConditionSimple* CActor::create_entity_condition(CEntityConditionSimple* ec)
{
    if (!ec)
        m_entity_condition = xr_new<CActorCondition>(this);
    else
        m_entity_condition = smart_cast<CActorCondition*>(ec);

    return (inherited::create_entity_condition(m_entity_condition));
}

IFactoryObject* CActor::_construct()
{
    m_pPhysics_support = xr_new<CCharacterPhysicsSupport>(CCharacterPhysicsSupport::etActor, this);
    CEntityAlive::_construct();
    CInventoryOwner::_construct();
    CStepManager::_construct();

    return (this);
}

bool CActor::use_center_to_aim() const { return (!!(mstate_real & mcCrouch)); }
bool CActor::can_attach(const CInventoryItem* inventory_item) const
{
    const CAttachableItem* item = smart_cast<const CAttachableItem*>(inventory_item); // XXX: CInventoryItem cannot be casted to CAttachableItem
    if (!item || /*!item->enabled() ||*/ !item->can_be_attached())
        return (false);

    //можно ли присоединять объекты такого типа
    if (m_attach_item_sections.end() ==
        std::find(m_attach_item_sections.begin(), m_attach_item_sections.end(), inventory_item->object().cNameSect()))
        return false;

    //если уже есть присоединённый объект такого типа
    if (attached(inventory_item->object().cNameSect()))
        return false;

    return true;
}

void CActor::OnDifficultyChanged()
{
    // immunities
    VERIFY(g_SingleGameDifficulty >= egdNovice && g_SingleGameDifficulty <= egdMaster);
    pcstr diff_name = get_token_name(difficulty_type_token, g_SingleGameDifficulty);
    string128 tmp;
    strconcat(sizeof(tmp), tmp, "actor_immunities_", diff_name);
    conditions().LoadImmunities(tmp, pSettings);
    // hit probability
    strconcat(sizeof(tmp), tmp, "hit_probability_", diff_name);
    m_hit_probability = pSettings->r_float(cNameSect().c_str(), tmp);
    // two hits death parameters
    strconcat(sizeof(tmp), tmp, "actor_thd_", diff_name);
    conditions().LoadTwoHitsDeathParams(tmp);
}

CVisualMemoryManager* CActor::visual_memory() const { return &memory().visual(); }
float CActor::GetMass()
{
    return g_Alive() ? character_physics_support()->movement()->GetMass() :
                       m_pPhysicsShell ? m_pPhysicsShell->getMass() : 0;
}

bool CActor::is_on_ground()
{
    return character_physics_support()->movement()->Environment() != CPHMovementControl::peInAir;
}

bool CActor::is_ai_obstacle() const
{
    return false; // true);
}

float CActor::GetRestoreSpeed(ALife::EConditionRestoreType const& type)
{
    float res = 0.0f;
    switch (type)
    {
    case ALife::eHealthRestoreSpeed:
    {
        res = conditions().change_v().m_fV_HealthRestore;
        res += conditions().V_SatietyHealth() * (conditions().GetSatiety() > 0.0f ? 1.0f : -1.0f);

        for (auto& it : inventory().m_belt)
        {
            const auto artefact = smart_cast<CArtefact*>(it);
            if (artefact)
                res += artefact->m_fHealthRestoreSpeed * artefact->GetCondition();
        }

        const auto outfit = GetOutfit();
        const auto helmet = smart_cast<CHelmet*>(inventory().ItemFromSlot(HELMET_SLOT));
        if (helmet)
            res += helmet->m_fHealthRestoreSpeed;

        if (outfit)
            res += outfit->m_fHealthRestoreSpeed;

        break;
    }
    case ALife::eRadiationRestoreSpeed:
    {
        for (auto& it : inventory().m_belt)
        {
            const auto artefact = smart_cast<CArtefact*>(it);
            if (artefact)
                res += artefact->m_fRadiationRestoreSpeed * artefact->GetCondition();
        }

        const auto outfit = GetOutfit();
        const auto helmet = smart_cast<CHelmet*>(inventory().ItemFromSlot(HELMET_SLOT));
        if (helmet)
            res += helmet->m_fRadiationRestoreSpeed;

        if (outfit)
            res += outfit->m_fRadiationRestoreSpeed;

        break;
    }
    case ALife::eSatietyRestoreSpeed:
    {
        res = conditions().V_Satiety();

        for (auto& it : inventory().m_belt)
        {
            const auto artefact = smart_cast<CArtefact*>(it);
            if (artefact)
                res += artefact->m_fSatietyRestoreSpeed * artefact->GetCondition();
        }

        const auto outfit = GetOutfit();
        const auto helmet = smart_cast<CHelmet*>(inventory().ItemFromSlot(HELMET_SLOT));
        if (helmet)
            res += helmet->m_fSatietyRestoreSpeed;

        if (outfit)
            res += outfit->m_fSatietyRestoreSpeed;

        break;
    }
    case ALife::ePowerRestoreSpeed:
    {
        res = conditions().GetSatietyPower() * conditions().GetSatiety();

        for (auto& it : inventory().m_belt)
        {
            const auto artefact = smart_cast<CArtefact*>(it);
            if (artefact)
                res += artefact->m_fPowerRestoreSpeed * artefact->GetCondition();
        }
        const auto helmet = smart_cast<CHelmet*>(inventory().ItemFromSlot(HELMET_SLOT));
        if (helmet)
        {
            VERIFY(!fis_zero(helmet->m_fPowerLoss));
            res = (res + helmet->m_fPowerRestoreSpeed) / helmet->m_fPowerLoss;
        }

        auto outfit = GetOutfit();
        if (outfit)
        {
            res += outfit->m_fPowerRestoreSpeed;
            VERIFY(outfit->m_fPowerLoss != 0.0f);
            res /= outfit->m_fPowerLoss;
        }
        else
            res /= 0.5f;

        break;
    }
    case ALife::eBleedingRestoreSpeed:
    {
        res = conditions().change_v().m_fV_WoundIncarnation;

        for (auto& it : inventory().m_belt)
        {
            const auto artefact = smart_cast<CArtefact*>(it);
            if (artefact)
                res += artefact->m_fBleedingRestoreSpeed * artefact->GetCondition();
        }

        const auto outfit = GetOutfit();
        const auto helmet = smart_cast<CHelmet*>(inventory().ItemFromSlot(HELMET_SLOT));
        if (helmet)
            res += helmet->m_fBleedingRestoreSpeed;

        if (outfit)
            res += outfit->m_fBleedingRestoreSpeed;

        break;
    }
    } // switch

    return res;
}

void CActor::On_SetEntity()
{
    auto pOutfit = GetOutfit();
    if (!pOutfit)
        g_player_hud->load_default();
    else
        pOutfit->ApplySkinModel(this, true, true);
}

bool CActor::unlimited_ammo() { return !!psActorFlags.test(AF_UNLIMITEDAMMO); }

CDaScriptCamEffector* CActor::script_cam_init()
{
    if (m_script_cam)
        return m_script_cam;

    m_script_cam = xr_new<CDaScriptCamEffector>();
    m_script_cam->m_on_b_remove_callback.bind(this, &CActor::script_cam_forget);
    Cameras().AddCamEffector(m_script_cam);
    return m_script_cam;
}

void CActor::script_cam_remove()
{
    if (!m_script_cam)
        return;
    // By type: the manager has no removal by pointer, and AddCamEffector keeps one effector per
    // type. The removal callback clears the handle.
    Cameras().RemoveCamEffector(cefScriptOverride);
}

void CActor::script_cam_forget() { m_script_cam = nullptr; }
