// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "PHCharacter.h"

#include "IPhysicsShellHolder.h"
#include "MathUtils.h"
#include "PHWorld.h"
#include "Include/xrRender/Kinematics.h"
#include "Solver/SolverWalker.h"
#include "Solver/SolverWorld.h"
#include "xrCDB/xr_area.h"

namespace
{
constexpr float least_trunk = 0.01f;

// Of a body that stands on its own feet: it does not turn, and it rests when it no longer goes anywhere.
SAllDDOParams rest_limits()
{
    const Fvector2 limits = g_on_feet->still;
    const SOneDDOParams still{.velocity = limits.x, .acceleration = limits.y};
    return {.translational = still, .rotational = still, .L2frames = g_free_bodies_rest->usual.L2frames};
}
} // namespace

CPHCharacter::CPHCharacter(Kind kind) : m_kind(kind), m_rest(rest_limits())
{
    m_contacts.character = this;
    m_contacts.rules.whole = this;
    m_contacts.rules.grip = 0.f; // what it stands on moves it by Hold
    m_contacts.rules.actor_obstacles = true;
    m_contacts.rules.heard = true;
    if (IsActor())
        SetRestrictionType(rtActor);
    m_held.reserve(32);
    m_met.reserve(16);
}

CPHCharacter::~CPHCharacter() { Destroy(); }

Solver::World& CPHCharacter::Bodies() const { return ph_world->Bodies(); }

void CPHCharacter::Create(const Fvector& sizes)
{
    if (Exists())
        return;
    VERIFY(ph_world && !ph_world->Processing());

    SetSizes(sizes);
    m_height = sizes.y;
    m_object_radius = m_radius;
    if (IsActor())
        m_slide_material = GMLib.GetMaterialIdx(g_on_feet->slippery.c_str());

    const auto parts = Parts(m_trunk);
    Solver::BodyDesc desc;
    desc.parts = parts;
    desc.mass = Solver::Mass::of(parts, m_mass);
    desc.place = m_frame.matrix();
    desc.classes = cbClassDynamic | cbClassCharacter | cbNCStatic;
    desc.rules = m_contacts.rules;
    desc.air = {.linear = 0.f, .angular = 0.f, .linear_scale = 1.f, .angular_scale = 1.f};
    desc.falls = desc.turns = false;
    desc.owner = &m_contacts;
    m_presence = Bodies().add(desc);
    if (m_presence == nobody)
        return;
    m_walker = std::make_unique<Solver::Walker>(Bodies(), m_presence, parts);

    m_own_last_material = m_injurious_material = m_picked_material = GAMEMTL_NONE_IDX;
    m_support = m_ground = {};
    m_damage.Clear();
    m_last_move = {};
    m_ladder.SetCharacter(this);
    ph_world->AddCharacter(*this);
    Stand(m_frame.position);
    Enable();
}

void CPHCharacter::Destroy()
{
    if (!Exists())
        return;
    R_ASSERT2(!ph_world->Processing(), "a character is destroyed while the physics goes on");
    m_ladder.Deactivate();
    m_active = false;
    ph_world->RemoveCharacter(*this);
    m_walker.reset();
    Bodies().remove(std::exchange(m_presence, nobody));
    m_held.clear();
    m_met.clear();
    // What it is asked for from now on is what it had while it was well.
    m_frame.position = m_safe_position;
    m_frame.velocity = m_safe_velocity;
    m_last_move = {};
    Center();
}

void CPHCharacter::Enable()
{
    if (!Exists() || m_active)
        return;
    m_active = true;
    m_look = true;
    m_may_sleep = false;
    m_from = m_frame.position;
    m_wish = m_frame.velocity;
    m_rest.restart(m_frame.matrix(), m_frame.velocity, {});
}

void CPHCharacter::Disable()
{
    if (!m_active)
        return;
    m_active = false;
    m_lost_control = false;
    m_support.turn = 0.f;
    ForgetContacts();
    m_met.clear();
    m_aside = {};
    Show();
    Bodies().put_to_rest(m_presence);
}

void CPHCharacter::SetPhysicsRefObject(IPhysicsShellHolder* ref_object)
{
    m_contacts.holder = ref_object;
    m_damage.SetHolder(ref_object);
    m_contacts.rules.owner = ref_object;
    m_contacts.rules.held_by_doors = ref_object && ref_object->IsActor();
    SetRules();
}

bool CPHCharacter::IsLed() const
{
    const IPhysicsShellHolder* const owner = PhysicsRefObject();
    return owner && owner->ObjectIsLed();
}

void CPHCharacter::SetRules()
{
    if (Exists())
        Bodies().set_rules(m_presence, m_contacts.rules);
}

