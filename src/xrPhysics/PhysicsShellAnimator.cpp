#include "StdAfx.h"
#include "PhysicsShellAnimator.h"
#include "PhysicsShellAnimatorBoneData.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "Include/xrRender/Kinematics.h"
#include "PHDynamicData.h"

#include "IPhysicsShellHolder.h"
#include "xrCore/Animation/Bone.hpp"
#include "xrEngine/device.h"

CPhysicsShellAnimator::CPhysicsShellAnimator(CPhysicsShell* _pPhysicsShell, CInifile const* ini, LPCSTR section)
    : m_pPhysicsShell(_pPhysicsShell)
{
    VERIFY(ini->section_exist(section));
    IPhysicsShellHolder* obj = (*(_pPhysicsShell->Elements().begin()))->PhysicsRefObject();
    m_StartXFORM.set(obj->ObjectXFORM());
    bool all_bones = true;
    if (ini->line_exist(section, "controled_bones"))
    {
        LPCSTR controled = ini->r_string(section, "controled_bones");
        all_bones = xr_strcmp(controled, "all") == 0;
        if (!all_bones)
            CreateJoints(controled);
    }

    if (all_bones)
        for (auto& it : m_pPhysicsShell->Elements())
            CreateJoint(it);

    if (ini->line_exist(section, "leave_joints") && xr_strcmp(ini->r_string(section, "leave_joints"), "all") == 0)
        return;

    for (u16 i = 0; i < m_pPhysicsShell->get_JointsNumber(); i++)
    {
        ((CPHShell*)(m_pPhysicsShell))->DeleteJoint(i);
    }
}

CPhysicsShellAnimator::~CPhysicsShellAnimator()
{
    for (auto& it : m_bones_data)
    {
        ((CPHShell*)(m_pPhysicsShell))->Island().DActiveIsland()->RemoveJoint(it.m_anim_fixed_dJointID);
        dJointDestroy(it.m_anim_fixed_dJointID);
    }
}
void CPhysicsShellAnimator::CreateJoints(LPCSTR controled)
{
    [[maybe_unused]] IPhysicsShellHolder* obj = (*(m_pPhysicsShell->Elements().begin()))->PhysicsRefObject();

    const u16 nb = (u16)_GetItemCount(controled);
    for (u16 i = 0; nb > i; ++i)
    {
        string64 n;
        _GetItem(controled, i, n);
        u16 bid = m_pPhysicsShell->PKinematics()->LL_BoneID(n);
        // The bone list is config data and the model may lack the bone or its physics element;
        // CreateJoint would dereference null either way.
        if (bid == BI_NONE)
        {
            Msg("! shell_animation - controled bone %s not found! object: %s, model: %s", n, obj->ObjectName(),
                obj->ObjectNameVisual());
            continue;
        }
        CPHElement* e = smart_cast<CPHElement*>(m_pPhysicsShell->get_Element(bid));
        if (!e)
        {
            Msg("! shell_animation - controled bone %s has no physics collision! object: %s, model: %s", n,
                obj->ObjectName(), obj->ObjectNameVisual());
            continue;
        }
        CreateJoint(e);
    }
}
void CPhysicsShellAnimator::CreateJoint(CPHElement* e)
{
    CPhysicsShellAnimatorBoneData PhysicsShellAnimatorBoneDataC;
    PhysicsShellAnimatorBoneDataC.m_element = e;
    PhysicsShellAnimatorBoneDataC.m_anim_fixed_dJointID = dJointCreateFixed(nullptr, nullptr);
    ((CPHShell*)(m_pPhysicsShell))
        ->Island()
        .DActiveIsland()
        ->AddJoint(PhysicsShellAnimatorBoneDataC.m_anim_fixed_dJointID);
    dJointAttach(
        PhysicsShellAnimatorBoneDataC.m_anim_fixed_dJointID, PhysicsShellAnimatorBoneDataC.m_element->get_body(), nullptr);
    dJointSetFixed(PhysicsShellAnimatorBoneDataC.m_anim_fixed_dJointID);
    m_bones_data.push_back(PhysicsShellAnimatorBoneDataC);
}
bool CPhysicsShellAnimatorBoneData::Place::near_to(const Place& other) const
{
    // A quaternion and its opposite are one turn.
    float straight = 0.f, opposite = 0.f;
    for (int i = 0; i < 4; ++i)
    {
        straight += _sqr(turn[i] - other.turn[i]);
        opposite += _sqr(turn[i] + other.turn[i]);
    }
    return centre.distance_to_sqr(other.centre) < _sqr(1e-4f) && std::min(straight, opposite) < _sqr(5e-5f);
}

