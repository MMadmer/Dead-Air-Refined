// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "object/vehicles/WheelMover.h"

#include "Common/world/ControlIntent.h"
#include "xrNav/Vehicle.h"
#include "xrPhysics/PHVehicle.h"
#include "xrPhysics/PhysicsShell.h"

#include <cmath>
#include "object/vehicles/ChassisDef.h"
#include "xrPhysics/Solver/SolverJoint.h"
#include "xrPhysics/Solver/SolverVehicle.h"

namespace
{
// What a careful driver counts on.
struct VehicleRoad
{
    float grip, brakes, sideways;
    float step, step_shares;
    float steepest, track_pace, heights;

    void Read(const Tuning::Section& in)
    {
        in(grip, "grip");
        in(brakes, "brakes");
        in(sideways, "sideways");
        in(step, "step");
        in(step_shares, "step_shares", EPS_L);
        in(steepest, "steepest");
        in(track_pace, "track_pace");
        in(heights, "heights", EPS_L);
    }
};
const Tuning::Table<VehicleRoad> g_vehicle_road{"engine_vehicle_road"};
} // namespace

WheelMover::WheelMover(const ChassisDef& def, DriveTrain* const train, CPhysicsShell& shell, const Fmatrix& object)
    : m_def(def), m_train(train), m_shell(shell), m_radius(def.radius), m_pedals(def.brakes_after)
{
    m_object.mul_43(Fmatrix().invert(stands_at()), object);

    xr_vector<SPHWheelDesc> wheels;
    for (const ChassisDef::Wheel& wheel : def.wheels)
        wheels.push_back({.bone = wheel.bone, .track = u16(wheel.side ? wheel.side + 2 : 0), .grip = wheel.grip});
    const CPHVehicle& vehicle = shell.go_on_wheels(object, wheels);
    for (u32 i = 0; i < wheels.size(); ++i)
    {
        if (!vehicle.has(i))
            continue;
        if (m_radius <= 0.f)
            m_radius = vehicle.radius(i);
        // Those of the wheel that has come off and rolls away.
        CPhysicsElement& element = *shell.get_Joint(wheels[i].bone)->PSecond_element();
        element.set_DynamicLimits(g_free_bodies->fastest, g_free_bodies->fastest_turn * g_vehicle_wheels->torn_off_spin);
        element.SetAirResistance(0.f, 0.f);
        SPHContactRules rules = element.contact_rules();
        rules.grip = wheels[i].grip;
        element.set_contact_rules(rules);
    }
    for (u32 i = 0; i < wheels.size(); ++i)
        m_sizes.push_back(vehicle.has(i) ? vehicle.radius(i) / m_radius : 1.f);
    measure(object);
}

// Where its axles are, and what they make of a turn of the steering wheel. An axle steers as far as its joints let it, and
// not because the configs name it: all eight wheels of a BTR are named, and its last pair does not turn at all. On an arc of
// the radius R about a point abreast of `z0` a wheel at `z` stands at the angle whose tangent is (z - z0) / R, so that both
// follow from the straight line that lies nearest to the wheels at full lock.
void WheelMover::measure(const Fmatrix& object)
{
    const CPHVehicle& vehicle = *m_shell.vehicle();
    const Fmatrix to_object = Fmatrix().invert(object);
    const float farthest = deg2rad(g_vehicle_wheels->most_steered);
    float at = 0.f, at_squared = 0.f, tangents = 0.f, tangents_at = 0.f;
    float first = -flt_max, last = flt_max, lowest = flt_max, gauge = 0.f;
    u32 rolling = 0, tracked = 0;
    for (u32 i = 0; i < m_sizes.size(); ++i)
    {
        if (!vehicle.has(i))
            continue;
        const ChassisDef::Wheel& wheel = m_def.wheels[i];
        Fmatrix place;
        m_shell.get_Joint(wheel.bone)->PSecond_element()->GetGlobalTransformDynamic(&place);
        Fvector hub;
        to_object.transform_tiny(hub, place.c);
        lowest = std::min(lowest, hub.y - vehicle.radius(i));
        if (wheel.side)
        {
            first = std::max(first, hub.z);
            last = std::min(last, hub.z);
            gauge += std::abs(hub.x);
            ++tracked;
        }
        else
        {
            const float lock =
                wheel.steers ? std::min({vehicle.most_steered(i, true), vehicle.most_steered(i, false), farthest}) : 0.f;
            if (wheel.steers && m_lock <= 0.f)
                m_lock = lock;
            const float tangent = std::tan(lock);
            at += hub.z;
            at_squared += hub.z * hub.z;
            tangents += tangent;
            tangents_at += tangent * hub.z;
            ++rolling;
        }
    }

    if (tracked)
    {
        m_half_gauge = m_turn = gauge / float(tracked);
        m_base = std::max(first - last, m_radius);
        m_place.set(0.f, lowest, 0.5f * (first + last));
        return;
    }
    if (!rolling)
        return;
    const float middle = at / float(rolling), spread = at_squared - at * middle;
    m_place.set(0.f, lowest, middle);
    if (spread < EPS_L || tangents <= 0.f)
        return;
    const float bends = (tangents_at - tangents * middle) / spread; // 1 / R
    if (m_lock < deg2rad(1.f) || bends <= 0.f)
        return;
    m_place.z = middle - tangents / float(rolling) / bends;
    m_base = tangents_at / tangents - m_place.z;
    if (m_base > m_radius)
        m_turn = 1.f / bends;
}

