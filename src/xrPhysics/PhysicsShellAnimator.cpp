#include "StdAfx.h"

#include "PhysicsShellAnimator.h"

#include "IPhysicsShellHolder.h"
#include "PHElement.h"
#include "PHShell.h"
#include "PHWorld.h"
#include "PhysicsCommon.h"

#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "xrCore/Animation/Bone.hpp"

CPhysicsShellAnimator::CPhysicsShellAnimator(CPHShell* _pPhysicsShell, CInifile const* ini, LPCSTR section)
    : m_pPhysicsShell(_pPhysicsShell)
{
    VERIFY(ini->section_exist(section));
    m_StartXFORM.set(m_pPhysicsShell->Elements().front()->PhysicsRefObject()->ObjectXFORM());

    LPCSTR controled = ini->line_exist(section, "controled_bones") ? ini->r_string(section, "controled_bones") : "all";
    if (xr_strcmp(controled, "all") != 0)
        LeadBones(controled);
    else
        for (CPHElement* element : m_pPhysicsShell->Elements())
            Lead(element);

    if (ini->line_exist(section, "leave_joints") && xr_strcmp(ini->r_string(section, "leave_joints"), "all") == 0)
        return;

    // Every other one goes: the next joint takes the number of the one deleted.
    for (u16 i = 0; i < m_pPhysicsShell->get_JointsNumber(); ++i)
        m_pPhysicsShell->DeleteJoint(i);
}

CPhysicsShellAnimator::~CPhysicsShellAnimator()
{
    for (const Led& led : m_led)
        led.element->SetLed(false);
}

void CPhysicsShellAnimator::LeadBones(LPCSTR controled)
{
    IPhysicsShellHolder* obj = m_pPhysicsShell->Elements().front()->PhysicsRefObject();
    const u16 count = u16(_GetItemCount(controled));
    for (u16 i = 0; i < count; ++i)
    {
        string64 name;
        _GetItem(controled, i, name);
        // The list is written for one model and may be worn by another, which lacks the bone or its form.
        const u16 bone = m_pPhysicsShell->PKinematics()->LL_BoneID(name);
        if (bone == BI_NONE)
        {
            Msg("! shell_animation - controled bone %s not found! object: %s, model: %s", name, obj->ObjectName(),
                obj->ObjectNameVisual());
            continue;
        }
        CPHElement* element = cast_PHElement(m_pPhysicsShell->get_Element(bone));
        if (!element)
        {
            Msg("! shell_animation - controled bone %s has no physics collision! object: %s, model: %s", name,
                obj->ObjectName(), obj->ObjectNameVisual());
            continue;
        }
        Lead(element);
    }
}

void CPhysicsShellAnimator::Lead(CPHElement* e)
{
    e->SetLed(true);
    m_led.push_back({e});
}

bool CPhysicsShellAnimator::Place::near_to(const Place& other) const
{
    const auto apart = [this, &other](float sign) {
        return _sqr(turn.x - other.turn.x * sign) + _sqr(turn.y - other.turn.y * sign) +
            _sqr(turn.z - other.turn.z * sign) + _sqr(turn.w - other.turn.w * sign);
    };
    // A quaternion and its opposite are one turn.
    return middle.distance_to_sqr(other.middle) < _sqr(1e-4f) && std::min(apart(1.f), apart(-1.f)) < _sqr(5e-5f);
}

CPhysicsShellAnimator::Place CPhysicsShellAnimator::AnimatedPlace(const Led& led) const
{
    const Fmatrix& bone = m_pPhysicsShell->PKinematics()->LL_GetBoneInstance(led.element->m_SelfID).mTransform;
    const Fmatrix form = Fmatrix().mul_43(m_StartXFORM, bone);
    Place place;
    form.transform_tiny(place.middle, led.element->local_mass_Center());
    place.turn.set(form);
    return place;
}

void CPhysicsShellAnimator::Go(Led& led, float share)
{
    led.held.middle.lerp(led.held.middle, led.target.middle, share);
    const Fquaternion from = led.held.turn;
    led.held.turn.slerp(from, led.target.turn, share);
    Fmatrix place;
    led.element->cv2bone_Xfrom(led.held.turn, led.held.middle, place);
    led.element->Lead(place);
}

void CPhysicsShellAnimator::OnFrame()
{
    if (m_led.empty())
        return;

    IKinematics* const kinematics = m_pPhysicsShell->PKinematics();

    // The bones are let go one by one on the first frame: a mod may list them in any order.
    if (!m_callbacks_reset)
    {
        for (Led& led : m_led)
        {
            CBoneInstance& B = kinematics->LL_GetBoneInstance(led.element->m_SelfID);
            B.link_body(B.body(), BodyLink::Carried);
            kinematics->CalculateBones_Invalidate();
            kinematics->CalculateBones(true);
            led.held = led.target = AnimatedPlace(led);
            Go(led, 1.f);
        }
        m_callbacks_reset = true;
        m_pPhysicsShell->Enable();
        return;
    }

    kinematics->CalculateBones_Invalidate();
    kinematics->CalculateBones(true);

    bool moves = false;
    for (Led& led : m_led)
    {
        const Place place = AnimatedPlace(led);
        if (place.near_to(led.target))
            continue;
        led.target = place;
        moves = true;
    }
    if (!moves)
        return;

    // The steps of a frame may leave a part of the last one over.
    m_ahead = std::min(m_ahead, fixed_step) + ph_world->Times().fTimeDelta;
    m_pPhysicsShell->Enable();
    Activate();
}

void CPhysicsShellAnimator::PhTune(float step)
{
    const bool arrives = m_ahead <= step;
    for (Led& led : m_led)
        Go(led, arrives ? 1.f : step / m_ahead);
    m_ahead = arrives ? 0.f : m_ahead - step;
    if (arrives)
        Deactivate();
}
