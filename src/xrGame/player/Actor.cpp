#include "pch_script.h"
#include "level/Actor_Flags.h"

#include "base/Hit.h"
#include "object/PHDestroyable.h"
#include "xrPhysics/PhysicsShell.h"
#include "player/CameraLook.h"
#include "player/CameraFirstEye.h"
#include "item/EffectorFall.h"
#include "player/EffectorBobbing.h"
#include "item/ActorEffector.h"
#include "player/EffectorZoomInertion.h"
#include "xrEngine/camera/CameraRig.h"
#include "xrEngine/Accessibility.h"
#include "item/CustomOutfit.h"
#include "player/ActorCondition.h"
#include "xrPhysics/matrix_utils.h"
#include "item/Grenade.h"

// breakpoints
#include "xrEngine/xr_input.h"
//
#include "player/Actor.h"
#include "base/actor_anim_defs.h"
#include "item/HudItem.h"
#include "xrSound/SoundTypes.h"
#include "item/Bolt.h"
#include "item/Inventory.h"

#include "object/Level.h"
#include "object/game_cl_base.h"
#include "xrCDB/Intersect.hpp"

#include "alife/alife_registry_wrappers.h"
#include "Include/xrRender/Kinematics.h"
#include "item/Artefact.h"
#include "object/CharacterPhysicsSupport.h"
#include "object/material_manager.h"
#include "xrPhysics/IColisiondamageInfo.h"
#include "player/actor_memory.h"
#include "object/script_game_object.h"
#include "xrEngine/game_object_space.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "xrScriptEngine/script_function.hpp"
#include "alife/location_manager.h"
#include "item/player_hud.h"
#include "player/hazard_sense.h"
#include "player/LessonsTold.h"
#include "player/PlayerData.h"
#include "player/named_boosters.h"
#include "player/CameraClearance.h"
#include "player/QuickSlots.h"
#include "object/presence.h"
#include "object/da_script_cam.h"
#include "object/PHMovementControl.h"
#include "xrEngine/XR_IOConsole.h"

#include "xrAICore/Navigation/ai_object_location.h"
#include "item/ActorHelmet.h"
#include "xrCore/xr_token.h"

//Alundaio
#include "object/script_hit.h"
#include "item/attachable_item.h"
#include "item/attachment_owner.h"
#include "item/CameraEffector.h"
#include "Common/world/BodyFrame.h"
#include "object/condition/Vitals.h"
#include "object/damage_manager.h"
#include "object/EntityCondition.h"
#include "base/game_event.h"
#include "base/hit_immunity.h"
#include "item/inventory_item.h"
#include "item/inventory_item_object.h"
#include "item/item_container.h"
#include "item/item_list.h"
#include "item/Torch.h"
#include "item/worn_artefacts.h"
#include "object/PhysicsShellHolder.h"
#include "item/HandsDirector.h"
#include "object/Screen.h"
#include "object/seats/SeatOccupant.h"
#include "level/da_ai.h"
#include "level/vision_client.h"
#include "object/visual_memory_manager.h"
#include "item/Weapon.h"
#include "xrCore/AnyButLast.h"
#include "xrEngine/CustomHUD.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "base/inventory_space.h"

//-Alundaio

extern int g_first_person_death;

// configs\engine\player.ltx, player_view.ltx
namespace
{
struct PlayerCamerasData
{
    shared_str first_eye, look_at, look_at_near, free_look, fixed_look;

    void Read(const Tuning::Section& in)
    {
        in(first_eye, "first_eye");
        in(look_at, "look_at");
        in(look_at_near, "look_at_near");
        in(free_look, "free_look");
        in(fixed_look, "fixed_look");
    }
};
const Tuning::Table<PlayerCamerasData> g_player_cameras{"engine_player_cameras"};

struct PlayerFallData
{
    float load_harm, worn_share, from_below;

    void Read(const Tuning::Section& in)
    {
        in(load_harm, "load_harm");
        in(worn_share, "worn_share");
        in(from_below, "from_below");
    }
};
const Tuning::Table<PlayerFallData> g_player_fall{"engine_player_fall"};

struct PlayerHitData
{
    float blast_volume, least_rumble;
    std::array<shared_str, 8> effects;
    float effect_strength;

    void Read(const Tuning::Section& in)
    {
        in(blast_volume, "blast_volume");
        in(least_rumble, "least_rumble");
        in(effects, "effects");
        in(effect_strength, "effect_strength");
    }
};
const Tuning::Table<PlayerHitData> g_player_hit{"engine_player_hit"};

struct PlayerDeathData
{
    shared_str camera, tutorial;
    std::array<shared_str, SND_DIE_COUNT> sounds;

    void Read(const Tuning::Section& in)
    {
        in(camera, "camera");
        in(tutorial, "tutorial");
        in(sounds, "sounds");
    }
};
const Tuning::Table<PlayerDeathData> g_player_death{"engine_player_death"};

struct PlayerTroublesData
{
    float bleeding_from, bleeding_louder, danger_from, danger_louder, psi_from, noise_fades;

    void Read(const Tuning::Section& in)
    {
        in(bleeding_from, "bleeding_from");
        in(bleeding_louder, "bleeding_louder");
        in(danger_from, "danger_from");
        in(danger_louder, "danger_louder");
        in(psi_from, "psi_from", 0.f, 0.999f);
        in(noise_fades, "noise_fades");
    }
};
const Tuning::Table<PlayerTroublesData> g_player_troubles{"engine_player_troubles"};

struct PlayerAimData
{
    float breath, crouched_sway, crouched_quick_sway;

    void Read(const Tuning::Section& in)
    {
        in(breath, "breath");
        in(crouched_sway, "crouched_sway");
        in(crouched_quick_sway, "crouched_quick_sway");
    }
};
const Tuning::Table<PlayerAimData> g_player_aim{"engine_player_aim"};
} // namespace

string32 ACTOR_DEFS::g_quick_use_slots[quick_slots_most] = {};
// skeleton

Flags32 psActorFlags =
{
    AF_GODMODE_RT |
    AF_AUTOPICKUP |
    AF_RUN_BACKWARD |
    AF_IMPORTANT_SAVE |
    AF_MULTI_ITEM_PICKUP
};


int psActorSleepTime = 1;

