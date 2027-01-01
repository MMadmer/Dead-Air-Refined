// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How a mutant chooses what to do (src/xrGame/creature/ai/monsters/skills.h): the rows of every species against its rules
// written out as code, over all the facts they ask for.
#include "Common/Common.hpp"
#include "xrEngine/stdafx.h"

#include "xrGame/creature/ai/monsters/brain_rows.h"
#include "xrGame/creature/ai/monsters/state_defs.h"

#include "check.h"

#include <initializer_list>
#include <optional>
#include <set>
#include <string>

using Skills::Word;

namespace
{
constexpr u32 nothing = u32(-1);

struct Facts
{
    bool controlled, enemy, actor, hides, afraid, hit, hit_lately, interesting, dangerous, corpse, busy, drags;
    bool begins; // the state asked for can begin
    bool done; // the state that ran last is complete
    u32 last; // the state that ran last
    bool social; // the feature switch
    bool within_5, within_60; // metres to the sound
};

struct Mind final : Skills::Chooser
{
    const Facts& facts;

    explicit Mind(const Facts& facts) : facts(facts) {}

    bool holds(const Skills::Condition& condition) override
    {
        switch (condition.word)
        {
        case Word::controlled: return facts.controlled;
        case Word::enemy:
        case Word::engaged: return facts.enemy;
        case Word::enemy_is_actor: return facts.enemy && facts.actor;
        case Word::hides: return facts.hides;
        case Word::afraid: return facts.afraid;
        case Word::hit: return facts.hit;
        case Word::hit_within: return facts.hit && facts.hit_lately;
        case Word::hears_interesting: return facts.interesting;
        case Word::hears_dangerous: return facts.dangerous;
        case Word::corpse: return facts.corpse;
        case Word::busy: return facts.busy;
        case Word::drags: return facts.drags;
        case Word::social: return facts.social;
        case Word::sound_nearer: return condition.value < 30.f ? facts.within_5 : facts.within_60;
        default: CHECK(!"a word no species asks for at its root"); return false;
        }
    }
    bool can_begin(u32) override { return facts.begins; }
    bool done() override { return facts.done; }
};

Skills::Table table_of(const auto& rows)
{
    Skills::Table table;
    for (const Skills::Row& row : rows)
    {
        Skills::Skill skill;
        xr_string mistake;
        CHECK(Skills::read(row, skill, mistake), "%s = %s: %s", row.name, row.words, mistake.c_str());
        table.put(std::move(skill));
    }
    return table;
}

bool goes_on(const Facts& f, u32 state) { return f.last == state ? !f.done : f.begins; }
u32 fights(const Facts& f) { return f.afraid ? eStatePanic : eStateAttack; }
u32 eats_or_rests(const Facts& f) { return f.corpse && goes_on(f, eStateEat) ? eStateEat : eStateRest; }

// What is heard, the first of the two that is asked for first.
std::optional<u32> hears(const Facts& f, bool interesting_first)
{
    if (interesting_first && f.interesting)
        return eStateHearInterestingSound;
    if (f.dangerous)
        return eStateHearDangerousSound;
    if (f.interesting)
        return eStateHearInterestingSound;
    return {};
}

// Who is shy runs from what is near, and lifts its head at what is far.
std::optional<u32> heeds(const Facts& f, bool interesting_first)
{
    const auto to = [&f](bool heard, bool is_near) -> std::optional<u32> {
        if (heard && is_near)
            return eStateHearDangerousSound;
        if (heard && goes_on(f, eStateRaiseHead))
            return eStateRaiseHead;
        return {};
    };
    const auto noise = to(f.interesting, f.within_5), shot = to(f.dangerous, f.within_60);
    return interesting_first ? (noise ? noise : shot) : (shot ? shot : noise);
}

u32 boar(const Facts& f)
{
    if (f.controlled)
        return eStateControlled;
    if (f.enemy)
        return fights(f);
    if (f.hit)
        return eStateHitted;
    return hears(f, true).value_or(eats_or_rests(f));
}

u32 flesh(const Facts& f)
{
    if (!f.controlled && f.enemy && f.hit)
        return eStateAttack;
    if (!f.social || f.controlled || f.enemy || f.hit)
        return boar(f);
    return heeds(f, true).value_or(eats_or_rests(f));
}

u32 cat(const Facts& f)
{
    if (f.enemy)
        return fights(f);
    if (f.hit)
        return eStateHitted;
    return hears(f, false).value_or(eats_or_rests(f));
}

u32 chimera(const Facts& f)
{
    if (f.enemy)
        return fights(f);
    return hears(f, false).value_or(eats_or_rests(f));
}

u32 fracture(const Facts& f)
{
    if (f.enemy)
        return fights(f);
    if (f.hit)
        return eStateHitted;
    if (f.interesting || f.dangerous)
        return eStateHearDangerousSound;
    return eats_or_rests(f);
}

u32 tushkano(const Facts& f)
{
    if (f.controlled)
        return eStateControlled;
    if (!f.social || f.enemy || f.hit)
        return fracture(f);
    return heeds(f, false).value_or(eats_or_rests(f));
}

u32 pseudodog(const Facts& f)
{
    if (f.enemy)
        return fights(f);
    if (f.hit)
        return eStateHitted;
    return hears(f, true).value_or(eats_or_rests(f));
}

u32 psy_dog(const Facts& f) { return f.enemy && f.actor && f.hides ? u32(eStateAttack_Psy) : pseudodog(f); }

u32 controller(const Facts& f) { return f.enemy ? u32(eStateAttack) : pseudodog(f); }

u32 burer(const Facts& f)
{
    if (f.enemy)
        return fights(f);
    if (f.hit && f.hit_lately)
        return eStateHitted;
    if (const auto heard = hears(f, true))
        return *heard;
    return eats_or_rests(f);
}

u32 zombie(const Facts& f)
{
    if (f.busy)
        return nothing;
    if (f.controlled)
        return eStateControlled;
    if (f.enemy)
        return eStateAttack;
    if (f.interesting || f.dangerous)
        return eStateHearInterestingSound;
    return eats_or_rests(f);
}

u32 poltergeist(const Facts& f) { return f.enemy ? eStateAttack_AttackHidden : eStateRest; }

u32 bloodsucker(const Facts& f)
{
    if (f.drags)
        return eStateCustom;
    if (f.busy)
        return nothing;
    if (f.enemy)
        return goes_on(f, eStateVampire_Execute) ? u32(eStateVampire_Execute) : fights(f);
    if (f.hit)
        return eStateHitted;
    return hears(f, true).value_or(eats_or_rests(f));
}

u32 dog(const Facts& f)
{
    if (f.controlled)
        return eStateControlled;
    if (f.enemy)
        return fights(f);
    if (f.hit)
        return eStateHitted;
    if (const auto heard = hears(f, true))
        return *heard;
    return f.busy ? nothing : eats_or_rests(f);
}

// The last three facts are asked for by those who are shy.
void compare(pcstr species, const BrainRows::Rows& rows, u32 (*rules)(const Facts&), bool is_shy = false)
{
    const Skills::Table table = table_of(rows);
    u32 wrong = 0;
    for (const u32 last :
        {nothing, u32(eStateRest), u32(eStateEat), u32(eStateVampire_Execute), u32(eStateRaiseHead)})
    {
        for (u32 bits = 0; bits < 1u << (is_shy ? 17 : 14); ++bits)
        {
            const auto bit = [bits](u32 i) { return (bits >> i & 1) != 0; };
            const Facts facts{bit(0), bit(1), bit(2), bit(3), bit(4), bit(5), bit(6), bit(7), bit(8), bit(9), bit(10),
                bit(11), bit(12), bit(13), last, bit(14), bit(15), bit(15) || bit(16)};
            Mind mind(facts);
            Skills::Choice choice(table);
            const Skills::Skill* const skill = choice.choose(mind, last, 1000);
            const u32 state = skill ? skill->state : nothing;
            if (state != rules(facts) && !wrong++)
                tests::fail(__FILE__, __LINE__, species, "facts %x after %s: %s instead of %s", bits, state_name(last),
                    state_name(state), state_name(rules(facts)));
        }
    }
    CHECK(!wrong, "%s: %u of the cases", species, wrong);
}

// The facts of the choices below the root, a bit each.
struct Below final : Skills::Chooser
{
    std::set<Word> true_words;
    std::set<u32> begins;
    bool complete{};
    float hour{};

