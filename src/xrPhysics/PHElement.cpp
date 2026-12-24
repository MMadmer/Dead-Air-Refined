#include "StdAfx.h"
#include "PHElement.h"

#include "IPhysicsShellHolder.h"
#include "MathUtils.h"
#include "PHShell.h"
#include "PHWorld.h"
#include "Solver/SolverWorld.h"
#include "matrix_utils.h"
#include "phvalide.h"

#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "xrCore/Threading/ScopeLock.hpp"
#include "xrEngine/Environment.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/device.h"

#ifdef DEBUG
#include "debug_output.h"
#endif

namespace
{
Solver::World& solver() { return ph_world->Bodies(); }

bool put_in_range(Fvector& v, float range)
{
    const float sq_mag = v.square_magnitude();
    if (sq_mag <= range * range)
        return false;
    v.mul(range / _sqrt(sq_mag));
    return true;
}
} // namespace

CPHElement::CPHElement()
    : m_material(GMLib.GetMaterialIdx("objects\\small_box"))
{
    m_contacts.level_listener = ph_world->default_contact_shotmark();
    m_contacts.element = this;
    m_SelfID = BI_NONE;
    mXFORM.identity();
}

CPHElement::~CPHElement()
{
    VERIFY(!isActive());
    ClearDestroyInfo();
}

// ---- Geometry

void CPHElement::add_part(const Solver::Part& part)
{
    m_shapes.push_back(xr_make_unique<CPHElementShape>(part, *this));
    m_shapes.back()->set_material(m_material);
}

void CPHElement::add_Sphere(const Fsphere& V)
{
    SBoneShape shape;
    shape.type = SBoneShape::stSphere;
    shape.sphere = V;
    add_Shape(shape);
}

void CPHElement::add_Box(const Fobb& V)
{
    SBoneShape shape;
    shape.type = SBoneShape::stBox;
    shape.box = V;
    add_Shape(shape);
}

void CPHElement::add_Cylinder(const Fcylinder& V)
{
    SBoneShape shape;
    shape.type = SBoneShape::stCylinder;
    shape.cylinder = V;
    add_Shape(shape);
}

void CPHElement::add_Shape(const SBoneShape& shape, const Fmatrix& offset)
{
    if (const std::optional<Solver::Part> part = shape_part(shape, offset))
        add_part(*part);
}

CPHElementShape* CPHElement::Shape(u16 num)
{
    R_ASSERT2(num < m_shapes.size(), "out of range");
    return m_shapes[num].get();
}

CPHElementShape* CPHElement::ShapeByBoneID(u16 bone_id)
{
    const auto found =
        std::ranges::find_if(m_shapes, [bone_id](const auto& shape) { return shape->bone() == bone_id; });
    return found != m_shapes.end() ? found->get() : nullptr;
}

u16 CPHElement::ShapeNumber(const CPHElementShape* shape) const
{
    const auto found = std::ranges::find_if(m_shapes, [shape](const auto& own) { return own.get() == shape; });
    return found != m_shapes.end() ? u16(found - m_shapes.begin()) : u16(-1);
}

void CPHElement::take_geometry(CPhysicsElement& from, xr_vector<IPhysicsGeometry*>& taken)
{
    CPHElement& source = static_cast<CPHElement&>(from);
    const Fmatrix frame = Fmatrix().mul_43(Fmatrix().invert(stands_at()), source.stands_at());
    for (auto& shape : source.m_shapes)
    {
        shape->move(frame);
        shape->set_bone(m_SelfID);
        shape->set_element(*this);
        taken.push_back(shape.get());
        m_shapes.push_back(std::move(shape));
    }
    source.m_shapes.clear();
    source.form_changed();
    form_changed();
}

void CPHElement::drop_geometry(xr_vector<IPhysicsGeometry*>& taken)
{
    std::erase_if(m_shapes,
        [&taken](const auto& shape) { return std::ranges::find(taken, shape.get()) != taken.end(); });
    taken.clear();
    form_changed();
}

void CPHElement::SetMaterial(u16 m)
{
    m_material = m;
    for (auto& shape : m_shapes)
        shape->set_material(m);
    form_changed();
}

float CPHElement::getVolume()
{
    float volume = 0.f;
    for (const auto& shape : m_shapes)
        volume += shape->volume();
    return volume;
}

void CPHElement::get_Extensions(const Fvector& axis, float center_prg, float& lo_ext, float& hi_ext) const
{
    join_extensions(m_shapes, axis, center_prg, lo_ext, hi_ext);
}

xr_vector<Solver::Part> CPHElement::parts() const
{
    xr_vector<Solver::Part> parts;
    parts.reserve(m_shapes.size());
    for (const auto& shape : m_shapes)
        parts.push_back(shape->part());
    return parts;
}

xr_vector<Solver::Part> CPHElement::body_parts() const
{
    xr_vector<Solver::Part> forms = parts();
    for (const Carried& carried : m_carried)
        forms.push_back(carried.guard);
    return forms;
}

