// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "base/combat/Ballistics.h"

namespace combat
{
namespace
{
constexpr float shortest_step = 1e-6f;

Fvector mad(const Fvector& a, const Fvector& b, float k) { return Fvector().mad(a, b, k); }
} // namespace

Fvector scatter(const Fvector& ahead, float dispersion, RandomStream& random)
{
    const float radius = _sqrt(-2.f * std::log(1.f - random.unit()));
    const float normal = radius * _cos(PI_MUL_2 * random.unit());
    // The deviation of the angle, as a share of the dispersion.
    const float deviation = 1.f / (g_flight->spread_deviations * g_flight->spread_narrowing);
    const float angle = clampr(normal * deviation * dispersion, -dispersion, dispersion);
    const float around = PI * random.unit();

    Fvector up, right;
    Fvector::generate_orthonormal_basis(ahead, up, right);
    const float aside = std::tan(angle);
    return mad(ahead, up, aside * _sin(around)).mad(right, aside * _cos(around)).normalize();
}

float Flight::fall_time() const { return drag > EPS ? _max(0.f, 1.f / drag - g_flight->fall_margin) : flt_max; }

Fvector Flight::acceleration(float time) const
{
    const Fvector down = {0.f, -gravity, 0.f};
    return time < fall_time() ? mad(mad(down, velocity, -drag), wind, drag) : down;
}

Fvector Flight::position(float time) const
{
    const float dragged = _min(time, fall_time()), falling = time - dragged;
    const Fvector a = acceleration(0.f);
    Fvector p = mad(origin, velocity, dragged).mad(a, dragged * dragged * .5f);
    if (falling > 0.f)
        p.mad(mad(velocity, a, dragged), falling).mad(acceleration(time), falling * falling * .5f);
    return p;
}

Fvector Flight::velocity_at(float time) const
{
    const float dragged = _min(time, fall_time()), falling = time - dragged;
    Fvector v = mad(velocity, acceleration(0.f), dragged);
    if (falling > 0.f)
        v.mad(acceleration(time), falling);
    return v;
}

float Chord::time_at(float distance) const
{
    const float root = _sqrt(_max(0.f, speed * speed + 2.f * acceleration * distance));
    const float along = speed + root;
    return along > EPS ? clampr(begin + 2.f * distance / along, begin, end) : end;
}

Chord chord(const Flight& flight, float begin, float end, float reach)
{
    const float fall = flight.fall_time();
    if (begin < fall - shortest_step)
        end = _min(end, fall);

    Chord c;
    c.from = flight.position(begin);
    c.begin = begin;
    const Fvector a = flight.acceleration(begin < fall - shortest_step ? begin : _max(begin, fall));
    const Fvector v = flight.velocity_at(begin);

    const auto reach_to = [&](float moment) {
        c.end = moment;
        c.direction.sub(flight.position(moment), c.from);
        c.length = c.direction.magnitude();
        if (c.length > EPS_S)
            c.direction.mul(1.f / c.length);
        else
            c.direction.normalize_safe(v);
        c.speed = v.dotproduct(c.direction);
        c.acceleration = a.dotproduct(c.direction);
    };

    reach_to(end);
    // A uniformly accelerated arc leaves its chord by an eighth of the acceleration across it times the time squared.
    const auto error = [&] {
        const float across = mad(a, c.direction, -c.acceleration).magnitude(), time = c.end - c.begin;
        return across * time * time * .125f;
    };
    const float most_error = g_flight->chord_error;
    while (error() > most_error && c.end - c.begin > shortest_step)
        reach_to(c.begin + (c.end - c.begin) * .5f);
    if (c.length > reach)
        reach_to(c.time_at(reach));
    return c;
}

float face_share(float armor_piercing, float resistance)
{
    if (armor_piercing <= EPS || armor_piercing < resistance)
        return 0.f;
    const float share = (armor_piercing - resistance) / armor_piercing;
    return share < EPS ? 0.f : share;
}

Strike strike(const Bullet& bullet, const Fvector& direction, float speed, const Fvector& normal, const Surface& surface,
    const BounceLoss& loss, RandomStream& random)
{
    Strike result{Outcome::passed, direction, speed, bullet.armor_piercing};
    if (surface.open())
        return result;

    const float share = face_share(bullet.armor_piercing, surface.resistance);
    if (bullet.beam && share > 0.f)
    {
        result.armor_piercing -= surface.resistance * bullet.beam_wear;
        return result;
    }

    if (bullet.may_bounce && surface.bounces)
    {
        const Fvector away = scatter(Fvector().reflect(direction, normal), g_strikes->bounce_spread * PI / 180.f, random);
        if (random.randF(g_strikes->bounce_along.x, g_strikes->bounce_along.y) < direction.dotproduct(away))
        {
            result.outcome = Outcome::bounced;
            result.direction = away;
            result.speed *= clampr(1.f - _abs(direction.dotproduct(normal)) * loss.straight, 0.f, loss.kept);
            return result;
        }
    }

    result.speed *= share;
    if (share <= 0.f)
        result.outcome = Outcome::stopped;
    return result;
}

Strike leave(const Bullet& bullet, const Strike& entry, float density, float thickness, const Surface& last)
{
    Strike result = entry;
    result.speed = _max(0.f, entry.speed - density * thickness);
    const float share = last.open() ? 1.f : face_share(entry.armor_piercing, last.resistance);
    if (!bullet.beam)
        result.speed *= share;
    else if (share <= 0.f)
        result.speed = 0.f;
    else if (!last.open())
        result.armor_piercing -= last.resistance * bullet.beam_wear;
    result.outcome = result.speed > 0.f ? Outcome::passed : Outcome::stopped;
    return result;
}

Fvector bend(const Fvector& direction, float speed_before, float speed_after, RandomStream& random)
{
    if (speed_before <= EPS)
        return direction;
    const float lost = clampr(1.f - speed_after / speed_before, 0.f, 1.f);
    const float aside = std::tan(g_strikes->bend_most * PI / 180.f * lost) * random.unit();
    const float height = _cos(PI * random.unit()), around = PI_MUL_2 * random.unit();
    const float radius = _sqrt(1.f - height * height);
    return mad(direction, Fvector{radius * _cos(around), radius * _sin(around), height}, aside).normalize();
}
} // namespace combat
