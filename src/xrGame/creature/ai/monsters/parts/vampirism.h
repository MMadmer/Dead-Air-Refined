// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "creature/ai/monsters/creature_part.h"
#include "creature/ai/monsters/anim_triple.h"
#include "creature/ai/monsters/controlled_actor.h"
#include "xrCore/PostProcess/PPInfo.hpp"

// Thirsty, and having struck the player often enough on the run, the creature may seize him, turn his eyes to its own
// and drink. The mind that does it is "bloodsucker".
class Vampirism final : public CreaturePart
{
    CControlledActor m_prey;
    SAnimationTripleData m_drinks;
    SPPInfo m_picture;

    float m_distance{}; // m
    float m_gain{}; // health
    float m_thirst{}; // 0..1
    float m_thirst_speed{}; // a second

    u32 m_strikes{};
    u32 m_strikes_wanted{};
    int m_strikes_wanted_more{};

public:
    using CreaturePart::CreaturePart;

    void load(pcstr section) override;
    void reload() override;
    void reinit() override;
    void update_frame() override;
    void on_run_hit() override { ++m_strikes; }
    void on_destroy() override
    {
        if (m_prey.is_controlling())
            m_prey.release();
    }

    bool wants() const;
    float distance() const { return m_distance; }
    CControlledActor& prey() { return m_prey; }

    // The strikes are counted anew.
    void seize();
    void show_picture() const;
    void grasp();
    void suck();
    void bite();
};