CActor::CActor() : CEntityAlive()
{
    m_hazards = std::make_unique<HazardSense>();
    m_around_eye = std::make_unique<CameraClearance>();
    m_around_body = std::make_unique<CameraClearance>();

    encyclopedia_registry = xr_new<CEncyclopediaRegistryWrapper>();
    game_news_registry = xr_new<CGameNewsRegistryWrapper>();

    // Cameras
    cameras[eacFirstEye] = xr_new<CCameraFirstEye>(this);
    cameras[eacFirstEye]->Load(g_player_cameras->first_eye.c_str());

    if (strstr(Core.Params, "-psp"))
        psActorFlags.set(AF_PSP, TRUE);
    else
        psActorFlags.set(AF_PSP, FALSE);

    if (psActorFlags.test(AF_PSP))
    {
        cameras[eacLookAt] = xr_new<CCameraLook2>(this);
        cameras[eacLookAt]->Load(g_player_cameras->look_at_near.c_str());
    }
    else
    {
        cameras[eacLookAt] = xr_new<CCameraLook>(this);
        cameras[eacLookAt]->Load(g_player_cameras->look_at.c_str());
    }
    cameras[eacFreeLook] = xr_new<CCameraLook>(this);
    cameras[eacFreeLook]->Load(g_player_cameras->free_look.c_str());
    cameras[eacFixedLookAt] = xr_new<CCameraFixedLook>(this);
    cameras[eacFixedLookAt]->Load(g_player_cameras->fixed_look.c_str());

    cam_active = eacFirstEye;
    fPrevCamPos = 0.0f;
    vPrevCamDir.set(0.f, 0.f, 1.f);
    fCurAVelocity = 0.0f;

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

    m_fCamHeightFactor = 0.f;

    m_bAnimTorsoPlayed = false;

    m_pPhysicsShell = nullptr;

    m_fFeelGrenadeRadius = 0.f;
    m_fFeelGrenadeTime = 0.f;

    //разрешить использование пояса в inventory
    inventory().SetBeltUseful(true);

    m_bPickupMode = false;

    SetZoomAimingMode(false);

    m_anims = xr_new<SActorMotions>();
    m_entity_condition = nullptr;
    m_statistic_manager = nullptr;
    //-----------------------------------------------------------------------------------
    m_memory = xr_new<CActorMemory>(this);
    m_told_out_border = false;
    m_hit_probability = 1.f;
    m_feel_touch_characters = 0;
    //-----------------------------------------------------------------------------------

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

    xr_delete(m_location_manager);
    xr_delete(m_memory);

    xr_delete(encyclopedia_registry);
    xr_delete(game_news_registry);
    for (auto& camera : cameras)
        xr_delete(camera);

    m_HeavyBreathSnd.destroy();
    m_BloodSnd.destroy();
    m_DangerSnd.destroy();

    xr_delete(m_pPhysics_support);

    xr_delete(m_anims);
}

