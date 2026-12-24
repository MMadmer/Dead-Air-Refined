#include "pch_script.h"
#include "helicopter.h"
#include "xrServer_Objects_ALife.h"
#include "xrPhysics/PhysicsShell.h"
#include "Level.h"
#include "ai_sounds.h"
#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "game_object_space.h"
#include "script_game_object.h"
#include "xrEngine/Environment.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/LightAnimLibrary.h"
#include "xrUICore/ui_base.h"
#include "xrCommon/xr_hash_map.h"

#ifdef DEBUG
#include "xrEngine/GameFont.h"
#endif

// 50fps fixed
float STEP = 0.02f;

namespace
{
// Runtime-only configuration keeps helicopter serialization and ABI unchanged.
struct HelicopterConfig
{
    shared_str lightTexture;
    float lightAngle{};
    bool lightVolumetric{};
    ref_sound explosionSound;
};

xr_flat_hash_map<const CHelicopter*, HelicopterConfig> helicopterConfigs;
}

CHelicopter::CHelicopter()
{
    m_pParticle = nullptr;
    m_light_render = nullptr;
    m_lanim = nullptr;

    ISpatial* self = smart_cast<ISpatial*>(this);
    if (self)
        self->GetSpatialData().type |= STYPE_VISIBLEFORAI;

    m_movement.parent = this;
    m_body.parent = this;
}

CHelicopter::~CHelicopter()
{
    const auto config = helicopterConfigs.find(this);
    if (config != helicopterConfigs.end())
        config->second.explosionSound.destroy();
    helicopterConfigs.erase(this);

    HUD_SOUND_ITEM::DestroySound(m_sndShotRocket);
}

void CHelicopter::setState(CHelicopter::EHeliState s) { m_curState = s; }
void CHelicopter::init()
{
    m_cur_rot.set(0.0f, 0.0f);
    m_tgt_rot.set(0.0f, 0.0f);
    m_bind_rot.set(0.0f, 0.0f);

    m_allow_fire = FALSE;
    m_use_rocket_on_attack = TRUE;
    m_use_mgun_on_attack = TRUE;
    m_syncronize_rocket = TRUE;
    m_min_rocket_dist = 20.0f;
    m_max_rocket_dist = 200.0f;
    m_time_between_rocket_attack = 0;
    m_last_rocket_attack = Device.dwTimeGlobal;

    SetfHealth(1.0f);
}

IFactoryObject* CHelicopter::_construct()
{
    CEntity::_construct();
    init();
    return this;
}

void CHelicopter::reinit()
{
    inherited::reinit();
    m_movement.reinit();
    m_body.reinit();
    m_enemy.reinit();
};

