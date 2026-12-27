// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "creature/ai/monsters/strike_judge.h"

class CAI_Rat;

// The bite of a rat, judged by the clip of it. The rat has no table of blows: a distance is all it is told.
class RatBite final : public StrikeFollower
{
    CAI_Rat& m_rat;
    std::shared_ptr<strike::Book> m_book;
    std::optional<strike::Strike> m_strike;
    collide::rq_results m_found;

    bool lands(const strike::Strike& stroke, const CEntityAlive& victim) override;
    void swung(const strike::Strike&) override {}
    void judged(const strike::Strike& stroke, const CEntityAlive& victim, bool hits, float nearest, float share) override;

public:
    explicit RatBite(CAI_Rat& rat) : m_rat(rat) {}

    void learn(MotionID clip, float distance);
    // Before the rat moves in a frame, while it attacks.
    void look(const BlendRef& playing, const CEntityAlive* victim);

    // The clip shows where it bites; otherwise the rat hurts by the clock.
    [[nodiscard]] bool plain() const { return m_strike && m_strike->plain(); }
    // From how far it is sure to land.
    [[nodiscard]] float lands_within() const;
};