// ---- What the solver is told when something of the element changes

template <typename Change>
void CPHElement::change_body(Change change)
{
    if (!simulated())
        return;
    Solver::World& world = solver();
    const bool slept = !world.awake(m_body);
    change(world);
    if (slept)
        world.put_to_rest(m_body);
}

void CPHElement::form_changed()
{
    m_whole_mass = m_mass;
    for (const Carried& carried : m_carried)
        m_whole_mass.add(carried.element->m_mass.seen_from(carried.place));
    change_body([this](Solver::World& world) { world.reshape(m_body, body_parts(), m_whole_mass); });
    if (m_carrier)
        m_carrier->form_changed();
}

void CPHElement::rules_changed()
{
    if (simulated())
        solver().set_rules(m_body, body_rules());
}

void CPHElement::motion_changed()
{
    change_body([this](Solver::World& world) { world.set_motion(m_body, motion()); });
}

void CPHElement::classes_changed()
{
    if (simulated())
        solver().set_classes(m_body, m_shell->collide_classes().bits, m_shell->collide_classes().group);
}

Solver::Motion CPHElement::motion() const
{
    if (m_carrier)
        return Solver::Motion::led;
    if (m_flags.test(flFixed))
        return Solver::Motion::still;
    return m_flags.test(flAnimated | flLed) ? Solver::Motion::led : Solver::Motion::free;
}

SPHContactRules CPHElement::body_rules() const
{
    SPHContactRules rules = m_contacts.rules;
    rules.whole = m_shell;
    rules.ghost |= !!m_carrier;
    // What breaks looks at the points its body is held at.
    rules.heard = !m_contacts.listeners.empty() || m_contacts.level_listener || m_fractures_holder;
    return rules;
}

void CPHElement::set_ContactCallback(ContactCallbackFun* callback)
{
    m_contacts.level_listener = callback;
    rules_changed();
}

void CPHElement::add_ContactEvent(ContactEventFun* listener)
{
    if (std::ranges::find(m_contacts.listeners, listener) != m_contacts.listeners.end())
        return;
    m_contacts.listeners.push_back(listener);
    rules_changed();
}

void CPHElement::remove_ContactEvent(ContactEventFun* listener)
{
    std::erase(m_contacts.listeners, listener);
    rules_changed();
}

void CPHElement::set_contact_rules(const SPHContactRules& rules)
{
    m_contacts.rules = rules;
    rules_changed();
}

void CPHElement::forget_contact_rules()
{
    m_contacts.rules = {};
    m_contacts.listeners.clear();
    rules_changed();
}

void CPHElement::set_PhysicsRefObject(IPhysicsShellHolder* ref_object)
{
    m_contacts.holder = ref_object;
    m_contacts.rules.owner = ref_object;
    rules_changed();
}

void CPHElement::SetShell(CPHShell* p)
{
    if (m_shell == p)
        return;
    m_shell = p;
    rules_changed();
    classes_changed();
}

CPhysicsShell* CPHElement::PhysicsShell() { return m_shell; }

// ---- Mass

void CPHElement::SetMass(const Solver::Mass& mass)
{
    m_mass = mass;
    form_changed();
}

void CPHElement::setMass(float M) { SetMass(Solver::Mass::of(parts(), M)); }
void CPHElement::setDensity(float M) { setMass(M * getVolume()); }
void CPHElement::setMassMC(float M, const Fvector& mass_center)
{
    SetMass(Solver::Mass::of(parts(), M).about(mass_center));
}
void CPHElement::setDensityMC(float M, const Fvector& mass_center) { setMassMC(M * getVolume(), mass_center); }

void CPHElement::set_local_mass_center(const Fvector& mc)
{
    m_mass.center = mc;
    form_changed();
}

void CPHElement::set_BoxMass(const Fobb& box, float mass) { SetMass(Solver::Mass::of(Solver::Part{box}, mass)); }

void CPHElement::add_Mass(
    const SBoneShape& shape, const Fmatrix& offset, const Fvector& mass_center, float mass, CPHFracture* fracture)
{
    Fvector center;
    offset.transform_tiny(center, mass_center);
    const std::optional<Solver::Part> part = shape_part(shape, offset);
    const Solver::Mass added = part ? Solver::Mass::of(*part, mass).about(center) : Solver::Mass{mass, center};
    if (m_fractures_holder)
        m_fractures_holder->DistributeAdditionalMass(added);
    if (fracture)
        fracture->MassAddToSecond(added);
    m_mass.add(added);
    form_changed();
}

void CPHElement::ResetMass(float density)
{
    m_flags.set(flActivating, TRUE);
    setDensity(density);
}

Fvector CPHElement::mass_Center() const
{
    if (simulated())
        return solver().middle(m_body);
    Fvector center;
    m_kept.place.transform_tiny(center, m_whole_mass.center);
    return center;
}

// ---- Rest

bool CPHElement::awake() const { return simulated() && solver().awake(m_body); }