Fmatrix WheelMover::stands_at() const
{
    Fmatrix place;
    m_shell.get_ElementByStoreOrder(0)->GetGlobalTransformDynamic(&place);
    return place;
}

Fvector WheelMover::ahead() const
{
    Fvector way;
    stands_at().transform_dir(way, m_object.k);
    return way;
}

Fvector WheelMover::place() const
{
    Fmatrix object;
    object.mul_43(stands_at(), m_object);
    Fvector at = m_place;
    if (const CPHVehicle* const vehicle = m_shell.vehicle(); vehicle && !m_sizes.empty())
    {
        for (u32 i = 0; i < m_sizes.size(); ++i)
            at.y += vehicle->state(i).raised / float(m_sizes.size());
    }
    object.transform_tiny(at);
    return at;
}

float WheelMover::rolls() const { return m_turns * m_radius; }

float WheelMover::steer_angle() const
{
    const CPHVehicle* const vehicle = m_shell.vehicle();
    for (u32 i = 0; vehicle && i < m_sizes.size(); ++i)
    {
        if (m_def.wheels[i].steers && vehicle->has(i) && std::min(vehicle->most_steered(i, true), vehicle->most_steered(i, false)) > 0.f)
            return vehicle->state(i).steered;
    }
    return 0.f;
}

float WheelMover::steered() const
{
    if (m_half_gauge > 0.f)
        return m_wheel;
    return m_turn > 0.f ? std::clamp(steer_angle() / m_lock, -1.f, 1.f) : 0.f;
}

float WheelMover::mean_turns(const s8 side) const
{
    const CPHVehicle& vehicle = *m_shell.vehicle();
    float turns = 0.f;
    u32 count = 0;
    for (u32 i = 0; i < m_sizes.size(); ++i)
    {
        const ChassisDef::Wheel& wheel = m_def.wheels[i];
        if (!wheel.drives || !vehicle.has(i) || (side && wheel.side != side))
            continue;
        turns += vehicle.state(i).rate;
        ++count;
    }
    return count ? turns / float(count) : 0.f;
}

void WheelMover::operate(const ControlIntent& intent)
{
    if (m_train && intent.is_pressed(ControlIntent::GearUp))
        m_train->shift_by(1);
    if (m_train && intent.is_pressed(ControlIntent::GearDown))
        m_train->shift_by(-1);

    const bool stood = m_throttle <= 0.f && m_brake <= 0.f;
    if (stood && (intent.throttle > 0.f || intent.brake > 0.f))
        m_parked = false;
    m_throttle = intent.throttle;
    m_brake = intent.brake;
    m_wheel = intent.steer;
    m_hand_brake = intent.is_held(ControlIntent::Handbrake);
    m_settled = false;
}

void WheelMover::let_go()
{
    m_throttle = m_brake = 0.f;
    m_hand_brake = false;
    park(true);
}

