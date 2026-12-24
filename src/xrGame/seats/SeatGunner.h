// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xrCore.h"

struct ControlIntent;

// The line of a seat's weapon.
struct SeatGun
{
    Fvector muzzle;
    Fvector barrel; // where it points
    Fvector wanted; // where it is told to point
};

// Somebody without a hand on the keys behind the weapon of a seat: turns it to a point no faster than a man does, and fires
// in bursts while the barrel is on the point. Knows neither the seat nor what stands there.
class SeatGunner
{
    float m_left{}; // seconds of the burst, or of the pause after it
    bool m_fires{};

public:
    // His part of the intent for the next `dt` seconds. Without a point he lets go of the trigger and the weapon stays as
    // it is.
    void aim(const SeatGun& gun, const Fvector* point, bool may_fire, float dt, ControlIntent& intent);
};
