// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "creature/ai/monsters/creature_part.h"
#include "creature/ai/monsters/strike_judge.h"

#include "xrNav/FlightFigures.h"

class CEntityAlive;
class FlyDrive;

// Who flies falls on an enemy it sees: up over him, down, a blow as it passes, and up again.
class Swoop final : public CreaturePart
{
    FlyDrive* m_fly{};
    Nav::Stoop::Plan m_plan{};
    ref_sound m_cry;

    float m_min_distance{};
    float m_max_distance{};
    u32 m_min_delay{};
    u32 m_max_delay{};
    u32 m_next{};
    float m_damage{};
    float m_impulse{};

    u16 m_prey_id{u16(-1)};
    Nav::Stoop::Prey m_prey{};

    // It has come to the prey and has not passed him yet.
    bool m_strikes{};
    FlyingFront m_front;
    float m_nearest{flt_max}; // m

public:
    using CreaturePart::CreaturePart;

    void load(pcstr section) override;
    void reinit() override;
    void update() override;
    void update_frame() override;

private:
    [[nodiscard]] const CEntityAlive* prey_in_sight() const;
    void strike_at(const CEntityAlive* prey);
    void judged(bool hits);
};