    bool holds(const Skills::Condition& condition) override
    {
        return condition.word == Word::hour ? condition.hours.holds(hour) : holds(condition.word);
    }
    bool holds(Word word) const { return true_words.contains(word); }
    bool can_begin(u32 state) override { return begins.contains(state); }
    bool done() override { return complete; }
};
} // namespace

TEST(brains, every_row_is_read)
{
    const auto check = [](pcstr choice, const BrainRows::Rows& rows) {
        std::set<std::string> names;
        for (const Skills::Row& row : rows)
        {
            Skills::Skill skill;
            xr_string mistake;
            CHECK(Skills::read(row, skill, mistake), "%s: %s = %s: %s", choice, row.name, row.words, mistake.c_str());
            CHECK(names.insert(row.name).second, "%s: %s stands twice", choice, row.name);
            CHECK(skill.state == nothing || state_by_name(state_name(skill.state)) == skill.state);
        }
        // Whatever a monster knows, it does something.
        Skills::Skill last;
        xr_string mistake;
        CHECK(Skills::read(rows.back(), last, mistake) && !last.until_done && last.always.empty(), "%s", choice);
    };
    check("bloodsucker", BrainRows::bloodsucker);
    check("boar", BrainRows::boar);
    check("burer", BrainRows::burer);
    check("cat", BrainRows::cat);
    check("chimera", BrainRows::chimera);
    check("controller", BrainRows::controller);
    check("dog", BrainRows::dog);
    check("flesh", BrainRows::flesh);
    check("fracture", BrainRows::fracture);
    check("poltergeist", BrainRows::poltergeist);
    check("pseudodog", BrainRows::pseudodog);
    check("psy_dog", BrainRows::psy_dog);
    check("tushkano", BrainRows::tushkano);
    check("zombie", BrainRows::zombie);
    check("attack", BrainRows::attack);
    check("rest", BrainRows::rest);
    check("poltergeist_rest", BrainRows::poltergeist_rest);
    (void)table_of(BrainRows::round_of_day);
    (void)table_of(BrainRows::round_of_night);
}

