#include "StdAfx.h"
#pragma hdrstop

#include "Common/math/Damp.h"
#include "xrEngine/camera/CameraRig.h"
#include "xrEngine/xr_level_controller.h"
#include "xrEngine/xr_input.h"

#include "player/CameraLook.h"
#include "player/Actor.h"
#include "player/actor_memory.h"
#include "object/visual_memory_manager.h"
#include "Common/math/BoxSweep.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "level/vision_client.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\player_view.ltx
struct PlayerCameraOutsideData
{
    float room, aims_over, comes_round_in;

    void Read(const Tuning::Section& in)
    {
        in(room, "room", EPS);
        in(aims_over, "aims_over");
        in(comes_round_in, "comes_round_in");
    }
};
const Tuning::Table<PlayerCameraOutsideData> g_player_camera_outside{"engine_player_camera_outside"};
} // namespace

void CCameraLook::Load(pcstr section)
{
    inherited::Load(section);
    lim_zoom = pSettings->r_fvector2(section, "lim_zoom");
    dist = (lim_zoom[0] + lim_zoom[1]) * 0.5f;
    m_away = 0.f;
}

void CCameraLook::Update(const Fvector& point, Fvector& /**noise_dangle**/)
{
    Fmatrix mR;
    mR.setHPB(-yaw, -pitch, -roll);
    TakeTurn(mR);
    UpdateDistance(point);
}

void CCameraLook::StandOff(const Fvector& point, const Fvector& way)
{
    pose.position = point;
    const float length = way.magnitude();
    if (length < EPS_L)
        return;
    const Fmatrix frame = pose.matrix();
    const float half = g_player_camera_outside->room;
    const BoxSweep::Box box{ point, { frame.i, frame.j, frame.k }, { half, half, half } };
    const float room = m_around.look_along(box, way, parent) * length;
    m_away = std::min(room, Damp::follow(m_away, room, Damp::left_of_share(psCamSlideInert, Device.fTimeDelta)));
    pose.position.mad(way, m_away / length);
}

void CCameraLook::UpdateDistance(const Fvector& point) { StandOff(point, pose.forward() * -(dist + VIEWPORT_NEAR)); }

void CCameraLook::Move(int cmd, float val, float factor)
{
    switch (cmd)
    {
    case kCAM_ZOOM_IN: dist -= val ? val : (rot_speed.z * Device.fTimeDelta); break;
    case kCAM_ZOOM_OUT: dist += val ? val : (rot_speed.z * Device.fTimeDelta); break;
    case kDOWN: pitch -= val ? val : (rot_speed.x * Device.fTimeDelta / factor); break;
    case kUP: pitch += val ? val : (rot_speed.x * Device.fTimeDelta / factor); break;
    case kLEFT: yaw -= val ? val : (rot_speed.y * Device.fTimeDelta / factor); break;
    case kRIGHT: yaw += val ? val : (rot_speed.y * Device.fTimeDelta / factor); break;
    }
    if (bClampYaw)
        clamp(yaw, lim_yaw[0], lim_yaw[1]);
    if (bClampPitch)
        clamp(pitch, lim_pitch[0], lim_pitch[1]);
    clamp(dist, lim_zoom[0], lim_zoom[1]);
}

void CCameraLook::OnActivate(CCameraBase* old_cam)
{
    if (old_cam && (m_Flags.is(flRelativeLink) == old_cam->m_Flags.is(flRelativeLink)))
    {
        yaw = old_cam->yaw;
        pose.position = old_cam->pose.position;
    }
    if (yaw > PI_MUL_2)
        yaw -= PI_MUL_2;
    if (yaw < -PI_MUL_2)
        yaw += PI_MUL_2;
}

