// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a creature takes to be so of the others: a belief for each of them, by the number of the object. Every sense and
// every word of another creature comes in as an estimate; what is kept of two of them is decided here. People and mutants
// hold their knowledge in the same store and differ in the rules and in what tells them.
#pragma once

#include "xrCore/xrCore.h"
#include "xrCommon/xr_vector.h"
#include "Common/world/ObjectHandle.h"
#include "xrEngine/Feel_Touch.h"

namespace Perception
{
// Saved with the beliefs of people and given to scripts: values are append-only.
enum class Source : u8
{
    none,
    seen,
    heard_shot,
    heard_step,
    heard_reload,
    heard_item,
    heard_voice,
    hit,
    near_miss,
    muzzle_flash,
    flashlight,
    report_voice,
    report_hushed,
    report_radio,
    report_gesture,
    report_pda,
    report_hq,
    witness,
    script,
    restored,
    scent, // a mutant that is near enough needs neither eyes nor ears
    kin // the mutants around it
};

struct Estimate
{
    Fvector pos{}; // as it was perceived: the truth and the error of the observation
    float err{}; // radius the creature itself assumes
    u32 t_observed{};
    u16 target{u16(-1)};
    u16 reporter{u16(-1)};
    Source source{Source::none};
    float confidence{};
    u32 vertex{u32(-1)}; // level vertex of pos
};

struct Belief
{
    Estimate e;
    Fvector vel{}; // last seen velocity: an enemy that has just left the sight goes on with it for a while
    u32 t_received{};
    u32 t_seen_own{}; // last time the creature's own eyes confirmed the target (0 = never)
    u32 t_seen_frame{};
    bool enemy{};
    ObjectHandle object; // whom it is about, for who asks more of him than his id: the id may be another's by now
};

struct BeliefRules
{
    u32 most; // beliefs at a time; the oldest gives way, one about no enemy first
    u32 reacquire_ms; // a sighting after a gap longer than this says nothing about the speed in between
    float age_growth; // metres of error an estimate gains a second
    float age_cap; // and the error it stops at
};

// The error of an estimate as it stands at a time.
float error_at(const Estimate& estimate, u32 time, const BeliefRules& rules);
// Where the target is taken to be: one that was seen last keeps its velocity for `window_ms`.
Fvector place_at(const Belief& belief, u32 time, u32 window_ms);

class Beliefs
{
    xr_vector<Belief> m_beliefs;

public:
    struct Outcome
    {
        bool taken; // false: what is known already is better
        bool acquired; // the own eyes had not had the target for a while
        bool evicted; // another belief gave way
    };

    // An own sighting is always taken. Of the rest the more precise one as it stands now is kept, the newer of two equals
    // unless the other is a sighting.
    Outcome take(const Estimate& estimate, bool enemy, u32 time, u32 frame, const BeliefRules& rules);

    [[nodiscard]] Belief* find(u16 target);
    [[nodiscard]] const Belief* find(u16 target) const { return const_cast<Beliefs*>(this)->find(target); }
    // False when there was none.
    bool forget(u16 target);
    // Goes over all of them: the visitor may change a belief, and one it answers false for is forgotten.
    template <typename Visitor>
    void review(const Visitor& keep)
    {
        for (size_t index = m_beliefs.size(); index-- > 0;)
        {
            if (!keep(m_beliefs[index]))
                m_beliefs.erase(m_beliefs.begin() + index);
        }
    }

    // For what was saved: as it is.
    void restore(const Belief& belief) { m_beliefs.push_back(belief); }
    void reserve(size_t count) { m_beliefs.reserve(count); }
    void clear() { m_beliefs.clear(); }

    [[nodiscard]] bool empty() const { return m_beliefs.empty(); }
    [[nodiscard]] size_t size() const { return m_beliefs.size(); }
    [[nodiscard]] auto begin() { return m_beliefs.begin(); }
    [[nodiscard]] auto end() { return m_beliefs.end(); }
    [[nodiscard]] auto begin() const { return m_beliefs.begin(); }
    [[nodiscard]] auto end() const { return m_beliefs.end(); }
};
} // namespace Perception
