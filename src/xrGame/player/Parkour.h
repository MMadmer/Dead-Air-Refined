// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a player does about an obstacle: the motions of [parkour] (items_anm_parkour.ltx), which of them fits the obstacle
// before him, how long it takes him and what it costs. Knows neither the level nor the player.
#pragma once

#include "player/LookLimit.h"
#include "player/ObstacleMotion.h"
#include "player/ObstacleSearch.h"

struct ParkourMove
{
    enum class Sign : u8
    {
        LeftFoot,
        RightFoot,
        LeftPalm,
        RightPalm,
        Cloth,
        EffortSoft,
        EffortMedium,
        EffortHard,
        Breath,
        Count,
    };
    // What is heard of it.
    struct Event
    {
        float share; // of its time
        Sign sign;
        float power;
    };

    shared_str name;
    u32 approaches{}; // bits of Parkour::Approach
    float lowest{}, highest{};
    float deepest{}; // it goes over
    float speed{}; // of who comes to it as the rows have it
    float stamina{}, stamina_by_weight{};
    shared_str hands; // their clip; without one they keep what they hold
    LookLimit look;
    xr_vector<Event> events;
    ObstacleMotion motion;
};

class Parkour
{
public:
    enum class Approach : u8
    {
        Stand,
        Walk,
        Run,
    };

    struct Slide
    {
        BodyMotion motion;
        LookLimit look;
        float stamina{}, stamina_by_weight{};
        float from{flt_max}, push{1.f}, friction{1.f}, ends{1.f}, longest{1.f};

        explicit operator bool() const { return !!motion; }
    };

    // Who asks.
    struct Asker
    {
        float speed{}; // on the level, metres a second
        float weight{}; // the share of all he can carry
        float stamina{1.f};
        float costs{1.f}; // what his outfit makes of every cost
        bool by_itself{}; // without the key: only a step
    };

    struct Choice
    {
        const ParkourMove* move{};
        ObstacleMotion::Place place;
        Fvector way{}; // over the edge
        float seconds{}; // of the whole motion, with what is left out
        float stamina{};
        Stance ends{Stance::Upright};
        float after{}; // seconds until he is near enough to begin
    };

    void Load(const CInifile& settings);
    explicit operator bool() const { return !m_moves.empty(); }

    Approach ApproachAt(float speed) const;
    // How far before him an obstacle counts, metres.
    float Reach(float speed, bool by_itself) const;
    std::optional<Choice> Choose(const Obstacle& obstacle, const Asker& asker) const;
    // Of a step without the key.
    bool StepsByItself() const { return m_step_to > 0.f; }
    float StepFrom() const { return m_step_from; }
    float StepTo() const { return m_step_to; }

    const xr_vector<ParkourMove>& Moves() const { return m_moves; }
    const Slide& Sliding() const { return m_slide; }

    // Without the key an obstacle is looked for so often, seconds.
    static constexpr float looks_every = 0.08f;

    shared_str hands; // the section of their clips
    float lowest{flt_max}, highest{};
    float behind{}; // the farthest behind an obstacle any of the motions ends
    float holds_on_from{0.45f};
    float down_most{2.5f};

private:
    bool Load(const CInifile& settings, pcstr section, ParkourMove& move) const;
    std::optional<Choice> Fit(const ParkourMove& move, const Obstacle& obstacle, const Asker& asker) const;

    xr_vector<ParkourMove> m_moves;
    Slide m_slide;
    float m_run_from{3.5f}, m_walk_from{0.5f};
    float m_waits{};
    float m_step_from{}, m_step_to{}, m_step_stamina{1.f};
    float m_heavy_slower{}, m_tired_slower{};
};