TEST(brains, species_choose_by_their_rules)
{
    compare("bloodsucker", BrainRows::bloodsucker, bloodsucker);
    compare("boar", BrainRows::boar, boar);
    compare("burer", BrainRows::burer, burer);
    compare("cat", BrainRows::cat, cat);
    compare("chimera", BrainRows::chimera, chimera);
    compare("controller", BrainRows::controller, controller);
    compare("dog", BrainRows::dog, dog);
    compare("flesh", BrainRows::flesh, flesh, true);
    compare("fracture", BrainRows::fracture, fracture);
    compare("poltergeist", BrainRows::poltergeist, poltergeist);
    compare("pseudodog", BrainRows::pseudodog, pseudodog);
    compare("psy_dog", BrainRows::psy_dog, psy_dog);
    compare("tushkano", BrainRows::tushkano, tushkano, true);
    compare("zombie", BrainRows::zombie, zombie);
}

TEST(brains, attack_chooses_by_its_rules)
{
    static constexpr u32 states[] = {eStateAttack_MoveToHomePoint, eStateAttack_Steal, eStateAttackCamp,
        eStateAttack_RunAttack, eStateAttack_Melee};
    static constexpr Word words[] = {
        Word::enemy_unseen, Word::enemy_is_actor, Word::despondent, Word::attacks_on_move, Word::runs_attack};

    const Skills::Table table = table_of(BrainRows::attack);
    u32 wrong = 0;
    for (const u32 last : {nothing, u32(eStateAttack_MoveToHomePoint), u32(eStateAttack_Steal), u32(eStateAttackCamp),
             u32(eStateAttack_FindEnemy), u32(eStateAttack_RunAway), u32(eStateAttack_RunAttack),
             u32(eStateAttack_Melee), u32(eStateAttack_Run)})
    {
        for (u32 bits = 0; bits < 1u << 11; ++bits)
        {
            Below mind;
            mind.begins.insert(eStateAttack_RunAway);
            for (u32 i = 0; i < 5; ++i)
            {
                if (bits >> i & 1)
                    mind.begins.insert(states[i]);
                if (bits >> (5 + i) & 1)
                    mind.true_words.insert(words[i]);
            }
            mind.complete = bits >> 10 & 1;

            const auto holds = [&mind](Word word) { return mind.true_words.contains(word); };
            const auto on = [&](u32 state) { return last == state ? !mind.complete : mind.begins.contains(state); };
            const auto from_the_start = [&](u32 state) {
                return last == state ? !mind.complete : last == nothing && mind.begins.contains(state);
            };
            const auto rules = [&]() -> u32 {
                if (on(eStateAttack_MoveToHomePoint))
                    return eStateAttack_MoveToHomePoint;
                if (from_the_start(eStateAttack_Steal))
                    return eStateAttack_Steal;
                if (from_the_start(eStateAttackCamp))
                    return eStateAttackCamp;
                if (holds(Word::enemy_unseen))
                    return eStateAttack_FindEnemy;
                if (last == eStateAttack_RunAway ? !mind.complete :
                                                   !holds(Word::enemy_is_actor) && holds(Word::despondent))
                    return eStateAttack_RunAway;
                if (!holds(Word::attacks_on_move) && holds(Word::runs_attack) &&
                    (last == eStateAttack_Run ? mind.begins.contains(eStateAttack_RunAttack) :
                                                last == eStateAttack_RunAttack && !mind.complete))
                    return eStateAttack_RunAttack;
                if (holds(Word::attacks_on_move))
                    return eStateAttack_Attack_On_Run;
                return on(eStateAttack_Melee) ? eStateAttack_Melee : eStateAttack_Run;
            };

            Skills::Choice choice(table);
            const Skills::Skill* const skill = choice.choose(mind, last, 100000);
            if ((!skill || skill->state != rules()) && !wrong++)
                tests::fail(__FILE__, __LINE__, "attack", "facts %x after %s: %s instead of %s", bits, state_name(last),
                    skill ? state_name(skill->state) : "nothing", state_name(rules()));
        }
    }
    CHECK(!wrong, "%u of the cases", wrong);
}

