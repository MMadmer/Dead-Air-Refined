// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "BoneMount.h"
#include "GameObject.h"
#include "Include/xrRender/Kinematics.h"

IKinematics& CBoneMount::model() const { return *m_platform->Visual()->dcast_PKinematics(); }

void CBoneMount::attach(CGameObject& platform, const u16 muzzle_bone)
{
    m_platform = &platform;
    m_bone = muzzle_bone;
    m_shooter = platform.ID();
    m_carried = {};
    m_frame = 0;

    xr_vector<Fmatrix> rest;
    model().LL_GetBindTransform(rest);
    m_muzzle.mul_43(platform.XFORM(), rest[m_bone]);
}

void CBoneMount::update()
{
    IKinematics& kinematics = model();
    kinematics.CalculateBones(TRUE);
    const Fmatrix& bone = kinematics.LL_GetTransform(m_bone);
    const Fmatrix& place = m_platform->XFORM();
    m_muzzle.mul_43(place, bone);

    if (m_frame == Device.dwFrame)
        return;
    m_carried = m_frame + 1 == Device.dwFrame ? combat::speed_of(bone.c, m_place, place, Device.fTimeDelta) : Fvector{};
    m_place = place;
    m_frame = Device.dwFrame;
}

combat::Line CBoneMount::aim(const Fvector& reach)
{
    combat::Line line{m_muzzle.c, m_muzzle.k};
    Fvector offset;
    m_muzzle.transform_dir(offset, reach);
    line.position.add(offset);
    return line;
}

void CTurretMount::attach(CGameObject& platform, const Bones& bones, const combat::Slew& slew)
{
    CBoneMount::attach(platform, bones.muzzle);
    m_bones = bones;

    IKinematics& kinematics = model();
    xr_vector<Fmatrix> rest;
    kinematics.LL_GetBindTransform(rest);
    const auto hinge = [&](const u16 bone, const u32 axis) {
        return combat::Hinge{rest[bone], kinematics.LL_GetData(bone).IK_data.limits[axis].limit};
    };
    m_turret = combat::Turret(hinge(bones.pitch, 0), hinge(bones.heading, 1), slew);
    look_ahead();
}

void CTurretMount::hold()
{
    IKinematics& kinematics = model();
    kinematics.LL_GetBoneInstance(m_bones.pitch).set_callback(bctCustom, turn_pitch, this);
    kinematics.LL_GetBoneInstance(m_bones.heading).set_callback(bctCustom, turn_heading, this);
    m_held = true;
}

void CTurretMount::let_go()
{
    IKinematics& kinematics = model();
    kinematics.LL_GetBoneInstance(m_bones.pitch).reset_callback();
    kinematics.LL_GetBoneInstance(m_bones.heading).reset_callback();
    m_held = false;
}

void CTurretMount::turn_pitch(CBoneInstance* bone)
{
    Fmatrix turn;
    turn.rotateX(static_cast<const CTurretMount*>(bone->callback_param())->m_turret.now().pitch);
    bone->mTransform.mulB_43(turn);
}

void CTurretMount::turn_heading(CBoneInstance* bone)
{
    Fmatrix turn;
    turn.rotateY(static_cast<const CTurretMount*>(bone->callback_param())->m_turret.now().heading);
    bone->mTransform.mulB_43(turn);
}

void CTurretMount::look_along(const Fvector& direction)
{
    m_target = direction;
    m_target_is = Target::Direction;
}

void CTurretMount::look_at(const Fvector& point)
{
    m_target = point;
    m_target_is = Target::Point;
}

void CTurretMount::look_ahead() { m_target_is = Target::Ahead; }

void CTurretMount::update(const float dt)
{
    if (m_held)
    {
        Fmatrix to_platform;
        to_platform.invert(platform().XFORM());
        Fvector target;
        switch (m_target_is)
        {
        case Target::Ahead: m_turret.aim_ahead(); break;
        case Target::Direction:
            to_platform.transform_dir(target, m_target);
            m_turret.aim_along(target);
            break;
        case Target::Point:
            to_platform.transform_tiny(target, m_target);
            m_turret.aim_at(target);
            break;
        }
        m_turret.turn(dt);
        model().CalculateBones_Invalidate();
    }
    CBoneMount::update();
}
