// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "object/debris_body.h"

#include <span>

namespace debris
{
namespace
{
constexpr float gravity = 9.81f;
constexpr float bounce = 0.3f;
constexpr float bounce_speed = 0.6f; // a slower knock does not bounce
constexpr float touch = 0.002f;
// Steps of a frame follow nothing faster.
constexpr float fastest = 25.f;
constexpr float fastest_spin = 30.f;
constexpr u32 iterations = 4;

// What the edges of a real thing lose on the ground, a second.
constexpr float spin_loss = 2.5f;
constexpr float speed_loss = 0.8f;
// What has slid or rocked for so long is brought to rest wherever it is.
constexpr float settle_after = 3.f;
constexpr float settle_growth = 2.f;

constexpr float rest_speed = 0.1f;
constexpr float rest_edge_speed = 0.15f;
constexpr float rest_after = 0.35f;

struct Contact
{
    Fvector arm; // from the centre
    const Plane* plane;
    float normal_mass;
    float wanted;  // the speed along the normal after the step
    float pressed; // the impulses so far
    Fvector rubbed;
};

void limit(Fvector& vector, float most)
{
    if (const float length = vector.magnitude(); length > most)
        vector.mul(most / length);
}
} // namespace

Body::Body(const Fmatrix& box, const Fvector& half_size, float mass) : half(half_size), inverse_mass(1.f / mass), place(box)
{
    // A thin box tumbles as a thicker one would: steps of a frame cannot follow the spin of a needle.
    const float least = 0.25f * _max(half.x, _max(half.y, half.z));
    const float x = _sqr(_max(half.x, least)), y = _sqr(_max(half.y, least)), z = _sqr(_max(half.z, least));
    inverse_inertia.set(3.f / (y + z), 3.f / (x + z), 3.f / (x + y)).mul(inverse_mass);
}

Fvector Body::turn(const Fvector& moment) const
{
    Fvector change;
    change.mul(place.i, inverse_inertia.x * place.i.dotproduct(moment));
    change.mad(place.j, inverse_inertia.y * place.j.dotproduct(moment));
    change.mad(place.k, inverse_inertia.z * place.k.dotproduct(moment));
    return change;
}

float Body::reach(const Fvector& dir) const
{
    return half.x * _abs(place.i.dotproduct(dir)) + half.y * _abs(place.j.dotproduct(dir)) +
        half.z * _abs(place.k.dotproduct(dir));
}

Fvector Body::longest() const
{
    if (half.x >= half.y && half.x >= half.z)
        return Fvector().mul(place.i, half.x);
    return half.y >= half.z ? Fvector().mul(place.j, half.y) : Fvector().mul(place.k, half.z);
}

Fvector Body::across() const
{
    if (half.x <= half.y && half.x <= half.z)
        return place.i;
    return half.y <= half.z ? place.j : place.k;
}

float Body::area(const Fvector& dir) const
{
    return 4.f *
        (half.y * half.z * _abs(place.i.dotproduct(dir)) + half.x * half.z * _abs(place.j.dotproduct(dir)) +
            half.x * half.y * _abs(place.k.dotproduct(dir)));
}

void Body::push(const Fvector& point, const Fvector& impulse)
{
    wake();
    velocity.mad(impulse, inverse_mass);
    spin.add(turn(Fvector().crossproduct(Fvector().sub(point, place.c), impulse)));
}

void Body::wake()
{
    resting = false;
    contact_time = still_time = 0.f;
}

Knock Body::step(float dt, const Plane* planes, u32 count)
{
    velocity.y -= gravity * dt;
    limit(velocity, fastest);
    limit(spin, fastest_spin);

    const auto speed_at = [this](const Fvector& arm) { return Fvector().crossproduct(spin, arm).add(velocity); };
    // How much of the body answers an impulse along `dir` at the arm.
    const auto mass_at = [this](const Fvector& arm, const Fvector& dir) {
        const Fvector change = turn(Fvector().crossproduct(arm, dir));
        return 1.f / (inverse_mass + Fvector().crossproduct(change, arm).dotproduct(dir));
    };
    const auto apply = [this](const Fvector& arm, const Fvector& impulse) {
        velocity.mad(impulse, inverse_mass);
        spin.add(turn(Fvector().crossproduct(arm, impulse)));
    };

    const auto corner_of = [this](u32 i) {
        Fvector corner;
        corner.mul(place.i, i & 1 ? half.x : -half.x);
        corner.mad(place.j, i & 2 ? half.y : -half.y);
        return corner.mad(place.k, i & 4 ? half.z : -half.z);
    };
    Fvector corners[8];
    for (u32 i = 0; i < 8; ++i)
        corners[i] = corner_of(i);

    Contact contacts[planes_max * 8];
    u32 total = 0;
    Knock knock;
    for (u32 p = 0; p < _min(count, planes_max); ++p)
    {
        const Plane& plane = planes[p];
        Fvector to_centre;
        to_centre.sub(place.c, plane.point);
        for (const Fvector& corner : corners)
        {
            if (corner.dotproduct(plane.end) < 0.f)
                continue;
            const float gap = Fvector().add(to_centre, corner).dotproduct(plane.normal);
            const float into = -speed_at(corner).sub(plane.velocity).dotproduct(plane.normal);
            if (gap - _max(into, 0.f) * dt >= touch)
                continue;
            const float back = into > bounce_speed ? into * bounce : 0.f;
            contacts[total++] = {corner, &plane, mass_at(corner, plane.normal), back - _max(gap, 0.f) / dt, 0.f, {}};
            if (into > knock.speed)
                knock = {into, p, Fvector().add(place.c, corner)};
        }
    }

    for (u32 pass = 0; pass < iterations; ++pass)
    {
        for (u32 i = 0; i < total; ++i)
        {
            Contact& contact = contacts[i];
            const Plane& plane = *contact.plane;
            const float speed = speed_at(contact.arm).sub(plane.velocity).dotproduct(plane.normal);
            const float pressed =
                clampr(contact.pressed + contact.normal_mass * (contact.wanted - speed), 0.f, plane.strength);
            apply(contact.arm, Fvector().mul(plane.normal, pressed - contact.pressed));
            contact.pressed = pressed;

            Fvector slide = speed_at(contact.arm).sub(plane.velocity);
            slide.mad(plane.normal, -slide.dotproduct(plane.normal));
            const float slide_speed = slide.magnitude();
            if (slide_speed < EPS)
                continue;
            slide.div(slide_speed);
            Fvector rubbed;
            rubbed.mad(contact.rubbed, slide, -slide_speed * mass_at(contact.arm, slide));
            const float most = plane.friction * contact.pressed;
            if (const float length = rubbed.magnitude(); length > most)
                rubbed.mul(length > EPS_S ? most / length : 0.f);
            apply(contact.arm, Fvector().sub(rubbed, contact.rubbed));
            contact.rubbed = rubbed;
        }
    }

    if (total)
    {
        contact_time += dt;
        const float settle = 1.f + settle_growth * _max(contact_time - settle_after, 0.f);
        spin.mul(_max(1.f - spin_loss * settle * dt, 0.f));
        velocity.mul(_max(1.f - speed_loss * settle * dt, 0.f));
    }
    else
        contact_time = _max(contact_time - 4.f * dt, 0.f);

    place.c.mad(velocity, dt);
    if (const float angle = spin.magnitude() * dt; angle > EPS_S)
    {
        Fvector axis;
        axis.mul(spin, dt / angle);
        const float c = _cos(angle), s = _sin(angle);
        const auto turned = [&](const Fvector& v) {
            Fvector result;
            result.mul(v, c).mad(Fvector().crossproduct(axis, v), s).mad(axis, axis.dotproduct(v) * (1.f - c));
            return result;
        };
        place.i = turned(place.i).normalize();
        place.j = turned(place.j);
        place.j.mad(place.i, -place.i.dotproduct(place.j)).normalize();
        place.k.crossproduct(place.i, place.j);
    }
    // What nothing moves is not entered, however hard the step was.
    for (const Plane& plane : std::span(planes, _min(count, planes_max)))
    {
        if (plane.strength < flt_max)
            continue;
        float deep = 0.f;
        for (u32 i = 0; i < 8; ++i)
        {
            const Fvector corner = corner_of(i);
            if (corner.dotproduct(plane.end) >= 0.f)
                deep = _max(deep, Fvector().sub(plane.point, place.c).sub(corner).dotproduct(plane.normal));
        }
        place.c.mad(plane.normal, deep);
    }

    const bool still = total && velocity.square_magnitude() < _sqr(rest_speed) &&
        spin.square_magnitude() * half.square_magnitude() < _sqr(rest_edge_speed);
    still_time = still ? still_time + dt : 0.f;
    if (still_time > rest_after)
    {
        resting = true;
        velocity.set(0.f, 0.f, 0.f);
        spin.set(0.f, 0.f, 0.f);
    }
    return knock;
}
} // namespace debris
