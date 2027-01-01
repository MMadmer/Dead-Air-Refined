// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How a person takes the player's weapon and his company: the temper, the ladder of the threatened and of those who see it,
// the clock of somebody who is followed. Rules alone: da_ai_social.cpp asks who sees what, and the numbers stand in
// [ai_social*] of dead_air_x64_ai.ltx. The values are given to scripts (dead_air_x64_ai_social.script): append-only.
#pragma once

#include "xrCore/xr_types.h"

#include <algorithm>
#include <array>

namespace DaAi
{
// The same bits for the same number each time.
constexpr u64 splitmix64(u64 value)
{
    value += 0x9E3779B97F4A7C15ull;
    value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ull;
    value = (value ^ (value >> 27)) * 0x94D049BB133111EBull;
    return value ^ (value >> 31);
}

namespace Social
{
inline constexpr u16 nobody = u16(-1);

// What the script says a person is; one of none is left alone.
enum class Person : u8
{
    none,
    ordinary,
    guard,
    trader,
    companion
};

enum class Role : u8
{
    none,
    threatened,
    mate,
    bystander,
    guard,
    followed
};

// Steps of the threatened, a mate and a guard.
enum class Step : u8
{
    calm,
    notice,
    word,
    stand,
    unwatched,
    fight
};

// Steps of a bystander.
enum class Onlooker : u8
{
    looks = 1,
    leaves = 2
};

// Steps of the followed.
enum class Follow : u8
{
    calm,
    glance,
    look,
    word,
    demand,
    turn_away,
    answer
};

enum class Temper : u8
{
    bold,
    careful,
    frightened
};

enum class Cause : u8
{
    none,
    muzzle,
    sights,
    grenade,
    shot,
    blade,
    following,
    crowding,
    staring,
    mate,
    called
};

struct Span
{
    float lo{}, hi{};

    float at(float share) const { return lo + (hi - lo) * share; }
};

// A constant of the person's own, 0 to 1: he is the same man tomorrow.
constexpr float own_share(u16 id, u32 section_crc)
{
    return float(double(splitmix64(u64(id) ^ (u64(section_crc) << 16) ^ 0x50C1A1ull) >> 11) * 0x1.0p-53);
}

struct TemperRules
{
    float rank{}, mates{}, hurt{}, character{}, backed{}, bold_from{}, timid_below{};
    u32 full_company{}; // so many mates and more make him as bold as mates can
    u32 lone_band{}; // the rank from which a man alone may be bold
};

// What a temper comes from.
struct Nature
{
    float faction{}; // the weight of his community
    float health{1.f};
    float own{}; // own_share
    u32 mates{}; // of his squad, near by
    u8 band{1}; // of rank, 1 to 4
    bool armed{}, timid{}, friendly{};
    bool backed{}; // he comes to somebody's help, or stands by a bold one
};

inline Temper temper(const Nature& who, const TemperRules& rules)
{
    if (who.friendly)
        return Temper::careful;
    const float courage = rules.rank * float(who.band - 1) / 3.f + who.faction +
        rules.mates * float(std::min(who.mates, rules.full_company)) / float(rules.full_company) -
        rules.hurt * (1.f - who.health) +
        rules.character * (2.f * who.own - 1.f);
    if (!who.armed || who.timid || courage < rules.timid_below)
        return Temper::frightened;
    const bool alone = !who.mates && !who.backed;
    const float bold_from = rules.bold_from - (who.backed ? rules.backed : 0.f);
    return courage >= bold_from && (!alone || who.band >= rules.lone_band) ? Temper::bold : Temper::careful;
}

// Milliseconds, but for the last.
struct LadderRules
{
    Span notice;
    float word{}, stand{}, voiceless{}, count{};
    std::array<float, 3> calm{}; // under a muzzle, at the first steps, from the stand on
    float lost{}, unwatched{}, rewatched{}, draw{};
    float yields{}, fight_lost{}, fight_m{};
    float pace{}; // of who remembers the player's manner
    float walk{}, talk{}; // the longest way of a guard called to a follower, and how long he stays
    u32 warnings{};
};

// Who climbs a ladder.
struct Climber
{
    float own{};
    u8 last_step{};
    u8 manner{}; // what he remembers, 0 to 2
    bool armed{}, friendly{}, trader{};

