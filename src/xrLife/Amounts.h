// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What more than one of the systems reads out of configs\engine\life_*.ltx (DATA.md); what one of them alone asks for
// stands in its own file.
#pragma once

#include "Measures.h"
#include "Numbers.h"

#include "xrCore/Tuning.h"

namespace life
{
// A time the file says in minutes, hours or days.
inline void read_time(const Tuning::Section& in, Time& value, const pcstr key, const Time unit)
{
    in(value, key, 0, never / unit);
    value *= unit;
}
inline void read_time(const Tuning::Section& in, Ivector2& range, const pcstr key, const Time unit)
{
    in(range, key, 0, s32(never / 2 / unit));
    range.mul(s32(unit));
}

// From the least to the most of a range, both among them.
[[nodiscard]] inline s32 roll(Dice& dice, const Ivector2& range) { return dice.between(range.x, range.y); }
[[nodiscard]] inline s32 roll(Dice&& dice, const Ivector2& range) { return dice.between(range.x, range.y); }

// From the least to the most by the whole minute, the most not reached.
[[nodiscard]] inline Time by_minutes(Dice& dice, const Ivector2& range)
{
    return Time(range.x) + dice.below(u32(range.y - range.x) / minute) * minute;
}

// What an entry of the journal is worth telling.
struct Weights
{
    s32 killed, killed_for_step, killed_with_role, left, left_for_step, rose, rose_for_step;
    u8 wounded, fought_near, turned, cared_for, helped, came_in, joined_company, joined_faction, home_lost, missing,
        missing_saved, missing_dead, threat, succeeded, dream_reached, evening, base_changed, outpost_changed,
        place_changed, raid_ordered, campaign_began, campaign_over, truce_made, toll_paid, purse_robbed,
        caravan_robbed, caravan_lost, caravan_ordered, delivered, found_near, hunted, nest_cleared, nest_settled,
        nest_settled_rare, story_told, call_saved, call_met, call_unanswered, call_cheated, studied, task_done,
        task_done_dear;
    u32 fought, fought_for_each, fought_most, found, found_for_each, found_counted;

    void Read(const Tuning::Section& in)
    {
        in(killed, "killed", 0);
        in(killed_for_step, "killed_for_step", 0);
        in(killed_with_role, "killed_with_role", 0);
        in(wounded, "wounded", 0, 100);
        in(fought, "fought");
        in(fought_for_each, "fought_for_each");
        in(fought_most, "fought_most", 0, 100);
        in(fought_near, "fought_near", 0, 100);
        in(turned, "turned", 0, 100);
        in(cared_for, "cared_for", 0, 100);
        in(helped, "helped", 0, 100);
        in(came_in, "came_in", 0, 100);
        in(left, "left", 0);
        in(left_for_step, "left_for_step", 0);
        in(joined_company, "joined_company", 0, 100);
        in(joined_faction, "joined_faction", 0, 100);
        in(home_lost, "home_lost", 0, 100);
        in(missing, "missing", 0, 100);
        in(missing_saved, "missing_saved", 0, 100);
        in(missing_dead, "missing_dead", 0, 100);
        in(threat, "threat", 0, 100);
        in(rose, "rose", 0);
        in(rose_for_step, "rose_for_step", 0);
        in(succeeded, "succeeded", 0, 100);
        in(dream_reached, "dream_reached", 0, 100);
        in(evening, "evening", 0, 100);
        in(base_changed, "base_changed", 0, 100);
        in(outpost_changed, "outpost_changed", 0, 100);
        in(place_changed, "place_changed", 0, 100);
        in(raid_ordered, "raid_ordered", 0, 100);
        in(campaign_began, "campaign_began", 0, 100);
        in(campaign_over, "campaign_over", 0, 100);
        in(truce_made, "truce_made", 0, 100);
        in(toll_paid, "toll_paid", 0, 100);
        in(purse_robbed, "purse_robbed", 0, 100);
        in(caravan_robbed, "caravan_robbed", 0, 100);
        in(caravan_lost, "caravan_lost", 0, 100);
        in(caravan_ordered, "caravan_ordered", 0, 100);
        in(delivered, "delivered", 0, 100);
        in(found, "found");
        in(found_for_each, "found_for_each");
        in(found_counted, "found_counted");
        in(found_near, "found_near", 0, 100);
        in(hunted, "hunted", 0, 100);
        in(nest_cleared, "nest_cleared", 0, 100);
        in(nest_settled, "nest_settled", 0, 100);
        in(nest_settled_rare, "nest_settled_rare", 0, 100);
        in(story_told, "story_told", 0, 100);
        in(call_saved, "call_saved", 0, 100);
        in(call_met, "call_met", 0, 100);
        in(call_unanswered, "call_unanswered", 0, 100);
        in(call_cheated, "call_cheated", 0, 100);
        in(studied, "studied", 0, 100);
        in(task_done, "task_done", 0, 100);
        in(task_done_dear, "task_done_dear", 0, 100);
    }
};
inline const Tuning::Table<Weights> g_weights{"engine_life_weights"};

// By how much a tie changes.
struct Ties
{
    s32 saved, friend_saved, helped_in_fight, stood_together, gave, foe_killed, found_again, debt_paid, leads,
        evening, robbed, wounded, friend_hurt, attacked, dead_robbed, call_saved, call_met, caller_met,
        caller_cheated, heard_met, heard_cheated, story, task_done, task_done_dear;

