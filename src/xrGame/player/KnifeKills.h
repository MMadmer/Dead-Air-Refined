// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The paired kills with a knife: the motions of [knife_kills] (items_anm_knife_kills.ltx) and which of them fits how the man
// stands. A motion is two of them that go by one clock: that of the player and that of the man.
#pragma once

#include "player/BodyMotion.h"
#include "player/LookLimit.h"

class CInifile;

struct KnifeKill
{
    // Where the player is to the man.
    enum class Side : u8
    {
        Behind,
        Front,
        Left,
        Right,
    };
    enum class Man : u8
    {
        Calm,
        Alert, // stands ready to fight
        Low, // sits or squats
        Count,
    };

    shared_str name, hands;
    Side side{};
    u8 men{}; // a bit for each it fits
    float distance{};
    xr_vector<float> enters; // the moments the blade goes in, seconds
    xr_vector<shared_str> wounds; // the bone each time
    float lets_go{};
    LookLimit look;
    BodyMotion motion, man;

    bool Fits(Side from, Man how) const { return side == from && men & (1 << u32(how)); }
    // Where the man looks, against the way from the player to him.
    static float Heading(Side side);
    // The man looks `ahead`, the player comes by `way`; both lie flat.
    static Side SideOf(const Fvector& ahead, const Fvector& way);
    // Of the left-handed, whose motions are turned over.
    static Side Mirrored(Side side);
};

class KnifeKills
{
public:
    void Load(const CInifile& settings);
    explicit operator bool() const { return !m_kills.empty(); }

    // All that fit, from one by `chance` (0 to 1) on. The one that was played last comes last.
    xr_vector<const KnifeKill*> Choose(KnifeKill::Side side, KnifeKill::Man man, float chance) const;
    void Played(const KnifeKill& kill) { m_last = &kill; }

    shared_str hands; // the section of the clips
    float reach{};
    float aside{}; // radians
    float steps{};
    float comes_in{};
    float low_neck{}, lying_neck{};
    float power{}, impulse{};

private:
    bool LoadKill(const CInifile& settings, pcstr section, KnifeKill& kill) const;

    xr_vector<KnifeKill> m_kills;
    const KnifeKill* m_last{};
};