void CPHCharacter::PassThrough(const IPhysicsShellHolder* holder)
{
    m_contacts.rules.passes = holder;
    SetRules();
}

void CPHCharacter::SetGhost(bool ghost)
{
    m_contacts.rules.ghost = ghost;
    SetRules();
    m_look = true;
}

bool CPHCharacter::Overlaps(Solver::BodyId body) const { return Exists() && Bodies().overlap(m_presence, body); }

float CPHCharacter::TrunkRadius() const { return m_radius * g_on_feet->trunk; }

void CPHCharacter::SetSizes(const Fvector& sizes)
{
    m_radius = std::min(sizes.x, sizes.z) / 2.f;
    m_trunk = sizes.y - 2.f * m_radius;
    if (m_trunk < 0.f)
        m_trunk = least_trunk;
    Center();
}

// The trunk begins inside the foot, where the two are as wide.
std::array<Solver::Part, 3> CPHCharacter::Parts(float trunk_height) const
{
    const float down = m_radius * _sqrt(1.f - _sqr(g_on_feet->trunk)) / 2.f;
    const Fvector axis{0.f, 1.f, 0.f};
    const auto at = [this](float height) { return Fvector{0.f, m_radius + height, 0.f}; };
    Fsphere foot, head;
    foot.set(at(0.f), m_radius);
    head.set(at(trunk_height), TrunkRadius());
    Fcylinder trunk;
    trunk.m_center = at(trunk_height / 2.f - down);
    trunk.m_direction = axis;
    trunk.m_height = trunk_height + down;
    trunk.m_radius = TrunkRadius();
    return {Solver::Part{foot, m_material}, Solver::Part{trunk, m_material}, Solver::Part{head, m_material}};
}

void CPHCharacter::Reshape()
{
    if (!Exists())
        return;
    const auto parts = Parts(m_trunk);
    Bodies().reshape(m_presence, parts, Solver::Mass::of(parts, m_mass));
    m_walker->reshape(parts);
    m_look = true;
}

void CPHCharacter::SetBox(const Fvector& sizes)
{
    SetSizes(sizes);
    Reshape();
}

std::optional<Fvector> CPHCharacter::WayToRoom(const Fvector& sizes, float deepest)
{
    if (!Exists())
        return {};
    const float radius = m_radius, trunk = m_trunk;
    SetSizes(sizes);
    const auto parts = Parts(m_trunk);
    const auto [aside, depth] = Bodies().find_place({.parts = parts,
        .place = m_frame.matrix(),
        .classes = cbClassDynamic | cbClassCharacter,
        .rules = m_contacts.rules});
    const bool room = depth <= deepest && aside.magnitude() <= m_radius;
    m_radius = radius;
    m_trunk = trunk;
    Center();
    return room ? std::optional(aside) : std::nullopt;
}

bool CPHCharacter::TryBox(const Fvector& sizes, float deepest)
{
    const std::optional<Fvector> aside = WayToRoom(sizes, deepest);
    if (!aside)
        return false;
    SetBox(sizes);
    Stand(Fvector().add(m_frame.position, *aside));
    Enable();
    return true;
}

std::optional<CPHCharacter::WayOver> CPHCharacter::FindWayOver(
    const Fvector& from, const Fvector& ahead, float least) const
{
    const float highest = g_on_feet_steps->over_highest, drop = g_on_feet_steps->over_drop;
    const auto way = [&](float height, std::span<const Solver::Part> parts) -> std::optional<WayOver> {
        const auto over = m_walker->over(from, ahead, least, highest, drop, parts);
        return over ? std::optional(WayOver{over->rise, over->ahead, height}) : std::nullopt;
    };
    if (const auto found = way(Height(), {}))
        return found;
    for (const float height : m_low_heights)
        if (height > 0.f && height < Height() - EPS_L)
            if (const auto found = way(height, Parts(std::max(height - 2.f * m_radius, least_trunk))))
                return found;
    return std::nullopt;
}

void CPHCharacter::SetMas(float mass)
{
    m_mass = mass;
    Reshape();
}

void CPHCharacter::SetMaterial(u16 material)
{
    m_material = material;
    Reshape();
}

void CPHCharacter::SetPosition(const Fvector& pos)
{
    if (!Exists())
        return;
    m_safe_position = pos;
    Stand(pos);
    m_ladder.IsPut();
    m_rest.restart(m_frame.matrix(), m_frame.velocity, {});
    Show();
}

void CPHCharacter::SetUp(const Fvector& up)
{
    if (!Exists() || m_frame.up.similar(up, EPS_S))
        return;
    m_frame.turn_to(up);
    Stand(m_frame.position);
}

void CPHCharacter::Stand(const Fvector& at)
{
    m_frame.position = at;
    Center();
    m_walker->stand(at, m_frame.up);
    m_may_sleep = false;
    Carry({});
    if (!m_active)
        Bodies().put_to_rest(m_presence);
    m_look = true;
}

