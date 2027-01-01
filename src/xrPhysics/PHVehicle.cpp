// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "PHVehicle.h"

#include "IPhysicsShellHolder.h"
#include "PHElement.h"
#include "PHJoint.h"
#include "PHShell.h"
#include "PHWorld.h"
#include "Solver/SolverWorld.h"

namespace
{
// configs\engine\wheels.ltx
struct WheelGuards
{
    float size, over_gives, over_least;

    void Read(const Tuning::Section& in)
    {
        in(size, "size", 0.01f);
        in(over_gives, "over_gives", 0.f);
        in(over_least, "over_least", 0.f, 1.f);
    }
};
const Tuning::Table<WheelGuards> g_wheel_guards{"engine_wheels_guards"};

Fvector turned_back(const Fmatrix& place, const Fvector& way)
{
    return {way.dotproduct(place.i), way.dotproduct(place.j), way.dotproduct(place.k)};
}
} // namespace

CPHVehicle::CPHVehicle(CPHShell& shell, const Fmatrix& object, std::span<const SPHWheelDesc> wheels)
    : m_chassis(*shell.Elements().front()), m_wheels(wheels.size())
{
    const Fmatrix place = m_chassis.stands_at();
    Solver::VehicleDesc desc;
    desc.up = turned_back(place, object.j);
    desc.ahead = turned_back(place, object.k);

    const float mass = shell.getMass();
    xr_vector<Solver::WheelDesc> hung;
    for (u32 i = 0; i < wheels.size(); ++i)
    {
        Wheel& wheel = m_wheels[i];
        hang(wheel, shell, object.j, wheels[i].bone);
        if (!wheel.element)
            continue;
        wheel.number = u32(hung.size());
        hung.push_back(describe(wheel, wheels[i], desc.up, desc.ahead));
    }
    if (hung.empty())
        return;
    desc.wheels = hung;
    m_solver = std::make_unique<Solver::Vehicle>(ph_world->Bodies(), m_chassis.body(), desc);

    // What the springs give way by under the vehicle at rest leaves the guards off the ground.
    for (const Wheel& wheel : m_wheels)
    {
        if (!wheel.element)
            continue;
        const Solver::WheelDesc& own = hung[wheel.number];
        const float gives = mass * ph_world->Gravity() / (float(hung.size()) * std::max(own.spring.stiffness, EPS_L));
        const float rise =
            std::clamp(g_wheel_guards->over_gives * gives, g_wheel_guards->over_least * own.radius, own.radius);
        Fcylinder form;
        form.m_center.mad(own.hub, desc.up, rise);
        form.m_direction = own.axle;
        form.m_height = g_wheel_guards->size * own.width;
        form.m_radius = g_wheel_guards->size * own.radius;
        // The wheel's own body tells of what it meets.
        m_chassis.carry(*wheel.element, own.rest, {form, own.material, wheel.element->m_SelfID, false});
        wheel.joint->set_holding(false);
    }
}

CPHVehicle::~CPHVehicle()
{
    for (Wheel& wheel : m_wheels)
        if (wheel.element)
            let_go(wheel);
}

void CPHVehicle::hang(Wheel& wheel, CPHShell& shell, const Fvector& up, u16 bone)
{
    CPHJoint* const joint = static_cast<CPHJoint*>(shell.get_Joint(bone));
    CPHElement* const element = joint ? joint->PSecondElement() : nullptr;
    if (!joint || !joint->IsWheelJoint() || !joint->joined() || element == &m_chassis || !element->has_geoms())
    {
        IPhysicsShellHolder* const holder = shell.PhysicsRefObject();
        Msg("! [physics] bone %u of [%s] is no wheel: it needs a form and the joint of a wheel", bone,
            holder ? holder->ObjectNameVisual() : "a shell");
        return;
    }
    wheel.element = element;
    wheel.joint = joint;
    wheel.radius = element->getRadius();
    const Solver::JointLimits steered = joint->steering_limits(up);
    wheel.most_steered = {std::clamp(-steered.low, 0.f, PI_DIV_2), std::clamp(steered.high, 0.f, PI_DIV_2)};
}

Solver::WheelDesc CPHVehicle::describe(
    const Wheel& wheel, const SPHWheelDesc& desc, const Fvector& up, const Fvector& ahead) const
{
    const Fmatrix place = m_chassis.stands_at(), to_own = Fmatrix().invert(place);
    CPHElement& element = *wheel.element;
    Fvector at, axle;
    wheel.joint->GetAnchorDynamic(at);
    wheel.joint->GetAxisDirDynamic(1, axle);
    float low, high;
    element.get_Extensions(axle, at.dotproduct(axle), low, high);
    at.mad(axle, 0.5f * (low + high));

    Solver::WheelDesc own;
    own.body = element.body();
    own.rest.mul_43(to_own, element.stands_at());
    to_own.transform_tiny(own.hub, at);
    own.axle = turned_back(place, axle);
    if (Fvector().crossproduct(own.axle, up).dotproduct(ahead) < 0.f)
        own.axle.invert();
    own.radius = own.rise = wheel.radius;
    own.width = high - low;
    const Solver::Mass& mass = element.Mass();
    const Fvector spin = turned_back(element.stands_at(), axle);
    own.inertia = mass.torque_for(spin).dotproduct(spin);
    own.material = element.last_shape()->part().material;
    own.track = desc.track;
    own.grip = desc.grip;
    own.spring = wheel.joint->spring_for_solver();
    return own;
}

void CPHVehicle::work(u32 wheel, const Solver::WheelWork& work)
{
    if (has(wheel))
        m_solver->work(m_wheels[wheel].number, work);
}

Solver::WheelState CPHVehicle::state(u32 wheel) const
{
    return has(wheel) ? m_solver->state(m_wheels[wheel].number) : Solver::WheelState{};
}

const CPHVehicle::Wheel* CPHVehicle::wheel_of(const CPHJoint& joint) const
{
    const auto found = std::ranges::find(m_wheels, &joint, [](const Wheel& wheel) { return wheel.joint; });
    return found != m_wheels.end() ? &*found : nullptr;
}

void CPHVehicle::spring_changed(const CPHJoint& joint)
{
    if (const Wheel* const wheel = wheel_of(joint))
        m_solver->set_spring(wheel->number, joint.spring_for_solver());
}

void CPHVehicle::axle_changed(const CPHJoint& joint, const Fvector& axle)
{
    if (const Wheel* const wheel = wheel_of(joint))
        m_solver->set_axle(wheel->number, turned_back(m_chassis.stands_at(), axle));
}

void CPHVehicle::let_go(const CPHElement& wheel)
{
    const auto found = std::ranges::find(m_wheels, &wheel, [](const Wheel& own) { return own.element; });
    if (found != m_wheels.end())
        let_go(*found);
}

void CPHVehicle::let_go(Wheel& wheel)
{
    m_solver->let_go(wheel.number);
    m_chassis.let_go(*wheel.element);
    wheel.joint->set_holding(true);
    wheel.element = nullptr;
    wheel.joint = nullptr;
}
