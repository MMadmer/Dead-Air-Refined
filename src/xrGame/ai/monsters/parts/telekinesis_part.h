// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The things the creature holds in the air and throws. What it takes and when it throws is its mind's to choose
// (burer/burer_state_attack_tele.h).
#pragma once

#include "ai/monsters/creature_part.h"
#include "ai/monsters/telekinesis.h"
#include "xrEngine/Feel_Touch.h"

class CPhysicsShellHolder;

class TelekinesisPart final : public CreaturePart
{
public:
    struct Numbers
    {
        u32 most_objects;
        u32 longest; // ms, all of it
        u32 hold; // ms, before it throws
        float lightest; // kg
        float heaviest;
        float radius; // m, where it looks for things
        float nearest; // m to the enemy
        float farthest;
        float raise_speed; // m/s
        float throw_speed;
        float height; // m
    };

    CTelekinesis held;

private:
    Numbers m_numbers{};
    pcstr m_particles{};
    ref_sound m_hold_sound;
    ref_sound m_throw_sound;

public:
    using CreaturePart::CreaturePart;

    void load(pcstr section) override;
    void reload() override;
    void update() override { held.schedule_update(); }
    void on_death() override { held.Deactivate(); }

    [[nodiscard]] const Numbers& numbers() const { return m_numbers; }

    void take(CPhysicsShellHolder& object, float speed, float height, bool rotates);
    void throw_at(CPhysicsShellHolder& object, const Fvector& target);
    void stop_glow(CPhysicsShellHolder& object) const;
    // As it throws.
    void shout();
};
