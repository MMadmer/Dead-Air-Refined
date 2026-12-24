#include "StdAfx.h"

#include "PHShell.h"

#include "IPhysicsShellHolder.h"
#include "PHElement.h"
#include "PHWorld.h"
#include "PhysicsShellAnimator.h"

#include "Include/xrRender/Kinematics.h"

extern CPHWorld* ph_world;

void CPHShell::place_elements(bool disable)
{
    if (!CPHUpdateObject::IsActive())
        vis_update_deactivate();
    if (!disable)
        EnableObject();
    for (CPHElement* element : elements)
        element->Activate(mXFORM, disable);
}

void CPHShell::start_joints()
{
    for (CPHJoint* joint : joints)
        joint->Activate();
    m_flags.set(flActive | flActivating, TRUE);
}

void CPHShell::Activate(const Fmatrix& m0, float dt01, const Fmatrix& m2, bool disable)
{
    if (isActive())
        return;
    mXFORM.set(m0);
    place_elements(disable);
    start_joints();

    // GetGlobalTransformDynamic() changes mXFORM.
    Fmatrix m;
    GetGlobalTransformDynamic(&m);
    mXFORM.set(m0);
    m.invert();
    m.mulA_43(mXFORM);
    TransformPosition(m);
    if (PKinematics())
        SetCallbacks();

    set_LinearVel(Fvector().sub(m2.c, m0.c));
}

void CPHShell::Activate(const Fmatrix& transform, const Fvector& lin_vel, const Fvector& ang_vel, bool disable)
{
    if (isActive())
        return;
    if (!CPHUpdateObject::IsActive())
        vis_update_deactivate();
    if (!disable)
        EnableObject();
    mXFORM.set(transform);
    for (CPHElement* element : elements)
        element->Activate(transform, lin_vel, ang_vel);
    start_joints();
    if (PKinematics())
        SetCallbacks();
}

void CPHShell::Activate(bool disable, bool not_set_bone_callbacks /*= false*/)
{
    if (isActive())
        return;
    IKinematics* K = m_pKinematics;
    if (not_set_bone_callbacks)
        m_pKinematics = nullptr;
    place_elements(disable);
    m_pKinematics = K;
    start_joints();
    if (PKinematics() && !not_set_bone_callbacks)
        SetCallbacks();
}

void CPHShell::Build(bool disable /*false*/)
{
    if (isActive())
        return;
    m_flags.set(flActive | flActivating, TRUE);
    for (CPHElement* element : elements)
        element->build(disable);
    for (CPHJoint* joint : joints)
        joint->Create();
}

void CPHShell::RunSimulation(bool place_current_forms /*true*/)
{
    if (!CPHUpdateObject::IsActive())
        vis_update_deactivate();
    EnableObject();
    if (place_current_forms)
        for (CPHElement* element : elements)
            element->RunSimulation(mXFORM);
    for (CPHJoint* joint : joints)
        joint->RunSimulation();
}

void CPHShell::AfterSetActive()
{
    if (isActive())
        return;
    PureActivate();
    for (CPHElement* element : elements)
        element->PresetActive();
}

void CPHShell::PureActivate()
{
    if (isActive())
        return;
    m_flags.set(flActive, TRUE);
    if (!CPHUpdateObject::IsActive())
        vis_update_deactivate();
    EnableObject();
    m_object_in_root.identity();
}

void CPHShell::Deactivate()
{
    VERIFY(ph_world);
    ph_world->NetRelcase(this);

    if (m_pPhysicsShellAnimatorC)
    {
        VERIFY(PhysicsRefObject());
        PhysicsRefObject()->ObjectProcessingDeactivate();
        xr_delete(m_pPhysicsShellAnimatorC);
    }

    if (!isActive())
        return;
    R_ASSERT2(!ph_world->Processing(), "can not deactivate physics shell during physics processing!!!");
    R_ASSERT2(!ph_world->IsFreezed(), "can not deactivate physics shell when ph world is freezed!!!");
    ZeroCallbacks();
    VERIFY(ph_world->Exist());
    if (isFullActive())
    {
        vis_update_deactivate();
        start_updates();
    }
    vis_update_activate();
    DisableObject();

    for (CPHJoint* joint : joints)
        joint->Deactivate();
    for (CPHElement* element : elements)
        element->Deactivate();

    m_flags.set(flActive | flActivating | flThrown, FALSE);
    meet_doors();
}

void CPHShell::ActivatingBonePoses(IKinematics& K)
{
    for (CPHElement* element : elements)
        element->ActivatingPos(K.LL_GetTransform(element->m_SelfID));
}