TEST(brains, rest_chooses_by_its_rules)
{
    static constexpr u32 states[] = {
        eStateSmartTerrainTask, eStateCustomMoveToRestrictor, eStateRest_MoveToHomePoint};
    constexpr u32 rounds = eStateRest_Round;

    u32 wrong = 0;
    for (const bool flies : {false, true})
    {
        const Skills::Table table = table_of(flies ? BrainRows::poltergeist_rest : BrainRows::rest);
        Skills::Choice choice(table);
        for (const u32 last : {nothing, states[0], states[1], states[2], rounds, u32(eStateRest_Idle)})
        {
            for (u32 bits = 0; bits < 1u << 9; ++bits)
            {
                Below mind;
                for (u32 i = 0; i < 3; ++i)
                    if (bits >> i & 1)
                        mind.begins.insert(states[i]);
                const bool rests = bits >> 3 & 1, follows = bits >> 4 & 1, strolls = bits >> 5 & 1;
                if (rests)
                    mind.true_words.insert(Word::rest_ordered);
                if (follows)
                    mind.true_words.insert(Word::follow_ordered);
                if (strolls)
                    mind.true_words.insert(Word::strolls);
                mind.complete = bits >> 6 & 1;
                const bool social = bits >> 7 & 1;
                if (social)
                    mind.true_words.insert(Word::social);
                if (bits >> 8 & 1)
                    mind.begins.insert(rounds);

                const auto rules = [&]() -> u32 {
                    for (const u32 state : states)
                        if (last == state ? !mind.complete : mind.begins.contains(state))
                            return state;
                    if (flies)
                        return eStateRest_WalkGraphPoint;
                    if (rests)
                        return eStateSquad_Rest;
                    if (follows)
                        return eStateSquad_RestFollow;
                    if (social && (last == rounds ? !mind.complete : mind.begins.contains(rounds)))
                        return rounds;
                    return strolls ? eStateRest_WalkGraphPoint : eStateRest_Idle;
                };
                const Skills::Skill* const skill = choice.choose(mind, last, 1000);
                wrong += !skill || skill->state != rules();
            }
        }
    }
    CHECK(!wrong, "%u of the cases", wrong);
}

