#include "pch_script.h"
#include "place/helicopter.h"
#include "object/carried_sounds.h"
#include "alife/xrServer_Objects_ALife.h"
#include "xrPhysics/PhysicsShell.h"
#include "object/Level.h"
#include "xrSound/SoundTypes.h"
#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "xrEngine/game_object_space.h"
#include "xrEngine/Environment.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrUICore/ui_base.h"
#include "base/combat/Turret.h"
#include "base/combat/WeaponStats.h"
#include "object/ParticlesObject.h"
#include "object/ShootingObject.h"
#include "base/weapon_def.h"
#include "xrCDB/xr_area.h"
#include "xrCore/Tuning.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/env/Wind.h"
#include "xrEngine/env/WindSources.h"
#include "xrEngine/IGame_Level.h"
#include "xrNav/FlightBody.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_Abstract.h"

namespace
{
// configs\engine\helicopter.ltx
struct Helicopter
{
    float rotor_radius;
    u32 rockets;
    float gun_turns, engine_size;
    float wash_seen, wash_height, wash_look, wash_strength, wash_change;

    void Read(const Tuning::Section& in)
    {
        in(rotor_radius, "rotor_radius");
        in(rockets, "rockets");
        in(gun_turns, "gun_turns");
        in(engine_size, "engine_size");
        in(wash_seen, "wash_seen");
        in(wash_height, "wash_height");
        in(wash_look, "wash_look");
        in(wash_strength, "wash_strength");
        in(wash_change, "wash_change");
    }
};
const Tuning::Table<Helicopter> g_helicopter{"engine_helicopter"};
} // namespace

CHelicopter::CHelicopter()
{
    m_pParticle = nullptr;

    ISpatial* self = smart_cast<ISpatial*>(this);
    if (self)
        self->GetSpatialData().type |= STYPE_VISIBLEFORAI;
}

CHelicopter::~CHelicopter()
{
    m_explosionSound.destroy();
    HUD_SOUND_ITEM::DestroySound(m_sndShotRocket);
}

void CHelicopter::setState(CHelicopter::EHeliState s) { m_curState = s; }
void CHelicopter::init()
{
    m_use_rocket_on_attack = TRUE;
    m_use_mgun_on_attack = TRUE;
    m_syncronize_rocket = TRUE;
    m_min_rocket_dist = 0.f;
    m_max_rocket_dist = 0.f;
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
    m_movement.reinit(XFORM());
    m_body.reinit(XFORM());
    m_enemy.reinit();
};

void CHelicopter::Load(LPCSTR section)
{
    inherited::Load(section);
    m_movement.Load(section);
    m_body.Load(section);
    m_enemy.Load(section);

    m_rotor_radius = pSettings->read_if_exists<float>(section, "rotor_radius", g_helicopter->rotor_radius);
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

    m_explosionSound.destroy();
    m_explosionSound.create(pSettings->r_string(section, "explode_sound"), st_Effect, sg_SourceType);
}

