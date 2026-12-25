// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "ai/monsters/creature_part.h"
#include "xrEngine/Feel_Touch.h"

class CBaseMonster;
struct SHit;

// The creature feels the player by how fast he moves, the nearer the better, and forgets him while he is still. He sees
// on himself how close it is to finding him.
class Detection final : public CreaturePart
{
    shared_str m_picture; // before the player's eyes
    u32 m_picture_id{};

    float m_near_factor{};
    float m_far_factor{};
    float m_range{}; // m
    float m_speed_power{};
    float m_loses{}; // a second

    // Of the level: it comes at the player, it has found him, and there is no more.
    float m_comes{};
    float m_found{};
    float m_most{};

    float m_level{};
    Fvector m_player_was{};
    u32 m_felt_at{};
    bool m_ignores_player{};

public:
    using CreaturePart::CreaturePart;

    void load(pcstr section) override;
    void reinit() override;
    void on_destroy() override { take_picture_off(); }

    void begin_frame() override;
    void update() override;
    void begin_hit(const SHit& hit) override;
    bool engages() const override { return m_level > m_comes; }

    [[nodiscard]] bool ignores_player() const { return m_ignores_player; }
    void ignore_player(bool ignores) { m_ignores_player = ignores; }

    // Whether the creature has found the player: one without the part has when he is its enemy.
    static bool has_found_player(const CBaseMonster& creature);

private:
    bool works() const;
    float share() const;
    void feel();
    void show_picture();
    void take_picture_off();
};
