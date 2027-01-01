// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "place/anomaly/Cycle.h"
#include "place/anomaly/Force.h"

#include "Common/Noncopyable.hpp"

#include <memory>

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
    // Whether it turns about the place of the anomaly and not about the middle of its shape.
    virtual bool about_its_place() const { return false; }

protected:
    CCustomZone& zone;
};

std::unique_ptr<Kernel> make_kernel(Force force, CCustomZone& zone);
} // namespace anomaly
