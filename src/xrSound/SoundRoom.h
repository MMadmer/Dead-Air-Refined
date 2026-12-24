// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SoundAcoustics.h"
#include "SoundPace.h"

#include "xrCore/_random.h"

#include <array>

class CSoundRender_Environment;
class SoundGeometry;

// How a place answers to a sound made in it: the reverb, and how much of it there is.
struct SoundRoom
{
    float gain{}, highs{ 1.f };
    float decay{ 1.f }, decay_highs{ .8f }; // seconds to -60 dB, and the share of them the highs last
    float early{}, early_delay{};
    Fvector early_from{}; // in the world; the shorter, the more from everywhere
    float late{}, late_delay{};
    Fvector late_from{};
    float diffusion{ 1.f };

    float reach{ 1.f };   // metres from a source to where the room is as loud as the source itself
    float extent{ 10.f }; // metres across

    static SoundRoom authored(const CSoundRender_Environment& env);
    void glide(const SoundRoom& to, float share);
    // Alike enough to be one.
    [[nodiscard]] bool like(const SoundRoom& other) const;

    // How much of a sound this far away is heard from the room, against what comes straight and in shares of the most.
    static constexpr float SHARE_MOST = 2.f;
    [[nodiscard]] float share(float distance) const;
};

// Listens to a place: energy leaves it in all directions, goes from wall to wall by the level's geometry and its
// materials, and what comes back, and when, is the room. A few rays a frame.
class SoundRoomProbe
{
public:
    static constexpr u32 RAYS = 64;

    void begin(const Fvector& at, u32 seed);
    [[nodiscard]] bool running() const { return m_done < RAYS; }
    [[nodiscard]] const Fvector& at() const { return m_at; }
    // Returns how many rays it took.
    u32 step(const SoundGeometry& geometry, const SoundAir& air, u32 rays);
    [[nodiscard]] SoundRoom room(const SoundAir& air) const;
    // For the log.
    [[nodiscard]] float open() const { return m_segments ? float(m_lost) / float(m_segments) : 1.f; }
    [[nodiscard]] float path() const { return m_met ? m_length / float(m_met) : 0.f; }

private:
    Fvector m_at{};
    Pcg32 m_random{ 1 };
    u32 m_done{ RAYS };

    // Energies are against what is heard straight a metre from the source.
    SoundBands m_early, m_late, m_last;
    float m_early_time{}, m_early_weight{};
    Fvector m_early_from{};
    u32 m_segments{}, m_met{}, m_lost{};
    float m_length{};
    SoundBands m_swallowed;
    float m_scattered{};

    void trace(const SoundGeometry& geometry, const SoundAir& air, const Fvector& direction, u32& cast);
};

// The rooms that are heard: the listener's own, and those of the loudest sounds in other places. The places that have
// been listened to are kept.
class SoundRooms
{
public:
    static constexpr u32 HEARD = 4; // the listener's is the first
    static constexpr u8 NONE = 0xff;

    // Another level: the next room is there at once.
    void reset();

    // The listener's room: authored, or measured where he is.
    void set_authored(const SoundRoom* room);
    void set_listener(const Fvector& at) { m_listener = at; }

    // The room round a sound, nullptr while nothing is known of it; asks for it.
    [[nodiscard]] const SoundRoom* around(const Fvector& at, float importance);
    // Where that room is heard, NONE for nowhere: `energy` of it comes from `direction`.
    [[nodiscard]] u8 hear(const Fvector& at, float energy, const Fvector& direction);

    // Once a frame, before the sounds ask: a few rays more, and everything glides.
    void update(const SoundGeometry& geometry, const SoundAir& air, float dt, bool measured, bool log);

    [[nodiscard]] const SoundRoom& listener() const { return m_heard[0].now; }
    [[nodiscard]] const SoundRoom& heard(u32 slot) const { return m_heard[slot].now; }
    [[nodiscard]] u32 rays() const { return m_rays; }

private:
    static constexpr u32 KEPT = 96;
    static constexpr float CELL = 4.f; // metres

    struct Cell
    {
        std::array<int, 3> place{};
        bool used{}, known{};
        u32 asked{}; // the update somebody asked for it last
        float importance{};
        SoundRoom room;
    };

    struct Heard
    {
        int cell{ -1 };
        SoundRoom now;
        float energy{}, wanted{}; // of the sounds in it, over the last updates and in this one
        Fvector from{};
        float left{}; // seconds it still rings
    };

    std::array<Cell, KEPT> m_cells;
    std::array<Heard, HEARD> m_heard;
    u32 m_update{};
    u32 m_state{};    // of the geometry the rooms were measured in
    float m_stale{};  // seconds since it has changed
    u32 m_rays{};

    Fvector m_listener{};
    bool m_is_authored{}, m_settled{};
    SoundRoom m_aim;
    SoundRoomProbe m_near, m_far;
    SoundPace m_near_pace, m_far_pace;
    Fvector m_near_at{ flt_max, flt_max, flt_max };
    int m_far_cell{ -1 };

    void forget();
    [[nodiscard]] int find(const Fvector& at) const;
    void take_slots(float dt);
};