void CHelicopter::reload(LPCSTR section) { inherited::reload(section); }
bool CHelicopter::net_Spawn(CSE_Abstract* DC)
{
    setState(CHelicopter::eAlive);
    m_flame_started = false;
    m_exploded = false;
    m_ready_explode = false;
    m_dead = false;

    if (!inherited::net_Spawn(DC))
        return (FALSE);

    CPHSkeleton::Spawn((CSE_Abstract*)(DC));
    for (u32 i = 0; i < g_helicopter->rockets; ++i)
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

    const float gun_turns = deg2rad(g_helicopter->gun_turns);
    m_mount.attach(*this, {bone("wpn_rotate_x_bone"), bone("wpn_rotate_y_bone"), bone("wpn_fire_bone")},
        {.slowest = gun_turns, .fastest = gun_turns});
    m_mount.hold();

    IKinematicsAnimated* A = smart_cast<IKinematicsAnimated*>(Visual());
    if (A)
    {
        // One a script has made names no motion until the script does.
        if (const MotionID motion = A->ID_Cycle_Safe(heli->startup_animation); motion.valid())
            A->PlayCycle(motion);
        else
            Msg("! The model of helicopter [%s] has no motion [%s]", cName().c_str(), heli->startup_animation.c_str());
        K->CalculateBones(TRUE);
    }

    m_engineSound.create(heli->engine_sound.c_str());
    m_engine_numbers = FlightNumbers(m_engineSound);
    m_engineSound.set_size(Radius() * g_helicopter->engine_size); // of the rotor
    m_engineSound.start(nullptr, XFORM().c);
    carry_sound(m_engineSound, *this);

    if (m_gun_def->flashes)
        CShootingObject::Light_Create();

    setVisible(TRUE);
    setEnabled(TRUE);

    const Fbox& box = BoundingBox();
    m_flight.begin({m_rotor_radius > 0.f ? m_rotor_radius : (box.vMax.x - box.vMin.x) / 2.f, (box.vMax.y - box.vMin.y) / 2.f},
        true);

    if (g_Alive())
        processing_activate();
    TurnEngineSound(false);
    if (pUserData->section_exist("destroyed"))
        CPHDestroyable::Load(pUserData, "destroyed");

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
    if (m_explosionSound._feedback())
        m_explosionSound.stop();
    CParticlesObject::Destroy(m_pParticle);
    m_searchlight.destroy();
    m_flight.end();
}

void CHelicopter::PlayExplosionSound()
{
    m_explosionSound.play_at_pos(nullptr, XFORM().c);
}

void CHelicopter::SpawnInitPhysics(CSE_Abstract* D)
{
    PPhysicsShell() = P_build_Shell(this, false);
    if (g_Alive())
    {
        PPhysicsShell()->EnabledCallbacks(FALSE);
        PPhysicsShell()->change_contact_rules([](SPHContactRules& rules) { rules.ghost = true; });
        PPhysicsShell()->set_ContactCallback(nullptr);
        PPhysicsShell()->Disable();
    }
}

void CHelicopter::net_Save(NET_Packet& P)
{
    inherited::net_Save(P);
    CPHSkeleton::SaveNetState(P);
}

void CHelicopter::UpdateCL()
{
    inherited::UpdateCL();
    CExplosive::UpdateCL();
    if (PPhysicsShell() && (state() == CHelicopter::eDead))
    {
        m_flight.end();
        PPhysicsShell()->InterpolateGlobalTransform(&XFORM());

        IKinematics* K = smart_cast<IKinematics*>(Visual());
        K->CalculateBones();
        // smoke
        UpdateHeliParticles();

        return;
    }
    else
        PPhysicsShell()->SetTransform(XFORM());

    m_movement.Update();
    if (m_body.b_looking_at_point)
        m_flight.look = m_body.looking_point;
    else
        m_flight.look.reset();
    m_flight.turn(*this);
    m_flight.move(Device.fTimeDelta);
    if (m_flight.body.goes())
    {
        const auto [position, hpb] = m_flight.pose();
        XFORM().setHPB(hpb.x, hpb.y, hpb.z);
        XFORM().translate_over(position);
    }

    m_engine_numbers.tell(m_engineSound, m_flight);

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
    const Helicopter& air = *g_helicopter;
    const Fvector& pos = XFORM().c;
    if (m_rotor_radius <= 0.f || pos.distance_to_sqr(Device.vCameraPosition) > _sqr(air.wash_seen))
        return;
    // Past this height the wash has spread to a breeze.
    const float highest = air.wash_height * m_rotor_radius;
    if (m_rotor_stamp < 0.f || Device.fTimeGlobal - m_rotor_stamp > air.wash_look)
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
    wash.strength = air.wash_strength;
    wash.rise = wash.fall = air.wash_change;
    env::services().wind.Hold(ID() + 1u, wash);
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
        for (u32 i = getRocketCount(); i < g_helicopter->rockets; ++i)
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
