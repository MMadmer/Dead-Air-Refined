// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A shield no bullet goes through: while it is up nothing hurts the creature, and a shot only sparkles on it. The mind
// raises it (burer/burer_state_attack_shield.h).
#pragma once

#include "creature/ai/monsters/creature_part.h"

struct SHit;

class Shield final : public CreaturePart
{
public:
    struct Numbers
    {
        u32 rest; // ms, between two times it is up
        u32 lasts; // ms
        pcstr glow; // the particles of the creature as it holds the shield, if any
        u32 glow_period; // ms
        pcstr sparkle; // where a shot meets it
    };

private:
    Numbers m_numbers{};
    bool m_up{};
    u32 m_hit_frame{};

public:
    using CreaturePart::CreaturePart;

    void load(pcstr section) override;
    void reinit() override { m_up = false; }
    bool takes(const SHit& hit) override;
    [[nodiscard]] bool shows_shots() const override { return !m_up; }

    [[nodiscard]] const Numbers& numbers() const { return m_numbers; }
    void set(bool up) { m_up = up; }

    // Whether the enemy gives no reason to hold it now.
    [[nodiscard]] bool is_needless() const;
};