    bool may(Step step) const { return last_step >= u8(step); }
};

// What his update finds.
struct Moment
{
    float ms{};
    Cause threat{}; // what threatens him now
    bool aware{}; // he sees the player or has just heard or been told of him
    bool sees{};
    bool watched{}; // the player looks his way
    bool talks{};
    bool room{}; // one more may join the answer
    bool answered{}; // somebody has come at the call
    bool under_fire{}; // the sights lie on him or bullets go past him, and not only within the time he remembers one
};

struct Ladder
{
    u8 step{};
    u8 highest{};
    u8 warned{};
    Temper temper{Temper::careful};
    Cause cause{};
    bool called{};
    // Milliseconds of his own updates.
    float held{}; // under the threat since the step began
    float counted{}; // under the sights without a break since the last warning
    float eased{}; // without a threat, in a fight: with the player's weapon away
    float lost{}; // without knowing of the player, in a fight: without seeing him
    float watched{}, unwatched{};

    void go(u8 to)
    {
        step = to;
        highest = std::max(highest, step);
        held = 0.f;
        if (Step(to) == Step::fight)
            eased = lost = 0.f;
    }
    void go(Step to) { go(u8(to)); }

    void warn()
    {
        if (warned < u8(-1))
            ++warned;
        counted = 0.f;
    }
};

enum class Turn : u8
{
    goes_on,
    over,
    calls // he calls for the guards
};

inline float pace_of(const Climber& who, const LadderRules& rules) { return who.manner ? rules.pace : 1.f; }

inline void count(Ladder& ladder, const Moment& now)
{
    ladder.watched = now.watched ? ladder.watched + now.ms : 0.f;
    ladder.unwatched = now.watched ? 0.f : ladder.unwatched + now.ms;
    ladder.counted = now.under_fire ? ladder.counted + now.ms : 0.f;
}

// The last step is of the bold alone: he sees the player, has warned him and has counted under the sights since.
inline bool fires(const Ladder& ladder, const Moment& now, const Climber& who, const LadderRules& rules)
{
    return ladder.temper == Temper::bold && who.armed && !who.friendly && who.may(Step::fight) && now.sees && now.room &&
        now.under_fire && ladder.warned >= rules.warnings && ladder.counted >= rules.count;
}

// The step a threatened person begins with; calm: he has not taken it in yet. `ms` is the time he has been under the threat.
inline Step notices(float& ms, const Moment& now, const Climber& who, const LadderRules& rules)
{
    if (now.threat == Cause::none || !now.aware || now.talks)
    {
        ms = 0.f;
        return Step::calm;
    }
    if (now.threat == Cause::shot && who.may(Step::stand))
        return Step::stand;
    ms += now.ms;
    if (ms < rules.notice.at(who.own) * pace_of(who, rules))
        return Step::calm;
    return who.manner >= 2 && who.may(Step::word) ? Step::word : Step::notice;
}

inline Turn threatened(Ladder& ladder, const Moment& now, const Climber& who, const LadderRules& rules)
{
    count(ladder, now);
    ladder.lost = now.aware ? 0.f : ladder.lost + now.ms;
    if (now.talks || ladder.lost >= rules.lost)
        return Turn::over;

    const bool pressed = now.threat != Cause::none;
    const bool muzzle = pressed ? now.threat == Cause::muzzle : ladder.cause == Cause::muzzle;
    if (pressed)
    {
        ladder.eased = 0.f;
        ladder.cause = now.threat;
        // A muzzle alone leads no farther than words: the stand is counted from the moment it rises to the sights.
        ladder.held = muzzle && Step(ladder.step) == Step::word ? 0.f : ladder.held + now.ms;
        if (now.threat == Cause::shot && ladder.step < u8(Step::stand) && who.may(Step::stand))
        {
            ladder.go(Step::stand);
            return Turn::goes_on;
        }
    }
    else
    {
        ladder.eased += now.ms;
        if (ladder.eased >= rules.calm[ladder.step >= u8(Step::stand) ? 2 : muzzle ? 0 : 1])
            return Turn::over;
    }

    const float pace = pace_of(who, rules);
    switch (Step(ladder.step))
    {
    case Step::notice:
        if (pressed && who.may(Step::word) && ladder.held >= rules.word * pace)
            ladder.go(Step::word);
        break;
    case Step::word:
        if (pressed && who.may(Step::stand) &&
            ladder.held >= rules.stand * pace + (ladder.warned ? 0.f : rules.voiceless))
        {
            ladder.go(Step::stand);
        }
        break;
    // People act when they are not watched.
    case Step::stand:
        if ((ladder.temper != Temper::bold || who.trader) && who.may(Step::unwatched) &&
            ladder.unwatched >= rules.unwatched)
        {
            ladder.go(Step::unwatched);
        }
        else if (!who.trader && fires(ladder, now, who, rules))
            ladder.go(Step::fight);
        break;
    case Step::unwatched:
        if (ladder.watched >= rules.rewatched)
            ladder.go(Step::stand);
        else if (ladder.temper == Temper::frightened && who.armed && !who.trader && who.may(Step::fight) &&
            ladder.unwatched >= rules.draw && !now.answered)
        {
            ladder.temper = Temper::bold;
            ladder.counted = 0.f;
            ladder.go(Step::stand);
        }
        else if (!ladder.called && (ladder.temper == Temper::frightened || who.trader))
        {
            ladder.called = true;
            return Turn::calls;
        }
        break;
    default: break;
    }
    return Turn::goes_on;
}

// `principal` is the step of the threatened one.
inline Turn mate(Ladder& ladder, u8 principal, const Moment& now, const Climber& who, const LadderRules& rules, float delay)
{
    count(ladder, now);
    if (!principal || now.talks)
        return Turn::over;
    if (Step(ladder.step) == Step::notice)
    {
        // The bold wait until the player looks away, unless it has come to shots.
        if (principal >= u8(Step::stand) && who.may(Step::stand) &&
            (ladder.temper != Temper::bold || ladder.unwatched >= rules.unwatched || principal == u8(Step::fight)))
        {
            ladder.go(Step::stand);
        }
    }
    else if (Step(ladder.step) == Step::stand && principal == u8(Step::fight))
    {
        ladder.held += now.ms;
        if (ladder.temper == Temper::bold && who.armed && !who.friendly && who.may(Step::fight) && now.sees && now.room &&
            ladder.held >= delay)
        {
            ladder.go(Step::fight);
        }
    }
    return Turn::goes_on;
}

inline Turn bystander(Ladder& ladder, bool running, const Moment& now, const Climber& who, float delay)
{
    if (!running || now.talks)
        return Turn::over;
    ladder.held += now.ms;
    if (Onlooker(ladder.step) == Onlooker::looks && ladder.held >= delay && !who.trader &&
        (!who.armed || ladder.temper == Temper::frightened))
    {
        ladder.go(u8(Onlooker::leaves));
    }
    return Turn::goes_on;
}

// `running`: the threat he was called for goes on; `arrived`: he sees the player and stands near enough to speak to him. The
// cause of his ladder tells what he was called for, the moment's what threatens the caller or himself.
inline Turn guard(Ladder& ladder, bool running, bool arrived, const Moment& now, const Climber& who, const LadderRules& rules)
{
    count(ladder, now);
    const bool follower = ladder.cause == Cause::following;
    if (now.talks || (!follower && !running))
        return Turn::over;
    switch (Step(ladder.step))
    {
    case Step::notice:
        ladder.held += now.ms;
        if (arrived && who.may(Step::word))
            ladder.go(Step::word);
        else if (follower && ladder.held >= rules.walk)
            return Turn::over;
        break;
    case Step::word:
        if (follower)
        {
            ladder.held += now.ms;
            return ladder.held >= rules.talk ? Turn::over : Turn::goes_on;
        }
        if (now.threat == Cause::none)
            break;
        ladder.held += now.ms;
        if (ladder.warned && who.may(Step::stand) && ladder.held >= rules.stand)
            ladder.go(Step::stand);
        break;
    case Step::stand:
        if (fires(ladder, now, who, rules))
            ladder.go(Step::fight);
        break;
    default: break;
    }
    return Turn::goes_on;
}

// A fight by the ladder alone ends when the player has put his weapon away, is out of sight for long or has gone.
inline Turn fight(Ladder& ladder, bool weapon_away, float distance, const Moment& now, const LadderRules& rules)
{
    ladder.eased = weapon_away ? ladder.eased + now.ms : 0.f;
    ladder.lost = now.sees ? 0.f : ladder.lost + now.ms;
    return ladder.eased >= rules.yields || ladder.lost >= rules.fight_lost || distance > rules.fight_m ? Turn::over :
                                                                                                         Turn::goes_on;
}

struct FollowRules
{
    float follow_m{}, speed_min{}, same_way{}, behind{};
    float crowd_m{}, crowd_rate{};
    float stare_m{}, stare_rate{};
    float glass_m{}, glass_rate{};
    float decay{};
    std::array<float, 6> steps{}; // seconds at which each step begins
};

// How the player stands to a person.
struct Company
{
    float distance{};
    bool he_walks{}, player_walks{}, behind{}, same_way{};
    bool stared{}; // the player looks at him
    bool glass{}; // and does it through binoculars
    bool queue{}; // at a trader's
};

struct Nuisance
{
    Cause cause{};
    float rate{}; // seconds of the clock a second; below zero he forgets it
};

inline Nuisance nuisance(const Company& company, const FollowRules& rules)
{
    Nuisance worst{Cause::none, -rules.decay};
    const auto weigh = [&worst](bool holds, Cause cause, float rate) {
        if (holds && rate > worst.rate)
            worst = {cause, rate};
    };
    const bool still = !company.he_walks && !company.player_walks;
    weigh(company.he_walks && company.player_walks && company.behind && company.same_way &&
            company.distance <= rules.follow_m, Cause::following, 1.f);
    weigh(still && !company.queue && company.distance <= rules.crowd_m, Cause::crowding, rules.crowd_rate);
    weigh(still && company.stared && company.distance <= rules.stare_m, Cause::staring, rules.stare_rate);
    weigh(company.glass && company.distance <= rules.glass_m, Cause::staring, rules.glass_rate);
    return worst;
}

// The last step of the followed by the last step of the ladder.
constexpr u8 last_follow(u8 last_step)
{
    return last_step >= u8(Step::fight) ? u8(Follow::answer) : std::min(last_step, u8(Follow::demand));
}

struct FollowClock
{
    float seconds{};
    u8 step{};

    // `knows`: he has seen or heard who is about him; without it the clock waits at the first step.
    void pass(float by, bool knows, u8 last, const FollowRules& rules)
    {
        if (!last)
            return;
        const auto begins = [&rules](u8 which) { return rules.steps[which - 1]; };
        seconds = std::clamp(seconds + by, 0.f, begins(step || knows ? last : u8(1)));
        if (seconds <= 0.f)
        {
            step = 0;
            return;
        }
        if (by > 0.f && (step || knows))
        {
            while (step < last && seconds >= begins(u8(step + 1)))
                ++step;
        }
        // A step holds until the clock has fallen to where the one before it began; then he goes on and only looks back.
        else if (step > u8(Follow::look) && seconds < begins(u8(step - 1)))
            step = u8(Follow::look);
    }
};
} // namespace Social
} // namespace DaAi
