// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The rules the life beyond the online radius is shown by. Numbers go in and numbers come out.
#pragma once

#include "FarReport.h"

#include "xrCore/Tuning.h"

namespace crowd::far_life
{
// By the quality of the effects, 0 to 3.
struct Limits
{
    u32 figures;    // at once
    float farthest; // metres
    u32 lights;
};
Limits limits(int quality);

// Metres in a second of those who are on their way.
struct Paces
{
    float unhurried, brisk, run;
};
Paces paces(Kind kind);

struct Gait
{
    enum Kind : u8
    {
        Stands,
        Walks,
        Strides,
        Runs
    } kind = Stands;
    float rate = 1; // of the animation
};
// How somebody goes at this speed. He stays with what he does at the border between two gaits.
Gait gait(const Look& look, float speed, Gait::Kind now);

// Where the simulation switches from the player's place: he himself, and how fast he goes.
class Player
{
    Fvector m_place{}, m_velocity{};
    float m_online = 0;
    bool m_is_known = false;

public:
    void go_on(const Fvector& here, float online, float dt);
    void forget() { m_is_known = false; }

    const Fvector& place() const { return m_place; }
    // Seconds until what is there becomes real, a few too few of them; as if he came at least at a walk.
    float seconds_to(const Fvector& there) const;
};

// What those who show them ask as well (configs\engine\far_squads.ltx).
struct FarManners
{
    float torches_out, torches_on; // hours of the clock
    float fire_circle;             // metres
    float kindling, handover;      // seconds

    void Read(const Tuning::Section& in)
    {
        in(torches_out, "torches_out");
        in(torches_on, "torches_on");
        in(fire_circle, "fire_circle");
        in(kindling, "kindling");
        in(handover, "handover", EPS);
    }
};
inline const Tuning::Table<FarManners> g_far_manners{"engine_far_squads_manners"};

// The hours of the clock in which people light their torches.
inline bool is_torch_hour(const float hour) { return hour <= g_far_manners->torches_out || hour >= g_far_manners->torches_on; }

// Whether there is a fire to be seen where the simulation has nobody light one: some time after people have sat down round
// it, and not in the rain unless a roof is over it.
class FarFire
{
    float m_warm = 0;

public:
    bool burns(bool has_people, bool is_put_out, float dt);
};

// Two bodies for one: the share of the pixels the real one has, a moment after it has come. The figure keeps the others.
inline float handed_over(const float seconds)
{
    const float handover = g_far_manners->handover;
    return seconds <= 0 ? 0.f : seconds >= handover ? 1.f : seconds / handover;
}

// How bright a torch looks from beside its way, by the cosine to the eye.
float facing(float cosine);

// What is always the same of somebody and differs between two, from 0 to 1.
float lot(u32 number, u32 of_what);
} // namespace crowd::far_life