// The hours of a day and of a night, with a home that has a place of every kind.
TEST(brains, the_round_follows_the_hour)
{
    const auto at = [](const BrainRows::Rows& rows, float hour, std::initializer_list<u32> places) {
        const Skills::Table table = table_of(rows);
        Skills::Choice choice(table);
        Below mind;
        mind.hour = hour;
        mind.begins = places;
        const Skills::Skill* const skill = choice.choose(mind, nothing, 1000);
        return skill ? skill->state : nothing;
    };
    const std::initializer_list<u32> all = {eStateRest_Den, eStateRest_Water, eStateRest_Carrion, eStateRest_Shelter};
    for (u32 half = 0; half < 48; ++half)
    {
        const float hour = float(half) * .5f;
        const u32 by_day = hour < 5 || hour >= 21 ? u32(eStateRest_Den) : hour < 8 ? u32(eStateRest_Water) :
            hour >= 12 && hour < 15 ? u32(eStateRest_Shelter) : u32(eStateRest_Carrion);
        const u32 by_night = hour >= 6 && hour < 19 ? u32(eStateRest_Den) : hour >= 19 && hour < 22 ?
            u32(eStateRest_Water) : u32(eStateRest_Carrion);
        CHECK(at(BrainRows::round_of_day, hour, all) == by_day, "%f", hour);
        CHECK(at(BrainRows::round_of_night, hour, all) == by_night, "%f", hour);
    }
    // Without water about, or anything at all.
    CHECK(at(BrainRows::round_of_day, 6, {eStateRest_Den, eStateRest_Carrion}) == eStateRest_Carrion);
    CHECK(at(BrainRows::round_of_day, 6, {eStateRest_Den}) == nothing);
}

// Who has drunk does not go to drink again when he is called away and begins his round anew.
TEST(brains, the_round_remembers_what_is_done)
{
    const Skills::Table table = table_of(BrainRows::round_of_day);
    Skills::Choice choice(table);
    Below mind;
    mind.hour = 6;
    mind.begins = {eStateRest_Water, eStateRest_Carrion};
    const auto chosen = [&](u32 last, u32 now) {
        const Skills::Skill* const skill = choice.choose(mind, last, now);
        return skill ? skill->state : nothing;
    };
    CHECK(chosen(nothing, 1000) == eStateRest_Water);
    CHECK(chosen(eStateRest_Water, 2000) == eStateRest_Water);
    mind.complete = true;
    CHECK(chosen(eStateRest_Water, 3000) == eStateRest_Carrion);
    CHECK(chosen(nothing, 4000) == eStateRest_Carrion);
    CHECK(chosen(nothing, 903000) == eStateRest_Carrion);
    CHECK(chosen(nothing, 903001) == eStateRest_Water);
    // The hour is over: so is what it was for.
    mind.complete = false;
    mind.hour = 8;
    CHECK(chosen(eStateRest_Water, 904000) == eStateRest_Carrion);
}

