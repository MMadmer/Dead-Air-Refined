// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The landing roll as a motion of the body: over the ground from the touchdown to the feet ([landing_roll] of
// items_anm_landing_roll.ltx). The height of its eye is a share of the one of who stands.
#pragma once

#include "player/BodyMotion.h"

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
    explicit operator bool() const { return !!m_motion; }

    // `share` is of the time of the whole roll. Who may not stand up under what is over him ends it with his eye no higher
    // than `up_to`, a share of the height of who stands. The hands of a left-handed player are drawn mirrored, and his shadow
    // with them: of the pose only the bank of his view turns over. The places are told from the feet of the body.
    BodyPose At(float share, const Start& start, float up_to, bool mirrored) const;
    // How far the feet of the body have gone by then, metres.
    float Way(float share) const { return m_motion.Value(BodyMotion::Travel, m_motion.At(share)); }
    // How much of what the motions of the model have is left in the pose: the roll comes out of it and ends in it.
    static float MotionsLeft(float share);
    // How fast it goes at that moment against its mean speed.
    float Pace(float share) const;

private:
    BodyMotion m_motion;
};
