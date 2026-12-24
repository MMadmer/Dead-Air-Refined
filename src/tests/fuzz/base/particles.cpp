// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The action lists of particles.xr and of a module's effects: read, and played for a second.
#include "../fuzz.h"

#include "xrParticles/particle_effect.h"

#include <bit>

namespace
{
void breeze(const Fvector&, Fvector& velocity) { velocity.set(2.f, 0.f, -1.f); }
bool floor_below(const Fvector& from, const Fvector& way, float length, bool, float& range, Fvector& normal)
{
    normal.set(0.f, 1.f, 0.f);
    range = way.y < 0.f ? -from.y / way.y : -1.f;
    return range >= 0.f && range <= length;
}
} // namespace

FUZZ(particle_actions)
{
    if (bytes.size() < 4)
        return;
    particles::Behaviour behaviour;
    behaviour.max_particles = bytes[0];
    behaviour.collision.on = behaviour.collision.deletes = bytes[1] & 1;
    behaviour.flipbook.plays = bytes[1] & 2;
    behaviour.flipbook.random_start = behaviour.flipbook.random_way = bytes[1] & 4;
    behaviour.flipbook.count = s8(bytes[2]);
    behaviour.flipbook.speed = float(s8(bytes[3]));
    string256 why;
    // The actions before a fault are kept, and played.
    behaviour.program.load(std::as_bytes(bytes.subspan(4)), why);

    particles::Effect effect;
    effect.set(behaviour);
    const particles::World world{&breeze, nullptr, nullptr, &floor_below};
    effect.play();
    // Particles for the actions to act on, whether or not one of them is a source.
    for (u32 i = 0; i < 5 && effect.room(); ++i)
    {
        particles::Particle particle{};
        particle.pos = particle.posB = {float(i), .2f, 0.f};
        particle.vel = {0.f, -1.f, 0.f};
        particle.size.set(1.f, 1.f);
        particle.color = u32(-1);
        particle.before = particle;
        effect.add(particle);
    }
    for (int step = 0; step < 30; ++step)
        effect.advance(particles::Effect::step_ms, world);
    effect.stop(false);
    effect.advance(particles::Effect::step_ms, world);
}
SEEDS(particle_actions)
{
    constexpr u32 kinds = 32;
    for (u32 kind = 0; kind < kinds; ++kind)
    {
        CMemoryWriter file;
        file.w_u32(0x0a030732);
        file.w_u32(1);
        for (const u32 word : {kind, 0u, kind})
            file.w_u32(word);
        for (int number = 0; number < 80; ++number)
            file.w_u32(number % 17 ? std::bit_cast<u32>(1.f) : 0);
        seeds.add(file);
    }
}
