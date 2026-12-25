#include "StdAfx.h"
#include "object/animation_movement_controller.h"

#include "Include/xrRender/Kinematics.h"
#include "xrEngine/game_object_space.h"
#include "xrCore/Animation/AnimationBlendSettings.hpp"
#include "Common/Noncopyable.hpp"
void DBG_DrawBones(const Fmatrix& xform, IKinematics* K);

animation_movement_controller::animation_movement_controller(
    Fmatrix* _pObjXForm, const Fmatrix& inital_pose, IKinematics* _pKinematicsC, const BlendRef& b)
    : m_pObjXForm(*_pObjXForm), m_startObjXForm(inital_pose), m_poses_blending(Fidentity, Fidentity, -1.f),
      m_pKinematicsC(_pKinematicsC),  m_pKinematicsA(smart_cast<IKinematicsAnimated*>(_pKinematicsC)),  m_control_blend(b)
{
    VERIFY(_pKinematicsC);
    VERIFY(m_pKinematicsA);
    VERIFY(_pObjXForm);
    VERIFY(b);

    const u16 root = m_pKinematicsC->LL_GetBoneRoot();
    m_still_root = m_pKinematicsC->AddLayer({.bone = root, .kind = poses::LayerKind::ModelPlace});
    m_pKinematicsC->LL_GetBoneInstance(root).mTransform = Fidentity;
    m_pKinematicsA->SetBlendDestroyCallback(this);
    m_pKinematicsC->CalculateBones_Invalidate();
    m_pKinematicsC->CalculateBones(TRUE);
    SetPosesBlending();
}

animation_movement_controller::~animation_movement_controller()
{
    if (m_still_root)
        deinitialize();
}

void animation_movement_controller::deinitialize()
{
    m_pKinematicsC->RemoveLayer(m_still_root);
    m_pKinematicsA->SetBlendDestroyCallback(nullptr);
    m_control_blend = {};
}

bool animation_movement_controller::IsBlending() const
{
    return m_control_blend && m_control_blend->blend_state() == CBlend::eAccrue &&
        m_control_blend->blendPower - EPS > m_control_blend->blendAmount;
}

Fmatrix animation_movement_controller::root_at(const float seconds) const
{
    Fmatrix place;
    m_pKinematicsA->LL_MotionPlace(m_control_blend->motionID, seconds, 0, place);
    return place;
}

void animation_movement_controller::OnFrame()
{
    VERIFY(IsActive());

    const float now = m_control_blend->timeCurrent;
    const Fmatrix led = Fmatrix().mul_43(m_startObjXForm, root_at(now));
    if (m_poses_blending.target_reached(now))
        m_pObjXForm.set(led);
    else
        m_poses_blending.pose(m_pObjXForm, now);
}

void animation_movement_controller::NewBlend(const BlendRef& B, const Fmatrix& new_matrix, bool local_animation)
{
    VERIFY(IsActive());

    bool set_blending = !m_poses_blending.target_reached(m_control_blend->timeCurrent);

    if (stopped)
    {
        m_startObjXForm.set(new_matrix);
        set_blending = true;
        stopped = false;
    }
    else if (local_animation)
    {
        // The next motion goes on from where the last frame of this one brings the object.
        m_startObjXForm.mulB_43(root_at(m_control_blend->timeTotal - SAMPLE_SPF));
    }

    m_control_blend = B;
    if (set_blending)
        SetPosesBlending();
    else
        m_poses_blending = poses_blending(Fidentity, Fidentity, -1.f);
}

bool animation_movement_controller::IsActive() const { return bool(m_control_blend); }
void animation_movement_controller::BlendDestroy(const BlendRef& motion)
{
    if (m_control_blend == motion)
        deinitialize();
}

void animation_movement_controller::stop() { stopped = true; }
void animation_movement_controller::SetPosesBlending()
{
    VERIFY(IsActive());
    const float blending_time = AnimationBlend::g_movement_blend_fraction * m_control_blend->timeTotal;
    m_poses_blending =
        poses_blending(m_pObjXForm, Fmatrix().mul_43(m_startObjXForm, root_at(blending_time)), blending_time);
}