void CPHElement::Enable()
{
    if (!isActive())
        return;
    if (m_carrier)
        return m_carrier->Enable();
    m_shell->EnableObject();
    if (simulated() && !awake())
        solver().wake(m_body);
}

void CPHElement::Disable()
{
    if (!isActive() || !awake())
        return;
    FillInterpolation();
    solver().put_to_rest(m_body);
}

void CPHElement::set_DisableParams(const SAllDDOParams& params)
{
    m_rest = params;
    if (simulated())
        solver().set_rest(m_body, m_rest);
}

// ---- Updates

void CPHElement::Update()
{
    if (!isActive())
        return;
    m_flags.set(flActivating, FALSE);
    if (!awake() && !m_flags.test(flUpdate))
        return;
    InterpolateGlobalTransform(&mXFORM);
    VERIFY2(_valid(mXFORM), "invalid position in update");
}

void CPHElement::PhTune(float /*step*/) { m_flags.set(flAwakeOnStep, awake()); }

void CPHElement::PhDataUpdate(float /*step*/)
{
    if (!isActive() || isFixed())
        return;
    ApplyWind();
#ifdef DEBUG
    if (debug_output().ph_dbg_draw_mask().test(phDbgDrawMassCenters))
        debug_output().DBG_DrawPoint(mass_Center(), 0.03f, color_xrgb(255, 0, 0));
#endif
    if (EnabledStateOnStep())
        UpdateInterpolation();
}

// Wind drag on a free body. Only the light ones can notice: a can, a box, a sheet of paper -
// for a barrel the force is as real and the acceleration is nothing, so bodies past a mass
// ceiling skip the work. Sleeping bodies are polled too: a gust that beats the ground's grip
// wakes them.
void CPHElement::ApplyWind()
{
    if (!g_pGamePersistent || !g_pGameLevel || !simulated() || motion() != Solver::Motion::free)
        return;
    const float mass = m_mass.amount;
    if (mass <= 0.f || mass > 15.f)
        return;

    const env::WindFrame& air = env::frame().wind;
    const Fvector pos = mass_Center();
    const float now = Device.fTimeGlobal;
    // The front of a blast passes in a tenth of a second: near a local source the air is asked at every step.
    if (m_wind_stamp < 0.f || now - m_wind_stamp > 0.25f || air.sources.Reaches(pos))
    {
        m_wind_stamp = now;
        m_wind_ms = env::frame().AirAt(pos, 0.5f);
    }
    if (m_wind_ms.square_magnitude() < 0.25f)
        return;

    // Drag: F = 1/2 rho Cd A |v_rel| v_rel, the frontal area from the volume of a compact body.
    const Fvector v = solver().velocity(m_body);
    const Fvector rel{m_wind_ms.x - v.x, 0.f, m_wind_ms.z - v.z};
    const float rel_mag = rel.magnitude();
    if (rel_mag < 0.05f)
        return;
    const float area = 0.8f * powf(std::max(getVolume(), 1e-4f), 2.f / 3.f);
    // The acceleration is capped: nothing of ours gets launched.
    const float f_mag = std::min(0.5f * 1.2f * area * rel_mag * rel_mag, mass * 12.f);
    // Friction holds a resting body until the wind out-pulls it.
    if (!awake() && f_mag < mass * 9.81f * 0.4f)
        return;
    solver().add_force(m_body, Fvector().mul(rel, f_mag / rel_mag));
}

CPHElement::Pose CPHElement::pose() const
{
    Pose pose{mass_Center()};
    pose.turn.set(stands_at());
    return pose;
}

void CPHElement::FillInterpolation()
{
    m_poses.fill(pose());
    m_flags.set(flUpdate, TRUE);
}

void CPHElement::UpdateInterpolation()
{
    m_poses[0] = m_poses[1];
    m_poses[1] = pose();
    m_flags.set(flUpdate, TRUE);
}

void CPHElement::from_mass_center(Fmatrix& form) const
{
    Fvector center;
    form.transform_dir(center, m_whole_mass.center);
    form.c.sub(center);
}

void CPHElement::InterpolateGlobalTransform(Fmatrix* m)
{
    // A body in motion is drawn between its two last steps in every frame, the ones without a step included.
    if (!m_flags.test(flUpdate) && !awake())
    {
        *m = stands_at();
        VERIFY(_valid(*m));
        return;
    }
    Fquaternion turn;
    turn.slerp(m_poses[0].turn, m_poses[1].turn, ph_world->FramePart());
    m->rotation(turn);
    InterpolateGlobalPosition(&m->c);
    from_mass_center(*m);
    m_flags.set(flUpdate | flStands, FALSE);
    VERIFY(_valid(*m));
}

void CPHElement::follow_body()
{
    // Whatever moves a body leaves flUpdate behind.
    const bool sleeps = !m_flags.test(flUpdate) && !awake();
    if (sleeps && m_flags.test(flStands))
        return;
    InterpolateGlobalTransform(&mXFORM);
    m_flags.set(flStands, sleeps);
}

