// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "particle_effect.h"

#include <atomic>

namespace particles
{
namespace
{
constexpr float frame_units = 255.f; // of Look::frame, a frame

// Random numbers of its own for every effect.
Sequence next_sequence()
{
    static std::atomic<u32> count{};
    const auto scrambled = [](u32 seed) {
        seed = (seed ^ seed >> 16) * 0x7feb352du;
        seed = (seed ^ seed >> 15) * 0x846ca68bu;
        return seed ^ seed >> 16;
    };
    const u32 number = count.fetch_add(2, std::memory_order_relaxed);
    return {scrambled(number + 1), scrambled(number + 2)};
}
} // namespace

Effect::Effect() : m_random(next_sequence())
{
    m_frame.identity();
    m_box.invalidate();
}

void Effect::set(const Behaviour& behaviour)
{
    m_behaviour = &behaviour;
    m_particles.clear();
    m_particles.reserve(behaviour.max_particles);
    m_state.resize(behaviour.program.state_size());
    behaviour.program.start(m_state.data());
    m_placed = true;
    m_playing = m_started = m_stopping = false;
    m_clock = 0;
    m_time_left = behaviour.time_limit;
    m_wind_age = -1.f;
    m_box.invalidate();
}

void Effect::play()
{
    m_playing = m_started = true;
    m_stopping = false;
    if (m_behaviour)
        m_behaviour->program.play(m_state.data());
}

void Effect::stop(bool deferred)
{
    if (m_behaviour)
        m_behaviour->program.stop(m_state.data());
    if (deferred)
        m_stopping = true;
    else
    {
        m_playing = false;
        m_particles.clear();
    }
}

void Effect::place(const Fmatrix& frame, const Fvector& velocity)
{
    m_frame = frame;
    m_velocity = velocity;
    m_placed = false;
}

void Effect::advance(u32 ms, const World& world)
{
    if (!m_behaviour || !m_playing)
        return;

    // What starts is there at once: its first step is taken, and shown from its beginning.
    m_clock = m_started ? step_ms : m_clock + ms;
    m_started = false;
    u32 steps = std::min(m_clock / step_ms, 3u);
    m_clock %= step_ms;
    for (; steps; --steps)
    {
        if (m_behaviour->limited && !m_stopping)
        {
            m_time_left -= step_seconds;
            if (m_time_left < 0.f)
            {
                m_time_left = m_behaviour->time_limit;
                stop(true);
                break;
            }
        }

        step(world);
        if (m_stopping && m_particles.empty())
        {
            m_playing = m_stopping = false;
            break;
        }
    }
}

void Effect::step(const World& world)
{
    if (!m_placed)
    {
        m_behaviour->program.place(m_state.data(), m_frame, m_velocity);
        m_placed = true;
    }

    for (Particle& m : m_particles)
        m.before = m;
    Step step{*this, m_random, world, step_seconds};
    m_behaviour->program.run(m_state.data(), step);
    if (m_behaviour->flipbook.plays)
        animate();
    if (m_behaviour->collision.on)
        collide(world);
    measure();
}

void Effect::add(const Particle& particle)
{
    if (!room())
        return;
    Particle& m = m_particles.emplace_back(particle);
    const auto& flipbook = m_behaviour->flipbook;
    if (flipbook.random_start)
        m.frame = u16(iFloor(float(m_random.below(flipbook.count)) * frame_units));
    if (flipbook.random_way && m_random.below(2))
        m.flags |= Particle::plays_backward;
    m.before = m;
    if (m_listener)
        m_listener->on_birth(m);
}

void Effect::kill(u32 index)
{
    if (m_listener)
        m_listener->on_death(m_particles[index], index);
    m_particles[index] = m_particles.back();
    m_particles.pop_back();
}

Vector Effect::wind(const Step& step)
{
    if (!step.world.wind || !(m_behaviour->wind_share > 0.f) || m_particles.empty())
        return {0.f, 0.f, 0.f};

    // A question to the world with a test for shelter: asked a few times a second, for the whole effect at once.
    m_wind_age += step.dt;
    if (m_wind_age < 0.f || m_wind_age > 0.33f)
    {
        m_wind_age = 0.f;
        step.world.wind(m_particles.front().pos, m_wind);
    }
    return m_wind * m_behaviour->wind_share;
}

bool Effect::stirred(const Step& step) const
{
    if (!step.world.stirred || !(m_behaviour->wind_share > 0.f) || m_particles.empty())
        return false;
    // (By the box of the last step: what was born since is at its source.)
    Fvector middle;
    float radius;
    m_box.getsphere(middle, radius);
    return step.world.stirred(middle, radius);
}

void Effect::animate()
{
    const auto& flipbook = m_behaviour->flipbook;
    const float moved = flipbook.speed * step_seconds;
    const float count = float(flipbook.count);
    for (Particle& m : m_particles)
    {
        float frame = float(m.frame) / frame_units + (m.flags & Particle::plays_backward ? -moved : moved);
        if (frame > count)
            frame -= count;
        if (frame < 0.f)
            frame += count;
        m.frame = u16(iFloor(frame * frame_units));
    }
}

void Effect::collide(const World& world)
{
    const auto& collision = m_behaviour->collision;
    for (u32 i = u32(m_particles.size()); i--;)
    {
        // The way of the step, and what is left of it after the first bounce.
        for (u32 bounce = 0; bounce < 2; ++bounce)
        {
            Particle& m = m_particles[i];
            Vector way = m.pos - m.posB;
            const float length = way.length();
            if (length < EPS)
            {
                m.pos = m.posB;
                break;
            }
            way = way / length;

            float range;
            Vector normal;
            if (!world.ray(m.posB, way, length, collision.objects, range, normal))
                break;
            if (collision.deletes)
            {
                kill(i);
                break;
            }
            const Vector into = normal * (m.vel * normal);
            const Vector along = m.vel - into;
            m.vel = (along.length2() <= collision.cutoffSqr ? along : along * collision.one_minus_friction) -
                into * collision.resilience;
            m.pos = m.posB + m.vel * step_seconds;
        }
    }
}

void Effect::measure()
{
    if (m_particles.empty())
        return;
    m_box.invalidate();
    float largest = 0.f;
    for (const Particle& m : m_particles)
    {
        m_box.modify(m.pos);
        m_box.modify(m.before.pos);
        largest = std::max({largest, m.size.x, m.size.y, m.before.size.x, m.before.size.y, m.depth});
    }
    m_box.grow(largest);
}

Look between(const Look& from, const Look& to, float share, s32 frames)
{
    Look look;
    look.pos = from.pos + (to.pos - from.pos) * share;
    look.rotation = from.rotation + (to.rotation - from.rotation) * share;
    look.size = {from.size.x + (to.size.x - from.size.x) * share, from.size.y + (to.size.y - from.size.y) * share};
    look.vel = from.vel + (to.vel - from.vel) * share;

    look.color = to.color;
    if (from.color != to.color)
    {
        const u32 part = u32(share * 256.f);
        const u32 a = (from.color & 0x00ff00ff) * (256 - part) + (to.color & 0x00ff00ff) * part;
        const u32 b = (from.color >> 8 & 0x00ff00ff) * (256 - part) + (to.color >> 8 & 0x00ff00ff) * part;
        look.color = (a >> 8 & 0x00ff00ff) | (b & 0xff00ff00);
    }

    // The short way round the flipbook.
    look.frame = to.frame;
    if (from.frame != to.frame)
    {
        const s32 whole = frames * s32(frame_units);
        s32 moved = s32(to.frame) - s32(from.frame);
        if (moved * 2 > whole)
            moved -= whole;
        else if (moved * 2 < -whole)
            moved += whole;
        s32 frame = s32(from.frame) + iFloor(float(moved) * share);
        if (frame < 0)
            frame += whole;
        else if (frame > whole)
            frame -= whole;
        look.frame = u16(frame);
    }
    return look;
}
} // namespace particles
