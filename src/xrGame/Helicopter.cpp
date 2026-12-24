#include "pch_script.h"
#include "helicopter.h"
#include "carried_sounds.h"
#include "xrServer_Objects_ALife.h"
#include "xrPhysics/PhysicsShell.h"
#include "Level.h"
#include "xrSound/SoundTypes.h"
#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "game_object_space.h"
#include "script_game_object.h"
#include "xrEngine/Environment.h"
#include "xrEngine/IGame_Persistent.h"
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
    ref_sound explosionSound;
};

xr_flat_hash_map<const CHelicopter*, HelicopterConfig> helicopterConfigs;
}

CHelicopter::CHelicopter()
{
    m_pParticle = nullptr;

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
    LoadGun(section, m_mount);
    m_fire_time = pSettings->read_if_exists<float>(section, "fire_time", -1.f);
    m_no_fire_time = pSettings->read_if_exists<float>(section, "no_fire_time", -1.f);
    m_fire_trace_width = pSettings->read_if_exists<float>(section, "fire_trace_width", 0.f);
    m_trail_dispersion = pSettings->line_exist(section, "fire_dispersion_null") ?
        deg2rad(pSettings->r_float(section, "fire_dispersion_null")) :
        m_stats.dispersion;
    HUD_SOUND_ITEM::LoadSound(section, "snd_shoot_rocket", m_sndShotRocket, HudSoundUse(SOUND_TYPE_WEAPON_SHOOTING, "launch"));
    CRocketLauncher::Load(section);

    UseFireTrail(m_enemy.bUseFireTrail);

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

    m_smoke_particle = pSettings->r_string(section, "smoke_particle");

    HelicopterConfig& config = helicopterConfigs[this];
    config.explosionSound.destroy();
    config.explosionSound.create(pSettings->r_string(section, "explode_sound"), st_Effect, sg_SourceType);

    m_magic_angle = pSettings->r_float(section, "magic_angle");
}

void CHelicopter::reload(LPCSTR section) { inherited::reload(section); }
static void CollisionCallbackAlife(bool& do_collide, SPHContact& /**contact**/) { do_collide = false; }
bool CHelicopter::net_Spawn(CSE_Abstract* DC)
{
    SetfHealth(100.0f);
    setState(CHelicopter::eAlive);
    m_flame_started = false;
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

    const auto bone = [&](pcstr key) { return K->LL_BoneID(pUserData->r_string("helicopter_definition", key)); };
    m_death_bones_to_hide = pUserData->r_string("on_death_mode", "scale_bone");
    m_rocket_pods[0].attach(*this, bone("left_rocket_bone"));
    m_rocket_pods[1].attach(*this, bone("right_rocket_bone"));

    m_smoke_bone = bone("smoke_bone");
    m_searchlight.create(IRender_Light::SPOT, cNameSect_str());
    m_searchlight.main.bone = bone("light_bone");
    m_searchlight.follow(*this, true);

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

    m_mount.attach(*this, {bone("wpn_rotate_x_bone"), bone("wpn_rotate_y_bone"), bone("wpn_fire_bone")},
        {.slowest = PI, .fastest = PI});
    m_mount.hold();

    IKinematicsAnimated* A = smart_cast<IKinematicsAnimated*>(Visual());
    if (A)
    {
        A->PlayCycle(heli->startup_animation.c_str());
        K->CalculateBones(TRUE);
    }

    m_engineSound.create(heli->engine_sound.c_str());
    m_engine_speed = m_engineSound.number("speed");
    m_engine_climb = m_engineSound.number("climb");
    m_engine_load = m_engineSound.number("load");
    m_engineSound.set_size(Radius() * .5f); // of the rotor
    m_engineSound.start(nullptr, XFORM().c);
    carry_sound(m_engineSound, *this);

    if (m_gun_def->flashes)
        CShootingObject::Light_Create();

    setVisible(TRUE);
    setEnabled(TRUE);

    m_stepRemains = 0.0f;
    m_stepped = false;

    const Fbox& box = BoundingBox();
    m_air_body.radius = m_rotor_radius > 0.f ? m_rotor_radius : (box.vMax.x - box.vMin.x) / 2.f;
    m_air_body.half_height = (box.vMax.y - box.vMin.y) / 2.f;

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
    m_searchlight.destroy();
    m_route.land();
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
        PPhysicsShell()->set_ContactCallback(nullptr);
        PPhysicsShell()->Disable();
    }
}

void CHelicopter::net_Save(NET_Packet& P)
{
    inherited::net_Save(P);
    CPHSkeleton::SaveNetState(P);
}

float GetCurrAcc(float V0, float V1, float dist, float a0, float a1);

CFlightRoute::Place CHelicopter::FlightPlace() const
{
    return {m_movement.currP, Fvector().setHP(m_movement.currPathH, m_movement.currPathP).mul(m_movement.curLinearSpeed)};
}

void CHelicopter::MoveStep()
{
    Fvector dir, pathDir;
    float desired_H = m_movement.currPathH;
    float desired_P;
    if (m_movement.type != eMovNone)
    {
        const Nav::Aim aim =
            m_route.aim(FlightPlace(), m_movement.desiredPoint, m_movement.GetTurnRadius(m_movement.curLinearSpeed));
        float dist = aim.left;

        dir.sub(aim.place, m_movement.currP);
        dir.normalize_safe();
        pathDir = dir;
        dir.getHP(desired_H, desired_P);
        float speed_ = std::min(m_movement.GetSpeedInDestPoint(), GetMaxVelocity());

        if (m_movement.curLinearSpeed > GetMaxVelocity() || angle_difference(m_movement.currPathH, desired_H) > m_magic_angle)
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
        m_route.land();
        PPhysicsShell()->InterpolateGlobalTransform(&XFORM());

        IKinematics* K = smart_cast<IKinematics*>(Visual());
        K->CalculateBones();
        // smoke
        UpdateHeliParticles();

        return;
    }
    else
        PPhysicsShell()->SetTransform(XFORM(), mh_unspecified);

    m_movement.Update();
    m_route.fly(*this, m_air_body, FlightPlace(), m_movement.type != eMovNone ? &m_movement.desiredPoint : nullptr,
        m_movement.GetTurnRadius(GetMaxVelocity()));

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

    m_engineSound.set(m_engine_speed, m_movement.curLinearSpeed);
    m_engineSound.set(m_engine_climb, m_movement.curLinearSpeed * _sin(m_movement.currPathP));
    const float forward = std::max(m_movement.LinearAcc_fw, EPS_L);
    m_engineSound.set(m_engine_load, clampr(m_movement.curLinearAcc / forward, 0.f, 1.f));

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