void CHelicopter::Load(LPCSTR section)
{
    inherited::Load(section);
    m_movement.Load(section);
    m_body.Load(section);
    m_enemy.Load(section);

    m_rotor_radius = pSettings->read_if_exists<float>(section, "rotor_radius", 8.6f);
    m_death_ang_vel = pSettings->r_fvector3(section, "death_angular_vel");
    m_death_lin_vel_k = pSettings->r_float(section, "death_lin_vel_koeff");

    CHitImmunity::LoadImmunities(pSettings->r_string(section, "immunities_sect"), pSettings);

    // weapons
    CShootingObject::Load(section);
    m_sndShot.LoadSound(section, "snd_shoot", "sndShot", false, SOUND_TYPE_WEAPON_SHOOTING);
    m_sndShot.LoadAround(pSettings, section, "snd_shoot", "sndShot", "shot");
    HUD_SOUND_ITEM::LoadSound(section, "snd_shoot_rocket", m_sndShotRocket, SOUND_TYPE_WEAPON_SHOOTING);
    CRocketLauncher::Load(section);

    UseFireTrail(m_enemy.bUseFireTrail); // temp force reloar disp params

    m_sAmmoType = pSettings->r_string(section, "ammo_class");
    m_CurrentAmmo.Load(m_sAmmoType.c_str(), 0);

    m_sRocketSection = pSettings->r_string(section, "rocket_class");

    m_use_rocket_on_attack = !!pSettings->r_bool(section, "use_rocket");
    m_use_mgun_on_attack = !!pSettings->r_bool(section, "use_mgun");
    m_min_rocket_dist = pSettings->r_float(section, "min_rocket_attack_dist");
    m_max_rocket_dist = pSettings->r_float(section, "max_rocket_attack_dist");
    m_min_mgun_dist = pSettings->r_float(section, "min_mgun_attack_dist");
    m_max_mgun_dist = pSettings->r_float(section, "max_mgun_attack_dist");
    m_time_between_rocket_attack = pSettings->r_u32(section, "time_between_rocket_attack");
    m_syncronize_rocket = !!pSettings->r_bool(section, "syncronize_rocket");
    m_barrel_dir_tolerance = pSettings->r_float(section, "barrel_dir_tolerance");

    // lighting & sounds
    m_smoke_particle = pSettings->r_string(section, "smoke_particle");

    m_light_range = pSettings->r_float(section, "light_range");
    m_light_brightness = pSettings->r_float(section, "light_brightness");

    HelicopterConfig& config = helicopterConfigs[this];
    config.lightAngle = pSettings->r_float(section, "light_angle");
    config.lightVolumetric = pSettings->r_bool(section, "light_volumetric");
    config.lightTexture = pSettings->r_string(section, "light_texture");
    config.explosionSound.destroy();
    config.explosionSound.create(pSettings->r_string(section, "explode_sound"), st_Effect, sg_SourceType);

    m_light_color = pSettings->r_fcolor(section, "light_color");
    m_light_color.a = 1.f;
    m_light_color.mul_rgb(m_light_brightness);
    LPCSTR lanim = pSettings->r_string(section, "light_color_animmator");
    m_lanim = LALib.FindItem(lanim);
}

void CHelicopter::reload(LPCSTR section) { inherited::reload(section); }
void CollisionCallbackAlife(bool& do_colide, bool bo1, dContact& c, SGameMtl* material_1, SGameMtl* material_2)
{
    do_colide = false;
}