void CPHElement::InterpolateGlobalPosition(Fvector* v)
{
    v->lerp(m_poses[0].middle, m_poses[1].middle, ph_world->FramePart());
    VERIFY(_valid(*v));
}

void CPHElement::BoneGlPos(Fmatrix& m, const Fmatrix& BoneTransform) const
{
    VERIFY(m_shell);
    m.mul_43(m_shell->mXFORM, BoneTransform);
}

void CPHElement::GetAnimBonePos(Fmatrix& bp)
{
    IKinematics* pK = m_shell->PKinematics();
    VERIFY(pK);
    const CBoneInstance& BI = pK->LL_GetBoneInstance(m_SelfID);
    if (BI.body_moves_it())
        pK->Bone_GetAnimPos(bp, m_SelfID, u8(-1), true);
    else
        bp.set(BI.mTransform);
}

bool CPHElement::AnimToVel(float dt, float l_limit, float a_limit)
{
    VERIFY(m_shell && m_shell->PKinematics() && PhysicsRefObject());
    Fmatrix bone;
    GetAnimBonePos(bone);
    const Fmatrix goal = Fmatrix().mul_43(PhysicsRefObject()->ObjectXFORM(), bone);
    const Fmatrix diff = Fmatrix().mul_43(Fmatrix().invert(stands_at()), goal);
    dt = std::max(dt, EPS_S);

    Fvector goal_center;
    goal.transform_tiny(goal_center, m_whole_mass.center);
    Fvector velocity, turning;
    linear_diff(velocity, goal_center, mass_Center(), dt);
    angular_diff(turning, diff, dt);
    const bool too_fast = put_in_range(velocity, l_limit);
    const bool turns_too_fast = put_in_range(turning, a_limit);
    VERIFY(_valid(velocity) && _valid(turning));
    set_velocities(velocity, turning);
    return !too_fast && !turns_too_fast;
}

void CPHElement::ToBonePos(const Fmatrix& BoneTransform)
{
    VERIFY2(!ph_world->Processing(), PhysicsRefObject()->ObjectNameSect());
    VERIFY(_valid(BoneTransform));
    BoneGlPos(mXFORM, BoneTransform);
    SetTransform(mXFORM);
    FillInterpolation();
}

void CPHElement::ActivatingPos(const Fmatrix& BoneTransform)
{
    ToBonePos(BoneTransform);
    m_flags.set(flActivating, FALSE);
    if (!m_parent_element)
        m_shell->SetObjVsShellTransform(BoneTransform);
    VERIFY_RMATRIX(BoneTransform);
    VERIFY(valid_pos(BoneTransform.c, phBoundaries));
}

void CPHElement::CalculateBoneTransform(Fmatrix& bone_transform) const
{
    bone_transform.mul_43(Fmatrix().invert(m_shell->mXFORM), mXFORM);
}

void CPHElement::pose_bone(Fmatrix& place)
{
    VERIFY(isActive());
    VERIFY(_valid(m_shell->mXFORM));
    VERIFY_RMATRIX(place);
    VERIFY_BOUNDARIES2(place.c, phBoundaries, PhysicsRefObject(), "pose_bone incoming bone position");

    if (m_flags.test(flActivating))
    {
        // Skeletons are posed side by side, and the world their bodies are placed in is one.
        static Lock placing;
        ScopeLock lock(&placing);
        ActivatingPos(place);
    }

    // A solver that has failed leaves a place that is no place, and the renderer stops the game on one. The bone keeps
    // its pose then.
    Fmatrix candidate = place;
    CalculateBoneTransform(candidate);
    if (!_valid(candidate))
    {
        if (!_valid(place))
            place = Fidentity;

        ++m_invalid_pose_contained;
        // At once, then not more often than every 300 steps: a body that is broken for good would flood the log.
        const u64 now = ph_world->StepsNum();
        if (m_invalid_pose_contained == 1 || now - m_invalid_pose_report_step > 300)
        {
            m_invalid_pose_report_step = now;
            IPhysicsShellHolder* owner = PhysicsRefObject();
            IKinematics* kinematics = m_shell->PKinematics();
            // LL_BoneName_dbg returns null on a miss - it cannot feed %s directly
            LPCSTR bone = kinematics ? kinematics->LL_BoneName_dbg(m_SelfID) : nullptr;
            Msg("! Physics solver produced an invalid bone transform, previous pose kept: object "
                "'%s', visual '%s', bone '%s', contained %u",
                owner ? owner->ObjectName() : "unknown", owner ? owner->ObjectNameVisual() : "unknown",
                bone ? bone : "unknown", m_invalid_pose_contained);
        }
        return;
    }
    place = candidate;
    VERIFY_RMATRIX(place);
    VERIFY(valid_pos(place.c, phBoundaries));
}

// ---- Dynamics

void CPHElement::SetAirResistance(float linear, float angular)
{
    m_air.linear = linear;
    m_air.angular = angular;
    if (simulated())
        solver().set_air(m_body, m_air);
}