void CPHCharacter::Carry(const Fvector& fall)
{
    Bodies().carry(m_presence, m_frame.matrix(), m_frame.velocity, fall, m_may_sleep);
}

void CPHCharacter::Show()
{
    m_lag = 0.f;
    m_shown[0] = m_shown[1] = m_frame.position;
}

void CPHCharacter::IPosition(Fvector& pos) const
{
    if (Exists())
        pos.lerp(m_shown[0], m_shown[1], ph_world->FramePart());
    else
        pos = m_frame.position;
}

void CPHCharacter::DeathPosition(Fvector& deathPos) const
{
    if (Exists())
        deathPos = _valid(m_frame.position) ? m_frame.position : m_safe_position;
}

bool CPHCharacter::TryPosition(const Fvector& pos)
{
    if (!Exists() || ForcedPhysicsControl() || JumpState())
        return false;
    // What bears it carries it, and what it is in lets it out, by the steps of the world alone.
    Solver::World& bodies = Bodies();
    if ((m_support.body != nobody && bodies.has(m_support.body)) || bodies.sunk(m_presence) > 0.f)
        return false;
    // So does what has struck it or lies against it.
    if (m_damage.Waits() || std::ranges::any_of(m_held, &Contact::loose))
        return false;

    const Fvector from = m_frame.position;
    const Fvector way = Fvector().sub(pos, from);
    const float seconds = ph_world->FrameSeconds();
    if (fis_zero(way.magnitude()) || fis_zero(seconds))
        return true;
    if (HeldOff(way))
        return false;
    const Fvector free = bodies.free_way({&m_presence, 1}, way);
    const bool all = free.similar(way, EPS_L);
    SetPosition(all ? pos : Fvector().add(from, free));
    m_last_move.sub(m_frame.position, from).mul(1.f / seconds);
    if (all)
        Rest();
    else
        Enable();
    return all;
}

void CPHCharacter::LeadTo(const Fvector& pos)
{
    SetPosition(pos);
    Rest();
}

void CPHCharacter::Rest()
{
    Disable();
    m_frame.support = SupportKind::None;
}

Fvector CPHCharacter::FreeWay(const Fvector& way)
{
    if (!Exists())
        return way;
    const Fvector by = Bodies().free_way({&m_presence, 1}, way);
    m_walker->walk({.by = by, .velocity = Fvector().mul(by, 1.f / fixed_step)});
    const Fvector free = Fvector().sub(m_walker->place(), m_frame.position);
    m_walker->stand(m_frame.position, m_frame.up);
    m_look = true;
    return free;
}

void CPHCharacter::SetVelocity(Fvector vel)
{
    if (!Exists())
        return;
    if (const float speed = vel.magnitude(); speed > g_free_bodies->fastest)
        vel.mul(g_free_bodies->fastest / speed);
    m_frame.velocity = vel;
}

void CPHCharacter::StartAnew(const Fvector& vel)
{
    SetVelocity(vel);
    if (!Exists())
        m_frame.velocity = vel;
    m_safe_velocity = m_frame.velocity;
    m_last_move = Borne(m_frame.velocity);
}

Fvector CPHCharacter::OwnVelocity() const
{
    if (!m_active)
        return Borne(m_frame.velocity);
    return IsActor() ? Borne(m_safe_velocity) : m_last_move;
}

void CPHCharacter::ApplyImpulse(const Fvector& dir, float P)
{
    if (!Exists() || m_external_impulse)
        return;
    m_impulse = dir;
    if (m_lost_control || JumpState())
        m_impulse.invert(m_frame.up);
    Enable();
    m_lost_control = m_external_impulse = true;
    m_impulse_end = ph_world->StepsNum() + g_on_feet->blow_steps;
    m_frame.velocity = {};
    m_force.mul(m_impulse, P / fixed_step);
}

void CPHCharacter::ApplyForce(const Fvector& force)
{
    if (!Exists())
        return;
    Enable();
    m_force.add(force);
}

void CPHCharacter::SetAcceleration(Fvector accel)
{
    if (!Exists())
        return;
    // The hand of a player trembles.
    if (IsActor())
    {
        const Fvector2 trembles = g_on_feet->trembles;
        const float had = m_acceleration.magnitude(), has = accel.magnitude();
        if (Fvector().set(m_acceleration).normalize_safe().similar(
                Fvector().set(accel).normalize_safe(), trembles.x) &&
            fis_zero(has - had, trembles.y))
            return;
    }
    if (!fis_zero(accel.square_magnitude()))
        Enable();
    m_acceleration = accel;
}

