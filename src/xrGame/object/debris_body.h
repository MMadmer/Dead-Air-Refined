// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/Tuning.h"

// A piece of a broken thing as a box that falls, tumbles, slides and comes to rest. It knows nothing of the level: each
// step is given the planes it may touch.
namespace debris
{
// configs\engine\debris.ltx
struct BodyData
{
    float gravity, friction, bounce, bounce_speed, touch;
    float fastest, fastest_spin;
    u32 passes;
    float thinnest_tumble;
    float spin_loss, speed_loss;
    float settle_after, settle_growth, settle_forgets;
    float rest_speed, rest_edge_speed, rest_after;
    float of_sphere, of_cylinder, least_half;

    void Read(const Tuning::Section& in)
    {
        in(gravity, "gravity");
        in(friction, "friction");
        in(bounce, "bounce");
        in(bounce_speed, "bounce_speed");
        in(touch, "touch");
        in(fastest, "fastest");
        in(fastest_spin, "fastest_spin");
        in(passes, "passes");
        in(thinnest_tumble, "thinnest_tumble");
        in(spin_loss, "spin_loss");
        in(speed_loss, "speed_loss");
        in(settle_after, "settle_after");
        in(settle_growth, "settle_growth");
        in(settle_forgets, "settle_forgets");
        in(rest_speed, "rest_speed");
        in(rest_edge_speed, "rest_edge_speed");
        in(rest_after, "rest_after");
        in(of_sphere, "of_sphere");
        in(of_cylinder, "of_cylinder");
        in(least_half, "least_half", EPS_L);
    }
};
inline const Tuning::Table<BodyData> g_body{"engine_debris_body"};

struct Plane
{
    Fvector point;
    Fvector normal;
    float friction{};
    Fvector end{};           // only the corners on this side of the centre meet it; all of them where it is zero
    Fvector velocity{};      // of what moves against the body,
    float strength{flt_max}; // and the greatest impulse it has for it in one step: a man does not push a wardrobe
};

// The hardest of the contacts of a step.
struct Knock
{
    float speed{}; // into the plane
    u32 plane{};
    Fvector point{};
};

class Body
{
    Fvector half{};
    Fvector inverse_inertia{}; // about the axes of the box
    float inverse_mass{};
    float contact_time{};
    float still_time{};

    Fvector turn(const Fvector& moment) const; // the change of the spin a moment gives

public:
    Fmatrix place{Fidentity}; // the centre and the axes
    Fvector velocity{};
    Fvector spin{}; // radians a second
    bool resting{};

    Body() = default;
    Body(const Fmatrix& box, const Fvector& half_size, float mass);

    float mass() const { return 1.f / inverse_mass; }
    float radius() const { return half.magnitude(); }
    // From the centre to the farther end.
    Fvector longest() const;
    // Out of its largest face, a unit.
    Fvector across() const;
    // The area it shows to what comes that way.
    float area(const Fvector& dir) const;
    // How far the box reaches from its centre that way.
    float reach(const Fvector& dir) const;
    // How far down it may come within the time.
    float fall(float time) const;
    void push(const Fvector& point, const Fvector& impulse);
    void wake();
    Knock step(float dt, const Plane* planes, u32 count);
};

// Those a body looks at in a step: what is in its way, what is under it, what is at its two ends, who walks into it.
inline constexpr u32 planes_max = 6;
} // namespace debris