void CPHElement::GetAirResistance(float& linear, float& angular)
{
    linear = m_air.linear;
    angular = m_air.angular;
}

void CPHElement::set_DynamicLimits(float l_limit, float w_limit)
{
    m_air.linear_limit = l_limit;
    m_air.angular_limit = w_limit;
    if (simulated())
        solver().set_air(m_body, m_air);
}

void CPHElement::set_DynamicScales(float l_scale, float w_scale)
{
    m_air.linear_scale = l_scale;
    m_air.angular_scale = w_scale;
    if (simulated())
        solver().set_air(m_body, m_air);
}

void CPHElement::Fix()
{
    if (isFixed())
        return;
    m_flags.set(flFixed, TRUE);
    motion_changed();
}

void CPHElement::ReleaseFixed()
{
    if (!isFixed())
        return;
    m_flags.set(flFixed, FALSE);
    motion_changed();
    set_ApplyByGravity(true);
}

void CPHElement::SetAnimated(bool v)
{
    m_flags.set(flAnimated, v);
    motion_changed();
}

void CPHElement::SetLed(bool v)
{
    m_flags.set(flLed, v);
    motion_changed();
}

void CPHElement::Lead(const Fmatrix& place)
{
    VERIFY(m_flags.test(flLed) && _valid(place));
    if (simulated() && !isFixed())
        solver().lead(m_body, place);
}

void CPHElement::carry(CPHElement& wheel, const Fmatrix& place, const Solver::Part& guard)
{
    VERIFY(simulated() && wheel.simulated() && !m_carrier && !wheel.m_carrier);
    m_carried.push_back({&wheel, place, guard});
    wheel.m_carrier = this;
    wheel.carrier_changed();
}

void CPHElement::let_go(CPHElement& wheel)
{
    VERIFY(wheel.m_carrier == this);
    std::erase_if(m_carried, [&wheel](const Carried& carried) { return carried.element == &wheel; });
    wheel.m_carrier = nullptr;
    form_changed();
    FillInterpolation();
    wheel.carrier_changed();
}

void CPHElement::carrier_changed()
{
    motion_changed();
    rules_changed();
    if (!m_carrier)
        return;
    m_carrier->form_changed();
    // The center of mass is another one, and the poses are of it.
    m_carrier->FillInterpolation();
}

void CPHElement::set_ApplyByGravity(bool flag)
{
    if (!isActive() || isFixed())
        return;
    m_flags.set(flWeightless, !flag);
    if (simulated())
        solver().set_falls(m_body, flag);
}

void CPHElement::set_load(Fvector force, Fvector torque)
{
    VERIFY(_valid(force) && _valid(torque));
    put_in_range(force, m_air.linear_limit / fixed_step * m_whole_mass.amount);
    const Fmatrix place = stands_at();
    const Fvector own_torque{torque.dotproduct(place.i), torque.dotproduct(place.j), torque.dotproduct(place.k)};
    const float turn = m_whole_mass.turned_by(own_torque).magnitude();
    const float most_turn = m_air.angular_limit / fixed_step;
    if (turn > most_turn)
        torque.mul(most_turn / turn);

    if (simulated())
        solver().set_force(m_body, force, torque);
    else
    {
        m_kept.force = force;
        m_kept.torque = torque;
    }
}

void CPHElement::getForce(Fvector& force) const
{
    if (isActive())
        force = simulated() ? solver().force(m_body) : m_kept.force;
}

void CPHElement::getTorque(Fvector& torque) const
{
    if (isActive())
        torque = simulated() ? solver().torque(m_body) : m_kept.torque;
}

void CPHElement::setForce(const Fvector& force)
{
    if (!isActive() || isFixed())
        return;
    m_shell->EnableObject();
    if (m_carrier)
        return add_load({}, force);
    Fvector torque{};
    getTorque(torque);
    set_load(force, torque);
}

void CPHElement::setTorque(const Fvector& torque)
{
    if (!isActive() || isFixed())
        return;
    m_shell->EnableObject();
    if (m_carrier)
        return add_load({}, {}, torque);
    Fvector force{};
    getForce(force);
    set_load(force, torque);
}

void CPHElement::applyForce(float x, float y, float z)
{
    VERIFY(_valid(x) && _valid(y) && _valid(z));
    if (!isActive() || isFixed())
        return;
    m_shell->EnableObject();
    add_load({}, {x, y, z});
}

void CPHElement::applyImpulse(const Fvector& dir, float val) { applyForce(dir, val / fixed_step); }

void CPHElement::applyGravityAccel(const Fvector& accel) { applyForce(accel, m_mass.amount); }

void CPHElement::add_load(const Fvector& arm, const Fvector& added, const Fvector& turning)
{
    if (m_carrier)
    {
        const Fvector whole_arm = Fvector().add(arm, mass_Center()).sub(m_carrier->mass_Center());
        return m_carrier->add_load(whole_arm, added, turning);
    }
    Fvector force{}, torque{};
    getForce(force);
    getTorque(torque);
    set_load(force.add(added), torque.add(turning).add(Fvector().crossproduct(arm, added)));
}

