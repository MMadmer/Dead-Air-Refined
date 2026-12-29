// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How a body goes over the ground in the landing roll, from the touchdown to its feet: where the eye, the hips, the feet
// and the palms are at every moment. It is one table of keys, [landing_roll] of items_anm_landing_roll.ltx, and everything
// that shows the roll follows it: the view, the body the player sees of himself, his shadow, how fast he is carried. The
// clip of the first person hands is made from the same keys (tools/animation/landing_roll_hands.py).
#pragma once

#include "xrCore/xrCore.h"

class CInifile;

struct RollPose
{
    enum Side : u8
    {
        Left,
        Right,
        Sides,
    };
    // From the feet of the body: to the right, up from the ground, ahead. The turns go forward, in radians.
    struct Part
    {
        Fvector place{};
        float turn{};
    };

    Part eye; // its height is a share of the one of the eye of who stands
    float bank{}; // of the view, to the right
    Part hips;
    float curl{}; // of the back, from the hips up to the neck
    Part feet[Sides];
    Fvector hands[Sides]{};

    void MoveAhead(float way);
};

class RollMotion
{
public:
    // What the view and the body were as the roll began: the motion comes out of it.
    struct Start
    {
        float turn{};
        float height{1.f};
        float body{}; // how far ahead of its feet the motions of the model hold it, metres; it stands so afterwards as well
    };

    // False when there is no whole motion there: then there is none.
    bool Load(const CInifile& settings, pcstr section);
    explicit operator bool() const { return !m_moments.empty(); }

    // `share` is of the time of the whole roll. Who may not stand up under what is over him ends it with his eye no higher
    // than `up_to`, a share of the height of who stands. The hands of a left-handed player are drawn mirrored, and his shadow
    // with them: of the pose only the bank of his view turns over.
    RollPose At(float share, const Start& start, float up_to, bool mirrored) const;
    // How far the feet of the body have gone by then, metres.
    float Way(float share) const { return Value(Travel, SpanAt(share)); }
    // How much of what the motions of the model have is left in the pose: the roll comes out of it and ends in it.
    static float MotionsLeft(float share);
    // How fast it goes at that moment against its mean speed.
    float Pace(float share) const;

private:
    enum Row : u8
    {
        Travel,
        EyeTurn,
        EyeHeight,
        EyeWay,
        EyeBank,
        HipsTurn,
        HipsHeight,
        HipsWay,
        Curl,
        LeftFootHeight,
        LeftFootWay,
        LeftFootTurn,
        RightFootHeight,
        RightFootWay,
        RightFootTurn,
        LeftHandAside,
        LeftHandHeight,
        LeftHandWay,
        RightHandAside,
        RightHandHeight,
        RightHandWay,
        Rows,
    };
    static pcstr const row_names[Rows];

    // A curve through its keys that never runs past them (Fritsch and Butland).
    struct Curve
    {
        xr_vector<float> values, slopes;
        void Build(const xr_vector<float>& moments);
    };
    struct Span
    {
        size_t key;
        float length, share;
    };
    Span SpanAt(float share) const;
    float Value(Row row, const Span& at) const;

    xr_vector<float> m_moments; // seconds
    Curve m_rows[Rows];
};
