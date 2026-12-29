// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "player/RollMotion.h"

#include <algorithm>

namespace
{
constexpr float feet_apart = 0.11f; // of each from the middle, metres
constexpr float start_fades = 0.1f; // by this share of the roll the view goes as the motion has it
// The boots stay where they stood until they are off the ground.
constexpr float feet_leave = 0.125f, feet_gone = 0.275f;
constexpr float body_comes_back = 0.67f;
constexpr float gets_up = 0.58f; // from here on the body goes up, onto its feet

float rises(float share, float from, float to)
{
    const float passed = clampr((share - from) / (to - from), 0.f, 1.f);
    return passed * passed * (3.f - 2.f * passed);
}

bool read_keys(const CInifile& settings, pcstr section, pcstr row, xr_vector<float>& values)
{
    if (!settings.line_exist(section, row))
        return false;
    pcstr at = settings.r_string(section, row);
    values.clear();
    for (;;)
    {
        char* end;
        const float value = std::strtof(at, &end);
        if (end == at)
            return false;
        values.push_back(value);
        at = end + strspn(end, " \t");
        if (*at != ',')
            return !*at;
        ++at;
    }
}
} // namespace

pcstr const RollMotion::row_names[Rows]{"travel", "eye_turn", "eye_height", "eye_way", "eye_bank", "hips_turn",
    "hips_height", "hips_way", "curl", "left_foot_height", "left_foot_way", "left_foot_turn", "right_foot_height",
    "right_foot_way", "right_foot_turn", "left_hand_aside", "left_hand_height", "left_hand_way", "right_hand_aside",
    "right_hand_height", "right_hand_way"};

void RollMotion::Curve::Build(const xr_vector<float>& moments)
{
    const size_t last = moments.size() - 1;
    const auto length = [&](size_t key) { return moments[key + 1] - moments[key]; };
    const auto slope = [&](size_t key) { return (values[key + 1] - values[key]) / length(key); };
    slopes.assign(moments.size(), 0.f);
    slopes.front() = slope(0);
    slopes.back() = slope(last - 1);
    for (size_t key = 1; key < last; ++key)
    {
        const float before = slope(key - 1), after = slope(key);
        const float wide = length(key - 1), next = length(key);
        if (before * after > 0.f)
            slopes[key] = 3.f * (wide + next) / ((2.f * next + wide) / before + (next + 2.f * wide) / after);
    }
}

bool RollMotion::Load(const CInifile& settings, pcstr section)
{
    m_moments.clear();
    xr_vector<float> moments;
    if (!settings.section_exist(section) || !read_keys(settings, section, "moments", moments) || moments.size() < 2 ||
        !fis_zero(moments.front()) || std::ranges::adjacent_find(moments, std::greater_equal{}) != moments.end())
    {
        Msg("! [%s] has no moments of the roll, or they do not go on from 0", section);
        return false;
    }
    for (size_t row = 0; row < Rows; ++row)
    {
        Curve& curve = m_rows[row];
        if (!read_keys(settings, section, row_names[row], curve.values) || curve.values.size() != moments.size())
        {
            Msg("! [%s] %s: a value is needed for each of the %zu moments", section, row_names[row], moments.size());
            return false;
        }
        curve.Build(moments);
    }
    if (m_rows[Travel].values.back() <= m_rows[Travel].values.front())
    {
        Msg("! [%s] travel: the roll goes nowhere", section);
        return false;
    }
    m_moments = std::move(moments);
    return true;
}

void RollPose::MoveAhead(float way)
{
    for (Fvector* const place : {&eye.place, &hips.place, &feet[Left].place, &feet[Right].place, &hands[Left], &hands[Right]})
        place->z += way;
}

