// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/perception/beliefs.h"

#include "xrCore/Tuning.h"

#include <algorithm>

namespace Perception
{
namespace
{
// configs\engine\creature_senses.ltx
struct BelievedData
{
    float pace_by_new;

    void Read(const Tuning::Section& in) { in(pace_by_new, "pace_by_new"); }
};
const Tuning::Table<BelievedData> g_believed{"engine_sight"};
} // namespace

float error_at(const Estimate& estimate, u32 time, const BeliefRules& rules)
{
    const float age = time > estimate.t_observed ? float(time - estimate.t_observed) / 1000.f : 0.f;
    return estimate.err + _min(rules.age_growth * age, _max(0.f, rules.age_cap - estimate.err));
}

Fvector place_at(const Belief& belief, u32 time, u32 window_ms)
{
    if (belief.e.source != Source::seen || belief.vel.similar(Fvector().set(0.f, 0.f, 0.f)) || !belief.t_seen_own)
        return belief.e.pos;
    const u32 elapsed = _min(time - belief.t_seen_own, window_ms);
    return Fvector().mad(belief.e.pos, belief.vel, float(elapsed) / 1000.f);
}

Belief* Beliefs::find(u16 target)
{
    const auto found = std::find_if(
        m_beliefs.begin(), m_beliefs.end(), [target](const Belief& belief) { return belief.e.target == target; });
    return found == m_beliefs.end() ? nullptr : &*found;
}

bool Beliefs::forget(u16 target)
{
    return std::erase_if(m_beliefs, [target](const Belief& belief) { return belief.e.target == target; }) != 0;
}

Beliefs::Outcome Beliefs::take(const Estimate& estimate, bool enemy, u32 time, u32 frame, const BeliefRules& rules)
{
    Outcome outcome{};
    Belief* belief = find(estimate.target);
    const bool seen = estimate.source == Source::seen;

    if (!seen && belief && belief->e.source != Source::none)
    {
        const float incoming = error_at(estimate, time, rules);
        const float held = error_at(belief->e, time, rules);
        if (incoming > held || (incoming == held && belief->e.source == Source::seen))
        {
            belief->enemy = enemy;
            return outcome;
        }
    }

    if (!belief)
    {
        if (m_beliefs.size() < rules.most)
            belief = &m_beliefs.emplace_back();
        else
        {
            belief = &*std::min_element(m_beliefs.begin(), m_beliefs.end(), [](const Belief& a, const Belief& b) {
                return a.enemy != b.enemy ? !a.enemy : a.t_received < b.t_received;
            });
            *belief = {};
            outcome.evicted = true;
        }
    }

    Fvector velocity{};
    if (seen)
    {
        outcome.acquired = !belief->t_seen_own || time > belief->t_seen_own + rules.reacquire_ms;
        if (!outcome.acquired && belief->e.source == Source::seen && time > belief->t_seen_own)
        {
            const float dt = float(time - belief->t_seen_own) / 1000.f;
            velocity.sub(estimate.pos, belief->e.pos).div(dt);
            velocity.y = 0.f;
            velocity.lerp(belief->vel, velocity, g_believed->pace_by_new);
        }
        belief->t_seen_own = time;
        belief->t_seen_frame = frame;
    }
    belief->e = estimate;
    belief->vel = velocity;
    belief->t_received = time;
    belief->enemy = enemy;
    outcome.taken = true;
    return outcome;
}
} // namespace Perception
