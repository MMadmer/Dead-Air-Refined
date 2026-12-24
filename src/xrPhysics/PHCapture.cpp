#include "StdAfx.h"

#include "PHCapture.h"

#include "IPhysicsShellHolder.h"
#include "PHCharacterBase.h"
#include "PHElement.h"
#include "PHShell.h"
#include "PHWorld.h"
#include "Solver/SolverWorld.h"

#include "Include/xrRender/Kinematics.h"
#include "xrCore/Animation/Bone.hpp"
#include "xrEngine/device.h"

extern CPHWorld* ph_world;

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

    VERIFY(m_character && m_character->b_exist);
    VERIFY(m_taget_object && m_taget_object->ObjectPPhysicsShell());
    VERIFY(m_taget_object->ObjectPPhysicsShell()->isFullActive());
    VERIFY(m_taget_element && m_taget_element->isFullActive());

    const bool act_capturer = m_character->CPHObject::is_active();
    const bool act_taget = m_taget_object->ObjectPPhysicsShell()->isEnabled();

    b_disabled = !act_capturer && !act_taget;
    if (act_capturer)
        m_taget_element->Enable();
    if (act_taget)
        m_character->Enable();
}

Fvector CPHCapture::HandPosition() const
{
    Fvector position = m_capture_bone->mTransform.c;
    m_character->PhysicsRefObject()->ObjectXFORM().transform_tiny(position);
    return position;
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
    if (!m_taget_element->isActive() || Device.dwTimeGlobal - m_time_start > m_capture_time)
    {
        Release();
        return;
    }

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
    if (m_character->CPHObject::is_active())
        m_taget_element->Enable();

    Solver::World& bodies = ph_world->Bodies();
    if (!m_taget_element->isActive() ||
        bodies.load(m_taget_element->body()).force.square_magnitude() > _sqr(m_capture_force))
    {
        Release();
        return;
    }

    // The character feels what it drags.
    if (m_taget_element->EnabledStateOnStep())
    {
        const Fvector pull = Fvector().invert(bodies.hold(m_joint));
        const float mag = pull.magnitude();
        if (mag > m_capture_force / 2.2f)
            m_character->ApplyForce(Fvector().mul(pull, m_capture_force / 15.f / mag));
    }

    bodies.lead(m_hand, Fmatrix().translate(HandPosition()));
}

void CPHCapture::ReleasedUpdate()
{
    if (b_disabled)
        return;
    if (!b_collide)
    {
        e_state = cstFree;
        m_taget_element->Enable();
    }
    b_collide = false;
}

void CPHCapture::ReleaseInCallBack()
{
    b_collide = true;
}

// What a capturer holds, or has just let go of, passes through it.
bool CPHCapture::MeetsCapturer(IPhysicsShellHolder* capturer, IPhysicsShellHolder* target)
{
    CPHCapture* capture = capturer ? static_cast<CPHCapture*>(capturer->PHCapture()) : nullptr;
    if (!capture || capture->m_taget_element->PhysicsRefObject() != target)
        return false;

    capture->m_taget_element->Enable();
    if (capture->e_state == CPHCapture::cstReleased)
        capture->ReleaseInCallBack();
    return true;
}

void CPHCapture::object_contactCallbackFun(bool& do_collide, SPHContact& contact)
{
    if (!contact.own.shape || !contact.other.shape)
        return;
    if (MeetsCapturer(contact.own.holder, contact.other.holder))
        do_collide = false;
    if (MeetsCapturer(contact.other.holder, contact.own.holder))
        do_collide = false;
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
