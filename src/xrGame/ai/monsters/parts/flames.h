// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "ai/monsters/creature_part.h"
#include "xrEngine/Feel_Touch.h"

class CParticlesObject;

// Flames strike at the player out of the air around him, once the creature has found him near by (detection.h).
class Flames final : public CreaturePart
{
    enum class Stage : u8
    {
        Gathers,
        Burns,
        Over,
    };

    struct Flame
    {
        Fvector place;
        Fvector direction;
        CParticlesObject* particles; // of the one that burns
        ref_sound sound;
        u32 since;
        u32 struck_at;
        Stage stage;
    };

    struct Range
    {
        float least;
        float most;

        [[nodiscard]] float any() const { return ::Random.randF(least, most); }
    };

    ref_sound m_sound;
    shared_str m_particles_gather;
    shared_str m_particles_burn;
    shared_str m_particles_over;

    u32 m_gathers{}; // ms
    u32 m_burns{};
    float m_length{}; // m
    float m_power{}; // at its root
    u32 m_strikes_every{}; // ms

    u32 m_most{}; // at once
    u32 m_every{}; // ms, between two
    float m_reach{}; // m, from the creature to the player
    Range m_distance{}; // m, from him
    Range m_height{};

    xr_vector<Flame> m_flames;
    u32 m_last{};

public:
    using CreaturePart::CreaturePart;

    void load(pcstr section) override;
    void on_destroy() override;
    void update() override;

private:
    void go_on(Flame& flame);
    void enter(Flame& flame, Stage stage);
    void strike(Flame& flame);
    void light();
    bool find_place(Fvector& place) const;
};
