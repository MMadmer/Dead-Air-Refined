#include "StdAfx.h"
#include "WeaponStatMgun.h"
#include "Include/xrRender/Kinematics.h"
#include "xrPhysics/PhysicsShell.h"
#include "Common/object_broker.h"
#include "Actor.h"
#include "ActorEffector.h"
#include "CameraFirstEye.h"
#include "xrEngine/xr_level_controller.h"
#include "game_object_space.h"
#include "Level.h"

CWeaponStatMgun::CWeaponStatMgun()
{
    camera = xr_new<CCameraFirstEye>(
        this, CCameraBase::flRelativeLink | CCameraBase::flPositionRigid | CCameraBase::flDirectionRigid);
    camera->Load("mounted_weapon_cam");
}

CWeaponStatMgun::~CWeaponStatMgun() { xr_delete(camera); }

void CWeaponStatMgun::Load(cpcstr section)
{
    inheritedPH::Load(section);
    LoadGun(section);

    camMaxAngle = pSettings->r_float(section, "cam_max_angle");
    camMaxAngle = _abs(deg2rad(camMaxAngle));
    camRelaxSpeed = pSettings->r_float(section, "cam_relax_speed");
    camRelaxSpeed = _abs(deg2rad(camRelaxSpeed));

    m_overheat_enabled = pSettings->read_if_exists<bool>(section, "overheat_enabled", false);
    m_overheat_time_quant = pSettings->read_if_exists<float>(section, "overheat_time_quant", 0.025f);
    m_overheat_decr_quant = pSettings->read_if_exists<float>(section, "overheat_decr_quant", 0.002f);
    m_overheat_threshold = pSettings->read_if_exists<float>(section, "overheat_threshold", 110.f);
    m_overheat_particles = pSettings->read_if_exists<pcstr>(section, "overheat_particles", "damage_fx\\burn_creatures00");

    m_bEnterLocked = pSettings->read_if_exists<bool>(section, "lock_enter", false);
    m_bExitLocked = pSettings->read_if_exists<bool>(section, "lock_exit", false);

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
    m_camera_bone = bone("camera_bone");

    xr_vector<u16> fixed_bones;
    fixed_bones.push_back(K->LL_GetBoneRoot());
    PPhysicsShell() = P_build_Shell(this, false, fixed_bones);

    m_mount.attach(*this, {bone("rotate_x_bone"), bone("rotate_y_bone"), bone("fire_bone")},
        {.slowest = 0.5f, .fastest = 3.5f, .slack = PI_DIV_6});
    m_destEnemyDir = m_mount.aim().direction;

    if (m_bLightShotEnabled)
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

    if (OwnerActor() && OwnerActor()->IsMyCamera())
    {
        cam_Update(Device.fTimeDelta, g_fov);
        OwnerActor()->Cameras().UpdateFromCamera(Camera());
        OwnerActor()->Cameras().ApplyDevice();
    }
}

void CWeaponStatMgun::Hit(SHit* pHDS)
{
    if (!Owner())
        inheritedPH::Hit(pHDS);
}

void CWeaponStatMgun::cam_Update(float dt, float fov)
{
    Fvector P, Da;
    Da.set(0, 0, 0);

    IKinematics* K = smart_cast<IKinematics*>(Visual());
    K->CalculateBones(TRUE);
    const Fmatrix& C = K->LL_GetTransform(m_camera_bone);
    XFORM().transform_tiny(P, C.c);

    Fvector d = C.k;
    XFORM().transform_dir(d);
    Fvector2 des_cam_dir;

    d.getHP(des_cam_dir.x, des_cam_dir.y);
    des_cam_dir.mul(-1.0f);

    Camera()->yaw = angle_inertion_var(Camera()->yaw, des_cam_dir.x, 0.5f, 7.5f, PI_DIV_6, Device.fTimeDelta);
    Camera()->pitch = angle_inertion_var(Camera()->pitch, des_cam_dir.y, 0.5f, 7.5f, PI_DIV_6, Device.fTimeDelta);

    if (OwnerActor())
    {
        // rotate head
        OwnerActor()->Orientation().yaw = -Camera()->yaw;
        OwnerActor()->Orientation().pitch = -Camera()->pitch;
    }

    Camera()->Update(P, Da);
    Level().Cameras().UpdateFromCamera(Camera());
}

void CWeaponStatMgun::renderable_Render(u32 context_id, IRenderable* root)
{
    inheritedPH::renderable_Render(context_id, root);

    RenderLight();
}

void CWeaponStatMgun::SetDesiredDir(float h, float p)
{
    m_destEnemyDir.setHP(h, p);
    m_mount.look_along(m_destEnemyDir);
}

void CWeaponStatMgun::Action(u16 id, u32 flags)
{
    inheritedHolder::Action(id, flags);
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
    inheritedHolder::SetParam(id, val);
    switch (id)
    {
    case DESIRED_DIR: SetDesiredDir(val.x, val.y); break;
    }
}

bool CWeaponStatMgun::attach_Actor(CGameObject* actor)
{
    inheritedHolder::attach_Actor(actor);
    m_pPhysicsShell->EnabledCallbacks(FALSE);
    m_mount.answers(actor->ID());
    m_mount.hold();
    FireEnd();
    return true;
}

void CWeaponStatMgun::detach_Actor()
{
    FireEnd();
    inheritedHolder::detach_Actor();
    m_mount.let_go();
    m_mount.answers(ID());
    m_pPhysicsShell->EnabledCallbacks(TRUE);
}
