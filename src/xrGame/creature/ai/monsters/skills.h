// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How a monster chooses: rows of words, the same in the tables of the engine and in a config, asked from the most
// important one down at every update. The first row whose conditions hold is what the monster does.
//
//     <name> = <priority>, <state>[, <condition>]...[, until_done[, <condition to begin>]...]
//
//     panic = 800, Panic, enemy, afraid
//     eat   = 300, Eat, corpse, until_done
//     flee  = 500, Attack_RunAway, until_done, !enemy_is_actor, despondent, rested:10000
//
// A condition is a word, with "!" before it when it must not hold and with ":" before its value if it takes one.
// A skill with until_done begins once its state is able to begin, and goes on until the state is complete. The state
// `none` lets whatever plays go on. The page for authors is docs/dead-air/MODDING.md, "The brain of a mutant".
#pragma once

#include "base/hour_range.h"
#include "creature/ai/monsters/row_text.h"

namespace Skills
{
enum class Word : u8
{
    controlled, // a controller leads it
    enemy,
    enemy_is_actor,
    enemy_unseen, // longer than so many ms
    enemy_nearer, // than so many metres
    engaged, // the enemy is worth a fight to this species
    afraid, // the enemy is too strong for it
    hit, // it remembers a hit
    hit_within, // the last so many ms
    hears_interesting,
    hears_dangerous,
    sound_nearer, // than so many metres: the place of the sound it minds most
    corpse, // it knows a corpse to eat
    despondent, // its morale is gone
    health_below, // a share of the full health
    at_home,
    attacks_on_move, // it bites as it runs
    runs_attack, // it leaps with its blow
    busy, // an animation of a scene or of its own plays
    drags, // it leaps to its prey to drag it away
    hides, // a psy dog is out of its copies
    rest_ordered, // by the leader of the squad
    follow_ordered,
    role, // the leader gave it the role of that name in the attack
    strolls, // it has lain long enough
    chance, // so often
    hour, // the hour of the game is among these, over midnight too: hour:21-5
    social, // the feature switch of that name (da_ai.h) is on
    flag, // a script has raised the flag of that name (brain_flags.h)

    opening, // nothing of this choice has run yet
    after, // the state that ran last
    rested, // so many ms since the skill was last done
};

struct Condition
{
    Word word;
    bool wanted{true};
    float value{};
    u32 state{u32(-1)}; // of `after`
    shared_str name{}; // of `role` and `flag`
    HourRange hours{};
};

struct Skill
{
    shared_str name;
    s32 priority{};
    u32 state{u32(-1)}; // u32(-1): `none`
    bool until_done{};
    xr_vector<Condition> always;
    xr_vector<Condition> to_begin;
};

using Row = RowText::Row;
// The skills of one choice.
using Table = RowText::Ranked<Skill>;

// The rows a config gives a monster, "<choice>.<name>" for a choice below the first one.
struct Overlay
{
    struct Entry
    {
        pcstr section;
        Row row;
        bool taken{};
    };
    xr_vector<Entry> entries;
};

// False with a sentence for the author of the row when it cannot be read.
bool read(const Row& row, Skill& skill, xr_string& mistake);

// Whom a choice is made for.
struct XR_NOVTABLE Chooser
{
    // Every condition but `opening`, `after` and `rested`, which the choice knows by itself.
    virtual bool holds(const Condition& condition) = 0;
    virtual bool can_begin(u32 state) = 0;
    // The state that runs has nothing left to do.
    virtual bool done() = 0;

protected:
    ~Chooser() = default;
};

// What one monster chooses by: skills it shares with others, and when it was last done with each.
class Choice
{
    std::span<const Skill> m_skills;
    xr_vector<u32> m_done_at; // 0: not yet

public:
    Choice() = default;
    // The table outlives the choice.
    explicit Choice(const Table& table) : m_skills(table.items()), m_done_at(m_skills.size()) {}

    void forget(); // when a skill was last done

    // The skill to go on with or to begin; null if no row holds. `last`: the state that ran last, or u32(-1).
    const Skill* choose(Chooser& chooser, u32 last, u32 now);
};
} // namespace Skills
