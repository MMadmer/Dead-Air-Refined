#include "StdAfx.h"
#pragma hdrstop

#include "player/CameraFirstEye.h"
#include "xrEngine/xr_level_controller.h"
#include "xrEngine/xr_object.h"
#include "xrCore/Tuning.h"
#include "xrCore/_quaternion.h"

namespace
{
// configs\engine\player_view.ltx
struct PlayerPointedViewData
{
    Fvector2 turn_speed;

    void Read(const Tuning::Section& in) { in(turn_speed, "turn_speed"); }
};
const Tuning::Table<PlayerPointedViewData> g_player_pointed_view{"engine_player_pointed_view"};
} // namespace

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

void CCameraFirstEye::UpdateLookat()
{
    if (!lookat_active)
        return;

    Fvector _dest_dir;
    _dest_dir.sub(lookat_point, pose.position);

    Fmatrix _m;
    _m.identity();
    _m.k.normalize_safe(_dest_dir);
    Fvector::generate_orthonormal_basis(_m.k, _m.j, _m.i);

    Fvector xyz;
    _m.getXYZi(xyz);

    if (fsimilar(yaw, xyz.y, EPS) && fsimilar(pitch, xyz.x, EPS))
        lookat_active = false;

    const Fvector2& speed = g_player_pointed_view->turn_speed;
    yaw = angle_inertion_var(yaw, xyz.y, speed.x, speed.y, PI, Device.fTimeDelta);

    pitch = angle_inertion_var(pitch, xyz.x, speed.x, speed.y, PI, Device.fTimeDelta);
}

void CCameraFirstEye::Update(const Fvector& point, Fvector& noise_dangle)
{
    pose.position = point;

    UpdateLookat();

    Fmatrix mR, R;
    Fmatrix rX, rY, rZ;
    rX.rotateX(noise_dangle.x);
    rY.rotateY(-noise_dangle.y);
    rZ.rotateZ(noise_dangle.z);
    R.mul_43(rY, rX);
    R.mulB_43(rZ);

    mR.identity();
    Fquaternion Q;
    Q.rotationYawPitchRoll(roll, yaw, pitch);
    mR.rotation(Q);
    mR.transpose();
    mR.mulB_43(R);
    TakeTurn(mR);
}

void CCameraFirstEye::Move(int cmd, float val, float factor)
{
    if (bClampPitch)
    {
        while (pitch < lim_pitch[0])
            pitch += PI_MUL_2;
        while (pitch > lim_pitch[1])
            pitch -= PI_MUL_2;
    };
    switch (cmd)
    {
    case kDOWN: pitch -= val ? val : (rot_speed.y * Device.fTimeDelta / factor); break;
    case kUP: pitch += val ? val : (rot_speed.y * Device.fTimeDelta / factor); break;
    case kLEFT: yaw -= val ? val : (rot_speed.x * Device.fTimeDelta / factor); break;
    case kRIGHT: yaw += val ? val : (rot_speed.x * Device.fTimeDelta / factor); break;
    }
    if (bClampYaw)
        clamp(yaw, lim_yaw[0], lim_yaw[1]);
    if (bClampPitch)
        clamp(pitch, lim_pitch[0], lim_pitch[1]);
}

void CCameraFirstEye::OnActivate(CCameraBase* old_cam)
{
    if (old_cam && (m_Flags.is(flRelativeLink) == old_cam->m_Flags.is(flRelativeLink)))
        yaw = (old_cam)->yaw;
}
