// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "creature/ai/monsters/creature_part.h"
#include "creature/ai/monsters/anim_triple.h"

#include <array>

struct SHit;

// Shot low enough, the creature falls down as if it were dead and stands up again a while later. A script may have it
// fall and stand up too.
class FakeDeath final : public CreaturePart
{
public:
    static constexpr size_t ways = 4; // it may fall

private:
    std::array<SAnimationTripleData, ways> m_falls;

    u32 m_fell_at{}; // 0: it does not lie
    u32 m_stood_up_at{};
    u32 m_last_hit_frame{};

    float m_health{}; // it may fall below it
    u8 m_times{};
    u8 m_times_left{};

public:
    using CreaturePart::CreaturePart;

    void load(pcstr section) override;
    void reload() override;
    void reinit() override;
    void update() override;
    void on_hit(const SHit& hit) override;

    // False: it is busy with such a motion already.
    bool fall_down();
    void stand_up();

private:
    void fall();
};
