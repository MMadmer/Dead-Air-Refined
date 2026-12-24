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

#include <span>
#include <string_view>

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
    corpse, // it knows a corpse to eat
    despondent, // its morale is gone
    health_below, // a share of the full health
    at_home,
    attacks_on_move, // it bites as it runs
    runs_attack, // it leaps with its blow
    busy, // an animation of a scene or of its own plays
    drags, // it leaps to its prey to drag it away
    hides, // a psy dog is out of its copies
    scans, // a burer looks round for what it has felt
    rest_ordered, // by the leader of the squad
    follow_ordered,
    strolls, // it has lain long enough
    chance, // so often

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
};

struct Skill
{
    shared_str name;
    s32 priority{};
    u32 state{u32(-1)}; // u32(-1): `none`
    bool until_done{};
    xr_vector<Condition> always;
    xr_vector<Condition> to_begin;
    u32 done_at{};
};

// A row as it is written.
struct Row
{
    pcstr name;
    pcstr words;
};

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
    virtual bool holds(Word word, float value) = 0;
    virtual bool can_begin(u32 state) = 0;
    // The state that runs has nothing left to do.
    virtual bool done() = 0;

protected:
    ~Chooser() = default;
};

class Choice
{
    xr_vector<Skill> m_skills; // the most important first, equals in the order they came

public:
    // In place of the skill of the same name if there is one.
    void put(Skill&& skill);
    void remove(std::string_view name);
    void forget(); // when a skill was last done

    // The skill to go on with or to begin; null if no row holds. `last`: the state that ran last, or u32(-1).
    const Skill* choose(Chooser& chooser, u32 last, u32 now);

    std::span<const Skill> skills() const { return m_skills; }
};
} // namespace Skills
