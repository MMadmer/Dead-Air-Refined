// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What carries a body through the air: its speed by its thrust, its course by the turns it can make, how it leans. It is
// told where to steer and goes by steps of its own, so that it flies the same way at any frame rate; a frame shows it
// between two of them.
#pragma once

#include "xrCore/xrCore.h"

#include <optional>
#include <utility>

namespace Nav
{
// What a body can do in the air, in metres, seconds and radians.
struct FlightModel
{
    static constexpr float gravity = 9.81f; // of what leans into a turn

    // How fast it turns by how fast it goes: (still + by_speed * v) / (under + under_by_speed * v).
    struct Rate
    {
        float still{};
        float by_speed{};
        float under{1.f};
        float under_by_speed{};

        float at(const float speed) const { return (still + by_speed * speed) / (under + under_by_speed * speed); }
    };

    float fastest{}; // on the level
    float slowest{}; // 0: it can hang in one place
    float dive_speed{}; // as it goes down, if that is faster
    float thrust{}; // m/s2
    float brake{}; // m/s2
    float weight{}; // m/s2: what a climb takes of the thrust and a dive adds to it, straight up and down
    float upkeep{}; // the share of its thrust that keeps it up on the level; for its effort alone

    Rate turn; // of the course to the side
    float lift{}; // m/s2, the most across the course; 0: whatever the turn takes
    float steepest_bank{}; // it goes round no faster than such a lean takes it; 0: whatever the turn takes
    float full_turn_at{}; // turned from its aim by less it turns more gently; 0: it always turns as fast as it can
    float turn_time{}; // to come into a turn and out of it
    float slow_down_at{PI}; // turned from its aim by more it brakes

    Rate climb; // of the course up and down
    float steepest{PI_DIV_2};
    // Of the height of its aim: until then it climbs or sinks at its steepest. 0: it goes straight at its aim.
    float level_within{};
    float level_time{}; // to come level there; 0: by the rate

    // Under a rotor the body dips with the speed, rears as it brakes and may look elsewhere than it goes. On wings it
    // points along its course.
    bool rotor{};
    float dip_by_speed{};
    float dip_rate{};
    float bank_by_aim{}; // under a rotor: for each radian it is turned from its aim and each m/s
    float bank_rate{}; // under a rotor
    float bank_by_turn{}; // on wings: for each radian a second it turns by; 0: as the turn at its speed asks for

    // The rate of a turn at a speed, by how far the aim is off the course.
    float turn_rate(float speed, float off) const;
    // Of the circle it goes to come round to what is abeam.
    float turn_radius(float speed) const;
};

struct FlightState
{
    Fvector position{};
    float heading{}; // of the course
    float pitch{};
    float speed{};
    float acceleration{}; // along the course
    float turning{}; // to the side, radians a second
    Fvector hpb{}; // of the body

    Fvector course() const { return Fvector().setHP(heading, pitch); }
    Fvector velocity() const { return course().mul(speed); }
};

// What the body is asked for in one step.
struct FlightOrder
{
    std::optional<Fvector> aim; // none: it keeps its course and slows down as far as it can
    float left{}; // the way to its end
    float end_speed{}; // there
    float pace{}; // 0: as fast as it flies on the level
    std::optional<Fvector> look; // under a rotor: what the body is turned to
};

class FlightBody
{
public:
    static constexpr float step_time = .02f;

    FlightModel model;

    // It is there, turned along its course.
    void place(const Fvector& position, float heading, float pitch, float speed);

    const FlightState& now() const { return m_now; }
    // For who keeps it in a save.
    FlightState& state() { return m_now; }

    // `pilot` answers with the order of a step for the state it begins with.
    template <class Pilot>
    void go(const float time, Pilot&& pilot)
    {
        m_rest += time;
        for (; m_rest > step_time; m_rest -= step_time)
            step(pilot(std::as_const(m_now)));
    }
    void step(const FlightOrder& order);

    // Whether it has made a step since it was placed.
    bool goes() const { return m_goes; }
    // What a frame shows.
    struct Pose
    {
        Fvector position;
        Fvector hpb;
    };
    Pose seen() const;

    // The share of its thrust it flies by, 0 to 1: to keep up, to go faster, to hold its speed as it climbs.
    float effort() const;

private:
    FlightState m_now;
    FlightState m_before;
    float m_rest{};
    float m_drive{}; // the acceleration over the last moments
    bool m_goes{};

    void steer(const FlightOrder& order, float& heading, float& pitch);
    void lean(const FlightOrder& order, float heading);
};
} // namespace Nav
