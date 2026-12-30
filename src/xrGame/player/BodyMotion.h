// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A motion of the whole body: where the eye, the hips, the feet and the palms are at every moment of it. It is one table of
// keys, a section of an .ltx file, and everything that shows the motion follows it: the view, the body the player sees of
// himself, his shadow, the way he is carried. The clip of the first person hands is made from the same keys
// (tools/animation/body_motion_hands.py). What a motion does to the ground or to an obstacle is told by who owns it:
// RollMotion, ObstacleMotion, Parkour::Slide.
#pragma once

#include "xrCore/xrCore.h"

class CInifile;

struct BodyPose
{
    enum Side : u8
    {
        Left,
        Right,
        Sides,
    };
    // To the right, up and ahead, metres. The turn goes forward, the bank and the yaw to the right, in radians; they follow
    // each other in that order.
    struct Part
    {
        Fvector place{};
        float turn{};
        float bank{};
        float yaw{};
    };

    Part eye;
    Part hips;
    float curl{}; // of the back, from the hips up to the neck
    float lean{}, twist{}; // of the back too, to the right
    float nod{}, tilt{}, shake{}; // of the head on it: forward, on to the right shoulder, and to look to the right
    Part feet[Sides];
    Fvector hands[Sides]{};
    bool hands_are_free{true}; // of what they hold: only then the places of the hands count
    bool wrists_follow{}; // the hands go on from the forearms, or else they stay turned as his motions have them
    bool sits{}; // the legs and the place of the hips are those of his motions

    void Move(const Fvector& way);
    // The body of who does it the other way round.
    void Mirror();
};

class BodyMotion
{
public:
    enum Row : u8
    {
        Travel, // of the feet of the body
        Rise,
        Stage, // of an obstacle: 0 before it, 1 on its top, 2 behind it
        EyeTurn,
        EyeHeight,
        EyeWay,
        EyeAside,
        EyeBank,
        HipsTurn,
        HipsHeight,
        HipsWay,
        HipsAside,
        HipsBank,
        HipsYaw,
        Curl,
        BackLean,
        BackTwist,
        HeadNod,
        HeadTilt,
        HeadShake,
        LeftFootHeight,
        LeftFootWay,
        LeftFootAside,
        LeftFootTurn,
        RightFootHeight,
        RightFootWay,
        RightFootAside,
        RightFootTurn,
        LeftHandAside,
        LeftHandHeight,
        LeftHandWay,
        RightHandAside,
        RightHandHeight,
        RightHandWay,
        Rows,
    };
    // A moment between two keys.
    struct Span
    {
        size_t key{};
        float length{}; // seconds from the one to the other
        float share{};
    };

    // False when there is no whole motion there: then there is none.
    bool Load(const CInifile& settings, pcstr section);
    explicit operator bool() const { return !m_moments.empty(); }

    float Seconds() const { return m_moments.back(); }
    bool Has(Row row) const { return !m_rows[row].values.empty(); }
    Span At(float share) const;
    // A row the section has not is the one of who stands still.
    float Value(Row row, const Span& at) const;
    // How fast it changes at that moment, a second.
    float Slope(Row row, const Span& at) const;
    float First(Row row) const { return Value(row, At(0.f)); }
    float Last(Row row) const { return Value(row, At(1.f)); }
    // As the table has it.
    BodyPose Pose(const Span& at) const;

private:
    struct Curve
    {
        xr_vector<float> values;
        xr_vector<float> slopes; // a monotone cubic between the keys: it never runs past them

        void Build(const xr_vector<float>& moments);
    };

    xr_vector<float> m_moments; // seconds, from 0
    Curve m_rows[Rows];
};

namespace motion
{
// From 0 to 1 while `at` goes from the one to the other, without a jerk at either end.
inline float rises(float at, float from, float to)
{
    if (to <= from)
        return at < to ? 0.f : 1.f;
    const float passed = clampr((at - from) / (to - from), 0.f, 1.f);
    return passed * passed * (3.f - 2.f * passed);
}
} // namespace motion
