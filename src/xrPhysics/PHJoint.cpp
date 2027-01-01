#include "StdAfx.h"

#include "PHJoint.h"

#include "PHElement.h"
#include "PHJointDestroyInfo.h"
#include "PHShell.h"
#include "PHVehicle.h"
#include "PHWorld.h"
#include "Solver/SolverWorld.h"

namespace
{
// The suspension of a wheel, by which its factors are given.
struct WheelSprings
{
    float stiffness, damping;

    void Read(const Tuning::Section& in)
    {
        in(stiffness, "stiffness", 0.f);
        in(damping, "damping", 0.f);
    }
};
const Tuning::Table<WheelSprings> g_wheel_springs{"engine_wheels_springs"};

// Of an angle: the pose the joint is made in is always within them.
Solver::JointLimits angle_limits(Solver::JointLimits limits)
{
    if (limits.high - limits.low >= PI_MUL_2)
        return Solver::JointLimits::none();
    if (limits.low < -PI)
    {
        limits.high -= limits.low + PI;
        limits.low = -PI;
    }
    if (limits.low > 0.f)
    {
        limits.high -= limits.low;
        limits.low = 0.f;
    }
    if (limits.high > PI)
    {
        limits.low -= limits.high - PI;
        limits.high = PI;
    }
    if (limits.high < 0.f)
    {
        limits.low -= limits.high;
        limits.high = 0.f;
    }
    return limits;
}
} // namespace

CPHJoint::CPHJoint(enumType type, CPhysicsElement* first, CPhysicsElement* second)
    : pFirst_element(cast_PHElement(first)), pSecond_element(cast_PHElement(second))
{
    eType = type;
    bActive = false;
    switch (eType)
    {
    case ball: break;
    case hinge: axes.resize(1); break;
    case hinge2:
    case slider: axes.resize(2); break;
    // Scripts are told of five axes, though it turns about three.
    case full_control: axes.resize(5); break;
    }
    if (eType == hinge2 || eType == full_control)
        axes[1].direction.set(1.f, 0.f, 0.f);
}

CPHJoint::~CPHJoint()
{
    VERIFY(!bActive);
    ClearDestroyInfo();
    if (m_back_ref)
        *m_back_ref = nullptr;
}

void CPHJoint::SetBackRef(CPhysicsJoint** j)
{
    R_ASSERT2(*j == static_cast<CPhysicsJoint*>(this), "wronng reference");
    m_back_ref = j;
}

CPhysicsElement* CPHJoint::PFirst_element() { return cast_PhysicsElement(pFirst_element); }
CPhysicsElement* CPHJoint::PSecond_element() { return cast_PhysicsElement(pSecond_element); }

// ---- Axes

u32 CPHJoint::used_axes() const { return std::min(u32(axes.size()), Solver::JointDesc::most_axes); }

void CPHJoint::LimitAxisNum(int& axis_num) const { axis_num = std::clamp(axis_num, -1, int(used_axes()) - 1); }

const CPHJoint::SPHAxis* CPHJoint::axis_of(int axis_num) const
{
    LimitAxisNum(axis_num);
    return axis_num < 0 ? nullptr : &axes[axis_num];
}

CPHJoint::SolverAxis CPHJoint::solver_axis(u32 axis) const
{
    switch (eType)
    {
    case hinge: return {0, -1.f, 1.f};
    // The first axis is the one it is steered about, the second one it spins about.
    case hinge2: return {1 - axis, -1.f, 1.f};
    case full_control:
    {
        // The first and the last ones are given, the middle one goes across them.
        constexpr SolverAxis of_ball[] = {{1, -1.f, 1.f}, {2, 1.f, -1.f}, {0, -1.f, 1.f}};
        return of_ball[axis];
    }
    case slider:
    {
        // It slides the other way when nothing but the world holds it.
        const float aim = m_from_world ? -1.f : 1.f;
        return axis == 0 ? SolverAxis{0, aim, 1.f} : SolverAxis{1, aim, -aim};
    }
    case ball: break;
    }
    VERIFY(!"a ball turns about no axis");
    return {};
}

Fvector CPHJoint::to_world(eVs vs, const Fvector& direction) const
{
    Fvector way;
    switch (vs)
    {
    case vs_first: pFirst_element->stands_at().transform_dir(way, direction); break;
    case vs_second: pSecond_element->stands_at().transform_dir(way, direction); break;
    case vs_global: pShell->mXFORM.transform_dir(way, direction); break;
    }
    return way;
}

