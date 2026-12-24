#include "StdAfx.h"
#include "CarWeapon.h"
#include "PhysicsShellHolder.h"

#include "Include/xrRender/Kinematics.h"
#include "xrEngine/xr_level_controller.h"

CCarWeapon::CCarWeapon(CPhysicsShellHolder* obj) : m_object(obj)
{
    IKinematics* K = smart_cast<IKinematics*>(m_object->Visual());
    CInifile* pUserData = K->LL_UserData();
    constexpr pcstr definition = "mounted_weapon_definition";
    const auto bone = [&](pcstr key) { return K->LL_BoneID(pUserData->r_string(definition, key)); };

    m_mount.attach(*m_object, {bone("rotate_x_bone"), bone("rotate_y_bone"), bone("fire_bone")},
        {
            .slowest = pUserData->r_float(definition, "min_gun_speed"),
            .fastest = pUserData->r_float(definition, "max_gun_speed"),
            .slack = PI,
        });
    m_mount.hold();
    // The barrel is aimed, whatever the bodies of its bones do.
    for (const u16 aimed : {bone("rotate_x_bone"), bone("rotate_y_bone")})
    {
        CBoneInstance& instance = K->LL_GetBoneInstance(aimed);
        instance.link_body(instance.body(), BodyLink::Carried);
    }

    LoadGun(pUserData->r_string(definition, "wpn_section"), m_mount);
    if (m_gun_def->flashes)
        Light_Create();
    m_drops_shells = false;
    m_object->processing_activate();
}

void CCarWeapon::UpdateCL()
{
    if (!m_bActive)
        return;

    m_mount.update(Device.fTimeDelta);
    m_allow_fire = m_mount.turret().on_target(deg2rad(5.f));
    if (m_bAutoFire)
    {
        if (m_allow_fire)
            FireStart();
        else
            FireEnd();
    }
    UpdateGun(Device.fTimeDelta, IsWorking());
}

void CCarWeapon::Render_internal() { RenderLight(); }

float CCarWeapon::FireDirDiff() const { return rad2deg(m_mount.turret().off_target()); }

void CCarWeapon::Action(u16 id, u32 flags)
{
    switch (id)
    {
    case eWpnFire:
        if (flags == 1)
            FireStart();
        else
            FireEnd();
        break;
    case eWpnActivate:
        m_bActive = flags == 1;
        if (!m_bActive)
            FireEnd();
        break;
    case eWpnAutoFire: m_bAutoFire = flags == 1; break;
    case eWpnToDefaultDir: m_mount.look_ahead(); break;
    }
}

void CCarWeapon::SetParam(int id, Fvector2 val)
{
    if (id == eWpnDesiredDir)
        m_mount.look_along(Fvector().setHP(val.x, val.y));
}

void CCarWeapon::SetParam(int id, Fvector val)
{
    if (id == eWpnDesiredPos)
        m_mount.look_along(val.sub(get_CurrentFirePoint()));
}