void WheelMover::step(const float seconds)
{
    CPHVehicle* const vehicle = m_shell.vehicle();
    const bool runs = m_train && m_train->runs();
    if (!vehicle || (m_settled && !runs && !m_shell.isEnabled()))
        return;
    m_settled = true;
    Fvector velocity;
    m_shell.get_LinearVel(velocity);
    m_speed = velocity.dotproduct(ahead());
    m_turns = mean_turns();

    const Pedals::Meant meant = m_pedals.step(m_throttle, m_brake, m_speed, runs, seconds);
    const DriveTrain::Work work = m_train ? m_train->step(meant, m_turns, seconds) : DriveTrain::Work{};
    const bool holds = m_hand_brake || m_parked;
    const bool by_tracks = m_half_gauge > 0.f && !fis_zero(m_wheel) && runs && m_train->runs();
    const bool on_the_spot = !work.drives && meant.brakes <= 0.f && std::abs(m_speed) < g_vehicle_wheels->on_the_spot;
    const float outer = by_tracks ? mean_turns(m_wheel > 0.f ? -1 : 1) : 0.f;

    for (u32 i = 0; i < m_sizes.size(); ++i)
    {
        if (!vehicle->has(i))
            continue;
        const ChassisDef::Wheel& wheel = m_def.wheels[i];
        const float size = m_sizes[i];
        Solver::WheelWork told;
        // Each of the driven wheels gets all that the engine gives.
        if (wheel.drives && work.drives)
            told.drive = {work.rate / size, work.torque / size};
        else
            told.brake = wheel.drives && m_train ? work.drag / size : m_def.friction;
        if (by_tracks && wheel.side && wheel.drives)
            turn_track(told, i, on_the_spot, outer);

        if (wheel.brakes)
            told.brake = std::max(told.brake, wheel.brake * size * meant.brakes);
        if (wheel.brakes && holds)
        {
            told.drive = {};
            told.brake = std::max(told.brake, wheel.hand_brake * size);
        }
        if (wheel.steers)
        {
            told.steer = m_wheel * vehicle->most_steered(i, m_wheel > 0.f);
            told.steer_rate = m_def.steers_by;
        }
        vehicle->work(i, told);
    }
}

void WheelMover::turn_track(Solver::WheelWork& told, const u32 wheel, const bool on_the_spot, const float outer) const
{
    const float torque = (m_def.track_torque > 0.f ? m_def.track_torque : m_train->strongest()) / m_sizes[wheel];
    const bool inner = m_wheel * float(m_def.wheels[wheel].side) > 0.f;
    if (on_the_spot)
    {
        const float rate = std::abs(m_wheel) * g_vehicle_wheels->on_the_spot / (m_radius * m_sizes[wheel]);
        told.drive = {inner ? -rate : rate, torque};
        told.brake = 0.f;
    }
    else if (inner)
    {
        // The middle goes by the arc that front wheels so far steered would make it go by.
        const float leans = m_half_gauge / m_base * std::tan(std::abs(m_wheel) * std::atan(m_base / m_turn));
        told.drive = {outer * (1.f - leans) / (1.f + leans), torque};
        told.brake = 0.f;
    }
}

std::optional<Nav::Vehicle> WheelMover::on_road(const Fbox& form, const float weighs) const
{
    const CPHVehicle* const wheels = m_shell.vehicle();
    if (!wheels || !m_train || m_turn <= 0.f)
        return {};
    float braked = 0.f, grip = 1.f;
    u32 count = 0, driven = 0;
    for (u32 i = 0; i < m_sizes.size(); ++i)
    {
        if (!wheels->has(i))
            continue;
        const ChassisDef::Wheel& wheel = m_def.wheels[i];
        ++count;
        driven += wheel.drives;
        braked += wheel.brakes ? wheel.brake : 0.f;
        grip = std::min(grip, wheel.grip);
    }
    if (!driven)
        return {};

    const VehicleRoad& road = *g_vehicle_road;
    const float pushes = 1.f / (m_radius * m_shell.getMass()), held = road.grip * grip * weighs;
    Nav::Vehicle vehicle;
    vehicle.body.height = std::ceil((form.vMax.y - m_place.y) / road.heights) * road.heights;
    vehicle.body.step = std::round(road.step * m_radius * road.step_shares) / road.step_shares;
    vehicle.body.steepest = road.steepest;
    vehicle.width = form.vMax.x - form.vMin.x;
    vehicle.length = form.vMax.z - form.vMin.z;
    vehicle.behind = m_place.z - form.vMin.z;
    vehicle.base = m_base;
    vehicle.turn = m_turn;
    vehicle.wheels = m_half_gauge > 0.f ? road.track_pace : 2.f * m_lock / std::max(m_def.steers_by, EPS_L);
    vehicle.fastest = m_train->fastest(u32(m_train->def().gears.size()) - 1) * m_radius;
    vehicle.backwards = std::abs(m_train->fastest(0)) * m_radius;
    vehicle.speeds_up = std::min(float(driven) * m_train->strongest() * pushes, held * float(driven) / float(count));
    vehicle.slows_down = road.brakes * std::min(braked * pushes, held);
    vehicle.sideways = road.sideways * weighs;
    return vehicle;
}