void CPHElement::apply_impulse(const Fvector& arm, const Fvector& dir, float val)
{
    add_load(arm, Fvector().mul(dir, val / fixed_step));
}

void CPHElement::applyImpulseVsMC(const Fvector& pos, const Fvector& dir, float val)
{
    if (!isActive() || isFixed())
        return;
    Fvector arm;
    stands_at().transform_dir(arm, pos);
    apply_impulse(arm, dir, val);
}

void CPHElement::applyImpulseVsGF(const Fvector& pos, const Fvector& dir, float val)
{
    VERIFY(_valid(pos) && _valid(dir) && _valid(val));
    if (!isActive() || isFixed())
        return;
    apply_impulse(Fvector().sub(pos, mass_Center()), dir, val);
}

void CPHElement::applyImpulseTrace(const Fvector& pos, const Fvector& dir, float val, u16 id)
{
    VERIFY(_valid(pos) && _valid(dir) && _valid(val));
    if (!isActive() || isFixed())
        return;
    // From the center of mass; what hits no bone the body knows hits the center itself.
    Fvector body_pos{};
    if (id == m_SelfID)
        body_pos.sub(pos, m_whole_mass.center);
    else if (IKinematics* K = id != BI_NONE ? m_shell->PKinematics() : nullptr)
    {
        const Fmatrix bone_in_own =
            Fmatrix().mul_43(Fmatrix().invert(K->LL_GetTransform(m_SelfID)), K->LL_GetTransform(id));
        bone_in_own.transform_tiny(body_pos, pos);
        body_pos.sub(m_whole_mass.center);
    }

#ifdef DEBUG
    if (debug_output().ph_dbg_draw_mask().test(phHitApplicationPoints))
    {
        const Fvector center = mass_Center();
        Fvector point;
        stands_at().transform_dir(point, body_pos);
        point.add(center);
        debug_output().DBG_OpenCashedDraw();
        debug_output().DBG_DrawPoint(point, 0.01f, color_xrgb(255, 255, 255));
        debug_output().DBG_DrawLine(center, point, color_xrgb(255, 255, 255));
        debug_output().DBG_DrawLine(point, Fvector().mad(point, dir, 0.4f), color_xrgb(255, 0, 255));
        debug_output().DBG_ClosedCashedDraw(10000);
    }
#endif

    applyImpulseVsMC(body_pos, dir, val);
    if (m_fractures_holder)
        m_fractures_holder->AddImpact(Fvector().mul(dir, val / fixed_step), body_pos, m_shell->BoneIdToRootGeom(id));
}

void CPHElement::applyImpact(const SPHImpact& I)
{
    const float val = I.force.magnitude();
    if (fis_zero(val) || !ShapeByBoneID(I.geom))
        return;
    applyImpulseTrace(Fvector().add(I.point, m_whole_mass.center), Fvector().mul(I.force, 1.f / val), val, I.geom);
}

// ---- Velocities

void CPHElement::set_velocities(const Fvector& velocity, const Fvector& turning)
{
    if (m_carrier)
        return;
    if (simulated() && !m_flags.test(flAnimated))
        solver().set_velocity(m_body, velocity, turning);
    else
    {
        m_kept.velocity = velocity;
        m_kept.turning = turning;
    }
}

void CPHElement::get_LinearVel(Fvector& velocity) const
{
    if (!isActive())
        velocity = {};
    else if (m_flags.test(flAnimated))
        velocity = m_kept.velocity;
    else
        velocity = awake() ? solver().velocity(m_body) : Fvector{};
}

void CPHElement::get_AngularVel(Fvector& velocity) const
{
    if (!isActive())
        velocity = {};
    else if (m_flags.test(flAnimated))
        velocity = m_kept.turning;
    else
        velocity = awake() ? solver().turning(m_body) : Fvector{};
}

void CPHElement::set_LinearVel(const Fvector& velocity)
{
    VERIFY2(_valid(velocity), "not valid arqument velocity");
    if (!isActive() || isFixed())
        return;
    // A body at rest that is told to stand sleeps on.
    if (!awake() && fis_zero(velocity.square_magnitude()))
        return;
    Fvector limited = velocity, turning;
    put_in_range(limited, m_air.linear_limit);
    get_AngularVel(turning);
    set_velocities(limited, turning);
}

void CPHElement::set_AngularVel(const Fvector& velocity)
{
    VERIFY(_valid(velocity));
    if (!isActive() || isFixed())
        return;
    if (!awake() && fis_zero(velocity.square_magnitude()))
        return;
    Fvector linear, limited = velocity;
    put_in_range(limited, m_air.angular_limit);
    get_LinearVel(linear);
    set_velocities(linear, limited);
}

void CPHElement::GetPointVel(Fvector& res_vel, const Fvector& point) const
{
    Fvector turning;
    get_LinearVel(res_vel);
    get_AngularVel(turning);
    res_vel.add(Fvector().crossproduct(turning, Fvector().sub(point, mass_Center())));
}