void ContactCallbackAlife(CDB::TRI* T, dContactGeom* c) {}
bool CHelicopter::net_Spawn(CSE_Abstract* DC)
{
    SetfHealth(100.0f);
    setState(CHelicopter::eAlive);
    m_flame_started = false;
    m_light_started = false;
    m_exploded = false;
    m_ready_explode = false;
    m_dead = false;

    if (!inherited::net_Spawn(DC))
        return (FALSE);

    CPHSkeleton::Spawn((CSE_Abstract*)(DC));
    for (u32 i = 0; i < 4; ++i)
        CRocketLauncher::SpawnRocket(m_sRocketSection.c_str(), smart_cast<CGameObject*>(this));

    // assigning m_animator here
    CSE_Abstract* abstract = (CSE_Abstract*)(DC);
    CSE_ALifeHelicopter* heli = smart_cast<CSE_ALifeHelicopter*>(abstract);
    VERIFY(heli);

    R_ASSERT(Visual() && smart_cast<IKinematics*>(Visual()));
    IKinematics* K = smart_cast<IKinematics*>(Visual());
    CInifile* pUserData = K->LL_UserData();

    m_rotate_x_bone = K->LL_BoneID(pUserData->r_string("helicopter_definition", "wpn_rotate_x_bone"));
    m_rotate_y_bone = K->LL_BoneID(pUserData->r_string("helicopter_definition", "wpn_rotate_y_bone"));
    m_fire_bone = K->LL_BoneID(pUserData->r_string("helicopter_definition", "wpn_fire_bone"));
    m_death_bones_to_hide = pUserData->r_string("on_death_mode", "scale_bone");
    m_left_rocket_bone = K->LL_BoneID(pUserData->r_string("helicopter_definition", "left_rocket_bone"));
    m_right_rocket_bone = K->LL_BoneID(pUserData->r_string("helicopter_definition", "right_rocket_bone"));

    m_smoke_bone = K->LL_BoneID(pUserData->r_string("helicopter_definition", "smoke_bone"));
    m_light_bone = K->LL_BoneID(pUserData->r_string("helicopter_definition", "light_bone"));

    CExplosive::Load(pUserData, "explosion");
    CExplosive::SetInitiator(ID());

    LPCSTR s = pUserData->r_string("helicopter_definition", "hit_section");

    if (pUserData->section_exist(s))
    {
        int lc = pUserData->line_count(s);
        LPCSTR name;
        LPCSTR value;
        s16 boneID;
        for (int i = 0; i < lc; ++i)
        {
            pUserData->r_line(s, i, &name, &value);
            boneID = K->LL_BoneID(name);
            m_hitBones.insert(std::make_pair(boneID, (float)atof(value)));
        }
    }

    CBoneInstance& biX = smart_cast<IKinematics*>(Visual())->LL_GetBoneInstance(m_rotate_x_bone);
    biX.set_callback(bctCustom, BoneMGunCallbackX, this);
    CBoneInstance& biY = smart_cast<IKinematics*>(Visual())->LL_GetBoneInstance(m_rotate_y_bone);
    biY.set_callback(bctCustom, BoneMGunCallbackY, this);
    CBoneData& bdX = K->LL_GetData(m_rotate_x_bone);
    VERIFY(bdX.IK_data.type == jtJoint);
    m_lim_x_rot.set(bdX.IK_data.limits[0].limit.x, bdX.IK_data.limits[0].limit.y);
    CBoneData& bdY = K->LL_GetData(m_rotate_y_bone);
    VERIFY(bdY.IK_data.type == jtJoint);
    m_lim_y_rot.set(bdY.IK_data.limits[1].limit.x, bdY.IK_data.limits[1].limit.y);

    xr_vector<Fmatrix> matrices;
    K->LL_GetBindTransform(matrices);
    m_i_bind_x_xform.invert(matrices[m_rotate_x_bone]);
    m_i_bind_y_xform.invert(matrices[m_rotate_y_bone]);
    m_bind_rot.x = matrices[m_rotate_x_bone].k.getP();
    m_bind_rot.y = matrices[m_rotate_y_bone].k.getH();
    m_bind_x.set(matrices[m_rotate_x_bone].c);
    m_bind_y.set(matrices[m_rotate_y_bone].c);

    IKinematicsAnimated* A = smart_cast<IKinematicsAnimated*>(Visual());
    if (A)
    {
        A->PlayCycle(heli->startup_animation.c_str());
        K->CalculateBones(TRUE);
    }

    m_engineSound.create(heli->engine_sound.c_str(), st_Effect, sg_SourceType);
    m_engineSound.play_at_pos(nullptr, XFORM().c, sm_Looped);
    m_engineSound.set_size(Radius() * .5f); // of the rotor

    if (m_bLightShotEnabled)
        CShootingObject::Light_Create();

    setVisible(TRUE);
    setEnabled(TRUE);

    m_stepRemains = 0.0f;
    m_stepped = false;

    // lighting
    m_light_render = GEnv.Render->light_create();
    const auto config = helicopterConfigs.find(this);
    VERIFY(config != helicopterConfigs.end());
    m_light_render->set_shadow(true);
    m_light_render->set_type(IRender_Light::SPOT);
    m_light_render->set_range(m_light_range);
    m_light_render->set_color(m_light_color);
    m_light_render->set_cone(config->second.lightAngle);
    m_light_render->set_volumetric(config->second.lightVolumetric);
    m_light_render->set_texture(config->second.lightTexture.c_str());

    if (g_Alive())
        processing_activate();
    TurnEngineSound(false);
    if (pUserData->section_exist("destroyed"))
        CPHDestroyable::Load(pUserData, "destroyed");
#ifdef DEBUG
    Device.overlays.Add(this, CRenderDevice::OverlayMarks);
#endif

    return TRUE;
}