    void Read(const Tuning::Section& in)
    {
        in(saved, "saved", -100, 100);
        in(friend_saved, "friend_saved", -100, 100);
        in(helped_in_fight, "helped_in_fight", -100, 100);
        in(stood_together, "stood_together", -100, 100);
        in(gave, "gave", -100, 100);
        in(foe_killed, "foe_killed", -100, 100);
        in(found_again, "found_again", -100, 100);
        in(debt_paid, "debt_paid", -100, 100);
        in(leads, "leads", -100, 100);
        in(evening, "evening", -100, 100);
        in(robbed, "robbed", -100, 100);
        in(wounded, "wounded", -100, 100);
        in(friend_hurt, "friend_hurt", -100, 100);
        in(attacked, "attacked", -100, 100);
        in(dead_robbed, "dead_robbed", -100, 100);
        in(call_saved, "call_saved", -100, 100);
        in(call_met, "call_met", -100, 100);
        in(caller_met, "caller_met", -100, 100);
        in(caller_cheated, "caller_cheated", -100, 100);
        in(heard_met, "heard_met", -100, 100);
        in(heard_cheated, "heard_cheated", -100, 100);
        in(story, "story", -100, 100);
        in(task_done, "task_done", -100, 100);
        in(task_done_dear, "task_done_dear", -100, 100);
    }
};
inline const Tuning::Table<Ties> g_ties{"engine_life_ties"};

struct Loads
{
    u32 rounds, magazines;

    void Read(const Tuning::Section& in)
    {
        in(rounds, "rounds", 1);
        in(magazines, "magazines", 1, rounds);
    }
};
inline const Tuning::Table<Loads> g_loads{"engine_life_loads"};

struct Needs
{
    Ivector2 pull;

    void Read(const Tuning::Section& in)
    {
        in(pull, "pull", 0, 1000000);
    }
};
inline const Tuning::Table<Needs> g_needs{"engine_life_needs"};

// The factor of a choice by a need of so many thousandths.
[[nodiscard]] inline s64 pull_of(const s32 need)
{
    const Ivector2& pull = g_needs->pull;
    return pull.x + s64(pull.y - pull.x) * need / whole;
}

// The night on a road.
struct Dark
{
    Night hours;

    void Read(const Tuning::Section& in)
    {
        in(hours.from, "from", 0, 24);
        in(hours.to, "to", 0, 24);
    }
};
inline const Tuning::Table<Dark> g_dark{"engine_life_night"};

struct Bounds
{
    Ivector2 wish;
    s32 fastest;

    void Read(const Tuning::Section& in)
    {
        in(wish, "wish", 0, 1000000);
        in(fastest, "fastest", 0);
    }
};
inline const Tuning::Table<Bounds> g_bounds{"engine_life_bounds"};
} // namespace life
