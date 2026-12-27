// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The timid hears something: it stands and looks where the sound came from, for a few seconds.
#pragma once

#include "creature/ai/monsters/state.h"

class CStateMonsterRaiseHead : public CState
{
    using inherited = CState;

    Fvector m_sound{};
    TTime m_listens_for{};

public:
    using inherited::inherited;

    void initialize() override;
    void execute() override;
    bool check_completion() override { return time_started() + m_listens_for < Device.dwTimeGlobal; }
};
