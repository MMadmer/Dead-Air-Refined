// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "creature/ai/monsters/creature_part.h"
#include "creature/ai/monsters/telekinesis.h"

class CPhysicsShellHolder;

// Things near the player and near the creature rise into the air and fly at his head, once the creature has found him
// (detection.h).
class FlyingThings final : public CreaturePart
{
    enum class Stage : u8
    {
        Rests,
        Raises,
        Holds,
        Throws,
    };

    CTelekinesis m_held;
    xr_vector<IGameObject*> m_near;

    float m_reach{}; // m, from the creature to the player
    float m_radius{}; // m, where it looks for things
    float m_lightest{}; // kg
    float m_heaviest{};
    u32 m_most{};
    u32 m_rests{}; // ms
    u32 m_holds{};
    u32 m_between_raises{};
    u32 m_between_throws{};
    u32 m_longest{}; // ms, of one thing in the air
    float m_height{}; // m
    float m_raise_speed{}; // m/s
    float m_throw_speed{};
    float m_damage{}; // of a blow with a thing

    ref_sound m_hold_sound;
    ref_sound m_throw_sound;

    Stage m_stage{Stage::Rests};
    u32 m_since{};
    u32 m_pause{};

public:
    using CreaturePart::CreaturePart;

    void load(pcstr section) override;
    void reinit() override;
    void on_destroy() override { m_held.deactivate(); }
    void on_death() override { m_held.deactivate(); }
    void update() override;

private:
    void go_on();
    bool raise();
    void throw_one();
    bool fits(const CPhysicsShellHolder& thing) const;
    bool sees_player(CPhysicsShellHolder& thing) const;
};
