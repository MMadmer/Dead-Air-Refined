// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// One playing effect: its particles, moved in steps of a fixed length by the program of its definition. An effect is
// run by one thread at a time and shares nothing that changes with another.
#pragma once

#include "particle_program.h"

#include "xrCore/_fbox.h"

namespace particles
{
// What the simulation asks of the world around it, answered from any thread.
struct World
{
    // The weather's wind at a place, m/s, as far as it reaches it.
    void (*wind)(const Fvector& at, Fvector& velocity);
    // What a blast, a rotor or an anomaly moves the air there by, m/s; and whether any does within a radius.
    void (*stir)(const Fvector& at, Fvector& velocity);
    bool (*stirred)(const Fvector& at, float radius);
    // The first surface on a way: how far it is, and its normal.
    bool (*ray)(const Fvector& from, const Fvector& way, float length, bool objects, float& range, Fvector& normal);
};

// What the definition of an effect says of its particles. Shared by its effects and unchanged while they play.
struct Behaviour
{
    EffectProgram program;
    u32 max_particles{};
    float wind_share{}; // of the wind they drift in, 0..1
    float time_limit{}; // seconds; none when negative or 0 and not `limited`
    bool limited{};

    // The frames of a texture they run through.
    struct
    {
        s32 count{};
        float speed{}; // frames a second
        bool plays{}, random_start{}, random_way{};
    } flipbook;

    struct
    {
        bool on{}, objects{}, deletes{};
        float one_minus_friction{1.f}, resilience{}, cutoffSqr{};
    } collision;
};

// Told of every particle that comes and goes, inside the step.
class Listener
{
public:
    // The particle has just become the last one.
    virtual void on_birth(const Particle& particle) = 0;
    // The particle is about to go; the last one then takes its place.
    virtual void on_death(const Particle& particle, u32 index) = 0;

protected:
    ~Listener() = default;
};

class Effect
{
public:
    static constexpr u32 step_ms = 33;
    static constexpr float step_seconds = float(step_ms) / 1000.f;

private:
    const Behaviour* m_behaviour{};
    Listener* m_listener{};
    xr_vector<Particle> m_particles;
    xr_vector<std::byte> m_state;
    Sequence m_random;

    Fmatrix m_frame;
    Fvector m_velocity{};
    bool m_placed{true}; // the state is where m_frame is

    bool m_playing{};
    bool m_started{}; // and has not stepped since
    bool m_stopping{};
    u32 m_clock{}; // milliseconds since the last step
    float m_time_left{};

    Vector m_wind;
    float m_wind_age{-1.f};

    Fbox m_box;

    void step(const World& world);
    void animate();
    void collide(const World& world);
    void measure();

public:
    Effect();
    Effect(const Effect&) = delete;
    Effect& operator=(const Effect&) = delete;

    // Becomes an effect of a definition, without particles and not playing.
    void set(const Behaviour& behaviour);
    void set_listener(Listener* listener) { m_listener = listener; }
    void set_random(const Sequence& random) { m_random = random; }

    void play();
    // Emits no more: a deferred stop lets the particles there are live out their lives.
    void stop(bool deferred);
    bool playing() const { return m_playing; }

    // Where the effect is and how fast it moves: what the coming steps emit from and turn around.
    void place(const Fmatrix& frame, const Fvector& velocity);

    // Lets time pass. More than three steps at once are not made up for.
    void advance(u32 ms, const World& world);

    std::span<const Particle> particles() const { return m_particles; }
    // How far the present is from the step before the last toward the last one, 0..1.
    float between_steps() const { return float(m_clock) / float(step_ms); }
    // Around the particles, wherever they are drawn until the next step.
    const Fbox& box() const { return m_box; }

    // For the actions.
    std::span<Particle> all() { return m_particles; }
    u32 room() const { return m_behaviour->max_particles - u32(m_particles.size()); }
    void add(const Particle& particle);
    void kill(u32 index);
    // The wind they all drift in, m/s.
    Vector wind(const Step& step);
    // Whether something stirs the air among them, and then what of it moves each is asked of the world.
    bool stirred(const Step& step) const;
    float wind_share() const { return m_behaviour->wind_share; }
};

// A look on the way from one step to the next; `frames` is the length of the flipbook.
Look between(const Look& from, const Look& to, float share, s32 frames);
} // namespace particles