void CPHJoint::set_anchor(eVs vs, const Fvector& position)
{
    vs_anchor = vs;
    anchor = position;
}

void CPHJoint::set_axis_dir(eVs vs, const Fvector& direction, int axis_num)
{
    LimitAxisNum(axis_num);
    if (axis_num < 0)
        return;
    axes[axis_num].vs = vs;
    axes[axis_num].direction = direction;
}

void CPHJoint::SetAxisDir(const float x, const float y, const float z, const int axis_num)
{
    set_axis_dir(vs_global, {x, y, z}, axis_num);
    // What slides goes along the axis it was made with.
    if (!joined() || eType == ball || eType == slider)
        return;
    int aimed = axis_num;
    LimitAxisNum(aimed);
    if (aimed < 0)
        return;
    if (CPHVehicle* const vehicle = pShell->vehicle(); vehicle && vehicle->carries(*this))
    {
        if (aimed == 1)
            vehicle->axle_changed(*this, {x, y, z});
        return;
    }
    const Solver::World& world = ph_world->Bodies();
    std::array<Fvector, Solver::JointDesc::most_axes> directions{};
    for (u32 axis = 0; axis < used_axes(); ++axis)
    {
        const SolverAxis place = solver_axis(axis);
        directions[axis].mul(world.direction(m_joint, place.number), place.aim);
    }
    directions[aimed].set(x, y, z);
    const Fvector at = world.point(m_joint);
    change_joint([&](Solver::World& bodies) {
        bodies.unjoin(m_joint);
        join(at, directions);
    });
}

void CPHJoint::GetAxisDirDynamic(int num, Fvector& axis)
{
    LimitAxisNum(num);
    if (num < 0 || !joined())
        return;
    const SolverAxis place = solver_axis(num);
    // The world has no axis of its own: what it holds is told of by the axis turned over.
    const bool given = num != 1 || (eType != hinge2 && eType != full_control);
    const bool over = eType == slider || (given && m_from_world);
    axis.mul(ph_world->Bodies().direction(m_joint, place.number), over ? -place.aim : place.aim);
}

void CPHJoint::GetAnchorDynamic(Fvector& point)
{
    if (joined())
        point = ph_world->Bodies().point(m_joint);
}

// ---- What the solver is told

template <typename Change>
void CPHJoint::change_axes(int axis_num, Change change)
{
    LimitAxisNum(axis_num);
    if (axis_num >= 0)
        return change(u32(axis_num));
    for (u32 axis = 0; axis < used_axes(); ++axis)
        change(axis);
}

template <typename Change>
void CPHJoint::change_joint(Change change)
{
    Solver::World& world = ph_world->Bodies();
    const std::array held{pFirst_element->body(), pSecond_element->body()};
    std::array<bool, 2> slept;
    for (u32 i = 0; i < held.size(); ++i)
        slept[i] = !world.awake(held[i]);
    change(world);
    for (u32 i = 0; i < held.size(); ++i)
        if (slept[i])
            world.put_to_rest(held[i]);
}

Solver::JointLimits CPHJoint::limits_for_solver(u32 axis) const
{
    const Solver::JointLimits& limits = axes[axis].live_limits;
    return solver_axis(axis).sense > 0.f ? limits : Solver::JointLimits{-limits.high, -limits.low};
}

Solver::JointDrive CPHJoint::drive_for_solver(u32 axis) const
{
    const SPHAxis& own = axes[axis];
    return m_muscle ? own.muscle : Solver::JointDrive{own.velocity * solver_axis(axis).sense, std::max(own.force, 0.f)};
}

Solver::JointSpring CPHJoint::spring_for_solver() const
{
    return {g_wheel_springs->stiffness * m_spring, g_wheel_springs->damping * m_damping};
}

void CPHJoint::set_holding(bool holds) { ph_world->Bodies().set_holding(m_joint, holds); }

Solver::JointLimits CPHJoint::steering_limits(const Fvector& about) const
{
    const Solver::JointLimits limits = limits_for_solver(0);
    const bool along = ph_world->Bodies().direction(m_joint, solver_axis(0).number).dotproduct(about) > 0.f;
    return along ? limits : Solver::JointLimits{-limits.high, -limits.low};
}

