// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "combat/Ballistics.h"

namespace combat
{
namespace
{
// The fall begins this much before the drag would have eaten the whole first speed, in seconds.
constexpr float fall_margin = 0.1f;
// The deviation of a shot's angle, as a share of the weapon's dispersion.
constexpr float spread_deviation = 1.f / (3.f * 0.7975f);
constexpr float shortest_step = 1e-6f;
constexpr float bounce_spread = 10.f * PI / 180.f;
constexpr float bounce_low = 0.5f;
constexpr float bounce_high = 0.8f;
// The widest bend, of a bullet that has lost all its speed.
constexpr float bend_limit = 4.f * PI / 180.f;

Fvector mad(const Fvector& a, const Fvector& b, float k) { return Fvector().mad(a, b, k); }
} // namespace

RandomStream::RandomStream(u64 seed, u64 stream) : m_step(stream << 1 | 1)
{
    next();
    m_state += seed;
    next();
}

u32 RandomStream::next()
{
    const u64 old = m_state;
    m_state = old * 6364136223846793005ull + m_step;
    const u32 mixed = u32(((old >> 18) ^ old) >> 27);
    return std::rotr(mixed, int(old >> 59));
}

Fvector scatter(const Fvector& ahead, float dispersion, RandomStream& random)
{
    const float radius = _sqrt(-2.f * std::log(1.f - random.unit()));
    const float normal = radius * _cos(PI_MUL_2 * random.unit());
    const float angle = clampr(normal * spread_deviation * dispersion, -dispersion, dispersion);
    const float around = PI * random.unit();

    Fvector up, right;
    Fvector::generate_orthonormal_basis(ahead, up, right);
    const float aside = std::tan(angle);
    return mad(ahead, up, aside * _sin(around)).mad(right, aside * _cos(around)).normalize();
}

float Flight::fall_time() const { return drag > EPS ? _max(0.f, 1.f / drag - fall_margin) : flt_max; }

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
    while (error() > chord_error && c.end - c.begin > shortest_step)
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
        const Fvector away = scatter(Fvector().reflect(direction, normal), bounce_spread, random);
        if (random.range(bounce_low, bounce_high) < direction.dotproduct(away))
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
    const float aside = std::tan(bend_limit * lost) * random.unit();
    const float height = _cos(PI * random.unit()), around = PI_MUL_2 * random.unit();
    const float radius = _sqrt(1.f - height * height);
    return mad(direction, Fvector{radius * _cos(around), radius * _sin(around), height}, aside).normalize();
}

int solid_exit(const Face* faces, int count)
{
    int inside = 1;
    for (int i = 0; i < count; ++i)
    {
        if (faces[i].entering)
        {
            ++inside;
            continue;
        }
        // The next solid begins where this one ends: the two are one.
        if (inside == 1 && i + 1 < count && faces[i + 1].entering && faces[i + 1].distance - faces[i].distance < one_place)
        {
            ++i;
            continue;
        }
        if (--inside == 0)
            return i;
    }
    return -1;
}
} // namespace combat
