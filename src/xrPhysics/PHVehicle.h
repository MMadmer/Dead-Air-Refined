// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Solver/SolverVehicle.h"

class CPHElement;
class CPHJoint;
class CPHShell;

// A wheel of a vehicle: a bone whose joint is that of a wheel. The joint says where the wheel hangs, what it spins
// about and how it is sprung, the form of the bone how large it is.
struct SPHWheelDesc
{
    u16 bone{u16(-1)};
    u16 track{}; // the wheels of one track turn together; none: by itself
    float grip{1.f}; // by the friction of the materials
};

// A shell that goes on wheels (docs/dead-air/ENGINE_ARCHITECTURE.md, section 5). Its first element carries them: their
// bodies stand where the wheels are and hold nothing, and their joints are at rest. Whoever changes the springs or the
// axle of such a joint changes those of the wheel. The shell owns it: CPhysicsShell::go_on_wheels.
class CPHVehicle
{
public:
    // `object` stands on the wheels: its second axis is up and its third one ahead.
    CPHVehicle(CPHShell& shell, const Fmatrix& object, std::span<const SPHWheelDesc> wheels);
    ~CPHVehicle();

    CPHVehicle(const CPHVehicle&) = delete;
    CPHVehicle& operator=(const CPHVehicle&) = delete;

    // Wheels are numbered as they were named. One that has come off, or was none, takes no work and tells of nothing.
    bool has(u32 wheel) const { return !!m_wheels[wheel].element; }
    float radius(u32 wheel) const { return m_wheels[wheel].radius; }
    // How far the wheel may be steered to the right and to the left, both positive, rad.
    float most_steered(u32 wheel, bool right) const { return m_wheels[wheel].most_steered[right]; }
    void work(u32 wheel, const Solver::WheelWork& work);
    Solver::WheelState state(u32 wheel) const;

    // Of the shell and its joints.
    bool carries(const CPHJoint& joint) const { return !!wheel_of(joint); }
    void spring_changed(const CPHJoint& joint);
    void axle_changed(const CPHJoint& joint, const Fvector& axle); // in the world
    void let_go(const CPHElement& wheel);

private:
    struct Wheel
    {
        CPHElement* element{}; // none of one that is not there
        CPHJoint* joint{};
        u32 number{}; // in the solver
        float radius{};
        std::array<float, 2> most_steered{}; // to the left, to the right
    };

    CPHElement& m_chassis;
    xr_vector<Wheel> m_wheels;
    std::unique_ptr<Solver::Vehicle> m_solver; // none without a wheel

    void hang(Wheel& wheel, CPHShell& shell, const Fvector& up, u16 bone);
    Solver::WheelDesc describe(const Wheel& wheel, const SPHWheelDesc& desc, const Fvector& up, const Fvector& ahead) const;
    void let_go(Wheel& wheel);
    const Wheel* wheel_of(const CPHJoint& joint) const;
};
