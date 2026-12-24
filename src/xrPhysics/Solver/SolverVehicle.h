// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "SolverJoint.h"

#include <memory>

namespace Solver
{
class World;

// A wheel of a vehicle, in the frame of the body it is on, as it hangs free: lower than that it never gets.
struct WheelDesc
{
    BodyId body{BodyId::none}; // what is shown of the wheel; led by the vehicle, for as long as there is one
    Fmatrix rest{Fidentity}; // where that body hangs
    Fvector hub{};
    Fvector axle{1.f, 0.f, 0.f}; // the wheel rolls ahead when it turns about this by a positive angle
    float radius{};
    float width{};
    float rise{}; // how far up the wheel may go, m
    float inertia{}; // about the axle, kg m2
    u16 material{};
    u16 track{}; // the wheels of one track turn together; none: by itself
    float grip{1.f}; // by the friction of the two materials
    JointSpring spring;
};

struct VehicleDesc
{
    // In the frame of the body.
    Fvector up{0.f, 1.f, 0.f};
    Fvector ahead{0.f, 0.f, 1.f};
    std::span<const WheelDesc> wheels;
};

// What a wheel is told, until it is told otherwise.
struct WheelWork
{
    JointDrive drive; // the rate the engine turns the wheel at, rad/s ahead, and the greatest torque it does it with
    float brake{}; // against any turn, N m
    float steer{}; // the angle it is to stand at, rad to the side of up x ahead
    float steer_rate{}; // how fast it gets there, rad/s

    bool operator==(const WheelWork&) const = default;
};

// How a wheel went through the last step.
struct WheelState
{
    float rate{}; // rad/s ahead
    float steered{}; // rad
    float raised{}; // over where it hangs free, m
    // Of the ground it stands on; without any `stands` is false and nothing here is of use.
    bool stands{};
    u16 material{};
    float load{}; // N across the ground
    float slip{}; // of the rim over the ground, m/s
    Fvector at{};
    Fvector normal{};
};

// Wheels under a body: each is cast down from its highest place onto what the body's rules let it stand on, is sprung on
// it and pushes the body along by what the engine, the brakes and the friction give. A wall is met by the forms of the
// body itself. A wheel's own body is led after the step and holds nothing.
// Like the world, it is called by one thread at a time and never from inside a step.
class Vehicle
{
public:
    // The bodies outlive the vehicle, and their joints do not hold them meanwhile. The turn of the wheels is taken from
    // where their bodies are when the first step begins.
    Vehicle(World& world, BodyId body, const VehicleDesc& desc);
    ~Vehicle();

    Vehicle(const Vehicle&) = delete;
    Vehicle& operator=(const Vehicle&) = delete;

    void work(u32 wheel, const WheelWork& work);
    void set_spring(u32 wheel, const JointSpring& spring);
    void set_grip(u32 wheel, float grip);
    // In the frame of the body, as the wheel is steered now.
    void set_axle(u32 wheel, const Fvector& axle);
    // The wheel has come off: it stands on nothing from now on, and its body goes its own way.
    void let_go(u32 wheel);

    WheelState state(u32 wheel) const;

private:
    friend class World;
    void begin_step();
    void end_step();

    struct Inside;
    std::unique_ptr<Inside> m_inside;
};
} // namespace Solver
