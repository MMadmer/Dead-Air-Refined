// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "anomaly/Cycle.h"

#include "Common/Noncopyable.hpp"

#include <memory>
#include "xrEngine/Feel_Touch.h"

class CCustomZone;
class CEntityAlive;
class CGameObject;
class CPhysicsShellHolder;
class CPHDestroyableNotificate;

namespace anomaly
{
// An object inside an anomaly.
struct Contact
{
    CGameObject* object{};
    CPhysicsShellHolder* body{}; // the same, of one that has a physical body
    CEntityAlive* creature{}; // the same, of a creature, alive or not
    bool small{};
    bool dead{}; // entered so, or is a thing
    bool ignored{}; // the anomaly does not answer it, or does no more
    bool marked{}; // the particles of being inside are on it
    u32 time{}; // ms inside
    u32 dosed{}; // when it was given the last portion
};

// What an anomaly does to the objects inside.
enum class Force : u8
{
    none,
    burst, // strikes all about it at once
    hairs, // the same, woken by movement alone
    mire, // strikes and slows as long as the blowout lasts
    whirl, // draws in and lifts, then throws out and tears
    dose, // the longer inside, the more, and to the player alone
    weightless, // what is inside has no weight
};

class Kernel : Noncopyable
{
public:
    explicit Kernel(CCustomZone& zone) : zone(zone) {}
    virtual ~Kernel() = default;

    virtual void load(const shared_str& /*section*/) {}
    virtual void spawned() {}
    virtual void leaving() {}
    // With the schedule of the anomaly.
    virtual void think() {}

    // Whether an object is one it can do anything to.
    virtual bool takes(CGameObject&) const { return true; }
    virtual bool harms_creatures() const { return true; }
    virtual void entered(Contact&) {}
    virtual void left(Contact&) {}
    // Whether something inside wakes it; `stirred`: it answers somebody there.
    virtual bool wakes(bool stirred) const { return stirred; }

    virtual void changed(Phase /*from*/, Phase /*to*/) {}
    // While it is enabled: a slice of its phase, and that slice in steps.
    virtual void run(const Slice&, const Steps&) {}

    // How strong it is at a point of the world.
    virtual float power_at(const Fvector& point) const;
    // Something it held was torn apart.
    virtual void torn(CPHDestroyableNotificate*) {}

protected:
    CCustomZone& zone;
};

std::unique_ptr<Kernel> make_kernel(Force force, CCustomZone& zone);
} // namespace anomaly
