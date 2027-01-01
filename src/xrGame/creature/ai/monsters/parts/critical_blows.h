// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "creature/ai/monsters/creature_part.h"
#include "xrCore/Tuning.h"

class CEntity;

struct ThrowingBlows
{
    float chance, stronger;
    void Read(const Tuning::Section& in)
    {
        in(chance, "chance");
        in(stronger, "stronger");
    }
};
inline const Tuning::Table<ThrowingBlows> g_throwing_blows{"engine_special_blows_throwing"};

// Now and then a blow of the creature throws who it strikes.
class CriticalBlows final : public CreaturePart
{
    float m_chance{};

public:
    using CreaturePart::CreaturePart;

    void load(pcstr section) override
    {
        m_chance = pSettings->read_if_exists<float>(section, "critical_hit_chance", g_throwing_blows->chance);
    }

    void on_blow(const CEntity* /*struck*/, float& impulse) override
    {
        if (Random.randF() < m_chance)
            impulse *= g_throwing_blows->stronger;
    }
};