RollMotion::Span RollMotion::SpanAt(float share) const
{
    const float moment = clampr(share, 0.f, 1.f) * m_moments.back();
    const auto next = std::upper_bound(m_moments.begin() + 1, m_moments.end() - 1, moment);
    const size_t key = size_t(next - m_moments.begin()) - 1;
    const float length = m_moments[key + 1] - m_moments[key];
    return {key, length, (moment - m_moments[key]) / length};
}

float RollMotion::Value(Row row, const Span& at) const
{
    const Curve& curve = m_rows[row];
    const float from = curve.values[at.key], way = curve.values[at.key + 1] - from;
    const float leaves = curve.slopes[at.key] * at.length, comes = curve.slopes[at.key + 1] * at.length;
    const float s = at.share;
    return from + s * (leaves + s * (3.f * way - 2.f * leaves - comes + s * (leaves + comes - 2.f * way)));
}

float RollMotion::Pace(float share) const
{
    const Span at = SpanAt(share);
    const Curve& travel = m_rows[Travel];
    const float way = travel.values[at.key + 1] - travel.values[at.key];
    const float leaves = travel.slopes[at.key], comes = travel.slopes[at.key + 1];
    const float s = at.share;
    const float speed = leaves * (1.f - s) * (1.f - 3.f * s) + comes * s * (3.f * s - 2.f) + 6.f * s * (1.f - s) * way / at.length;
    return speed * m_moments.back() / (travel.values.back() - travel.values.front());
}

float RollMotion::MotionsLeft(float share) { return 1.f - rises(share, 0.f, start_fades) + rises(share, body_comes_back, 1.f); }

RollPose RollMotion::At(float share, const Start& start, float up_to, bool mirrored) const
{
    const Span at = SpanAt(share);
    const auto value = [&](Row row) { return Value(row, at); };
    const auto turn = [&](Row row) { return deg2rad(value(row)); };
    const float travel = value(Travel);
    const auto place = [&](float aside, Row height, Row way) { return Fvector{aside, value(height), value(way) - travel}; };

    RollPose pose;
    pose.eye = {place(0.f, EyeHeight, EyeWay), turn(EyeTurn)};
    pose.bank = turn(EyeBank);
    pose.hips = {place(0.f, HipsHeight, HipsWay), turn(HipsTurn)};
    pose.curl = turn(Curl);
    pose.feet[RollPose::Left] = {place(-feet_apart, LeftFootHeight, LeftFootWay), turn(LeftFootTurn)};
    pose.feet[RollPose::Right] = {place(feet_apart, RightFootHeight, RightFootWay), turn(RightFootTurn)};
    pose.hands[RollPose::Left] = place(value(LeftHandAside), LeftHandHeight, LeftHandWay);
    pose.hands[RollPose::Right] = place(value(RightHandAside), RightHandHeight, RightHandWay);

    const float left = 1.f - rises(share, 0.f, start_fades);
    pose.eye.turn += (start.turn - deg2rad(m_rows[EyeTurn].values.front())) * left;
    pose.eye.place.y += (start.height - m_rows[EyeHeight].values.front()) * left;
    pose.hips.place.z += start.body * MotionsLeft(share);
    for (RollPose::Part& foot : pose.feet)
        foot.place.z += start.body * (1.f - rises(share, feet_leave, feet_gone) + rises(share, body_comes_back, 1.f));

    if (share > gets_up)
    {
        const Span lies = SpanAt(gets_up);
        const float eye = Value(EyeHeight, lies), hips = Value(HipsHeight, lies);
        // Of the way up from there, so much is not gone.
        const float lower = up_to < 1.f ? 1.f - _max(up_to - eye, 0.f) / _max(1.f - eye, EPS_L) : 0.f;
        const float eye_down = (pose.eye.place.y - eye) * lower;
        pose.eye.place.y -= eye_down;
        pose.hips.place.y -= (pose.hips.place.y - hips) * lower;
        for (Fvector& hand : pose.hands)
            hand.y -= eye_down;
    }

    if (mirrored)
        pose.bank = -pose.bank;
    return pose;
}
