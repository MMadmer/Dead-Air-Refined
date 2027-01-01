// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SoundAcoustics.h"

#include "xrCore/_random.h"

#include <array>

class SoundGeometry;
class SoundRoutes;

// The way of one sound to the listener: through what stands between them, and round it. It is looked for again and
// again, a little each time: a way round that is found is kept while it is open and drawn tighter, and others are
// tried beside it; where there is no easy one, the ways through the rooms between are asked.
class SoundPath
{
public:
    // Where a look goes from and to.
    struct Ends
    {
        Fvector listener{}, source{};
        float size{}; // of the source, the radius in metres
        bool wind{};  // has a say in what is heard: what is over the way and under it is asked too
    };

    SoundPath() = default;
    explicit SoundPath(u32 seed) : m_random(seed, 0x50617468) {}

    // Ways round that one look tries, and the first look of a sound.
    [[nodiscard]] static u32 usual_tries();
    [[nodiscard]] static u32 first_tries();

    [[nodiscard]] bool looked() const { return m_looked; }
    void look(const SoundGeometry& geometry, const SoundRoutes* routes, const Ends& ends, u32 tries);
    // Of a sound that is to wait for its first look: what the straight way takes, by one ray. The look is glided to from
    // there.
    void glance(const SoundGeometry& geometry, const Ends& ends);
    // Glides to what the last look found; to what the first one found it does not glide.
    void follow(float dt);
    // The next look is the first again.
    void forget() { m_looked = m_followed = false; }

    // What the sound loses on its way, the farther way round among it, and is heard to come from.
    [[nodiscard]] const SoundBands& loss() const { return m_loss; }
    [[nodiscard]] Fvector direction(const Fvector& straight) const;

    // The straight way as the wind finds it, once a look has asked. A sound that is out of hearing keeps what is known.
    [[nodiscard]] bool in_the_wind_known() const { return m_wind_known; }
    [[nodiscard]] const SoundWind::Way& in_the_wind() const { return m_wind; }

private:
    // A way round by two corners, one on either side of what stands in between.
    struct Round
    {
        Fvector near_corner{}, far_corner{};
        float length{}; // of the whole way
        bool found{};
    };

    Pcg32 m_random{ 1 };
    bool m_looked{}, m_followed{};
    SoundBands m_through; // the energy that comes straight, over the last looks
    float m_straight{}; // of it, what would come if the walls took all they take
    Round m_round;
    SoundBands m_rooms; // the energy that comes through the rooms between, over the last looks
    Fvector m_rooms_corner{};

    SoundBands m_aim, m_loss;       // decibels
    Fvector m_turn_aim{}, m_turn{}; // from where the sound is to where it is heard from, for a source a metre away

    // Places in a row along the straight way, asked in turns: how high over the ground each is, below zero under a roof
    // or in the ground.
    static constexpr u32 PLACES = 8;
    std::array<float, PLACES> m_heights{};
    u32 m_next_place{};
    bool m_wind_known{};
    SoundWind::Way m_wind_aim, m_wind;

    void look_into_the_wind(const SoundGeometry& geometry, const Ends& ends, bool first);
    void look_round(const SoundGeometry& geometry, const Ends& ends, float first, float last, u32 tries);
    void draw_tighter(const SoundGeometry& geometry, const Ends& ends);
};
