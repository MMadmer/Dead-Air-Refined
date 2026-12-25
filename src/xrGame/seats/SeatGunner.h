// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xrCore.h"

#include <optional>
#include "xrEngine/Feel_Touch.h"

struct ControlIntent;

// The line of a seat's weapon.
struct SeatGun
{
    Fvector muzzle;
    Fvector barrel; // where it points
    Fvector wanted; // where it is told to point
    Fvector carried{}; // how the muzzle moves with what the seat is of, metres a second
    float bullet_speed{}; // 0: what it fires is there at once
};

// What the weapon is turned to, and how that moves.
struct SeatTarget
{
    Fvector point;
    Fvector velocity{};
};

// Somebody without a hand on the keys behind the weapon of a seat: turns it no faster than a man does to where a bullet
// meets the target, keeps it there while what he sits on turns under him, and fires in bursts while the barrel is on that
// place. Knows neither the seat nor what stands there.
class SeatGunner
{
    float m_left{}; // seconds of the burst, or of the pause after it
    bool m_fires{};
    std::optional<Fvector> m_looks; // the way in the world the weapon was told to point after his last turn

public:
    // His part of the intent for the next `dt` seconds. Without a target he lets go of the trigger and the weapon stays as
    // it is.
    void aim(const SeatGun& gun, const SeatTarget* target, bool may_fire, float dt, ControlIntent& intent);
};
