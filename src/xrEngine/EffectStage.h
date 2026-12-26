// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Where the effects of the game play (xrEffects): all that are known, all that play now, and what is drawn of them in this
// frame. The game's thread alone plays them; any thread may ask the bank to make one.
#pragma once

#include "xrEffects/Play/Bank.h"
#include "xrEffects/Play/Player.h"
#include "xrEffects/Play/Show.h"

class IEnvironment;

class EffectStage : private Noncopyable
{
    effects::Bank m_bank;
    effects::Player m_player;
    effects::Show m_show;
    const IEnvironment& m_environment;

public:
    explicit EffectStage(const IEnvironment& environment);

    effects::Bank& bank() { return m_bank; }
    effects::Player& player() { return m_player; }
    const effects::Show& show() const { return m_show; }

    // Time passes for all of them, and what is in sight is written down for the picture.
    void Tick(float dt);
    // The files are read again; what plays begins anew as it is now.
    void Reread();
};