void CPHElement::CutVelocity(float l_limit, float a_limit)
{
    VERIFY(_valid(l_limit) && _valid(a_limit));
    if (!isActive() || isFixed() || !awake())
        return;
    Fvector velocity, turning;
    get_LinearVel(velocity);
    get_AngularVel(turning);
    const bool too_fast = put_in_range(velocity, l_limit);
    if (put_in_range(turning, a_limit) || too_fast)
        set_velocities(velocity, turning);
}

// ---- Position

Fmatrix CPHElement::stands_at() const { return simulated() ? solver().place(m_body) : m_kept.place; }

void CPHElement::place_body(const Fmatrix& place)
{
    m_kept.place = place;
    change_body([this, &place](Solver::World& world) { world.set_place(m_body, place); });
    m_flags.set(flUpdate, TRUE);
}

void CPHElement::SetTransform(const Fmatrix& m0)
{
    VERIFY2(_valid(m0), make_string("invalid_form_in_set_transform") + (PhysicsRefObject()->dump(full_capped)));
    VERIFY2(valid_pos(m0.c), dbg_valide_pos_string(m0.c, PhysicsRefObject(), "invalid_form_in_set_transform"));
    place_body(m0);
}

void CPHElement::TransformPosition(const Fmatrix& form)
{
    VERIFY(_valid(form));
    if (!isActive())
        return;
    place_body(Fmatrix().mul_43(form, stands_at()));
    FillInterpolation();
}

void CPHElement::getQuaternion(Fquaternion& quaternion) const
{
    if (isActive())
        quaternion.set(stands_at());
}

void CPHElement::setQuaternion(const Fquaternion& quaternion)
{
    VERIFY(_valid(quaternion));
    if (!isActive())
        return;
    Fmatrix place;
    cv2bone_Xfrom(quaternion, mass_Center(), place);
    place_body(place);
}

void CPHElement::GetGlobalPositionDynamic(Fvector* v)
{
    if (isActive())
        *v = mass_Center();
}

void CPHElement::SetGlobalPositionDynamic(const Fvector& position)
{
    VERIFY(_valid(position));
    if (!isActive())
        return;
    Fmatrix place = stands_at();
    place.c = position;
    from_mass_center(place);
    place_body(place);
}

void CPHElement::cv2bone_Xfrom(const Fquaternion& q, const Fvector& pos, Fmatrix& xform)
{
    VERIFY2(_valid(q) && _valid(pos), "cv2bone_Xfrom receive wrong data");
    xform.rotation(q);
    xform.c.set(pos);
    from_mass_center(xform);
    VERIFY2(_valid(xform), "cv2bone_Xfrom returns wrong data");
}

void CPHElement::cv2obj_Xfrom(const Fquaternion& q, const Fvector& pos, Fmatrix& xform)
{
    cv2bone_Xfrom(q, pos, xform);
    xform.mulB_43(m_shell->m_object_in_root);
    VERIFY2(_valid(xform), "cv2obj_Xfrom returns wrong data");
}

// ---- Breaking

u16 CPHElement::setGeomFracturable(CPHFracture& fracture)
{
    if (!m_fractures_holder)
    {
        m_fractures_holder = xr_new<CPHFracturesHolder>();
        rules_changed();
    }
    return m_fractures_holder->AddFracture(fracture);
}

CPHFracture& CPHElement::Fracture(u16 num)
{
    R_ASSERT2(m_fractures_holder, "no fractures!");
    return m_fractures_holder->Fracture(num);
}

void CPHElement::ClearDestroyInfo()
{
    xr_delete(m_fractures_holder);
    rules_changed();
}

void CPHElement::PassEndGeoms(u16 from, u16 to, CPHElement* dest)
{
    const auto first = m_shapes.begin() + from, last = m_shapes.begin() + to;
    for (auto shape = first; shape != last; ++shape)
    {
        (*shape)->set_element(*dest);
        dest->m_shapes.push_back(std::move(*shape));
    }
    m_shapes.erase(first, last);
    // What is left weighs as much as all of it.
    form_changed();
}

void CPHElement::SplitProcess(ELEMENT_PAIR_VECTOR& new_elements)
{
    m_fractures_holder->SplitProcess(this, new_elements);
    if (!m_fractures_holder->m_fractures.size())
        ClearDestroyInfo();
}

void CPHElement::InitFromParts(const Fmatrix& shift_pivot, float density, const Fmatrix& place)
{
    VERIFY(_valid(shift_pivot) && _valid(density));
    float mass = 0.f;
    Fvector center{};
    IKinematics* K = m_shell->PKinematics();
    for (auto& shape : m_shapes)
    {
        shape->move(shift_pivot);
        if (!K)
            continue;
        const IBoneData& bone = K->GetBoneData(shape->bone());
        mass += bone.get_mass();
        center.mad(bone.get_center_of_mass(), bone.get_mass());
    }
    if (K)
        setMassMC(mass, center.div(mass));
    else
        setDensity(density);
    SetTransform(place);
    RunSimulation();
}

