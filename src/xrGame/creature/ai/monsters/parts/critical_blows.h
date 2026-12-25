// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "creature/ai/monsters/creature_part.h"

class CEntity;

// Now and then a blow of the creature throws who it strikes.
class CriticalBlows final : public CreaturePart
{
    float m_chance{};

public:
    using CreaturePart::CreaturePart;

    void load(pcstr section) override
    {
        m_chance = pSettings->read_if_exists<float>(section, "critical_hit_chance", 0.25f);
    }

    void on_blow(const CEntity* /*struck*/, float& impulse) override
    {
        constexpr float stronger = 10.f;
        if (Random.randF() < m_chance)
            impulse *= stronger;
    }
};
