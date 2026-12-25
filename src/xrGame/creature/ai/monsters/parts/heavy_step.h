// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "creature/ai/monsters/creature_part.h"

// The ground shakes at each step of the creature, the more the nearer the player is.
class HeavyStep final : public CreaturePart
{
    float m_time{}; // seconds
    float m_amplitude{};
    float m_periods{};

public:
    using CreaturePart::CreaturePart;

    void load(pcstr section) override;
    void on_step() override;
};
