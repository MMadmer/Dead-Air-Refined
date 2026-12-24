// CameraBase.cpp: implementation of the CCameraBase class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "IGame_Level.h"
#include "xr_object.h"

#include "CameraBase.h"

void CCameraBase::Load(pcstr section)
{
    rot_speed = pSettings->r_fvector3(section, "rot_speed");

    lim_yaw = pSettings->r_fvector2(section, "lim_yaw");
    lim_pitch = pSettings->r_fvector2(section, "lim_pitch");

    bClampPitch = (0 != lim_pitch[0]) || (0 != lim_pitch[1]);
    bClampYaw = (0 != lim_yaw[0]) || (0 != lim_yaw[1]);

    if (bClampPitch)
        pitch = (lim_pitch[0] + lim_pitch[1]) * 0.5f;
    if (bClampYaw)
        yaw = (lim_yaw[0] + lim_yaw[1]) * 0.5f;
}

void CCameraBase::TakeTurn(const Fmatrix& turn)
{
    Fmatrix frame = turn;
    pose.vertical.set(0.f, 1.f, 0.f);
    if (m_Flags.is(flRelativeLink))
    {
        frame.mul_43(parent->XFORM(), turn);
        pose.vertical = parent->XFORM().j;
    }
    frame.c = pose.position;
    pose.place(frame);
}
