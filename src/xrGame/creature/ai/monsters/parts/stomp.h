// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "creature/ai/monsters/creature_part.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/control_com_defs.h"

class CActor;

// The threat of the creature is a blow at the ground: it throws what lies near by and shakes the player who stands.
class Stomp final : public CreaturePart
{
    SAttackEffector m_effector;
    ref_sound m_hit_sound;
    ref_sound m_start_sound;
    shared_str m_particles;

    float m_min_distance{};
    float m_max_distance{};
    u32 m_min_delay{};
    u32 m_max_delay{};
    u32 m_next{};

    float m_damage{};
    u32 m_slow_down{}; // ms

    xr_vector<IGameObject*> m_nearest;

public:
    using CreaturePart::CreaturePart;

    void load(pcstr section) override;
    void reinit() override;
    void on_threat() override;
    bool may_start(ControlCom::EControlType move) override;
    void on_start(ControlCom::EControlType move) override;

private:
    void throw_objects();
    void strike(CActor& actor);
};
