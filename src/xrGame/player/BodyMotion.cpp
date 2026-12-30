// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "player/BodyMotion.h"

#include <algorithm>

namespace
{
struct RowInfo
{
    pcstr name;
    float otherwise;
    bool needed;
};

constexpr RowInfo rows[]{{"travel", 0.f, true}, {"rise", 0.f, false}, {"stage", 0.f, false}, {"eye_turn", 0.f, false},
    {"eye_height", 0.f, true}, {"eye_way", 0.f, true}, {"eye_aside", 0.f, false}, {"eye_bank", 0.f, false},
    {"hips_turn", 0.f, false}, {"hips_height", 0.f, true}, {"hips_way", 0.f, true}, {"hips_aside", 0.f, false},
    {"hips_bank", 0.f, false}, {"hips_yaw", 0.f, false}, {"curl", 0.f, false}, {"back_lean", 0.f, false},
    {"back_twist", 0.f, false}, {"head_nod", 0.f, false}, {"head_tilt", 0.f, false}, {"head_shake", 0.f, false},
    {"left_foot_height", 0.f, true}, {"left_foot_way", 0.f, true},
    {"left_foot_aside", -0.11f, false}, {"left_foot_turn", 0.f, false}, {"right_foot_height", 0.f, true},
    {"right_foot_way", 0.f, true}, {"right_foot_aside", 0.11f, false}, {"right_foot_turn", 0.f, false},
    {"left_hand_aside", 0.f, false}, {"left_hand_height", 0.f, false}, {"left_hand_way", 0.f, false},
    {"right_hand_aside", 0.f, false}, {"right_hand_height", 0.f, false}, {"right_hand_way", 0.f, false}};
static_assert(std::size(rows) == BodyMotion::Rows);

bool read_keys(const CInifile& settings, pcstr section, pcstr row, xr_vector<float>& values)
{
    pcstr at = settings.r_string(section, row);
    values.clear();
    while (at)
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
    return false;
}
} // namespace

void BodyPose::Move(const Fvector& way)
{
    for (Fvector* const place : {&eye.place, &hips.place, &feet[Left].place, &feet[Right].place, &hands[Left], &hands[Right]})
        place->add(way);
}

void BodyPose::Mirror()
{
    std::swap(feet[Left], feet[Right]);
    std::swap(hands[Left], hands[Right]);
    for (Part* const part : {&eye, &hips, &feet[Left], &feet[Right]})
    {
        part->place.x = -part->place.x;
        part->bank = -part->bank;
        part->yaw = -part->yaw;
    }
    for (float* const turn : {&lean, &twist, &tilt, &shake})
        *turn = -*turn;
    for (Fvector& hand : hands)
        hand.x = -hand.x;
}

void BodyMotion::Curve::Build(const xr_vector<float>& moments)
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

bool BodyMotion::Load(const CInifile& settings, pcstr section)
{
    m_moments.clear();
    xr_vector<float> moments;
    if (!settings.section_exist(section) || !settings.line_exist(section, "moments") ||
        !read_keys(settings, section, "moments", moments) || moments.size() < 2 || !fis_zero(moments.front()) ||
        std::ranges::adjacent_find(moments, std::greater_equal{}) != moments.end())
    {
        Msg("! [%s] has no moments of a motion, or they do not go on from 0", section);
        return false;
    }
    for (size_t row = 0; row < Rows; ++row)
    {
        Curve& curve = m_rows[row];
        curve = {};
        const bool there = settings.line_exist(section, rows[row].name);
        if (!there && !rows[row].needed)
            continue;
        if (!there || !read_keys(settings, section, rows[row].name, curve.values) || curve.values.size() != moments.size())
        {
            Msg("! [%s] %s: a value is needed for each of the %zu moments", section, rows[row].name, moments.size());
            return false;
        }
        curve.Build(moments);
    }
    m_moments = std::move(moments);
    return true;
}

BodyMotion::Span BodyMotion::At(float share) const
{
    const float moment = clampr(share, 0.f, 1.f) * m_moments.back();
    const auto next = std::upper_bound(m_moments.begin() + 1, m_moments.end() - 1, moment);
    const size_t key = size_t(next - m_moments.begin()) - 1;
    const float length = m_moments[key + 1] - m_moments[key];
    return {key, length, (moment - m_moments[key]) / length};
}

float BodyMotion::Value(Row row, const Span& at) const
{
    const Curve& curve = m_rows[row];
    if (curve.values.empty())
        return rows[row].otherwise;
    const float from = curve.values[at.key], way = curve.values[at.key + 1] - from;
    const float leaves = curve.slopes[at.key] * at.length, comes = curve.slopes[at.key + 1] * at.length;
    const float s = at.share;
    return from + s * (leaves + s * (3.f * way - 2.f * leaves - comes + s * (leaves + comes - 2.f * way)));
}

float BodyMotion::Slope(Row row, const Span& at) const
{
    const Curve& curve = m_rows[row];
    if (curve.values.empty())
        return 0.f;
    const float way = curve.values[at.key + 1] - curve.values[at.key];
    const float leaves = curve.slopes[at.key], comes = curve.slopes[at.key + 1];
    const float s = at.share;
    return leaves * (1.f - s) * (1.f - 3.f * s) + comes * s * (3.f * s - 2.f) + 6.f * s * (1.f - s) * way / at.length;
}

BodyPose BodyMotion::Pose(const Span& at) const
{
    const auto value = [&](Row row) { return Value(row, at); };
    const auto turn = [&](Row row) { return deg2rad(value(row)); };
    const auto place = [&](Row aside, Row height, Row way) { return Fvector{value(aside), value(height), value(way)}; };

    BodyPose pose;
    pose.eye = {place(EyeAside, EyeHeight, EyeWay), turn(EyeTurn), turn(EyeBank)};
    pose.hips = {place(HipsAside, HipsHeight, HipsWay), turn(HipsTurn), turn(HipsBank), turn(HipsYaw)};
    pose.curl = turn(Curl);
    pose.lean = turn(BackLean);
    pose.twist = turn(BackTwist);
    pose.nod = turn(HeadNod);
    pose.tilt = turn(HeadTilt);
    pose.shake = turn(HeadShake);
    pose.feet[BodyPose::Left] = {place(LeftFootAside, LeftFootHeight, LeftFootWay), turn(LeftFootTurn)};
    pose.feet[BodyPose::Right] = {place(RightFootAside, RightFootHeight, RightFootWay), turn(RightFootTurn)};
    pose.hands_are_free = Has(LeftHandHeight) && Has(RightHandHeight);
    if (pose.hands_are_free)
    {
        pose.hands[BodyPose::Left] = place(LeftHandAside, LeftHandHeight, LeftHandWay);
        pose.hands[BodyPose::Right] = place(RightHandAside, RightHandHeight, RightHandWay);
    }
    return pose;
}