TEST(brains, a_skill_rests_when_it_is_done)
{
    const Skills::Row rows[] = {{"flee", "10, Panic, until_done, enemy, rested:10000"}, {"rest", "0, Rest"}};
    const Skills::Table table = table_of(rows);
    Skills::Choice choice(table), other(table);
    Below mind;
    mind.true_words.insert(Word::enemy);
    mind.begins.insert(eStatePanic);

    const auto chosen = [&](u32 last, u32 now) {
        const Skills::Skill* const skill = choice.choose(mind, last, now);
        return skill ? skill->state : nothing;
    };
    CHECK(chosen(nothing, 1000) == eStatePanic);
    // It goes on without what made it begin.
    mind.true_words.clear();
    CHECK(chosen(eStatePanic, 2000) == eStatePanic);
    mind.true_words.insert(Word::enemy);
    mind.complete = true;
    CHECK(chosen(eStatePanic, 3000) == eStateRest);
    CHECK(chosen(eStateRest, 13000) == eStateRest);
    const Skills::Skill* const others = other.choose(mind, eStateRest, 13000);
    CHECK(others && others->state == eStatePanic, "who shares the skills does not share the rest");
    CHECK(chosen(eStateRest, 13001) == eStatePanic);

    CHECK(chosen(eStatePanic, 14000) == eStateRest);
    choice.forget();
    CHECK(chosen(eStateRest, 14001) == eStatePanic);
}

TEST(brains, rows_lie_over_rows)
{
    Skills::Table table = table_of(BrainRows::boar);
    const size_t count = table.items().size();

    Skills::Skill skill;
    xr_string mistake;
    CHECK(Skills::read({"panic", "650, Panic, enemy, health_below:0.25, !controlled"}, skill, mistake));
    CHECK(skill.always.size() == 3 && !skill.always[2].wanted);
    CHECK_NEAR(skill.always[1].value, .25f, 1e-6f);
    // A config keeps no blanks.
    Skills::Skill same;
    CHECK(Skills::read({"panic", "650,Panic,enemy,health_below:0.25,!controlled"}, same, mistake));
    CHECK(same.priority == skill.priority && same.state == skill.state && same.always.size() == 3);
    table.put(std::move(skill));
    CHECK(table.items().size() == count);

    // In the place its priority gives it, behind the attack.
    size_t panic = 0, attack = 0;
    for (size_t i = 0; i < table.items().size(); ++i)
    {
        if (!xr_strcmp(table.items()[i].name, "panic"))
            panic = i;
        if (!xr_strcmp(table.items()[i].name, "attack"))
            attack = i;
    }
    CHECK(panic == attack + 1);

    table.remove("panic");
    CHECK(table.items().size() == count - 1);
}

TEST(brains, a_wrong_row_says_what_is_wrong)
{
    const auto refused = [](pcstr words, pcstr part) {
        Skills::Skill skill;
        xr_string mistake;
        CHECK(!Skills::read({"row", words}, skill, mistake), "%s", words);
        CHECK(mistake.find(part) != mistake.npos, "%s: %s", words, mistake.c_str());
    };
    refused("", "priority");
    refused("high, Panic", "priority");
    refused("1", "no such state");
    refused("1, Flee", "Flee");
    refused("1, Panic, frightened", "frightened");
    refused("1, Panic, enemy:5", "takes no value");
    refused("1, Panic, enemy_nearer", "takes a number");
    refused("1, Panic, enemy_nearer:far", "takes a number");
    refused("1, Panic, after:Nowhere", "Nowhere");
    refused("1, Panic, role", "takes a name");
    refused("1, Panic, rested:1000", "until_done");
    refused("1, Panic, sound_nearer", "takes a number");
    refused("1, Panic, social:1", "takes no value");
    refused("1, Panic, hour", "takes two hours");
    refused("1, Panic, hour:21", "takes two hours");
    refused("1, Panic, hour:21-25", "takes two hours");
    refused("1, Panic, until_done, until_done", "once");
    refused("1, none, until_done", "none");
}