void CActor::reinit()
{
    m_kicks = false;
    RequestInfiniteBoltRestock();
    character_physics_support()->movement()->CreateCharacter();
    character_physics_support()->movement()->SetPhysicsRefObject(this);
    CEntityAlive::reinit();
    CInventoryOwner::reinit();

    material().reinit();

    m_focus.Clear();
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
    m_posture.Load();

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

    //// m_PhysicMovementControl: Foots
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
    m_crash_speeds = {cs_min, cs_max};
    m_crash_load = _max(READ_IF_EXISTS(pSettings, r_float, section, "fall_load_harm", g_player_fall->load_harm), 0.f);
    m_crash_worn_share = _max(READ_IF_EXISTS(pSettings, r_float, section, "fall_worn_share", g_player_fall->worn_share), 0.f);

    set_box(section, *character_physics_support()->movement(), 2);
    set_box(section, *character_physics_support()->movement(), 1);
    set_box(section, *character_physics_support()->movement(), 0);

    m_gait.Load(section);
    m_handling.Load(*pSettings, section);
    m_landing_roll.Load(section);
    m_roll_motion.Load(*pSettings, "landing_roll");
    m_parkour.Load(*pSettings);
    m_knife_kills.Load(*pSettings);
    // The tumble of the body and the gear, 2D like the heavy breath. Created on first use, see StartFallRoll.
    m_fall_roll_snd_name = READ_IF_EXISTS(pSettings, r_string, section, "fall_roll_snd", g_player_fall_roll->sound.c_str());
    m_fBreath = READ_IF_EXISTS(pSettings, r_float, section, "breath_koef", g_player_aim->breath);

    m_fZoomInertion = 0.f;
    m_fRecoilCoeff = 1.f;

    m_fCamHeightFactor = pSettings->r_float(section, "camera_height_factor");
    character_physics_support()->movement()->SetJumpUpVelocity(m_gait.jump);
    float AirControlParam = pSettings->r_float(section, "air_control_param");
    character_physics_support()->movement()->SetAirControlParam(AirControlParam);

    m_fPickupInfoRadius = pSettings->r_float(section, "pickup_info_radius");

    m_fFeelGrenadeRadius = pSettings->read_if_exists<float>(section, "feel_grenade_radius", g_player->grenade_near);
    m_fFeelGrenadeTime = pSettings->read_if_exists<float>(section, "feel_grenade_time", g_player->grenade_after);
    m_fFeelGrenadeTime *= 1000.0f;

    character_physics_support()->in_Load(section);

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
        if (cnt == 0)
        {
            Msg("~ [%s] is missing sounds for type [%s]", hit_snd_sect, hit_name);
        }
        sndHit[hit_type].reserve(cnt);
        for (int i = 0; i < cnt; ++i)
        {
            sndHit[hit_type].emplace_back().create(_GetItem(hit_snds, i, buf), st_Effect, sg_SourceType);
        }
    }

    for (size_t i = 0; i < std::size(sndDie); ++i)
        sndDie[i].create(strconcat(buf, cName().c_str(), "\\", g_player_death->sounds[i].c_str()), st_Effect,
            SOUND_TYPE_MONSTER_DYING);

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

    //-----------------------------------------
    //---------------------------------------------------------------------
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
    HDS.power *= g_accessibility.damage_taken;
    if (HDS.hit_type < ALife::eHitTypeBurn || HDS.hit_type >= ALife::eHitTypeMax)
    {
        string256 err;
        xr_sprintf(err, "Unknown/unregistered hit type [%d]", HDS.hit_type);
        R_ASSERT2(0, err);
    }

    float sound_seconds = 0.f;
    bool bPlaySound = true;
    if (!g_Alive())
        bPlaySound = false;

    if (!sndHit[HDS.hit_type].empty() && conditions().PlayHitSound(pHDS))
    {
        ref_sound& S = sndHit[HDS.hit_type][m_hit_takes[HDS.hit_type].next(u32(sndHit[HDS.hit_type].size()))];
        bool b_snd_hit_playing = sndHit[HDS.hit_type].end() !=
            std::find_if(sndHit[HDS.hit_type].begin(), sndHit[HDS.hit_type].end(), playing_pred());

        if (ALife::eHitTypeExplosion == HDS.hit_type)
        {
            if (this == Level().CurrentEntity())
            {
                S.set_volume(g_player_hit->blast_volume);
                if (g_accessibility.deafening && !m_sndShockEffector)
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
        sound_seconds = S.get_length_sec();
    }

    PadShake shake =
        shake_of(HDS.hit_type, HDS.damage(), HDS.phys_impulse(), std::max(sound_seconds, g_player_hit->least_rumble));
    if (ALife::eHitTypeExplosion == HDS.hit_type)
        shake = m_blast_rumble.begin(shake, Device.fTimeGlobal);
    if (!m_sndShockEffector && (HDS.hit_type != ALife::eHitTypeRadiation || carries_dosimeter(*this)))
        pInput->Feedback(CInput::FeedbackController, shake.heavy, shake.light, shake.seconds);

    // slow actor, only when he gets hit
    m_movement.SlowDown(conditions().HitSlowmo(pHDS));

    //---------------------------------------------------------------
    if ((Level().CurrentViewEntity() == this) && (HDS.hit_type == ALife::eHitTypeFireWound))
    {
        HitSector(HDS.who, Level().Objects.net_Find(HDS.weaponID));
    }

    if ((MovingState() & mcSprint) && Level().CurrentEntity() == this && conditions().DisableSprint(pHDS))
    {
        bool const is_special_burn_hit_2_self = (pHDS->who == this) && (pHDS->boneID == BI_NONE) &&
            ((pHDS->hit_type == ALife::eHitTypeBurn) || (pHDS->hit_type == ALife::eHitTypeLightBurn));
        if (!is_special_burn_hit_2_self)
            m_movement.StopSprint();
    }
    // the damage indicator shows the side by itself
    if (!m_disabled_hitmarks && !screen::shows_damage())
    {
        bool b_fireWound = (pHDS->hit_type == ALife::eHitTypeFireWound || pHDS->hit_type == ALife::eHitTypeWound_2);
        b_initiated = b_initiated && (pHDS->hit_type == ALife::eHitTypeStrike);

        if (b_fireWound || b_initiated)
            HitMark(HDS.damage(), HDS.dir, HDS.who, HDS.bone(), HDS.p_in_bone_space, HDS.impulse, HDS.hit_type);
    }

    if (GodMode())
    {
        HDS.power = 0.0f;
        inherited::Hit(&HDS);
        return;
    }

    HDS.power = HitArtefactsOnBelt(HDS.damage(), HDS.hit_type);
    if (g_Alive())
    {
        CScriptHit tLuaHit;

        tLuaHit.m_fPower = HDS.power;
        tLuaHit.m_fImpulse = HDS.impulse;
        tLuaHit.m_tDirection = HDS.direction();
        tLuaHit.m_tHitType = HDS.hit_type;
        tLuaHit.m_tpDraftsman = CGameObject::lua_game_object(HDS.who);
        tLuaHit.m_tag = HDS.tag;

        static CScriptFunction<bool> before_hit("_G.CActor__BeforeHitCallback");
        if (before_hit.find() && !before_hit(smart_cast<CGameObject*>(this->lua_game_object()), &tLuaHit, HDS.boneID))
            return;

        HDS.power = tLuaHit.m_fPower;
        HDS.impulse = tLuaHit.m_fImpulse;
        HDS.dir = tLuaHit.m_tDirection;
        HDS.hit_type = tLuaHit.type(HDS.hit_type);

        /* AVO: send script callback*/
        if (const auto& listener = callback(GameObject::eHit))
            listener(this->lua_game_object(), HDS.damage(), HDS.direction(), CGameObject::lua_game_object(HDS.who),
                HDS.boneID);
    }
    // the health a hit takes is the condition's to apply later: what is due, before and after
    const float due = conditions().GetHealth() + conditions().PendingHealthDelta();
    inherited::Hit(&HDS);
    DamageIndicate(HDS, due - (conditions().GetHealth() + conditions().PendingHealthDelta()));
}

void CActor::DamageIndicate(const SHit& hit, float lost)
{
    // a side to show: not the actor's own (a fall), not a dose or the psy field; a hit that hurt
    if (!screen::shows_damage() || m_disabled_hitmarks || !g_Alive() || Level().CurrentEntity() != this || hit.who == this || lost <= EPS_L)
        return;
    if (hit.hit_type == ALife::eHitTypeRadiation || hit.hit_type == ALife::eHitTypeTelepatic)
        return;
    screen::mark_damage(Fvector(hit.dir).invert(), lost / std::max(conditions().GetMaxHealth(), EPS_L));
}

void CActor::HitMark(float P, Fvector dir, IGameObject* who_object, s16 element, Fvector position_in_bone_space,
    float impulse, ALife::EHitType hit_type_)
{
    // hit marker
    if (/*(hit_type==ALife::eHitTypeFireWound||hit_type==ALife::eHitTypeWound_2) && */
        g_Alive() && (Level().CurrentEntity() == this))
    {
        CEffectorCam* ce = Cameras().GetCamEffector((ECamEffectorType)effFireHit);
        if (ce)
            return;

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

        // With the look, round in eighths over his right, against it and back over his left.
        size_t side = 0;
        for (float edge = PI_DIV_8; side < 4 && ang_diff > edge; edge += PI_DIV_4)
            ++side;
        if (side && side < 4 && !bUp)
            side = 8 - side;
        AddEffector(Cameras(), effFireHit, g_player_hit->effects[side], P * g_player_hit->effect_strength);

    } // if hit_type
}

void CActor::HitSignal(float perc, Fvector& vLocalDir, IGameObject* who, s16 element)
{

    if (g_Alive())
    {
        // check damage bone
        Fvector D;
        XFORM().transform_dir(D, vLocalDir);

        float yaw, pitch;
        D.getHP(yaw, pitch);
        IRenderVisual* pV = Visual();
        IKinematicsAnimated* tpKinematics = smart_cast<IKinematicsAnimated*>(pV);
        VERIFY(tpKinematics);
        MotionID motion_ID = m_anims->m_normal.m_damage[iFloor(HitMotion(element) +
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
    inherited::Die(who);

    u16 I = inventory().FirstSlot();
    u16 E = inventory().LastSlot();

    for (; I <= E; ++I)
    {
        PIItem item_in_slot = inventory().ItemFromSlot(I);
        if (I == inventory().GetActiveSlot())
        {
            if (item_in_slot)
            {
                CGrenade* grenade = smart_cast<CGrenade*>(item_in_slot);
                if (grenade)
                    grenade->DropGrenade();
                else
                    item_in_slot->SetDropManual(TRUE);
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
    const auto& l_blist = inventory().m_belt;
    while (!l_blist.empty())
        inventory().Ruck(l_blist.front());

    sndDie[Random.randI(SND_DIE_COUNT)].play_at_pos(this, Position());

    m_HeavyBreathSnd.stop();
    m_BloodSnd.stop();
    m_DangerSnd.stop();

    pcstr camera = READ_IF_EXISTS(pSettingsGrizzly, r_string, "gameplay", "actor_death_camera", g_player_death->camera.c_str());

    if (xr_strcmp("firsteye", camera) == 0 || g_first_person_death)
        cam_Set(eacFirstEye);
    else if (xr_strcmp("freelook", camera) == 0)
        cam_Set(eacFreeLook);
    else if (xr_strcmp("fixedlook", camera) == 0)
        cam_Set(eacFixedLookAt);

    CCustomOutfit* outfit = GetOutfit();
    xr_string corpse_visual = outfit && pSettings->line_exist(outfit->cNameSect(), "npc_visual")
        ? pSettings->r_string(outfit->cNameSect(), "npc_visual")
        : g_player->figure.c_str();
    if (!strext(corpse_visual.c_str()))
        corpse_visual += ".ogf";
    ChangeVisual(corpse_visual.c_str());

    screen::hide_dialogs();
    start_tutorial(g_player_death->tutorial.c_str());

    m_command = {};
    MoveSense sense = SenseMovement();
    sense.alive = false;
    AnswerMovement(m_movement.Follow(sense));

    xr_delete(m_sndShockEffector);
}

void CActor::SwitchOutBorder(bool new_border_state)
{
    if (new_border_state)
    {
        if (const auto& listener = callback(GameObject::eExitLevelBorder))
            listener(lua_game_object());
    }
    else
    {
        if (const auto& listener = callback(GameObject::eEnterLevelBorder))
            listener(lua_game_object());
    }
    m_told_out_border = new_border_state;
}

void CActor::RenewCrashSpeeds()
{
    const float harder =
        1.f + m_crash_load * clampr(inventory().TotalWeight(), 0.f, g_player->heaviest_load) / g_player->half_of_himself;
    character_physics_support()->movement()->SetCrashSpeeds(m_crash_speeds.x / harder, m_crash_speeds.y / harder);
}

// A suit meets a blow from aside in full, but it does not carry the weight of a man who comes down on the ground.
float CActor::WornShareOf(const ICollisionDamageInfo& blow) const
{
    Fvector way;
    blow.HitDir(way);
    return way.y > g_player_fall->from_below ? m_crash_worn_share : 1.f;
}

void CActor::g_Physics(Fvector& _accel, float jump, float dt)
{
    RenewCrashSpeeds();
    // Correct accel
    Fvector accel;
    accel.set(_accel);
    accel.mul(1.f - m_movement.Slowdown());

    // The roll drives the body itself: a fixed speed where the player looks, untouched by the hit
    // slow-down the landing has just applied (that was the standstill and the "slow at low health"
    // feel), by stamina, by the crouch factor or by the speed the player arrived with. Metres per
    // second; the movement control takes a tenth of the vector's length as its velocity ceiling.
    if (m_movement.Mode() == MoveMode::Roll)
        accel.mul(WalkFrame().forward,
            _max(m_landing_roll.MeanSpeed() * m_roll_motion.Pace(m_movement.RollShare()), 0.f) * 10.f);
    else if (m_movement.Mode() == MoveMode::Slide)
        accel.mul(m_act.from.k, m_act.speed * 10.f);

    const bool carried = m_movement.Carried();
    if (g_Alive())
    {
        if (m_movement.Mode() == MoveMode::Ladder && !cameras[eacFirstEye]->bClampYaw)
            accel.set(0.f, 0.f, 0.f);
        if (carried)
        {
            // The step is taken all the same: the borders and the water are told by it.
            accel.set(0.f, 0.f, 0.f);
            character_physics_support()->movement()->SetPosition(Position());
            character_physics_support()->movement()->SetVelocity(0.f, 0.f, 0.f);
        }
        const Fvector look = m_movement.Rolls() ? WayOfLook() : cameras[cam_active]->pose.forward();
        character_physics_support()->movement()->Calculate(accel, look, 0, jump, dt, false);
        bool new_border_state = character_physics_support()->movement()->isOutBorder();
        if (m_told_out_border != new_border_state && Level().CurrentEntity() == this)
        {
            SwitchOutBorder(new_border_state);
        }
        if (!carried)
            character_physics_support()->movement()->GetPosition(Position());
    }

    if (g_Alive() && !carried)
    {
        // Landing roll: jump held on touchdown and a real landing hit. Survival is judged on what
        // the ROLL costs (LandingRoll::HealthLost through the same armour and immunity path), not on
        // the stiff landing: a fall only the tumble survives is rolled, and the roll's loss
        // replaces the stock one before the hit below is sent - one hit per landing. When even
        // the roll would kill, there is no roll and the stock hit stands.
        {
            CPHMovementControl* mc = character_physics_support()->movement();
            if (!m_movement.Rolls() && !fis_zero(mc->gcontact_HealthLost) && (GetWishfulBodyState() & mcJump) &&
                !sitting() && Level().CurrentEntity() == this)
            {
                const float roll_loss =
                    m_landing_roll.HealthLost(mc->GetContactSpeed(), mc->GetMinCrashSpeed(), mc->GetMaxCrashSpeed());
                const ICollisionDamageInfo& blow = *mc->CollisionDamageInfo();
                const float predicted =
                    conditions().PredictHealthLoss(roll_loss, blow.HitType(), mc->ContactBone(), WornShareOf(blow));
                if (predicted < conditions().GetHealth() && StartFallRoll())
                {
                    mc->gcontact_HealthLost = roll_loss;
                    mc->gcontact_Power *= 1.f - m_landing_roll.damage_reduction;
                }
            }
        }

        // The roll has the way of the head from the touchdown on.
        if (character_physics_support()->movement()->gcontact_Was && !m_movement.Rolls())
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
            //				Hit
            //(m_PhysicMovementControl->gcontact_HealthLost,hdir,di->DamageInitiator(),m_PhysicMovementControl->ContactBone(),di->HitPos(),0.f,ALife::eHitTypeStrike);//s16(6
            //+ 2*::Random.randI(0,2))
            if (Level().CurrentEntity() == this)
            {
                SHit HDS = SHit(character_physics_support()->movement()->gcontact_HealthLost,
                    //.								0.0f,
                    hdir, di->DamageInitiator(), character_physics_support()->movement()->ContactBone(), di->HitPos(),
                    0.f, di->HitType(), 0.0f, b_hit_initiated);

                HDS.weaponID = HDS.whoID;
                HDS.worn_share = WornShareOf(*di);
                Level().Post(GameEvent::Hit(ID(), HDS));
            }
        }
    }
}

void CActor::FollowBody()
{
    // Who sits, climbs over, flies through walls or lies dead is placed by something else.
    if (sitting() || !getEnabled() || !Ready() || !g_Alive() || Level().CurrentEntity() != this || m_movement.Carried())
        return;

    CPHMovementControl* body = character_physics_support()->movement();
    if (body->CharacterExist())
        body->InterpolatePosition(Position());
}
extern float g_fov;

float CActor::currentFOV()
{
    float health = conditions().GetHealth();
    clamp(health, 0.0f, 1.0f);

    const float fovScale = g_player_view->share_of(health) * m_adrenaline.view_scale();
    float actorFov = g_fov * fovScale;
    clamp(actorFov, g_player_view->fov_limits.x, g_player_view->fov_limits.y);

    if (!psHUD_Flags.is(HUD_WEAPON | HUD_WEAPON_RT | HUD_WEAPON_RT2))
        return actorFov;

    CWeapon* const pWeapon = smart_cast<CWeapon*>(inventory().ActiveItem());
    const bool isWeaponZoomed = pWeapon && pWeapon->IsZoomed();
    if (eacFirstEye != cam_active || (!isWeaponZoomed && !m_pda.IsRaised()))
        return actorFov;

    const bool hasZoomTexture = isWeaponZoomed && pWeapon->ZoomTexture();
    const float zoomFactor = isWeaponZoomed ? pWeapon->GetZoomFactor() : m_pda.Zoom();

    // The scope shows its picture once the weapon has come up to the eye.
    if (hasZoomTexture && (zoomFactor < 1.f || pWeapon->IsRotatingToZoom()))
        return actorFov;

    float baseFov = (hasZoomTexture ? g_player_view->scope_fov : g_fov) * fovScale;
    clamp(baseFov, g_player_view->fov_limits.x, g_player_view->fov_limits.y);
    return rad2deg(2.f * atanf(tanf(deg2rad(baseFov) * 0.5f) / zoomFactor));
}

void CActor::UpdateCL()
{
    if (g_Alive() && sitting().on_feet())
        presence::tell({.object = ID(),
            .kind = Presence::Kind::Player,
            .place = Position(),
            .mass = character_physics_support()->movement()->GetMass(),
            .breadth = g_player->grass_breadth,
            .press = g_player->grass_press});

    if (g_Alive() && Level().CurrentViewEntity() == this)
    {
        if (screen::exists() && !screen::has_dialog() && !sitting())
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
    g_player_hud->settle();
    m_pda.Update();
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
    sitting().follow();

    m_snd_noise -= g_player_troubles->noise_fades * Device.fTimeDelta;

    inherited::UpdateCL();
    m_pPhysics_support->in_UpdateCL();

    UpdateGamepad(Device.fTimeDelta); // before the aiming of the last frame is forgotten

    SetZoomAimingMode(false);
    CWeapon* pWeapon = smart_cast<CWeapon*>(inventory().ActiveItem());

    cam_Update(float(Device.dwTimeDelta) / 1000.0f, currentFOV());

    // Whoever he sits for looks from a place of their own.
    if (Level().CurrentViewEntity() == this && !SitsFor())
        Device.OnCameraUpdated();

    m_focus.Update(m_bPickupMode ? m_fPickupInfoRadius : 0.f);
    TakeFocusedItem();
    if (Level().CurrentViewEntity() == this)
        m_posture.Update(*this);
    da_ai_update_actor();

    if (Level().CurrentViewEntity() == this)
        m_hazards->Update(*this);

    if (Level().CurrentEntity() && this->ID() == Level().CurrentEntity()->ID())
    {
        psHUD_Flags.set(HUD_CROSSHAIR_RT2, true);
        psHUD_Flags.set(HUD_DRAW_RT, true);
    }
    bool holds_breath = false;
    if (pWeapon)
    {
        if (pWeapon->IsZoomed())
            holds_breath = SteadyAim();

        if (Level().CurrentEntity() && this->ID() == Level().CurrentEntity()->ID())
        {
            float fire_disp_full = pWeapon->GetFireDispersion(true, true);
            m_fdisp_controller.SetDispertion(fire_disp_full);

            fire_disp_full = m_fdisp_controller.GetCurrentDispertion();

            screen::spread_crosshair(fire_disp_full);
            screen::show_crosshair(pWeapon->use_crosshair());

            BOOL B = true;

            psHUD_Flags.set(HUD_WEAPON_RT, B);

            B = B && (pWeapon->show_crosshair() || cam_active != eacFirstEye);

            psHUD_Flags.set(HUD_CROSSHAIR_RT2, B);

            psHUD_Flags.set(HUD_DRAW_RT, pWeapon->show_indicators());
        }
    }
    else
    {
        if (m_pda.IsRaised())
            holds_breath = SteadyAim();
        if (Level().CurrentEntity() && this->ID() == Level().CurrentEntity()->ID())
        {
            screen::close_crosshair();
            screen::show_crosshair(false);
        }
    }

    UpdateDefferedMessages();

    if (g_Alive())
        CStepManager::update(this == Level().CurrentViewEntity());

    spatial.type |= STYPE_REACTTOSOUND;

    // What he hears is told anew every frame, so nothing of it outlives its cause.
    const bool hears = g_Alive() && this == Level().CurrentViewEntity();
    GEnv.Sound->set_state(SoundStates::TALK, "player", hears && IsTalking() ? 1.f : 0.f);
    GEnv.Sound->set_state(SoundStates::BREATH, "player", hears && holds_breath ? 1.f : 0.f);
    // A light trouble may last for days: the world is heard through it as it is.
    const float unheard = g_player_troubles->psi_from;
    GEnv.Sound->set_state(SoundStates::PSI, "player",
        hears ? std::max(conditions().GetPsy() - unheard, 0.f) / (1.f - unheard) : 0.f);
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
    if (const std::optional<PadShake> shake = m_blast_rumble.next(Device.fTimeGlobal))
        pInput->Feedback(CInput::FeedbackController, shake->heavy, shake->light, shake->seconds);

    if (IsFocused())
        g_player_hud->update(Cameras().hands().matrix(), MovesOfHands());
    else
        g_hud_mirror = 1.f; // no first-person hud while the view is elsewhere

    if (psActorFlags.test(AF_MULTI_ITEM_PICKUP))
        m_bPickupMode = false;

    m_adrenaline.step(Device.fTimeDelta);
    m_dangling.update(*this);
}

void CActor::StartAimSway(const shared_str& section)
{
    Cameras().RemoveCamEffector(eCEActorMoving);
    auto* sway = smart_cast<CEffectorZoomInertion*>(Cameras().GetCamEffector(eCEZoom));
    if (!sway)
    {
        sway = xr_new<CEffectorZoomInertion>();
        sway->Init(section);
        Cameras().AddCamEffector(sway);
    }
    sway->SetRndSeed(GetZoomRndSeed());
}

void CActor::StopAimSway() { Cameras().RemoveCamEffector(eCEZoom); }

bool CActor::SteadyAim()
{
    SetZoomAimingMode(true);

    float share = 1.f;
    if (const u32 state = MovingState(); state & mcCrouch)
        share = isActorAccelerated(state, IsZoomAimingMode()) ? g_player_aim->crouched_quick_sway :
                                                               g_player_aim->crouched_sway;

    bool holds_breath = false;
    ForAllActionKeys(kSPRINT_TOGGLE, [&](size_t, int key)
    {
        holds_breath = pInput->iGetAsyncKeyState(key);
        return holds_breath;
    });

    // Dead Air drains stamina while the sprint action steadies the aim.
    if (holds_breath)
    {
        conditions().ChangePower(-m_fBreath * conditions().fdelta_time());
        share *= 1.f - conditions().GetPower();
    }

    if (auto* const sway = smart_cast<CEffectorZoomInertion*>(Cameras().GetCamEffector(eCEZoom)))
        sway->SetParams(m_fZoomInertion * share);
    return holds_breath;
}

hud_body CActor::MovesOfHands()
{
    hud_body moves;
    moves.landed = std::exchange(m_landing_speed, 0.f);
    if (sitting())
        return moves;

    moves.velocity = WalkFrame().flat(character_physics_support()->movement()->GetVelocity());
    if (const auto* const bobbing = smart_cast<CEffectorBobbing*>(Cameras().GetCamEffector(eCEBobbing)))
    {
        moves.step = bobbing->StepPhase();
        moves.stride = bobbing->StepAmplitude();
    }
    return moves;
}

bool CActor::AreHandsBusy() const
{
    const auto up = [](CInventoryItem* item) {
        CHudItem* const held = item ? item->cast_hud_item() : nullptr;
        return held && !held->IsHidden();
    };
    return m_pda.IsShown() || up(inventory().ActiveItem()) || up(inventory().ItemFromSlot(DETECTOR_SLOT));
}

float NET_Jump = 0;
void CActor::shedule_Update(u32 DT)
{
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
            else if (const attachable_hud_item* const held = g_player_hud->attached_item(0); held && held->inventory_item())
            {
                g_player_hud->detach_item_idx(0);
            }
        }
        else
        {
            g_player_hud->detach_all_items();
        }
    }

    if (!getEnabled() || !Ready())
    {
        m_command.Answered();
        inherited::shedule_Update(DT);
        return;
    }

    clamp(DT, 0u, g_player->longest_step);
    float dt = float(DT) / 1000.f;

    //----------- for E3 -----------------------------
    //	if (Local() && (OnClient() || Level().CurrentEntity()==this))
    if (Level().CurrentEntity() == this)
    //------------------------------------------------
    {
        if (sitting())
            sitting().control(m_command.Intent());
        else
        {
            if (!m_movement.InMotion() && (m_command.Asked(kL_STRAFE) || m_command.Asked(kR_STRAFE)))
                m_movement.StopSprint();
            const u32 wish = GetWishfulBodyState();

            PlanMovement(wish, NET_SavedAccel, NET_Jump, dt);
            g_cl_Orientate(MovingState(), dt);
            g_Orientate(MovingState(), dt);
            RenewLookTurns();

            g_Physics(NET_SavedAccel, NET_Jump, dt);

            SettleMovement(wish, dt);
            g_SetAnimation(MovingState());
        }

        // Check for game-contacts
        Fvector C;
        float R;

        Center(C);
        R = Radius();
        feel_touch_update(C, R);
        Feel_Grenade_Update(m_fFeelGrenadeRadius);

        // Dropping
        if (b_DropActivated)
        {
            f_DropPower += dt * g_player->drop_gathers;
            clamp(f_DropPower, 0.f, 1.f);
        }
        else
        {
            f_DropPower = 0.f;
        }
        // Only what is switched, a sprint and a crouch, stays on by itself.
        m_command.Answered();
    }
    if (this == Level().CurrentViewEntity())
    {
        UpdateMotionIcon(MovingState());
    };
    NET_Jump = 0;

    inherited::shedule_Update(DT);

    //эффектор включаемый при ходьбе
    if (!sitting())
    {
        auto* bobbing = smart_cast<CEffectorBobbing*>(Cameras().GetCamEffector(eCEBobbing));
        if (!bobbing)
        {
            bobbing = xr_new<CEffectorBobbing>();
            Cameras().AddCamEffector(bobbing);
        }
        // The body is led by a motion of its own there.
        const u32 bobs = m_act.GoesOn() ? 0 : MovingState();
        bobbing->SetState(bobs, conditions().IsLimping(), IsZoomAimingMode());
    }

    //звук тяжелого дыхания при уталости и хромании
    if (this == Level().CurrentEntity())
    {
        if (conditions().IsLimping() && g_Alive() && !psActorFlags.test(AF_GODMODE_RT))
        {
            if (!m_HeavyBreathSnd._feedback())
            {
                m_HeavyBreathSnd.play_at_pos(this, Fvector().set(0, g_player_voice->height, 0), sm_Looped | sm_2D);
            }
            else
            {
                m_HeavyBreathSnd.set_position(Fvector().set(0, g_player_voice->height, 0));
            }
        }
        else if (m_HeavyBreathSnd._feedback())
        {
            m_HeavyBreathSnd.stop();
        }

        // -------------------------------
        float bs = conditions().BleedingSpeed();
        if (bs > g_player_troubles->bleeding_from && g_Alive())
        {
            Fvector snd_pos;
            snd_pos.set(0, g_player_voice->height, 0);
            if (!m_BloodSnd._feedback())
                m_BloodSnd.play_at_pos(this, snd_pos, sm_Looped | sm_2D);
            else
                m_BloodSnd.set_position(snd_pos);

            float v = bs + g_player_troubles->bleeding_louder;

            m_BloodSnd.set_volume(v);
        }
        else
        {
            if (m_BloodSnd._feedback())
                m_BloodSnd.stop();
        }

        // -------------------------------
        bs = conditions().GetZoneDanger();
        if (bs > g_player_troubles->danger_from && g_Alive())
        {
            Fvector snd_pos;
            snd_pos.set(0, g_player_voice->height, 0);
            if (!m_DangerSnd._feedback())
                m_DangerSnd.play_at_pos(this, snd_pos, sm_Looped | sm_2D);
            else
                m_DangerSnd.set_position(snd_pos);

            float v = bs + g_player_troubles->danger_louder;

            m_DangerSnd.set_volume(v);
        }
        else
        {
            if (m_DangerSnd._feedback())
                m_DangerSnd.stop();
        }
    }

    //если в режиме HUD, то сама модель актера не рисуется
    if (!character_physics_support()->IsRemoved())
        setVisible(IsBodySeen());

    //	UpdateSleep									();

    //для свойст артефактов, находящихся на поясе
    UpdateArtefactsOnBeltAndOutfit();
    m_pPhysics_support->in_shedule_Update(DT);
};
// ---- landing roll -------------------------------------------------------------------------

bool CActor::FallRollAllowsCommand(int cmd) const
{
    // Only what a tumbling player could still do: quit to the menu, the console, screenshots,
    // saves, and stay low at the end. Movement, weapons, inventory and use wait for the roll to end.
    switch (cmd)
    {
    case kQUIT:
    case kCONSOLE:
    case kCROUCH:
    case kCROUCH_TOGGLE:
    case kSCREENSHOT:
    case kQUICK_SAVE:
    case kQUICK_LOAD:
    case kPAUSE:
        return true;
    default:
        return false;
    }
}

bool CActor::StartFallRoll(bool debug)
{
    if (!m_roll_motion || !m_movement.AskRoll(m_landing_roll.time))
        return false;

    const CCameraBase& eye = *cam_FirstEye();
    Fmatrix body = Fmatrix().setXYZ(0.f, r_torso.yaw, 0.f);
    body.c = XFORM().c;
    IKinematics* const skeleton = smart_cast<IKinematics*>(Visual());
    m_roll_start = {-std::asin(clampr(eye.pose.forward().y, -1.f, 1.f)), CurrentHeight / StandingEyeHeight(),
        skeleton ? PosedBody::Ahead(*skeleton, XFORM(), body) : 0.f};
    m_act.left = m_act.eye_left = 0.f;
    m_roll_from = XFORM().c;
    m_roll_stands = 1.f;
    m_roll_hands.take({.owner = hands::Owner::Roll, .left_item = true, .at_once = true});
    if (g_player_hud)
        g_player_hud->body_play(
            g_player_fall_roll->hands.c_str(), g_player_fall_roll->motion.c_str(), m_landing_roll.time);
    // The sound is created here, not in Load: an actor section loaded before the content
    // archives were mounted or without the sound system present kept a dead handle for good.
    if (!m_fall_roll_snd._handle())
        m_fall_roll_snd.create(m_fall_roll_snd_name.c_str(), st_Effect, sg_SourceType);
    if (m_fall_roll_snd._handle())
        m_fall_roll_snd.play(this, sm_2D);
    if (debug)
        Msg("- fall roll: sound '%s' handle %s, %.2f s, feedback %s", m_fall_roll_snd_name.c_str(),
            m_fall_roll_snd._handle() ? "ok" : "none", m_fall_roll_snd.get_length_sec(),
            m_fall_roll_snd._feedback() ? "yes" : "no");
    return true;
}

BodyPose CActor::RollNow() const
{
    // A body gathers speed later than the motion has it: palms and feet stay where they were put on the ground all the
    // same. What a wall keeps back is not followed further than that.
    const float behind_most = g_player_fall_roll->behind;
    const float share = m_movement.RollShare();
    const auto& boxes = character_physics_support()->movement()->Boxes();
    const auto height = [&boxes](Stance stance) { return boxes[u32(stance)].vMax.y - boxes[u32(stance)].vMin.y; };
    const float crouched = height(Stance::Crouched) / height(Stance::Upright);
    BodyPose pose = m_roll_motion.At(
        share, m_roll_start, crouched + (1.f - crouched) * m_roll_stands, g_hud_mirror < 0.f);
    const Fvector gone = Fvector().sub(XFORM().c, m_roll_from);
    const float way = gone.dotproduct(Fvector().setHP(r_torso.yaw, 0.f));
    pose.Move({0.f, 0.f, clampr(m_roll_motion.Way(share) - way, -behind_most, behind_most) * (1.f - share)});
    return pose;
}

void CActor::EndFallRoll()
{
    m_posed_body.Leave(smart_cast<IKinematics*>(Visual()), character_ik_controller());
    if (g_player_hud)
        g_player_hud->body_stop();
    m_roll_hands.give_back();
}

void CActor::renderable_Parts(SceneParts& parts)
{
    VERIFY(_valid(XFORM()));
    inherited::renderable_Parts(parts);
    CInventoryOwner::renderable_Parts(parts);
}

bool CActor::renderable_ShadowGenerate()
{
    // The hidden first-person body must not leave an orphaned world shadow.
    if (Level().CurrentViewEntity() == this && !IsBodySeen())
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

float CActor::ffGetFov() const { return g_player->sight_fov; }
float CActor::ffGetRange() const { return g_player->sight_range; }

// HUD
void CActor::OnHUDDraw(SceneParts& hands)
{
    R_ASSERT(IsFocused());
    g_player_hud->scene_parts(*H_Root(), hands);
}

void CActor::ForceTransform(const Fmatrix& m)
{
    // What he was at has stayed where he was.
    StopAct();
    // The place is settled by a physics step of a box at the target; the body still stands at the old place and, being
    // near, would throw that box off.
    CPHMovementControl& movement = *character_physics_support()->movement();
    movement.CollisionEnable(FALSE);
    character_physics_support()->ForceTransform(m);
    movement.CollisionEnable(TRUE);
    if (!g_Alive())
        return;
    movement.ResetGroundContact();
    m_movement.Placed();
}

void CActor::ForceTransformAndDirection(const Fmatrix& m)
{
    Fvector xyz;
    m.getHPB(xyz);

    ForceTransform(m);
    cam_Active()->Set(-xyz.x, -xyz.y, -xyz.z);
}

float CActor::Radius() const
{
    float R = inherited::Radius();
    CWeapon* W = smart_cast<CWeapon*>(inventory().ActiveItem());
    if (W)
        R += W->Radius();
    return R;
}

bool CActor::use_bolts() const
{
    return CInventoryOwner::use_bolts();
};

int g_iCorpseRemove = 1;

bool CActor::NeedToDestroyObject() const
{
    return false;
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
}

void CActor::OnItemDrop(CInventoryItem* inventory_item, bool just_before_destroy)
{
    CInventoryOwner::OnItemDrop(inventory_item, just_before_destroy);

    CCustomOutfit* outfit = smart_cast<CCustomOutfit*>(inventory_item);
    if (outfit && inventory_item->m_ItemCurrPlace.type == eItemPlaceSlot)
    {
        outfit->ApplySkinModel(*this, false, false);
    }

    CWeapon* weapon = smart_cast<CWeapon*>(inventory_item);
    if (weapon && inventory_item->m_ItemCurrPlace.type == eItemPlaceSlot)
    {
        weapon->OnZoomOut();
        UncoverNightVision(weapon->ID());
    }

    // The next one of the kind takes the place of a grenade; the place of grenades alone is filled with any other as well.
    const u16 slot = inventory_item->BaseSlot();
    if (!just_before_destroy && (slot == GRENADE_SLOT || smart_cast<CGrenade*>(inventory_item)) &&
        !inventory().ItemFromSlot(slot))
    {
        PIItem grenade = inventory().Same(inventory_item, true);
        if (!grenade && slot == GRENADE_SLOT)
            grenade = inventory().SameSlot(slot, inventory_item, true);

        if (grenade)
            inventory().Slot(slot, grenade, true, true);
    }

    // What the actor lets go of is thrown before his feet.
    if (auto* object = smart_cast<CInventoryItemObject*>(inventory_item);
        object && !just_before_destroy && !object->HasLaunchVelocity())
    {
        Fvector direction = Direction();
        direction.y = -g_player->drop_down;
        direction.normalize_safe();
        object->LaunchWith(direction * g_player->drop_speed);
    }
}

void CActor::OnItemDropUpdate()
{
    CInventoryOwner::OnItemDropUpdate();

    for (auto& it : inventory().m_all)
        if (it->IsInvalid() && !attached(it))
            attach(it);
}

void CActor::UpdateArtefactsOnBeltAndOutfit()
{
    if (!conditions().Wear() || GetOutfit() || smart_cast<CHelmet*>(inventory().ItemFromSlot(HELMET_SLOT)) ||
        !GetNightVisionStatus())
        return;
    const auto* const device = smart_cast<CTorch*>(inventory().ItemFromSlot(NVD_SLOT));
    if (!device || !device->NightVisionSection().size())
        SwitchNightVision(false);
}

void CActor::CollectWorn(xr_vector<vitals::Worn>& worn) const
{
    worn.clear();
    // The dose of an artefact, worn or carried, is the scripts' to give.
    for_each_working_artefact(inventory(), [&worn](const CArtefact& artefact) {
        const float condition = artefact.GetCondition();
        worn.push_back({.bleeding = artefact.GetBleedingPower() * condition,
            .health = artefact.GetHealthPower() * condition,
            .power = artefact.GetPowerPower() * condition,
            .satiety = artefact.GetSatietyPower() * condition});
    });

    const auto wear = [&](const auto* const cloth)
    {
        if (cloth)
            worn.push_back({.bleeding = cloth->m_fBleedingRestoreSpeed,
                .health = cloth->m_fHealthRestoreSpeed,
                .power = MovingState() & mcSprint ? cloth->m_fPowerRestoreSpeed : 0.f,
                .satiety = cloth->m_fSatietyRestoreSpeed,
                .radiation = cloth->m_fRadiationRestoreSpeed});
    };
    wear(smart_cast<CHelmet*>(inventory().ItemFromSlot(HELMET_SLOT)));
    wear(GetOutfit());
}

float CActor::HitArtefactsOnBelt(float hit_power, ALife::EHitType hit_type)
{
    for_each_working_artefact(inventory(),
        [&](const CArtefact& artefact) { hit_power -= artefact.ArtefactHitImmunity(hit_type); });

    const auto slot_artefact = smart_cast<CArtefact*>(inventory().ItemFromSlot(BACKPACK_SLOT));
    if (slot_artefact)
        hit_power -= slot_artefact->ArtefactHitImmunity(hit_type);

    clamp(hit_power, 0.0f, flt_max);

    return hit_power;
}

float CActor::GetProtection_ArtefactsOnBelt(ALife::EHitType hit_type) const
{
    float sum = 0.0f;
    for_each_working_artefact(inventory(), [&](const CArtefact& artefact) {
        sum += artefact.ArtefactHitImmunity(hit_type) * artefact.GetCondition();
    });

    const auto slot_artefact = smart_cast<CArtefact*>(inventory().ItemFromSlot(BACKPACK_SLOT));
    if (slot_artefact)
        sum += slot_artefact->ArtefactHitImmunity(hit_type) * slot_artefact->GetCondition();

    return sum;
}

void CActor::SetZoomRndSeed(s32 Seed)
{
    if (0 != Seed)
        m_ZoomRndSeed = Seed;
    else
        m_ZoomRndSeed = s32(Level().timeServer());
};

void CActor::SetShotRndSeed(s32 Seed)
{
    if (0 != Seed)
        m_ShotRndSeed = Seed;
    else
        m_ShotRndSeed = s32(Level().timeServer());
};

Fvector CActor::GetMissileOffset() const
{
    return m_vMissileOffset;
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
    using screen::Gait;
    const bool accelerated = isActorAccelerated(mstate_rl, IsZoomAimingMode());

    if (mstate_rl & mcClimb)
        screen::show_gait(Gait::Climb);
    else if (mstate_rl & mcCrouch)
        screen::show_gait(accelerated ? Gait::Crouch : Gait::Creep);
    else if (mstate_rl & mcSprint)
        screen::show_gait(Gait::Sprint);
    else
        screen::show_gait(mstate_rl & mcAnyMove && accelerated ? Gait::Run : Gait::Normal);
}

IPlayer* the_player() { return g_actor; }
IPlayer* player_of(IGameObject* const who) { return smart_cast<CActor*>(who); }
const IPlayer* player_of(const IGameObject* const who) { return smart_cast<const CActor*>(who); }
IPlayer* player_of(CInventoryOwner* const who) { return smart_cast<CActor*>(who); }

void CActor::DropShell() { character_physics_support()->SetRemoved(); }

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

bool CActor::use_center_to_aim() const { return MovingState() & mcCrouch; }
bool CActor::can_attach(const CInventoryItem* inventory_item) const
{
    const CAttachableItem* item = smart_cast<const CAttachableItem*>(inventory_item); // XXX: CInventoryItem cannot be casted to CAttachableItem
    if (!item || /*!item->enabled() ||*/ !item->can_be_attached())
        return false;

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
    // The steps of the parkour are heard by themselves.
    return !m_act.GoesOn() && character_physics_support()->movement()->Environment() != peInAir;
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
        res = conditions().rates().health;
        res += conditions().hunger().health * (conditions().GetSatiety() > 0.0f ? 1.0f : -1.0f);

        for_each_working_artefact(inventory(), [&res](const CArtefact& artefact) {
            res += artefact.GetHealthPower() * artefact.GetCondition();
        });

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
        for_each_working_artefact(inventory(), [&res](const CArtefact& artefact) {
            res += item_container::shielded_radiation(artefact) * artefact.GetCondition();
        });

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
        res = conditions().hunger().satiety;

        for_each_working_artefact(inventory(), [&res](const CArtefact& artefact) {
            res += artefact.GetSatietyPower() * artefact.GetCondition();
        });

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

        for_each_working_artefact(inventory(), [&res](const CArtefact& artefact) {
            res += artefact.GetPowerPower() * artefact.GetCondition();
        });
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
            res /= g_player->power_unsuited;

        break;
    }
    case ALife::eBleedingRestoreSpeed:
    {
        res = conditions().rates().wounds;

        for_each_working_artefact(inventory(), [&res](const CArtefact& artefact) {
            res += artefact.GetBleedingPower() * artefact.GetCondition();
        });

        const auto outfit = GetOutfit();
        const auto helmet = smart_cast<CHelmet*>(inventory().ItemFromSlot(HELMET_SLOT));
        if (helmet)
            res += helmet->m_fBleedingRestoreSpeed;

        if (outfit)
            res += outfit->m_fBleedingRestoreSpeed;

        break;
    }
    default: break;
    } // switch

    return res;
}

void CActor::On_SetEntity()
{
    auto pOutfit = GetOutfit();
    if (!pOutfit)
        g_player_hud->load_default();
    else
        pOutfit->ApplySkinModel(*this, true, true);
}

bool CActor::unlimited_ammo() { return !!psActorFlags.test(AF_UNLIMITEDAMMO); }

CDaScriptCamEffector* CActor::script_cam()
{
    return smart_cast<CDaScriptCamEffector*>(Cameras().GetCamEffector(cefScriptOverride));
}

CDaScriptCamEffector* CActor::script_cam_init()
{
    if (CDaScriptCamEffector* there = script_cam())
        return there;

    auto* camera = xr_new<CDaScriptCamEffector>();
    Cameras().AddCamEffector(camera);
    return camera;
}

void CActor::script_cam_remove()
{
    if (script_cam())
        Cameras().RemoveCamEffector(cefScriptOverride);
}
