// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Where the effects of the game play (xrEffects): all that are known, all that play now, and what is drawn of them in this
// frame. The game's thread alone plays them; any thread may ask the bank to make one.
#pragma once

#include "xrCrowd/Service.h"
#include "xrEffects/Play/Bank.h"
#include "EffectSounds.h"
#include "FarStage.h"

#include "xrEffects/Play/Player.h"
#include "xrEffects/Play/Show.h"

class IEnvironment;

extern int ps_effects_quality;  // which of the numbers an effect gives for each quality it goes by, 0 to 3
inline constexpr u32 effects_fogs = 1; // the fog volumes of levels play
extern Flags32 ps_effects_flags;
extern float ps_effects_budget; // milliseconds of a frame they may take before the far ones yield, none when it is 0

class EffectStage : private Noncopyable
{
    effects::Bank m_bank;
    crowd::Service m_crowds;
    effects::Player m_player;
    effects::Show m_show;
    EffectSounds m_sounds;
    FarStage m_far;
    const IEnvironment& m_environment;
    int m_quality = -1;
    float m_pace = 1;
    bool m_step = false;

public:
    explicit EffectStage(const IEnvironment& environment);

    effects::Bank& bank() { return m_bank; }
    effects::Player& player() { return m_player; }
    const effects::Player& player() const { return m_player; }
    const effects::Show& show() const { return m_show; }
    // What the crowds among them know of the level.
    crowd::Service& crowds() { return m_crowds; }
    // Those of the simulation who are too far away to be objects.
    FarStage& far_life() { return m_far; }

    // Time passes for all of them, and what is in sight is written down for the picture. Answers how much has passed.
    float Tick(float dt);
    // How fast it passes for the effects; at none they go on by steps.
    void SetPace(const float pace) { m_pace = pace; }
    void Step() { m_step = true; }
    // The files are read again; what plays begins anew as it is now.
    void Reread();
};