void CPHJoint::join(const Fvector& at, const std::array<Fvector, Solver::JointDesc::most_axes>& directions)
{
    static constexpr Solver::JointKind kinds[] = {Solver::JointKind::ball, Solver::JointKind::hinge,
        Solver::JointKind::wheel, Solver::JointKind::ball, Solver::JointKind::slider}; // by enumType
    Solver::JointDesc desc;
    desc.kind = kinds[eType];
    desc.first = pFirst_element->body();
    desc.second = pSecond_element->body();
    desc.at = at;
    desc.spring = spring_for_solver();
    for (Solver::JointAxis& axis : desc.axes)
        axis.limits = Solver::JointLimits::none();
    for (u32 axis = 0; axis < used_axes(); ++axis)
    {
        const SolverAxis place = solver_axis(axis);
        desc.axes[place.number] = {limits_for_solver(axis), drive_for_solver(axis)};
        // The second axis of a slider is the first one, and the middle one of three goes across the others.
        if (place.number == 0)
            desc.along.mul(directions[axis], place.aim);
        else if (place.number == 1 && eType != slider)
            desc.across.mul(directions[axis], place.aim);
    }
    m_joint = ph_world->Bodies().join(desc);
}

// ---- Activation

void CPHJoint::RunSimulation()
{
    // An element has no body in a world that is full.
    if (joined() || pFirst_element->body() == Solver::BodyId::none || pSecond_element->body() == Solver::BodyId::none)
        return;
    m_from_world = pFirst_element->isFixed();
    if (eType == slider)
        for (SPHAxis& axis : axes)
            axis.vs = m_from_world ? vs_second : vs_first;
    std::array<Fvector, Solver::JointDesc::most_axes> directions{};
    for (u32 axis = 0; axis < used_axes(); ++axis)
    {
        SPHAxis& own = axes[axis];
        directions[axis] = to_world(own.vs, own.direction);
        own.live_limits = eType == slider && axis == 0 ? own.limits : angle_limits(own.limits);
    }
    Fvector at;
    switch (vs_anchor)
    {
    case vs_first: pFirst_element->stands_at().transform_tiny(at, anchor); break;
    case vs_second: pSecond_element->stands_at().transform_tiny(at, anchor); break;
    case vs_global: pShell->mXFORM.transform_tiny(at, anchor); break;
    }
    change_joint([&](Solver::World&) { join(at, directions); });
}

void CPHJoint::Activate()
{
    Create();
    RunSimulation();
}

void CPHJoint::Deactivate()
{
    if (joined())
        ph_world->Bodies().unjoin(m_joint);
    m_joint = Solver::JointId::none;
    m_muscle = false;
    bActive = false;
}

void CPHJoint::ReattachFirstElement(CPHElement* new_element)
{
    pFirst_element = new_element;
    if (joined() && new_element->body() != Solver::BodyId::none)
        ph_world->Bodies().rejoin(m_joint, new_element->body());
}

// ---- Limits and motors

void CPHJoint::limits_changed(u32 axis, const Solver::JointLimits& limits)
{
    axes[axis].live_limits = limits;
    if (joined())
        change_joint([&](Solver::World& world) {
            world.set_limits(m_joint, solver_axis(axis).number, limits_for_solver(axis));
        });
}

void CPHJoint::SetLimits(const float low, const float high, const int axis_num)
{
    int axis = axis_num;
    LimitAxisNum(axis);
    if (axis < 0 || !pFirst_element || !pSecond_element)
        return;
    axes[axis].limits = {low, high};
    limits_changed(axis, axes[axis].limits);
}

void CPHJoint::GetLimits(float& lo_limit, float& hi_limit, int axis_num)
{
    lo_limit = hi_limit = 0.f;
    const SPHAxis* axis = axis_of(axis_num);
    if (!axis)
        return;
    const Solver::JointLimits& limits = axis->limits;
    const bool over = pFirst_element->isFixed();
    lo_limit = over ? -limits.high : limits.low;
    hi_limit = over ? -limits.low : limits.high;
}

float CPHJoint::GetAxisAngle(int axis_num)
{
    // A wheel is asked how far it is steered.
    if (eType == hinge2)
        axis_num = 0;
    LimitAxisNum(axis_num);
    if (axis_num < 0)
        return std::numeric_limits<float>::max();
    if (!joined())
        return 0.f;
    const SolverAxis place = solver_axis(axis_num);
    const float angle = ph_world->Bodies().position(m_joint, place.number) * place.sense;
    return eType == hinge && m_from_world ? -angle : angle;
}

