// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

struct ControlIntent;

// One of the things that move a vehicle. It reads what the driver wants and turns that into forces of its own kind: wheels
// and tracks push at the ground (WheelMover.h), a rotor at the air. A vehicle may have several of them, and each reads
// the same intent (docs/dead-air/ENGINE_ARCHITECTURE.md, "A vehicle").
class ChassisMover
{
public:
    virtual ~ChassisMover() = default;

    // What the driver wants, until he is asked again.
    virtual void operate(const ControlIntent& intent) = 0;
    // Nobody drives from here on: it is left as a driver leaves it.
    virtual void let_go() = 0;
    // Before a step of the physics.
    virtual void step(float seconds) = 0;
};
