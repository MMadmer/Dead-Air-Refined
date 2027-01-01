// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a mod may change of how the player holds a weapon and reaches for things, in his own section
// (docs/dead-air/MODDING.md, "How the player handles").
#pragma once

#include "xrCore/Tuning.h"

class CInifile;

struct Handling
{
    // A lamp, a lighter or a detector in the left hand leaves the weapon to one hand (the item stays in the hand while
    // aiming, CCustomDetector::UpdateVisibility). Without the support hand the hold sways more - a two-handed grip lowers
    // the vertical and lateral tremor of aiming and shoots measurably tighter (Kelleran, ODU 2018), shooters report
    // groups about half the size - and the loose wrist lets the gun rotate further and come back slower after each shot
    // (high-speed footage: much more rotation, most of it after the bullet is out).
    float one_hand_dispersion{};
    float one_hand_recoil{};
    float one_hand_relax{};
    // Metres to an item he does not point at: from his feet and from the line of his look.
    float pickup_reach{};
    float pickup_miss{};

    // What his section does not say: configs\engine\player_hands.ltx.
    void Read(const Tuning::Section& in);
    void Load(const CInifile& ini, pcstr section);
};
