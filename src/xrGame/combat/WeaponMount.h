// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What holds a weapon: the hands of a man, a turret, a bone of a creature or of a machine. The mount says where the line of
// fire is, how the muzzle itself moves and who answers for the shot. The weapon does not know which of them it is on.
#pragma once

#include "xrCore/xrCore.h"
#include "xrEngine/Feel_Touch.h"

namespace combat
{
struct Line
{
    Fvector position{};
    Fvector direction{0.f, 0.f, 1.f};
};

class IWeaponMount
{
public:
    // The line a shot leaves along now. `reach` moves its beginning along the holder's own axes: what is thrown leaves from
    // beside the eyes.
    virtual Line aim(const Fvector& reach = {}) = 0;

    // How the muzzle moves with whatever carries it; its bullets take this speed with them. Hands count as still.
    virtual Fvector carried() const { return {}; }

    // The object the hits of the weapon name.
    virtual u16 shooter() const = 0;

    // Whether a round that is due may leave.
    virtual bool may_fire() { return true; }

protected:
    ~IWeaponMount() = default;
};

// The speed of a point of a body, given in the body's own space, by the body's pose a moment of `dt` seconds ago. A body that
// was put elsewhere stands still.
Fvector speed_of(const Fvector& point, const Fmatrix& before, const Fmatrix& now, float dt);

// How fast a bullet that leaves at `speed` flies along `direction`, a unit vector, when its muzzle is carried along. The gun is
// laid so that whatever carries it across the direction is made up for; the rest goes with the bullet.
float speed_along(const Fvector& direction, const Fvector& carried, float speed);

// Where a bullet that leaves at `speed` meets what is at `way` from the muzzle now and goes on as it goes, from the muzzle too.
Fvector meeting(const Fvector& way, const Fvector& velocity, const Fvector& carried, float speed);
} // namespace combat