void CCameraLook2::Update(const Fvector& point, Fvector&)
{
    bool keyPressed = false;
    ForAllActionKeys(kCAM_AUTOAIM, [&](size_t /*keyboard_index*/, int key)
    {
        if (pInput->iGetAsyncKeyState(key))
        {
            keyPressed = true;
            return true;
        }
        return false;
    });

    if (!m_locked_enemy)
    {
        // autoaim
        if (keyPressed)
        {
            const CVisualMemoryManager::VISIBLES& vVisibles = Actor()->memory().visual().objects();
            CVisualMemoryManager::VISIBLES::const_iterator v_it = vVisibles.begin();
            float _nearest_dst = flt_max;

            for (; v_it != vVisibles.end(); ++v_it)
            {
                const IGameObject* _object_ = (*v_it).m_object;
                if (!_object_ || !Actor()->memory().visual().visible_now(smart_cast<const CGameObject*>(_object_)))
                    continue;

                IGameObject* object_ = const_cast<IGameObject*>(_object_);

                CEntityAlive* EA = smart_cast<CEntityAlive*>(object_);
                if (!EA || !EA->g_Alive())
                    continue;

                float d = object_->Position().distance_to_xz(Actor()->Position());
                if (!m_locked_enemy || d < _nearest_dst)
                {
                    m_locked_enemy = object_;
                    _nearest_dst = d;
                }
            }
        }
    }
    else
    {
        if (!keyPressed)
        {
            m_locked_enemy = nullptr;
            //.			Msg				("enemy is NILL");
        }
    }

    if (m_locked_enemy)
        UpdateAutoAim();

    Fmatrix mR;
    mR.setHPB(-yaw, -pitch, -roll);
    TakeTurn(mR);

    Fmatrix a_xform;
    a_xform.setXYZ(0, -yaw, 0);
    Fvector off;
    a_xform.transform_dir(off, m_cam_offset);
    StandOff(point, off);
}

void CCameraLook2::UpdateAutoAim()
{
    Fvector _dest_point;
    m_locked_enemy->Center(_dest_point);
    _dest_point.y += g_player_camera_outside->aims_over;

    Fvector _dest_dir;
    _dest_dir.sub(_dest_point, pose.position);

    Fmatrix _m;
    _m.identity();
    _m.k.normalize_safe(_dest_dir);
    Fvector::generate_orthonormal_basis(_m.k, _m.j, _m.i);

    Fvector xyz;
    _m.getXYZi(xyz);

    yaw = angle_inertion_var(yaw, xyz.y, m_autoaim_inertion_yaw.x, m_autoaim_inertion_yaw.y, PI, Device.fTimeDelta);

    pitch =
        angle_inertion_var(pitch, xyz.x, m_autoaim_inertion_pitch.x, m_autoaim_inertion_pitch.y, PI, Device.fTimeDelta);
}

void CCameraLook2::Load(pcstr section)
{
    CCameraLook::Load(section);
    m_cam_offset = pSettings->r_fvector3(section, "offset");
    m_autoaim_inertion_yaw = pSettings->r_fvector2(section, "autoaim_speed_y");
    m_autoaim_inertion_pitch = pSettings->r_fvector2(section, "autoaim_speed_x");
}

void CCameraFixedLook::OnActivate(CCameraBase* old_cam)
{
    inherited::OnActivate(old_cam);
    m_current_dir.rotationYawPitchRoll(-pitch, -yaw, -roll);

    Fmatrix rm;
    Fmatrix trm;
    Fmatrix brm;
    brm.setXYZ(-pitch, -yaw, -roll);
    trm.rotateX(PI_DIV_2);
    rm.mul(brm, trm);
    rm.getXYZ(pitch, yaw, roll);
    m_final_dir.set(rm);
    pitch = -pitch;
    yaw = -yaw;
    roll = -roll;
}

void CCameraFixedLook::Move(int cmd, float val, float factor) {}

void CCameraFixedLook::Update(const Fvector& point, Fvector& noise_dangle)
{
    Fquaternion new_dir;
    new_dir.slerp(m_current_dir, m_final_dir, 1.f - Damp::left(g_player_camera_outside->comes_round_in, Device.fTimeDelta));
    m_current_dir.set(new_dir);

    Fmatrix rm;
    rm.rotation(m_current_dir);
    TakeTurn(rm);
    UpdateDistance(point);
}

void CCameraFixedLook::Set(float Y, float P, float R)
{
    inherited::Set(Y, P, R);
    Fmatrix rm;
    rm.setXYZ(-P, -Y, -R);
    m_current_dir.set(rm);
    m_final_dir.set(m_current_dir);
}