void CHelicopter::net_Destroy()
{
    inherited::net_Destroy();
    CExplosive::net_Destroy();
    CShootingObject::Light_Destroy();
    CShootingObject::StopFlameParticles();
    CPHSkeleton::RespawnInit();
    CPHDestroyable::RespawnInit();
    m_engineSound.stop();
    m_brokenSound.stop();
    const auto config = helicopterConfigs.find(this);
    if (config != helicopterConfigs.end() && config->second.explosionSound._feedback())
        config->second.explosionSound.stop();
    CParticlesObject::Destroy(m_pParticle);
    m_light_render.destroy();
    m_movement.net_Destroy();
#ifdef DEBUG
    Device.overlays.Remove(this);
#endif
}

void CHelicopter::PlayExplosionSound()
{
    const auto config = helicopterConfigs.find(this);
    VERIFY(config != helicopterConfigs.end());
    config->second.explosionSound.play_at_pos(nullptr, XFORM().c);
}

void CHelicopter::SpawnInitPhysics(CSE_Abstract* D)
{
    PPhysicsShell() = P_build_Shell(this, false);
    if (g_Alive())
    {
        PPhysicsShell()->EnabledCallbacks(FALSE);
        PPhysicsShell()->set_ObjectContactCallback(CollisionCallbackAlife);
        PPhysicsShell()->set_ContactCallback(ContactCallbackAlife);
        PPhysicsShell()->Disable();
    }
}

void CHelicopter::net_Save(NET_Packet& P)
{
    inherited::net_Save(P);
    CPHSkeleton::SaveNetState(P);
}

float GetCurrAcc(float V0, float V1, float dist, float a0, float a1);

void CHelicopter::MoveStep()
{
    Fvector dir, pathDir;
    float desired_H = m_movement.currPathH;
    float desired_P;
    if (m_movement.type != eMovNone)
    {
        float dist = m_movement.currP.distance_to(m_movement.desiredPoint);

        dir.sub(m_movement.desiredPoint, m_movement.currP);
        dir.normalize_safe();
        pathDir = dir;
        dir.getHP(desired_H, desired_P);
        float speed_ = std::min(m_movement.GetSpeedInDestPoint(), GetMaxVelocity());

        static float ang = pSettings->r_float(cNameSect(), "magic_angle");
        if (m_movement.curLinearSpeed > GetMaxVelocity() || angle_difference(m_movement.currPathH, desired_H) > ang)
            m_movement.curLinearAcc = -m_movement.LinearAcc_bk;
        else
            m_movement.curLinearAcc = GetCurrAcc(
                m_movement.curLinearSpeed, speed_, dist * 0.95f, m_movement.LinearAcc_fw, -m_movement.LinearAcc_bk);

        angle_lerp(m_movement.currPathH, desired_H, m_movement.GetAngSpeedHeading(m_movement.curLinearSpeed), STEP);
        angle_lerp(m_movement.currPathP, desired_P, m_movement.GetAngSpeedPitch(m_movement.curLinearSpeed), STEP);

        dir.setHP(m_movement.currPathH, m_movement.currPathP);

        float vp = m_movement.curLinearSpeed * STEP + (m_movement.curLinearAcc * STEP * STEP) / 2.0f;
        m_movement.currP.mad(dir, vp);
        m_movement.curLinearSpeed += m_movement.curLinearAcc * STEP;
        static bool aaa = false;
        if (aaa)
            Log("1-m_movement.curLinearSpeed=", m_movement.curLinearSpeed);
        clamp(m_movement.curLinearSpeed, 0.0f, 1000.0f);
        if (aaa)
            Log("2-m_movement.curLinearSpeed=", m_movement.curLinearSpeed);
    }
    else
    { // go stopping
        if (!fis_zero(m_movement.curLinearSpeed))
        {
            m_movement.curLinearAcc = -m_movement.LinearAcc_bk;

            float vp = m_movement.curLinearSpeed * STEP + (m_movement.curLinearAcc * STEP * STEP) / 2.0f;
            dir.setHP(m_movement.currPathH, m_movement.currPathP);
            dir.normalize_safe();
            m_movement.currP.mad(dir, vp);
            m_movement.curLinearSpeed += m_movement.curLinearAcc * STEP;
            clamp(m_movement.curLinearSpeed, 0.0f, 1000.0f);
        }
        else
        {
            m_movement.curLinearAcc = 0.0f;
            m_movement.curLinearSpeed = 0.0f;
        }
    };

    if (m_body.b_looking_at_point)
    {
        Fvector desired_dir;
        desired_dir.sub(m_body.looking_point, m_movement.currP).normalize_safe();

        float center_desired_H, tmp_P;
        desired_dir.getHP(center_desired_H, tmp_P);
        angle_lerp(
            m_body.currBodyHPB.x, center_desired_H, m_movement.GetAngSpeedHeading(m_movement.curLinearSpeed), STEP);
    }
    else
    {
        angle_lerp(
            m_body.currBodyHPB.x, m_movement.currPathH, m_movement.GetAngSpeedHeading(m_movement.curLinearSpeed), STEP);
    }

    float needBodyP = -m_body.model_pitch_k * m_movement.curLinearSpeed;
    if (m_movement.curLinearAcc < 0)
        needBodyP *= -1;
    angle_lerp(m_body.currBodyHPB.y, needBodyP, m_body.model_angSpeedPitch, STEP);

    float sign;
    Fvector cp;
    cp.crossproduct(pathDir, dir);
    (cp.y > 0.0) ? sign = 1.0f : sign = -1.0f;
    float ang_diff = angle_difference(m_movement.currPathH, desired_H);

    float needBodyB = -ang_diff * sign * m_body.model_bank_k * m_movement.curLinearSpeed;
    angle_lerp(m_body.currBodyHPB.z, needBodyB, m_body.model_angSpeedBank, STEP);
}