void CPHCharacter::SetCamDir(const Fvector& cam_dir)
{
    m_cam_dir = cam_dir;
    if (const Fvector ahead = m_frame.flat(cam_dir); ahead.square_magnitude() > EPS_S)
        m_frame.forward.normalize(ahead);
}

void CPHCharacter::Jump(const Fvector& jump_velocity)
{
    if (!Exists())
        return;
    if (!IsActor())
    {
        m_jump = true;
        m_jump_velocity = jump_velocity;
        return;
    }

    const bool climbs = m_ladder.ClimbingState();
    if (m_lost_control || Slips() || (!climbs && m_frame.height(m_ground_normal) <= g_on_feet_slopes->jumps))
        return;
    m_jump = true;
    if (climbs)
    {
        m_ladder.GetJumpDir(m_acceleration, m_jump_velocity);
        m_jump_velocity.mul(g_on_feet_jump->off_ladder);
    }
    else
    {
        const Fvector goes = Fvector().sub(m_frame.velocity, m_support.velocity);
        m_jump_velocity.mul(m_frame.flat(goes), g_on_feet_jump->run_up);
        m_jump_velocity.mad(
            m_frame.flat(m_acceleration), g_on_feet_jump->will / std::max(m_acceleration.magnitude(), 1.f));
        m_jump_velocity.mad(m_frame.up, m_jump_up_velocity);
    }
    Enable();
}

EEnvironment CPHCharacter::CheckInvironment() const
{
    return m_lost_control ? peInAir : m_ladder.ClimbingState() ? peAtWall : peOnGround;
}

SupportKind CPHCharacter::Bearing() const
{
    return m_frame.support == SupportKind::None && !m_lost_control ? SupportKind::Ground : m_frame.support;
}

void CPHCharacter::GroundNormal(Fvector& norm) const
{
    if (m_ladder.ClimbingState())
        m_ladder.GetLeaderNormal(norm);
    else
        norm = m_ground_normal;
}

u16 CPHCharacter::ContactBone() const
{
    IPhysicsShellHolder* const holder = PhysicsRefObject();
    Fvector dir;
    m_damage.HitDir(dir);
    VERIFY(!fis_zero(dir.square_magnitude()));
    const collide::ray_defs ray(
        m_damage.HitPos(), dir, m_radius, CDB::OPT_ONLYNEAREST | CDB::OPT_CULL, collide::rqtBoth);
    collide::rq_results met;
    if (ph_world->ObjectSpace().RayQuery(met, holder->ObjectCollisionModel(), ray))
        return u16(met.r_begin()->element);

    // The bone nearest to the point, in the frame of the object.
    Fvector point = Fvector().sub(m_damage.HitPos(), holder->ObjectPosition());
    Fmatrix turned_back = holder->ObjectXFORM();
    turned_back.transpose();
    turned_back.transform_dir(point);
    IKinematics& model = *holder->ObjectKinematics();
    u16 nearest = 0;
    float least = flt_max;
    for (u16 bone = 0; bone < model.LL_BoneCount(); ++bone)
        if (const float far = model.LL_GetBoneInstance(bone).mTransform.c.distance_to_sqr(point); far < least)
        {
            least = far;
            nearest = bone;
        }
    return nearest;
}

Fbox CPHCharacter::Bounds() const
{
    const Fvector& up = m_frame.up;
    const float half = m_trunk / 2.f;
    Fbox bounds;
    bounds.setb(Fvector().mad(m_center, up, half),
        {_abs(up.x) * half + m_radius, _abs(up.y) * half + m_radius, _abs(up.z) * half + m_radius});
    return bounds;
}

const Fmatrix& CPHCharacter::XFORM() const { return PhysicsRefObject()->ObjectXFORM(); }

void CPHCharacter::get_Box(Fvector& sz, Fvector& c) const
{
    const float down = m_radius * _sqrt(1.f - _sqr(g_on_feet->trunk)) / 2.f;
    const float wide = 2.f * TrunkRadius();
    sz.set(wide, wide + m_trunk + down, wide);
    c.mad(m_center, m_frame.up, m_trunk / 2.f - down);
}

void CPHCharacter::get_State(SPHNetState& state)
{
    state.position = m_frame.position;
    state.previous_position = m_shown[0];
    state.linear_vel = m_frame.velocity;
    state.angular_vel = {};
    state.force = m_force;
    state.torque = {};
    state.quaternion.identity();
    state.previous_quaternion.identity();
    state.enabled = m_active;
}

void CPHCharacter::set_State(const SPHNetState& state)
{
    SetPosition(state.position);
    SetVelocity(state.linear_vel);
    if (!Exists())
        return;
    m_force = state.force;
    if (state.enabled)
    {
        Enable();
        m_shown[0] = state.previous_position;
    }
    else
        Disable();
}
