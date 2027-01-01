// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Eye.h"

#include "xrCore/Tuning.h"

namespace photo
{
namespace
{
struct FlightData
{
    float soft_way, soft_turn, turn_rate, usual_fov, roll_rate, faster, short_of_upright, turn_up_high;
    void Read(const Tuning::Section& in)
    {
        in(soft_way, "soft_way", EPS);
        in(soft_turn, "soft_turn", EPS);
        in(turn_rate, "turn_rate");
        in(usual_fov, "usual_fov", 1.f, 170.f);
        in(roll_rate, "roll_rate");
        in(faster, "faster");
        in(short_of_upright, "short_of_upright", 0.f, PI_DIV_2);
        in(turn_up_high, "turn_up_high", EPS, 1.f);
    }
};
const Tuning::Table<FlightData> g_flight{"engine_photo_flight"};

// The share of the way to a new value that is gone in this time.
float share_of(float seconds, float soft) { return 1.f - std::exp(-seconds / soft); }

float within_turn(float angle) { return angle - PI_MUL_2 * std::round(angle / PI_MUL_2); }
} // namespace

Fmatrix Eye::Frame() const
{
    Fmatrix frame;
    frame.setHPB(heading, pitch, roll);
    frame.c = place;
    return frame;
}

Fvector Eye::Ray(const Fvector2& at, float wide) const
{
    const Fmatrix frame = Frame();
    const float up = std::tan(deg2rad(fov) * 0.5f);
    Fvector ray = frame.k;
    ray.mad(frame.i, (at.x * 2.f - 1.f) * up * wide);
    ray.mad(frame.j, (1.f - at.y * 2.f) * up);
    return ray.normalize();
}

Fvector within_reach(const Fvector& from, const Fvector& way, const Fvector& middle, float reach)
{
    Fvector out = Fvector().add(from, way).sub(middle);
    const float length = out.magnitude();
    if (length <= reach)
        return way;
    return out.mul(reach / length).add(middle).sub(from);
}

Fvector Flight::Fly(Eye& eye, const Hands& hands, float speed, float seconds)
{
    const float lens = std::tan(deg2rad(eye.fov) * 0.5f);
    const float turning = share_of(seconds, g_flight->soft_turn);
    m_turn.x += (hands.turn.x - m_turn.x) * turning;
    m_turn.y += (hands.turn.y - m_turn.y) * turning;
    m_roll += (hands.roll - m_roll) * turning;

    const float through = lens / std::tan(deg2rad(g_flight->usual_fov) * 0.5f);
    const Fvector2 on_screen{(m_turn.x * g_flight->turn_rate * seconds + hands.drag.x) * through,
        (m_turn.y * g_flight->turn_rate * seconds + hands.drag.y) * through};
    eye.roll = within_turn(eye.roll + m_roll * g_flight->roll_rate * seconds);
    // The hand turns along the picture, however the camera is rolled.
    const float c = std::cos(eye.roll), s = std::sin(eye.roll);
    const float right = on_screen.x * c + on_screen.y * s, up = on_screen.y * c - on_screen.x * s;
    const float steepest = PI_DIV_2 - g_flight->short_of_upright;
    eye.pitch = std::clamp(eye.pitch + up, -steepest, steepest);
    eye.heading = within_turn(eye.heading - right / std::max(std::cos(eye.pitch), g_flight->turn_up_high));

    Fmatrix level;
    level.setHPB(eye.heading, eye.pitch, 0.f);
    Fvector wanted{};
    wanted.mad(level.i, hands.way.x);
    wanted.mad(level.k, hands.way.z);
    wanted.y += hands.way.y;
    if (const float length = wanted.magnitude(); length > 1.f)
        wanted.mul(1.f / length);
    wanted.mul(speed * (hands.fast ? g_flight->faster : 1.f));
    m_pace.lerp(Fvector(m_pace), wanted, share_of(seconds, g_flight->soft_way));
    if (m_pace.square_magnitude() < EPS_L * EPS_L)
        m_pace.set(0.f, 0.f, 0.f);
    return Fvector(m_pace).mul(seconds);
}

void Flight::Stop()
{
    m_pace.set(0.f, 0.f, 0.f);
    m_turn.set(0.f, 0.f);
    m_roll = 0.f;
}
} // namespace photo