CPhysicsShellAnimatorBoneData::Place CPhysicsShellAnimatorBoneData::place_of(const Fmatrix& object, const Fmatrix& bone) const
{
    Fmatrix form;
    form.mul_43(object, bone);
    dMatrix3 turn;
    PHDynamicData::FMXtoDMX(form, turn);

    Place result;
    dQfromR(result.turn, turn);
    m_element->CPHGeometryOwner::get_mc_vs_transform(result.centre, form);
    return result;
}

void CPhysicsShellAnimatorBoneData::go(float share)
{
    dReal alike = 0.f;
    for (int i = 0; i < 4; ++i)
        alike += m_held.turn[i] * m_target.turn[i];
    const float towards = alike < 0.f ? -share : share; // the shorter way round
    for (int i = 0; i < 4; ++i)
        m_held.turn[i] = m_held.turn[i] * (1.f - share) + m_target.turn[i] * towards;
    dNormalize4(m_held.turn);
    m_held.centre.lerp(m_held.centre, m_target.centre, share);
    dJointSetFixedQuaternionPos(m_anim_fixed_dJointID, m_held.turn, &m_held.centre.x);
}

void CPhysicsShellAnimator::OnFrame()
{
    if (m_bones_data.empty())
        return;

    IKinematics* const kinematics = m_pPhysicsShell->PKinematics();
    const auto place_of = [this, kinematics](const CPhysicsShellAnimatorBoneData& data) {
        return data.place_of(m_StartXFORM, kinematics->LL_GetBoneInstance(data.m_element->m_SelfID).mTransform);
    };

    // Preserve progressive callback removal on the first frame for unordered mod bone lists.
    if (!m_callbacks_reset)
    {
        for (auto& it : m_bones_data)
        {
            CBoneInstance& B = kinematics->LL_GetBoneInstance(it.m_element->m_SelfID);
#pragma todo("reset callback?")
            B.set_callback(B.callback_type(), nullptr, B.callback_param(), false);
            kinematics->CalculateBones_Invalidate();
            kinematics->CalculateBones(true);
            it.m_held = it.m_target = place_of(it);
            it.go(1.f);
        }
        m_callbacks_reset = true;
        m_pPhysicsShell->Enable();
        return;
    }

    kinematics->CalculateBones_Invalidate();
    kinematics->CalculateBones(true);

    bool moves = false;
    for (auto& it : m_bones_data)
    {
        const CPhysicsShellAnimatorBoneData::Place place = place_of(it);
        if (place.near_to(it.m_target))
            continue;
        it.m_target = place;
        moves = true;
    }
    if (!moves)
        return;

    // The steps of a frame may leave a part of the last one over.
    m_ahead = std::min(m_ahead, float(fixed_step)) + Device.fTimeDelta;
    m_pPhysicsShell->Enable();
    Activate();
}

void CPhysicsShellAnimator::PhTune(float step)
{
    const bool arrives = m_ahead <= step;
    for (auto& it : m_bones_data)
        it.go(arrives ? 1.f : step / m_ahead);
    m_ahead = arrives ? 0.f : m_ahead - step;
    if (arrives)
        Deactivate();
}