void CHelicopter::UpdateCL()
{
    inherited::UpdateCL();
    CExplosive::UpdateCL();
    if (PPhysicsShell() && (state() == CHelicopter::eDead))
    {
        PPhysicsShell()->InterpolateGlobalTransform(&XFORM());

        IKinematics* K = smart_cast<IKinematics*>(Visual());
        K->CalculateBones();
        // smoke
        UpdateHeliParticles();

        if (m_brokenSound._feedback())
            m_brokenSound.set_position(XFORM().c);

        return;
    }
    else
        PPhysicsShell()->SetTransform(XFORM(), mh_unspecified);

    m_movement.Update();

    m_stepRemains += Device.fTimeDelta;
    while (m_stepRemains > STEP)
    {
        m_previous_position = m_movement.currP;
        m_previous_hpb = m_body.currBodyHPB;
        MoveStep();
        m_stepRemains -= STEP;
        m_stepped = true;
    }
    if (m_stepped)
    {
        const float part = m_stepRemains / STEP;
        const auto between = [part](float from, float to) { return from + angle_normalize_signed(to - from) * part; };
        const Fvector& hpb = m_body.currBodyHPB;
        XFORM().setHPB(between(m_previous_hpb.x, hpb.x), between(m_previous_hpb.y, hpb.y), between(m_previous_hpb.z, hpb.z));
        Fvector position;
        position.lerp(m_previous_position, m_movement.currP, part);
        XFORM().translate_over(position);
    }

#ifdef DEBUG
    if (bDebug)
    {
        CGameFont* F = UI().Font().pFontDI;
        F->SetAligment(CGameFont::alCenter);
        F->OutSetI(0.f, -0.8f);
        F->SetColor(0xffffffff);
        F->OutNext("Heli: speed=%4.4f acc=%4.4f dist=%4.4f", m_movement.curLinearSpeed, m_movement.curLinearAcc,
            m_movement.GetDistanceToDestPosition());
    }
#endif

    if (m_engineSound._feedback())
        m_engineSound.set_position(XFORM().c);

    m_enemy.Update();
    // weapon
    UpdateWeapons();
    UpdateHeliParticles();
    UpdateRotorWash();

    IKinematics* K = smart_cast<IKinematics*>(Visual());
    K->CalculateBones();
}