float CPHJoint::GetAxisAngleRate(int axis_num)
{
    LimitAxisNum(axis_num);
    if (axis_num < 0 || !joined())
        return 0.f;
    const SolverAxis place = solver_axis(axis_num);
    const float rate = ph_world->Bodies().speed(m_joint, place.number) * place.sense;
    return eType == hinge && m_from_world ? -rate : rate;
}

void CPHJoint::SetForceAndVelocity(const float force, const float velocity, const int axis_num)
{
    if (pShell && pShell->isActive())
        pShell->Enable();
    SetForce(force, axis_num);
    SetVelocity(velocity, axis_num);
}

void CPHJoint::drive_changed(u32 axis)
{
    if (joined())
        change_joint([&](Solver::World& world) {
            world.set_drive(m_joint, solver_axis(axis).number, drive_for_solver(axis));
        });
}

void CPHJoint::SetForce(const float force, const int axis_num)
{
    change_axes(axis_num, [&](u32 axis) {
        axes[axis].force = force;
        if (!m_muscle)
            drive_changed(axis);
    });
}

void CPHJoint::SetVelocity(const float velocity, const int axis_num)
{
    change_axes(axis_num, [&](u32 axis) {
        axes[axis].velocity = velocity;
        if (!m_muscle)
            drive_changed(axis);
    });
}

void CPHJoint::hold(const Fmatrix& second, const Solver::Mass& beyond, const Solver::Mass& rest, const float frequency,
    const float most)
{
    if (!joined() || !can_hold())
        return;
    const Solver::World& world = ph_world->Bodies();
    const std::array goals = world.angles(m_joint, second);
    const Fvector at = world.point(m_joint);
    const Solver::Mass hanging = beyond.about(at), holding = rest.about(at);
    m_muscle = true;
    for (u32 axis = 0; axis < used_axes(); ++axis)
    {
        const u32 number = solver_axis(axis).number;
        // Both sides turn about the axis, each the easier the less of it there is.
        const Fvector about = world.direction(m_joint, number);
        const float one = about.dotproduct(hanging.torque_for(about));
        const float other = about.dotproduct(holding.torque_for(about));
        const float weight = one > 0.f && other > 0.f ? one * other / (one + other) : 0.f;
        axes[axis].muscle = {.most = most, .goal = goals[number], .frequency = frequency, .weight = weight};
        drive_changed(axis);
    }
}

void CPHJoint::let_go()
{
    if (!m_muscle)
        return;
    m_muscle = false;
    for (u32 axis = 0; axis < used_axes(); ++axis)
        drive_changed(axis);
}

void CPHJoint::GetMaxForceAndVelocity(float& force, float& velocity, int axis_num)
{
    const SPHAxis* axis = axis_of(axis_num);
    force = axis ? axis->force : 0.f;
    velocity = axis ? axis->velocity : 0.f;
}

void CPHJoint::SetAxisSDfactors(float spring_factor, float damping_factor, int axis_num)
{
    change_axes(axis_num, [&](u32 axis) {
        axes[axis].spring = spring_factor;
        axes[axis].damping = damping_factor;
    });
}

void CPHJoint::GetAxisSDfactors(float& spring_factor, float& damping_factor, int axis_num)
{
    const SPHAxis* axis = axis_of(axis_num);
    spring_factor = axis ? axis->spring : 0.f;
    damping_factor = axis ? axis->damping : 0.f;
}

void CPHJoint::SetJointSDfactors(float spring_factor, float damping_factor)
{
    m_spring = spring_factor;
    m_damping = damping_factor;
    if (!joined() || eType != hinge2)
        return;
    change_joint([this](Solver::World& world) { world.set_spring(m_joint, spring_for_solver()); });
    if (CPHVehicle* const vehicle = pShell->vehicle())
        vehicle->spring_changed(*this);
}

void CPHJoint::GetJointSDfactors(float& spring_factor, float& damping_factor)
{
    spring_factor = m_spring;
    damping_factor = m_damping;
}

// ---- Breaking

void CPHJoint::SetBreakable(float force)
{
    if (!m_destroy_info)
        m_destroy_info = xr_new<CPHJointDestroyInfo>(force);
}

bool CPHJoint::UpdateBreaking()
{
    bool broken = m_destroy_info->Breaked();
    for (const CPHElement* element : {pFirst_element, pSecond_element})
        if (element->body() != Solver::BodyId::none)
            broken = m_destroy_info->Update(ph_world->Bodies().load(element->body()));
    return broken;
}

void CPHJoint::ClearDestroyInfo() { xr_delete(m_destroy_info); }
