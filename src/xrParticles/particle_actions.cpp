// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "particle_actions.h"

#include "noise.h"
#include "particle_effect.h"

namespace particles
{
namespace
{
constexpr float one_over_sqrt_2pi = 1.f / 2.506628274631000502415765284811045253006f;

// How far an action works: a list writes 1e16 and more for "everywhere".
float reach(float distance) { return distance < 1.0e16f ? distance : type_max<float>; }

// A flat domain a particle may go through: a plane, a triangle, a rectangle or a disc.
class Surface
{
    const Domain& m_domain;
    const float m_distance;
    Vector m_along_u, m_along_v; // a point's place on the surface in its u and v

public:
    struct Crossing
    {
        float time; // at the particle's velocity
        Vector offset; // from the domain's origin
    };

    explicit Surface(const Domain& domain)
        : m_domain(domain), m_distance(domain.shape == Shape::Disc ? domain.radius1Sqr : domain.radius1)
    {
        if (domain.shape != Shape::Triangle && domain.shape != Shape::Rectangle)
            return;
        const Vector& u = domain.u;
        const Vector& v = domain.v;
        const Vector w = u ^ v;
        const float det = 1 / (w.z * u.x * v.y - w.z * u.y * v.x - u.z * w.x * v.y - u.x * v.z * w.y + v.z * w.x * u.y +
            u.z * v.x * w.y);
        m_along_u = (v ^ w) * det;
        m_along_v = (u ^ w) * -det;
    }

    bool crossed(const Particle& m, const Vector& way, Crossing& at) const
    {
        const float here = m.pos * m_domain.p2 + m_distance;
        const float there = (m.pos + way) * m_domain.p2 + m_distance;
        if (here * there >= 0)
            return false;

        at.time = -here / (m_domain.p2 * m.vel);
        at.offset = m.pos + m.vel * at.time - m_domain.p1;
        switch (m_domain.shape)
        {
        case Shape::Disc:
        {
            const float r2 = at.offset.length2();
            return !(r2 > _sqr(m_domain.radius1) || r2 < _sqr(m_domain.radius2));
        }
        case Shape::Triangle:
        case Shape::Rectangle:
        {
            const float u = at.offset * m_along_u;
            const float v = at.offset * m_along_v;
            return !(u < 0 || v < 0 || (m_domain.shape == Shape::Triangle ? u + v > 1 : u > 1 || v > 1));
        }
        default: return true;
        }
    }

