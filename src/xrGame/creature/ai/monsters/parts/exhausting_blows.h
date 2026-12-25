// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A blow of the creature takes the player's breath, and out of breath he lets fall what he holds.
#pragma once

#include "creature/ai/monsters/creature_part.h"

class CEntity;

class ExhaustingBlows final : public CreaturePart
{
    float m_breath{}; // 0..1

public:
    using CreaturePart::CreaturePart;

    void load(pcstr section) override;
    void on_blow(const CEntity* struck, float& impulse) override;
};