// ---- Activation

void CPHElement::RunSimulation()
{
    if (simulated())
    {
        solver().wake(m_body);
        return;
    }
    VERIFY2(m_shapes.empty() || m_mass.amount > 0.f, "Element has bad mass");
    const xr_vector<Solver::Part> forms = body_parts();
    Solver::BodyDesc desc;
    desc.parts = forms;
    desc.mass = m_whole_mass;
    desc.place = m_kept.place;
    desc.motion = motion();
    desc.classes = m_shell->collide_classes().bits;
    desc.group = m_shell->collide_classes().group;
    desc.rules = body_rules();
    desc.air = m_air;
    desc.rest = m_rest;
    desc.falls = !m_flags.test(flWeightless);
    desc.owner = &m_contacts;
    m_body = solver().add(desc);
    if (!simulated() || motion() != Solver::Motion::free)
        return;
    solver().set_velocity(m_body, m_kept.velocity, m_kept.turning);
    solver().set_force(m_body, m_kept.force, m_kept.torque);
    m_kept = {};
}

void CPHElement::RunSimulation(const Fmatrix& start_from)
{
    SetTransform(Fmatrix().mul_43(start_from, mXFORM));
    RunSimulation();
}

void CPHElement::start()
{
    // What has no form holds nothing and is a place alone.
    if (m_shapes.empty())
        Fix();
    m_kept = {};
    m_flags.set(flWeightless, FALSE);
}

void CPHElement::build(bool disable)
{
    if (isActive())
        return;
    start();
    m_flags.set(flActive | flActivating, TRUE);
    SetTransform(mXFORM);
    FillInterpolation();
}

void CPHElement::Activate(const Fmatrix& transform, const Fvector& lin_vel, const Fvector& ang_vel, bool disable)
{
    VERIFY(!isActive());
    mXFORM.set(transform);
    start();
    m_kept.velocity = lin_vel;
    m_kept.turning = ang_vel;
    SetTransform(transform);
    RunSimulation();
    FillInterpolation();
    if (disable && simulated())
        solver().put_to_rest(m_body);
    m_flags.set(flActive | flActivating, TRUE);
    if (m_shell->PKinematics())
        SetBoneCallback();
}

void CPHElement::Activate(const Fmatrix& m0, float /*dt01*/, const Fmatrix& m2, bool disable)
{
    Activate(m0, Fvector().sub(m2.c, m0.c), Fvector{}, disable);
}

void CPHElement::Activate(bool disable, bool /*not_set_bone_callbacks*/)
{
    Activate(Fmatrix(mXFORM), Fvector{}, Fvector{}, disable);
}

void CPHElement::Activate(const Fmatrix& start_from, bool disable)
{
    VERIFY(_valid(start_from));
    Activate(Fmatrix().mul_43(start_from, mXFORM), Fvector{}, Fvector{}, disable);
}

void CPHElement::PresetActive()
{
    if (isActive())
        return;
    const CBoneInstance& B = m_shell->PKinematics()->LL_GetBoneInstance(m_SelfID);
    mXFORM.set(B.mTransform);
    // A part that broke off stands where it did.
    if (!simulated())
        SetTransform(Fmatrix().mul_43(m_shell->mXFORM, mXFORM));
    if (!m_parent_element)
        m_shell->m_object_in_root.invert(mXFORM);
    FillInterpolation();
    m_flags.set(flActive, TRUE);
    RunSimulation();
}

void CPHElement::Deactivate()
{
    VERIFY(isActive());
    if (simulated())
    {
        m_kept.place = stands_at();
        solver().remove(m_body);
        m_body = Solver::BodyId::none;
    }
    m_flags.set(flActive | flActivating, FALSE);
    IKinematics* K = m_shell->PKinematics();
    if (K && K->LL_GetBoneInstance(m_SelfID).body())
        ClearBoneCallback();
}

void CPHElement::SetBoneCallback()
{
    IKinematics* K = m_shell->PKinematics();
    VERIFY(K);
    K->LL_GetBoneInstance(m_SelfID).link_body(this, BodyLink::Settling);
}

void CPHElement::ClearBoneCallback() { m_shell->PKinematics()->LL_GetBoneInstance(m_SelfID).unlink_body(); }

#ifdef DEBUG
void CPHElement::dbg_draw_velocity(float scale, u32 color)
{
    const Fvector at = stands_at().c;
    Fvector velocity;
    GetPointVel(velocity, at);
    debug_output().DBG_DrawPoint(at, 0.01f, color);
    debug_output().DBG_DrawLine(at, Fvector().mad(at, velocity, scale), color);
}

void CPHElement::dbg_draw_geometry(float /*scale*/, u32 color, Flags32 /*flags*/) const
{
    for (const auto& shape : m_shapes)
        shape->dbg_draw(color);
}
#endif
