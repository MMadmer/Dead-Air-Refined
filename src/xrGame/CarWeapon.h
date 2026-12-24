#pragma once
#include "MountedGun.h"

class CPhysicsShellHolder;

class CCarWeapon : public CMountedGun
{
protected:
    CPhysicsShellHolder* m_object;
    CTurretMount m_mount;
    bool m_bActive{};
    bool m_bAutoFire{};
    bool m_allow_fire{true};

public:
    enum
    {
        eWpnDesiredDir = 1,
        eWpnDesiredPos,
        eWpnActivate,
        eWpnFire,
        eWpnAutoFire,
        eWpnToDefaultDir,
    };
    CCarWeapon(CPhysicsShellHolder* obj);
    void UpdateCL();
    void Action(u16 id, u32 flags);
    void SetParam(int id, Fvector2 val);
    void SetParam(int id, Fvector val);
    // The barrel is where it was told to be.
    bool AllowFire() const { return m_allow_fire; }
    // In degrees.
    float FireDirDiff() const;
    bool IsActive() const { return m_bActive; }
    bool can_reach(const Fvector& point) const { return m_mount.can_reach(point); }
    float _height() const { return m_mount.turret().tower().rest.c.y; }
    const Fvector& ViewCameraPos() const { return m_mount.muzzle().c; }
    const Fvector& ViewCameraDir() const { return m_mount.muzzle().k; }
    const Fvector& ViewCameraNorm() const { return m_mount.muzzle().j; }

    void Render_internal();
};
