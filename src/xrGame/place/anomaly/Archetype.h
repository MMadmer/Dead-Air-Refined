// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "place/anomaly/Cycle.h"
#include "place/anomaly/Force.h"
#include "Common/world/HitType.h"

#include <memory>
#include <optional>
#include <string_view>
#include <variant>

class CInifile;

namespace anomaly
{
struct ParticlesEmitter
{
    shared_str name;
};

struct SoundEmitter
{
    shared_str name;
};

struct Beam
{
    float quality{ 1.f };
    float intensity{ 1.f };
    float distance{ 1.f };
};

// A light that burns as long as its emitter lives.
struct GlowEmitter
{
    shared_str track; // of colours; without one it is of the colour below
    Fcolor color{ 1.f, 1.f, 1.f, 1.f };
    float range{};
    float range_spread{ 0.25f };
    bool shadow{ true };
    bool volumetric{};
    bool wide{}; // with a fainter light round it, which stands for what the walls throw back
    std::optional<bool> fire; // it flickers as an open fire does; the class of the zone says when the section does not
    float fire_size{ 0.6f }; // m, the bed of that fire: it sets how fast the flame puffs
    Beam beam;
};

// A light that is brightest at once and fades.
struct FlashEmitter
{
    Fcolor color{ 1.f, 1.f, 1.f, 1.f };
    float range{};
    float time{}; // s
    bool shadow{};
    bool volumetric{};
    Beam beam;
};

// The wind of the whole place rises and falls.
struct WindEmitter
{
    float power{};
    u32 rise{}; // ms
    u32 fall{};
};

// A ring of air pushed out of the anomaly.
struct BlastEmitter
{
    float power{};
};

// The model of the anomaly strikes: over its motion of rest it plays the one of an attack.
struct MotionEmitter
{
};

// One thing an anomaly is seen, heard or felt in the air by. It lives in its phases from the moment `from` to the moment
// `till`; one without the latter is set off at the first and ends by itself.
struct Emitter
{
    std::variant<ParticlesEmitter, SoundEmitter, GlowEmitter, FlashEmitter, WindEmitter, BlastEmitter, MotionEmitter> what;
    Phases phases{};
    u32 from{};
    std::optional<u32> till;
    Fvector offset{}; // from the middle of the anomaly along the axes of the world
};

using EmitterList = xr_vector<Emitter>;

// The particles on a body, by its size.
struct BodyParticles
{
    shared_str small, big;

    const shared_str& of(bool is_small) const { return is_small ? small : big; }
};

// How a blowout throws out an artefact the anomaly holds.
struct Births
{
    float chance{}; // of one blowout
    float push{};
    float height{};
    shared_str particles;
    shared_str sound;
};

// What an anomaly is: all its section says to every anomaly, read once and shared by those of the section. What a class of
// anomalies does to a body has a definition of its own (Kernels.h).
struct Archetype
{
    // Whose radius is less is a small body.
    static constexpr float small_body = 0.6f;

    Archetype(const CInifile& ini, const shared_str& section);

    std::optional<Force> force; // in place of the one its class has
    Lengths lengths{};
    u32 burst{}; // the moment of the blowout when it strikes
    bool once{}; // and no more after the first

    // Bodies it does not answer.
    bool ignores_dead{}; // and things
    bool ignores_alive{};
    bool ignores_small{};
    bool ignores_big{};
    bool ignores_artefacts{};
    // ms in the anomaly after which it no more answers one that is not alive, and no more shows it by particles.
    u32 answers_for{ endless };
    u32 answers_small_for{ endless };
    u32 marks_for{ endless };

    ALife::EHitType hit_type{ ALife::eHitTypeWound };
    std::optional<float> power; // in place of the one the level gives
    float attenuation{ 1.f };
    float reach{ 1.f }; // of the radius of its shape
    float impulse{ 1.f }; // of the power, for a kilogram
    std::optional<float> steady_power; // given at every step of a cycle

    // An anomaly on the level goes on with the list it began with when the settings are read again.
    std::shared_ptr<const EmitterList> emitters;
    std::optional<float> air; // how strongly its blowout moves the air, when it does

    BodyParticles entrance, strike, marks;
    bool marks_stay{}; // on all but the player
    shared_str entrance_sound, strike_sound;
    shared_str bolt_particles; // all over its shape as a bolt flies in

    shared_str screen_effect; // the section
    bool blurs_far{}; // while the player is inside

    std::optional<Births> births;

    // For the evaluators of the creatures.
    u32 anomaly_type{};
    u32 weapon_type{ u32(-1) };
};

// The word a section calls a phase by.
pcstr name_of(Phase phase);
// Count for a word that is none.
Phase phase_by_name(std::string_view name);
} // namespace anomaly