void CHelicopter::UpdateRotorWash()
{
    const Fvector& pos = XFORM().c;
    if (m_rotor_radius <= 0.f || pos.distance_to_sqr(Device.vCameraPosition) > _sqr(200.f))
        return;
    // Past this height the wash has spread to a breeze.
    const float highest = 8.f * m_rotor_radius;
    if (m_rotor_stamp < 0.f || Device.fTimeGlobal - m_rotor_stamp > 0.25f)
    {
        m_rotor_stamp = Device.fTimeGlobal;
        collide::rq_result ground;
        const bool hit = Level().ObjectSpace.RayPick(pos, {0.f, -1.f, 0.f}, highest, collide::rqtStatic, ground, nullptr);
        m_rotor_height = hit ? ground.range : -1.f;
    }
    if (m_rotor_height < 0.f)
        return;
    env::WindSource wash;
    wash.shape = env::WindSource::Shape::downwash;
    wash.pos = pos;
    wash.radius = m_rotor_radius;
    wash.height = m_rotor_height;
    wash.strength = 1.6f;
    wash.rise = wash.fall = 0.5f;
    g_pGamePersistent->Environment().wind.Hold(ID() + 1u, wash);
}

void CHelicopter::shedule_Update(u32 time_delta)
{
    if (!getEnabled())
        return;

    inherited::shedule_Update(time_delta);
    if (CPHDestroyable::Destroyed())
        CPHDestroyable::SheduleUpdate(time_delta);
    else
        CPHSkeleton::Update(time_delta);

    if (state() != CHelicopter::eDead)
    {
        for (u32 i = getRocketCount(); i < 4; ++i)
            CRocketLauncher::SpawnRocket(m_sRocketSection.c_str(), this);
    }
    if (m_ready_explode)
        ExplodeHelicopter();
}

void CHelicopter::goPatrolByPatrolPath(LPCSTR path_name, int start_idx)
{
    m_movement.goPatrolByPatrolPath(path_name, start_idx);
}

void CHelicopter::goByRoundPath(Fvector center, float radius, bool clockwise)
{
    m_movement.goByRoundPath(center, radius, clockwise);
}

void CHelicopter::LookAtPoint(Fvector point, bool do_it) { m_body.LookAtPoint(point, do_it); }
void CHelicopter::save(NET_Packet& output_packet)
{
    m_movement.save(output_packet);
    m_body.save(output_packet);
    m_enemy.save(output_packet);
    output_packet.w_vec3(XFORM().c);
    output_packet.w_float(m_barrel_dir_tolerance);
    save_data(m_use_rocket_on_attack, output_packet);
    save_data(m_use_mgun_on_attack, output_packet);
    save_data(m_min_rocket_dist, output_packet);
    save_data(m_max_rocket_dist, output_packet);
    save_data(m_min_mgun_dist, output_packet);
    save_data(m_max_mgun_dist, output_packet);
    save_data(m_time_between_rocket_attack, output_packet);
    save_data(m_syncronize_rocket, output_packet);
}

void CHelicopter::load(IReader& input_packet)
{
    m_movement.load(input_packet);
    m_body.load(input_packet);
    m_enemy.load(input_packet);
    input_packet.r_fvector3(XFORM().c);
    m_barrel_dir_tolerance = input_packet.r_float();
    UseFireTrail(m_enemy.bUseFireTrail); // force reloar disp params

    load_data(m_use_rocket_on_attack, input_packet);
    load_data(m_use_mgun_on_attack, input_packet);
    load_data(m_min_rocket_dist, input_packet);
    load_data(m_max_rocket_dist, input_packet);
    load_data(m_min_mgun_dist, input_packet);
    load_data(m_max_mgun_dist, input_packet);
    load_data(m_time_between_rocket_attack, input_packet);
    load_data(m_syncronize_rocket, input_packet);
}
void CHelicopter::net_Relcase(IGameObject* O)
{
    CExplosive::net_Relcase(O);
    inherited::net_Relcase(O);
}
