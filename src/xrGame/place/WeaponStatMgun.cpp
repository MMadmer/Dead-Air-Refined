#include "StdAfx.h"
#include "place/WeaponStatMgun.h"
#include "place/mounted_guns.h"
#include "Include/xrRender/Kinematics.h"
#include "xrPhysics/PhysicsShell.h"
#include "Common/object_broker.h"
#include "xrEngine/CameraBase.h"
#include "xrEngine/xr_level_controller.h"
#include "xrEngine/game_object_space.h"
#include "object/seats/SeatGunner.h"
#include "base/combat/Turret.h"
#include "base/combat/WeaponMount.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "base/Hit.h"
#include "object/PhysicsShellHolder.h"
#include "object/seats/SeatDef.h"
#include "object/ShootingObject.h"
#include "base/weapon_def.h"
#include "base/inventory_space.h"
#include "alife/xrServer_Object_Base.h"

namespace
{
// configs\engine\mounted_guns.ltx
struct StandingGun
{
    float far_off;
    shared_str view;
    Fvector2 view_speed;
    float view_far;
    float heats, cools, hottest;
    shared_str smoke;

    void Read(const Tuning::Section& in)
    {
        in(far_off, "far_off");
        in(view, "view");
        in(view_speed, "view_speed");
        in(view_far, "view_far", EPS);
        in(heats, "heats");
        in(cools, "cools");
        in(hottest, "hottest", 0.f);
        in(smoke, "smoke");
    }
};
const Tuning::Table<StandingGun> g_standing_gun{"engine_standing_gun"};
} // namespace

CWeaponStatMgun::CWeaponStatMgun() : SeatHost(*part<Parts::Seats>()) {}

void CWeaponStatMgun::Load(cpcstr section)
{
    inheritedPH::Load(section);
    LoadGun(section, m_mount);

    camMaxAngle = pSettings->r_float(section, "cam_max_angle");
    camMaxAngle = _abs(deg2rad(camMaxAngle));
    camRelaxSpeed = pSettings->r_float(section, "cam_relax_speed");
    camRelaxSpeed = _abs(deg2rad(camRelaxSpeed));

    m_overheat_enabled = pSettings->read_if_exists<bool>(section, "overheat_enabled", false);
    m_overheat_time_quant = pSettings->read_if_exists<float>(section, "overheat_time_quant", g_standing_gun->heats);
    m_overheat_decr_quant = pSettings->read_if_exists<float>(section, "overheat_decr_quant", g_standing_gun->cools);
    m_overheat_threshold = pSettings->read_if_exists<float>(section, "overheat_threshold", g_standing_gun->hottest);
    m_overheat_particles =
        pSettings->read_if_exists<pcstr>(section, "overheat_particles", g_standing_gun->smoke.c_str());

    VERIFY(!fis_zero(camMaxAngle));
    VERIFY(!fis_zero(camRelaxSpeed));
}

bool CWeaponStatMgun::net_Spawn(CSE_Abstract* DC)
{
    if (!inheritedPH::net_Spawn(DC))
        return FALSE;

    IKinematics* K = smart_cast<IKinematics*>(Visual());
    CInifile* pUserData = K->LL_UserData();

    R_ASSERT2(pUserData, "Empty WeaponStatMgun user data!");

    const auto bone = [&](pcstr key) { return K->LL_BoneID(pUserData->r_string("mounted_weapon_definition", key)); };

    xr_vector<u16> fixed_bones;
    fixed_bones.push_back(K->LL_GetBoneRoot());
    PPhysicsShell() = P_build_Shell(this, false, fixed_bones);

    m_mount.attach(*this, {bone("rotate_x_bone"), bone("rotate_y_bone"), bone("fire_bone")},
        {.slowest = g_mounted_guns->slowest,
            .fastest = g_mounted_guns->fastest,
            .slack = deg2rad(g_standing_gun->far_off)});
    m_destEnemyDir = m_mount.aim().direction;

    if (m_gun_def->flashes)
        inheritedShooting::Light_Create();

    processing_activate();
    setVisible(TRUE);
    setEnabled(TRUE);
    return TRUE;
}

