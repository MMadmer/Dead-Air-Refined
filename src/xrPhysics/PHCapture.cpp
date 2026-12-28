#include "StdAfx.h"

#include "PHCapture.h"

#include "IPhysicsShellHolder.h"
#include "PHCharacter.h"
#include "PHElement.h"
#include "PHShell.h"
#include "PHWorld.h"
#include "Solver/SolverWorld.h"

#include "Include/xrRender/Kinematics.h"
#include "xrCore/Animation/Bone.hpp"

namespace
{
constexpr float followed = 0.2f; // of the way of the bone, by the hand in a step
constexpr float strained = 0.1f; // of what the hand holds in a step: a knock does not tear out of it what a pull does
} // namespace

IPHCapture* phcapture_create(CPHCharacter* ch, IPhysicsShellHolder* object, NearestToPointCallback* cb /*=0*/)
{
    VERIFY(ch);
    return xr_new<CPHCapture>(ch, object, cb);
}
IPHCapture* phcapture_create(CPHCharacter* ch, IPhysicsShellHolder* object, u16 element)
{
    VERIFY(ch);
    return xr_new<CPHCapture>(ch, object, element);
}
void phcapture_destroy(IPHCapture*& c)
{
    CPHCapture* capture = smart_cast<CPHCapture*>(c);
    xr_delete(capture);
    c = nullptr;
}

CPHCapture::~CPHCapture() { Deactivate(); }

void CPHCapture::PhDataUpdate(float /*step*/)
{
    switch (e_state)
    {
    case cstFree: break;
    case cstPulling: PullingUpdate(); break;
    case cstCaptured: CapturedUpdate(); break;
    case cstReleased: ReleasedUpdate(); break;
    default: NODEFAULT;
    }
}

void CPHCapture::PhTune(float /*step*/)
{
    if (e_state == cstFree)
        return;

    VERIFY(m_character && m_character->Exists());
    VERIFY(m_taget_object && m_taget_object->ObjectPPhysicsShell());
    VERIFY(m_taget_object->ObjectPPhysicsShell()->isFullActive());
    VERIFY(m_taget_element && m_taget_element->isFullActive());

    const bool act_capturer = m_character->IsEnabled();
    const bool act_taget = m_taget_object->ObjectPPhysicsShell()->isEnabled();

    b_disabled = !act_capturer && !act_taget;
    if (act_capturer)
        m_taget_element->Enable();
    if (act_taget)
        m_character->Enable();
}

Fvector CPHCapture::HandReach() const
{
    Fvector reach;
    float taken_from;
    if (m_character->PhysicsRefObject()->ObjectHands(reach, taken_from))
        return reach;
    m_character->PhysicsRefObject()->ObjectXFORM().transform_dir(reach, m_capture_bone->mTransform.c);
    return reach;
}

Fvector CPHCapture::HandPosition() const
{
    Fvector position;
    m_character->GetPosition(position);
    return position.add(HandReach());
}

void CPHCapture::Hold(const Fvector& at, const Fvector& way)
{
    Solver::World& bodies = ph_world->Bodies();
    Solver::BodyDesc hand;
    hand.place.translate(at);
    hand.motion = Solver::Motion::led;
    m_hand = bodies.add(hand);
    if (m_hand == Solver::BodyId::none)
        return;

    Solver::JointDesc joint;
    joint.first = m_hand;
    joint.second = m_taget_element->body();
    joint.at = at;
    joint.along = way;
    Fvector third;
    Fvector::generate_orthonormal_basis(joint.along, joint.across, third);
    // What is held turns in the hand, but not freely.
    for (Solver::JointAxis& axis : joint.axes)
        axis = {Solver::JointLimits::none(), {0.f, m_capture_force * 0.2f}};
    m_joint = bodies.join(joint);
}

void CPHCapture::PullingUpdate()
{
    if (!m_taget_element->isActive() || ph_world->Times().dwTimeGlobal - m_time_start > m_capture_time)
    {
        Release();
        return;
    }

    m_reach = HandReach();
    m_strain = 0.f;
    const Fvector hand = HandPosition();
    Fvector dir = Fvector().sub(hand, m_taget_element->mass_Center());
    const float dist = dir.magnitude();
    if (dist > m_pull_distance)
    {
        Release();
        return;
    }
    // One that is in the hand already is held by any axes.
    dir = dist > EPS_L ? dir.div(dist) : Fvector{0.f, 1.f, 0.f};
    if (dist >= m_capture_distance)
    {
        m_taget_element->applyForce(dir, m_pull_force);
        return;
    }

    if (m_taget_element->body() != Solver::BodyId::none)
        Hold(hand, dir);
    if (m_joint == Solver::JointId::none)
    {
        Release();
        return;
    }
    m_taget_element->set_LinearVel({});
    m_taget_element->set_AngularVel({});
    m_taget_element->set_DynamicLimits();
    e_state = cstCaptured;
}

void CPHCapture::CapturedUpdate()
{
    if (m_character->IsEnabled())
        m_taget_element->Enable();

    Solver::World& bodies = ph_world->Bodies();
    const Fvector pull = Fvector().invert(bodies.hold(m_joint));
    m_strain += (pull.magnitude() - m_strain) * strained;
    if (!m_taget_element->isActive() || m_strain > m_capture_force)
    {
        Release();
        return;
    }

    // The character feels what it drags.
    if (const float mag = pull.magnitude();
        m_taget_element->EnabledStateOnStep() && mag > m_capture_force / 2.2f)
        m_character->ApplyForce(Fvector().mul(pull, m_capture_force / 15.f / mag));

    // The body moves by frames, the hand by steps.
    m_reach.mad(Fvector().sub(HandReach(), m_reach), followed);
    Fvector at;
    m_character->GetPosition(at);
    bodies.lead(m_hand, Fmatrix().translate(at.add(m_reach)));
}

// What was let go of passes through the character until it has left him.
void CPHCapture::ReleasedUpdate()
{
    if (b_disabled || InCharacter())
        return;
    e_state = cstFree;
    m_taget_element->Enable();
}

bool CPHCapture::InCharacter() const
{
    CPhysicsShell& shell = *m_taget_object->ObjectPPhysicsShell();
    for (u16 i = 0; i < shell.get_ElementsNumber(); ++i)
    {
        const Solver::BodyId body = cast_PHElement(shell.get_ElementByStoreOrder(i))->body();
        if (body != Solver::BodyId::none && m_character->Overlaps(body))
            return true;
    }
    return false;
}

void CPHCapture::RemoveConnection(IPhysicsShellHolder* O)
{
    if (m_taget_object == O)
    {
        Deactivate();
    }
}

void CPHCapture::NetRelcase(CPhysicsShell* s)
{
    VERIFY(s);
    VERIFY(s->get_ElementByStoreOrder(0));
    VERIFY(s->get_ElementByStoreOrder(0)->PhysicsRefObject());
    RemoveConnection(s->get_ElementByStoreOrder(0)->PhysicsRefObject());
}
