// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// When the player is caught aiming at the creature (anti_aim_ability.h) his weapon grows heavy: it costs him breath, and
// out of breath he lets it fall.
#pragma once

#include "creature/ai/monsters/creature_part.h"

class Disarm final : public CreaturePart
{
    float m_breath_per_weight{};
    float m_drops_under{}; // times the breath it costs
    float m_drop_speed{}; // m/s

public:
    using CreaturePart::CreaturePart;

    void load(pcstr section) override;
    void reinit() override;

private:
    void strike();
};