void CWeaponStatMgun::net_Destroy()
{
    StopOverheatParticles();
    inheritedPH::net_Destroy();
    processing_deactivate();
}

void CWeaponStatMgun::net_Export(NET_Packet& P) // export to server
{
    inheritedPH::net_Export(P);
    P.w_u8(IsWorking() ? 1 : 0);
    save_data(m_destEnemyDir, P);
}

void CWeaponStatMgun::UpdateCL()
{
    inheritedPH::UpdateCL();
    UpdateFire();
}

void CWeaponStatMgun::Hit(SHit* pHDS)
{
    if (!engaged())
        inheritedPH::Hit(pHDS);
}

void CWeaponStatMgun::describe_seat(SeatDef& seat, const u16 index) const
{
    if (index)
        return;
    seat.role = SeatRole::Gunner;
    seat.cameras[SeatDef::First] = g_standing_gun->view;
    seat.camera_bone = PKinematics(Visual())->LL_UserData()->r_string("mounted_weapon_definition", "camera_bone");
}

// The gunner looks along the bone of the sight, a little behind it.
void CWeaponStatMgun::lead_view(Seat& seat, CCameraBase& view)
{
    if (!seat.fires_object())
        return;
    IKinematics* K = PKinematics(Visual());
    const u16 bone = K->LL_BoneID(seat.def().camera_bone);
    if (bone == BI_NONE)
        return;
    K->CalculateBones(TRUE);

    Fvector2 ahead;
    K->LL_GetTransform(bone).k.getHP(ahead.x, ahead.y);
    ahead.mul(-1.0f);
    const Fvector2& speed = g_standing_gun->view_speed;
    const float far_off = deg2rad(g_standing_gun->view_far);
    view.yaw = angle_inertion_var(view.yaw, ahead.x, speed.x, speed.y, far_off, Device.fTimeDelta);
    view.pitch = angle_inertion_var(view.pitch, ahead.y, speed.x, speed.y, far_off, Device.fTimeDelta);
}

bool CWeaponStatMgun::gun(const Seat& seat, SeatGun& gun) const
{
    if (!seat.fires_object())
        return SeatHost::gun(seat, gun);
    gun = seat_gun(m_destEnemyDir);
    return true;
}

bool CWeaponStatMgun::gun_reaches(const Seat& seat, const Fvector& point) const
{
    return seat.fires_object() ? m_mount.can_reach(point) : SeatHost::gun_reaches(seat, point);
}

CEntityAlive* CWeaponStatMgun::gunner() const
{
    const auto all = seats().all();
    const auto his = std::ranges::find_if(all, [](const auto& seat) { return seat->fires_object(); });
    return his != all.end() ? (*his)->occupant() : nullptr;
}

void CWeaponStatMgun::renderable_Drawn()
{
    inheritedPH::renderable_Drawn();

    RenderLight();
}

void CWeaponStatMgun::SetDesiredDir(float h, float p)
{
    m_destEnemyDir.setHP(h, p);
    m_mount.look_along(m_destEnemyDir);
}

void CWeaponStatMgun::Action(u16 id, u32 flags)
{
    switch (id)
    {
    case kWPN_FIRE:
    {
        if (flags == CMD_START)
            FireStart();
        else
            FireEnd();
    }
    break;
    }
}

void CWeaponStatMgun::SetParam(int id, Fvector2 val)
{
    switch (id)
    {
    case DESIRED_DIR: SetDesiredDir(val.x, val.y); break;
    }
}

void CWeaponStatMgun::seat_taken(Seat& seat)
{
    SeatHost::seat_taken(seat);
    if (!seat.fires_object())
        return;
    m_pPhysicsShell->EnabledCallbacks(FALSE);
    m_mount.answers(seat.occupant()->ID());
    m_mount.hold();
    FireEnd();
    m_trigger = false;
}

void CWeaponStatMgun::seat_left(Seat& seat, CEntityAlive& who)
{
    SeatHost::seat_left(seat, who);
    if (!seat.fires_object())
        return;
    FireEnd();
    RemoveShotEffector(&who);
    m_mount.let_go();
    m_mount.answers(ID());
    m_pPhysicsShell->EnabledCallbacks(TRUE);
}