    // From a crossing to the nearest edge.
    Vector to_edge(const Vector& offset) const
    {
        const Domain& d = m_domain;
        if (d.shape == Shape::Disc)
            return offset;

        const auto to_line = [](const Vector& along, const Vector& from) { return along * (along * from) - from; };
        const Vector u = d.u / d.radius1Sqr;
        const Vector to_u = to_line(u, offset);
        const Vector to_v = to_line(d.v / d.radius2Sqr, offset);
        Vector to_far;
        if (d.shape == Shape::Triangle)
        {
            Vector far_edge = d.v - d.u;
            far_edge.normalize_safe();
            to_far = to_line(far_edge, offset - d.u);
        }
        else
            to_far = to_line(u, d.u + d.v - offset);

        const float u2 = to_u.length2(), v2 = to_v.length2(), far2 = to_far.length2();
        return u2 <= v2 && u2 <= far2 ? to_u : v2 <= far2 ? to_v : to_far;
    }
};

// Turns the velocity toward `way`, the more the nearer the danger; the speed stays.
void swerve(Particle& m, const Vector& way, float strength)
{
    const float speed = m.vel.length();
    const Vector turned = way * strength + m.vel / speed;
    m.vel = turned * (speed / turned.length());
}

void reflect(Particle& m, const Vector& normal, const Bounce& a)
{
    const Vector into = normal * (m.vel * normal);
    const Vector along = m.vel - into;
    m.vel = (along.length2() <= a.cutoffSqr ? along : along * a.one_minus_friction) - into * a.resilience;
}
} // namespace

void Avoid::run(const State& s, Step& step) const
{
    const float strength = magnitude * step.dt;

    switch (s.shape)
    {
    case Shape::Plane:
    {
        const float nearest = reach(look_ahead);
        for (Particle& m : step.effect.all())
        {
            const float distance = m.pos * s.p2 + s.radius1;
            if (distance < nearest)
                swerve(m, s.p2, strength / (distance * distance + epsilon));
        }
        break;
    }
    case Shape::Triangle:
    case Shape::Rectangle:
    case Shape::Disc:
    {
        const Surface surface(s);
        for (Particle& m : step.effect.all())
        {
            Surface::Crossing at;
            if (!surface.crossed(m, m.vel * step.dt * look_ahead, at))
                continue;
            Vector way = surface.to_edge(at.offset);
            way.normalize_safe();
            swerve(m, way, strength / (at.time * at.time + epsilon));
        }
        break;
    }
    case Shape::Sphere:
    {
        const float r2 = s.radius1 * s.radius1;
        for (Particle& m : step.effect.all())
        {
            // Where its way enters the sphere, if it does and soon enough.
            const float speed = m.vel.length();
            const Vector way = m.vel / speed;
            const Vector to_center = s.p1 - m.pos;
            const float nearest = to_center * way;
            const float half_chord2 = r2 - to_center * to_center + nearest * nearest;
            if (half_chord2 < 0)
                continue;
            const float distance = nearest - _sqrt(half_chord2);
            if (distance < 0 || distance > speed * look_ahead)
                continue;

            Vector across = way ^ to_center;
            across.normalize_safe();
            swerve(m, way ^ across, strength / (distance * distance + epsilon));
        }
        break;
    }
    default: break;
    }
}

void Bounce::run(const State& s, Step& step) const
{
    switch (s.shape)
    {
    case Shape::Plane:
    case Shape::Triangle:
    case Shape::Rectangle:
    case Shape::Disc:
    {
        const Surface surface(s);
        for (Particle& m : step.effect.all())
        {
            Surface::Crossing at;
            if (surface.crossed(m, m.vel * step.dt, at))
                reflect(m, s.p2, *this);
        }
        break;
    }
    case Shape::Sphere:
    {
        for (Particle& m : step.effect.all())
        {
            if (!s.contains(m.pos + m.vel * step.dt, step.random))
                continue;
            Vector normal = m.pos - s.p1;
            normal.normalize_safe();
            if (!s.contains(m.pos, step.random))
            {
                reflect(m, normal, *this);
                continue;
            }
            // One that is inside already is let out and kept from turning deeper in.
            const float speed = m.vel * normal;
            if (speed < 0)
            {
                const Vector into = normal * speed;
                m.vel = m.vel - into - into;
            }
        }
        break;
    }
    default: break;
    }
}

void CopyVertexB::run(Step& step) const
{
    if (!copy_pos)
        return;
    for (Particle& m : step.effect.all())
        m.posB = m.pos;
}

void Damping::run(Step& step) const
{
    const Vector one(1.f, 1.f, 1.f);
    const Vector scale = one - (one - damping) * step.dt;
    for (Particle& m : step.effect.all())
    {
        const float speed2 = m.vel.length2();
        if (speed2 >= lowSqr && speed2 <= highSqr)
            m.vel = {m.vel.x * scale.x, m.vel.y * scale.y, m.vel.z * scale.z};
    }
}

void Explosion::run(State& s, Step& step) const
{
    const float radius = velocity * s.age;
    const float strength = magnitude * step.dt;
    const float one_over_sigma = 1.0f / stdev;
    const float in_exp = -0.5f * _sqr(one_over_sigma);
    const float out_exp = one_over_sqrt_2pi * one_over_sigma;
    for (Particle& m : step.effect.all())
    {
        const Vector way = m.pos - s.center;
        const float distance2 = way.length2();
        const float distance = _sqrt(distance2);
        const float push = expf(_sqr(radius - distance) * in_exp) * out_exp;
        m.vel += way * (push * strength / ((distance + EPS) * (distance2 + epsilon)));
    }
    s.age += step.dt;
}

void Follow::run(Step& step) const
{
    const float strength = magnitude * step.dt;
    const float reach2 = reach(max_radius * max_radius);
    const std::span<Particle> all = step.effect.all();
    for (size_t i = 1; i < all.size(); ++i)
    {
        const Vector to = all[i].pos - all[i - 1].pos;
        const float distance2 = to.length2();
        if (distance2 < reach2)
            all[i - 1].vel += to * (strength / (_sqrt(distance2) * (distance2 + epsilon)));
    }
}

void Gravitate::run(Step& step) const
{
    const float strength = magnitude * step.dt;
    const float reach2 = reach(max_radius * max_radius);
    const std::span<Particle> all = step.effect.all();
    for (size_t i = 0; i < all.size(); ++i)
    {
        for (size_t j = i + 1; j < all.size(); ++j)
        {
            const Vector to = all[j].pos - all[i].pos;
            const float distance2 = to.length2() + EPS_S;
            if (distance2 >= reach2)
                continue;
            const Vector pull = to * (strength / (_sqrt(distance2) * (distance2 + epsilon)));
            all[i].vel += pull;
            all[j].vel -= pull;
        }
    }
}

void Gravity::run(Step& step) const
{
    const Vector pull = direction * step.dt;
    for (Particle& m : step.effect.all())
        m.vel += pull;
}

void Jet::run(const State& s, Step& step) const
{
    const float strength = magnitude * step.dt;
    const float reach2 = reach(max_radius * max_radius);
    for (Particle& m : step.effect.all())
    {
        const float distance2 = (m.pos - s.center).length2();
        if (distance2 < reach2)
            m.vel += s.acceleration.generate(step.random) * (strength / (distance2 + epsilon));
    }
}

void KillOld::run(Step& step) const
{
    step.life = age_limit;
    const bool young = kill_less_than != 0;
    for (u32 i = u32(step.effect.all().size()); i--;)
    {
        if ((step.effect.all()[i].age < age_limit) == young)
            step.effect.kill(i);
    }
}

void MatchVelocity::run(Step& step) const
{
    const float strength = magnitude * step.dt;
    const float reach2 = reach(max_radius * max_radius);
    const std::span<Particle> all = step.effect.all();
    for (size_t i = 0; i < all.size(); ++i)
    {
        for (size_t j = i + 1; j < all.size(); ++j)
        {
            const float distance2 = (all[j].pos - all[i].pos).length2();
            if (distance2 >= reach2)
                continue;
            const Vector share = all[j].vel * (strength / (distance2 + epsilon));
            all[i].vel += share;
            all[j].vel -= share;
        }
    }
}

void Move::run(Step& step) const
{
    // The wind takes over the horizontal velocity at a rate set by the particle's size: a wide puff follows the air
    // slowly, a small spark at once, never within one step. The weather's wind is one for the whole effect; what a local
    // source stirs is asked at every particle, and it lifts and presses down besides.
    const Vector wind = step.effect.wind(step);
    const bool stirred = step.effect.stirred(step);
    const bool windy = wind.square_magnitude() > 0.01f;
    const float quickest = windy || stirred ? 1.f - expf(-step.dt * 20.f) : 0.f;
    for (Particle& m : step.effect.all())
    {
        Vector air = wind;
        bool blown = windy;
        if (stirred)
        {
            Vector stir;
            step.world.stir(m.pos, stir);
            air += stir * step.effect.wind_share();
            blown = air.square_magnitude() > 0.01f;
        }
        if (blown)
        {
            const float size = (m.size.x + m.size.y) * 0.5f;
            const float k = size > 0.05f ? 1.f - expf(-step.dt * std::min(1.f / size, 20.f)) : quickest;
            m.vel.x += (air.x - m.vel.x) * k;
            m.vel.z += (air.z - m.vel.z) * k;
        }
        m.age += step.dt;
        m.posB = m.pos;
        m.pos += m.vel * step.dt;
        if (stirred)
            m.pos.y += air.y * step.dt;
    }
}

void OrbitLine::run(const State& s, Step& step) const
{
    const float strength = magnitude * step.dt;
    const float reach2 = reach(max_radius * max_radius);
    for (Particle& m : step.effect.all())
    {
        const Vector from = m.pos - s.point;
        const Vector into = s.axis * (from * s.axis) - from; // to the nearest point of the line
        const float distance2 = into.length2();
        if (distance2 < reach2)
            m.vel += into * (strength / (_sqrt(distance2) + (distance2 + epsilon)));
    }
}

void OrbitPoint::run(const State& center_now, Step& step) const
{
    const float strength = magnitude * step.dt;
    const float reach2 = reach(max_radius * max_radius);
    for (Particle& m : step.effect.all())
    {
        const Vector to = center_now - m.pos;
        const float distance2 = to.length2();
        if (distance2 < reach2)
            m.vel += to * (strength / (_sqrt(distance2) + (distance2 + epsilon)));
    }
}

void RandomAccel::run(const State& s, Step& step) const
{
    for (Particle& m : step.effect.all())
        m.vel += s.generate(step.random) * step.dt;
}

void RandomDisplace::run(const State& s, Step& step) const
{
    for (Particle& m : step.effect.all())
        m.pos += s.generate(step.random) * step.dt;
}

void RandomVelocity::run(const State& s, Step& step) const
{
    for (Particle& m : step.effect.all())
        m.vel = s.generate(step.random);
}

void Restore::run(State& left, Step& step) const
{
    if (left <= 0)
    {
        for (Particle& m : step.effect.all())
        {
            m.pos = m.posB;
            m.vel = {0.f, 0.f, 0.f};
        }
    }
    else
    {
        // The velocity that ends at rest at posB when the time is up.
        const float t = left;
        const float dt = step.dt;
        const float two_dt = dt * 2.0f / (t * t);
        const float three_dt2 = dt * dt * 3.0f / (t * t * t);
        for (Particle& m : step.effect.all())
        {
            const auto axis = [&](float& vel, float pos, float home) {
                const float b = (-2 * t * vel + 3 * home - 3 * pos) * two_dt;
                const float a = (t * vel - home - home + pos + pos) * three_dt2;
                vel += a + b;
            };
            axis(m.vel.x, m.pos.x, m.posB.x);
            axis(m.vel.y, m.pos.y, m.posB.y);
            axis(m.vel.z, m.pos.z, m.posB.z);
        }
    }
    left -= step.dt;
}

void Sink::run(const State& s, Step& step) const
{
    const bool inside = kill_inside != 0;
    for (u32 i = u32(step.effect.all().size()); i--;)
    {
        if (s.contains(step.effect.all()[i].pos, step.random) == inside)
            step.effect.kill(i);
    }
}

void SinkVelocity::run(const State& s, Step& step) const
{
    const bool inside = kill_inside != 0;
    for (u32 i = u32(step.effect.all().size()); i--;)
    {
        if (s.contains(step.effect.all()[i].vel, step.random) == inside)
            step.effect.kill(i);
    }
}

void Source::run(const State& s, Step& step) const
{
    if (s.silent)
        return;

    // The part of a particle a step is short of comes as a chance of a whole one.
    const float due = rate * step.dt;
    s32 count = s32(floorf(due));
    if (step.random.unit() < due - float(count))
        ++count;
    count = std::min(count, s32(step.effect.room()));

    for (s32 i = 0; i < count; ++i)
    {
        Particle m;
        m.pos = m.posB = s.position.generate(step.random);
        const Vector extent = size.generate(step.random);
        const bool single = (flags & Action::single_size) != 0;
        m.size = {extent.x, single ? extent.x : extent.y};
        m.depth = single ? extent.x : extent.z;
        m.rotation = rotation.generate(step.random).x;
        m.vel = s.velocity.generate(step.random) + s.parent_velocity;
        const Vector tint = color.generate(step.random);
        m.color = color_argb_f(alpha, tint.x, tint.y, tint.z);
        m.age = age + step.random.normal(age_sigma);
        m.frame = 0;
        m.flags = 0;
        step.effect.add(m);
    }
}

void SpeedLimit::run(Step& step) const
{
    const float min2 = min_speed * min_speed;
    const float max2 = max_speed * max_speed;
    for (Particle& m : step.effect.all())
    {
        const float speed2 = m.vel.length2();
        if (speed2 < min2 && speed2)
            m.vel *= min_speed / _sqrt(speed2);
        else if (speed2 > max2)
            m.vel *= max_speed / _sqrt(speed2);
    }
}

void TargetColor::run(Step& step) const
{
    const float share = scale * step.dt;
    const float first = from * step.life, last = to * step.life;
    for (Particle& m : step.effect.all())
    {
        if (m.age < first || m.age > last)
            continue;
        const Fcolor c(m.color);
        m.color = color_argb_f(c.a + (alpha - c.a) * share, c.r + (color.x - c.r) * share, c.g + (color.y - c.g) * share,
            c.b + (color.z - c.b) * share);
    }
}

void TargetSize::run(Step& step) const
{
    const Vector share = scale * step.dt;
    for (Particle& m : step.effect.all())
    {
        m.size.x += (size.x - m.size.x) * share.x;
        m.size.y += (size.y - m.size.y) * share.y;
        m.depth += (size.z - m.depth) * share.z;
    }
}

void TargetRotate::run(Step& step) const
{
    const float share = scale * step.dt;
    const float target = _abs(rotation.x);
    for (Particle& m : step.effect.all())
        m.rotation += (target - _abs(m.rotation)) * (m.rotation >= 0.f ? share : -share);
}

void TargetVelocity::run(const State& target, Step& step) const
{
    const float share = scale * step.dt;
    for (Particle& m : step.effect.all())
        m.vel += (target - m.vel) * share;
}

void Vortex::run(const State& s, Step& step) const
{
    const float strength = magnitude * step.dt;
    const float reach2 = reach(max_radius * max_radius);
    for (Particle& m : step.effect.all())
    {
        const Vector offset = m.pos - s.center;
        const float distance2 = offset.length2();
        if (distance2 > reach2)
            continue;

        // Around the axis, in the frame of the parts of the offset along it, across it and across both.
        const float distance = _sqrt(distance2);
        const Vector way = offset / distance;
        const Vector along = s.axis * (way * s.axis);
        const Vector across = way - along;
        const Vector third = s.axis ^ across;
        const float angle = strength / (distance2 + epsilon);
        m.pos = (across * _cos(angle) + third * _sin(angle) + along) * distance + s.center;
    }
}

void Turbulence::run(State& age, Step& step) const
{
    age += step.dt;
    const std::span<Particle> all = step.effect.all();
    if (all.empty())
        return;

    // Down the slope of the noise at the particle's place; the speed stays.
    const Noise& noise = Noise::shared();
    for (Particle& m : all)
    {
        const Vector at = m.pos + offset * age;
        const float here = noise.fractal_sum(at, frequency, octaves);
        const Vector slope(noise.fractal_sum({at.x + epsilon, at.y, at.z}, frequency, octaves) - here,
            noise.fractal_sum({at.x, at.y + epsilon, at.z}, frequency, octaves) - here,
            noise.fractal_sum({at.x, at.y, at.z + epsilon}, frequency, octaves) - here);
        const float speed = m.vel.length();
        m.vel += slope * magnitude;
        m.vel *= speed / m.vel.length();
    }
}

void Scatter::run(const State& center_now, Step& step) const
{
    const float strength = magnitude * step.dt;
    const float reach2 = reach(max_radius * max_radius);
    for (Particle& m : step.effect.all())
    {
        const Vector from = m.pos - center_now;
        const float distance2 = from.length2();
        if (distance2 < reach2)
            m.vel += from / _sqrt(distance2) * (strength / (distance2 + epsilon));
    }
}
} // namespace particles
