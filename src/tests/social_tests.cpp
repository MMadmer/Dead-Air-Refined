// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// People and the player's weapon: what his hands say (src/xrGame/player/WeaponPosture.h), the tempers, the ladders and the
// clock of company (src/xrGame/creature/da_ai_social_rules.h), what is remembered of him (chunk AIS1) and the settings.
#include "Common/Common.hpp"
#include "xrEngine/stdafx.h"

#include "xrGame/creature/da_ai_social.h"
#include "xrGame/player/WeaponPosture.h"

#include "check.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace DaAi::Social;

namespace
{
constexpr posture::Limits hand_limits{5.f, 2.5f, 700, 350, 400, 4000};

// The player's hands, looked at every 10 ms.
class Hands
{
    posture::Track m_track;
    u32 m_time{1000};

public:
    posture::Sample now;
    u32 changes{};

    Hands(posture::Tool tool, float range)
    {
        now.tool = tool;
        now.ready = true;
        now.range = range;
    }

    const posture::Value& hold(u32 ms)
    {
        for (u32 passed = 0; passed < ms; passed += 10)
        {
            m_time += 10;
            changes += m_track.Update(now, hand_limits, m_time);
        }
        return m_track.Now();
    }
    const posture::Value& point_at(u16 target, u32 ms)
    {
        now.target = target;
        return hold(ms);
    }
};

bool is(const posture::Value& value, posture::Kind kind, u16 target = nobody)
{
    return value.kind == kind && value.target == target;
}

constexpr TemperRules temper_rules{.rank = .4f, .mates = .25f, .hurt = .3f, .character = .25f, .backed = .15f,
    .bold_from = .35f, .timid_below = -.1f};

constexpr LadderRules ladder_rules{.notice = {300.f, 900.f}, .word = 1200.f, .stand = 3000.f, .voiceless = 2500.f,
    .count = 4000.f, .calm = {1500.f, 3000.f, 4000.f}, .lost = 6000.f, .unwatched = 1500.f, .rewatched = 500.f,
    .draw = 3000.f, .yields = 5000.f, .fight_lost = 30000.f, .fight_m = 60.f, .pace = .5f, .walk = 30000.f,
    .talk = 6000.f, .warnings = 2};

constexpr Climber armed_stranger{.own = .5f, .last_step = 5, .armed = true};
constexpr Moment aimed_at{.threat = Cause::sights, .aware = true, .sees = true, .watched = true, .room = true, .under_fire = true};
constexpr Moment under_muzzle{.threat = Cause::muzzle, .aware = true, .sees = true, .watched = true, .room = true};
constexpr Moment let_go{.aware = true, .sees = true, .watched = true, .room = true};

// Somebody who climbs the ladder of the threatened, updated every 100 ms.
struct Threatened
{
    Ladder ladder;
    Climber who;
    float noticing{};
    u32 calls{};
    bool over{};

    Threatened(Temper temper, const Climber& climber) : who(climber) { ladder.temper = temper; }

    Step live(Moment now, float ms)
    {
        now.ms = 100.f;
        for (float passed = 0.f; passed < ms && !over; passed += now.ms)
        {
            if (!ladder.step)
            {
                if (const Step step = notices(noticing, now, who, ladder_rules); step != Step::calm)
                    ladder.go(step);
                continue;
            }
            const Turn turn = threatened(ladder, now, who, ladder_rules);
            calls += turn == Turn::calls;
            over = turn == Turn::over;
        }
        return Step(ladder.step);
    }
    // At the stand, both warnings spoken.
    void bring_to_the_edge()
    {
        live(aimed_at, 2200.f);
        ladder.warn();
        live(aimed_at, 3500.f);
        ladder.warn();
    }
};

constexpr FollowRules follow_rules{.follow_m = 3.5f, .speed_min = .6f, .same_way = .7f, .behind = .3f, .crowd_m = 1.2f,
    .crowd_rate = .5f, .stare_m = 4.f, .stare_rate = .5f, .glass_m = 15.f, .glass_rate = 1.f, .decay = 1.f,
    .steps = {10.f, 16.f, 22.f, 28.f, 38.f, 46.f}};

// An AIS1 record of an NPC.
void add_record(xr_vector<u8>& payload, u16 id, u32 crc, u8 level, u8 flags, u32 seconds)
{
    const auto add = [&payload](const auto& value) {
        const u8* bytes = reinterpret_cast<const u8*>(&value);
        payload.insert(payload.end(), bytes, bytes + sizeof(value));
    };
    if (payload.empty())
        add(u32(0));
    u32 count;
    std::memcpy(&count, payload.data(), sizeof(count));
    ++count;
    std::memcpy(payload.data(), &count, sizeof(count));
    add(id);
    add(crc);
    add(level);
    add(flags);
    add(seconds);
}
} // namespace

TEST(social, a_muzzle_that_passes_over_somebody_says_nothing)
{
    Hands hands(posture::Tool::firearm, 3.f);
    CHECK(is(hands.point_at(7, 300), posture::Kind::drawn), "a glance across");
    CHECK(is(hands.point_at(nobody, 300), posture::Kind::drawn));
    CHECK(is(hands.point_at(7, 600), posture::Kind::drawn), "the rests do not add up");
    CHECK(is(hands.point_at(7, 200), posture::Kind::muzzle, 7), "a long rest");
    CHECK(hands.changes == 2, "%u changes", hands.changes);
}

TEST(social, the_sights_reach_farther_than_the_muzzle)
{
    Hands hands(posture::Tool::firearm, 40.f);
    CHECK(is(hands.point_at(7, 3000), posture::Kind::drawn), "a lowered weapon at 40 m");
    hands.now.aimed = true;
    CHECK(is(hands.hold(400), posture::Kind::sights, 7), "the sights at 40 m");
    hands.now.aimed = false;
    hands.now.range = 6.f;
    CHECK(is(hands.hold(3000), posture::Kind::drawn), "a lowered weapon at 6 m");
    hands.now.aimed = true;
    hands.hold(400);
    hands.now.aimed = false;
    hands.now.range = 3.f;
    CHECK(is(hands.hold(450), posture::Kind::muzzle, 7), "lowered on the same person near by");
}

TEST(social, each_thing_in_the_hands_threatens_in_its_own_way)
{
    Hands runner(posture::Tool::firearm, 3.f);
    runner.point_at(7, 800);
    runner.now.sprint = true;
    CHECK(is(runner.hold(10), posture::Kind::drawn), "a run");

    Hands blade(posture::Tool::blade, 3.f);
    CHECK(is(blade.point_at(7, 2000), posture::Kind::drawn), "out of reach");
    blade.now.range = 2.f;
    CHECK(is(blade.hold(400), posture::Kind::sights, 7), "within reach");

    Hands grenade(posture::Tool::grenade, 20.f);
    CHECK(is(grenade.hold(10), posture::Kind::sights), "a grenade needs nobody under it");
    CHECK(is(grenade.point_at(7, 400), posture::Kind::sights, 7));

    Hands glass(posture::Tool::glass, 20.f);
    CHECK(is(glass.point_at(7, 1000), posture::Kind::away), "binoculars in the hands");
    glass.now.aimed = true;
    CHECK(is(glass.hold(10), posture::Kind::glass), "at the eyes");
    CHECK(is(glass.hold(400), posture::Kind::glass, 7));
}

TEST(social, a_window_is_no_peace_and_a_holster_is)
{
    Hands hands(posture::Tool::firearm, 3.f);
    hands.point_at(7, 800);
    hands.changes = 0;
    hands.now.shut = true;
    CHECK(is(hands.hold(10), posture::Kind::drawn), "the window opens");
    hands.now.tool = posture::Tool::none;
    hands.now.ready = false;
    CHECK(is(hands.point_at(nobody, 20000), posture::Kind::drawn), "for as long as it is open");
    hands.now.shut = false;
    hands.hold(1000);
    hands.now.tool = posture::Tool::firearm;
    hands.hold(500);
    hands.now.ready = true;
    CHECK(is(hands.hold(10), posture::Kind::drawn), "the weapon is up again");
    CHECK(hands.changes == 1, "a window is one change, not %u", hands.changes);

    hands.now.ready = false;
    CHECK(is(hands.hold(10), posture::Kind::away), "a holster calms at once");

    Hands left(posture::Tool::firearm, 3.f);
    left.hold(10);
    left.now.shut = true;
    left.now.tool = posture::Tool::none;
    left.hold(100);
    left.now.shut = false;
    CHECK(is(left.hold(3000), posture::Kind::drawn) && is(left.hold(2000), posture::Kind::away), "it does not come back");

    Hands gone(posture::Tool::firearm, 3.f);
    gone.point_at(7, 800);
    gone.now.absent = true;
    CHECK(is(gone.hold(10), posture::Kind::away), "in a seat");
}

TEST(social, a_trembling_hand_keeps_its_target)
{
    Hands hands(posture::Tool::firearm, 30.f);
    hands.now.aimed = true;
    hands.point_at(7, 400);
    for (u32 turn = 0; turn < 10; ++turn)
    {
        CHECK(is(hands.point_at(nobody, 300), posture::Kind::sights, 7));
        CHECK(is(hands.point_at(7, 50), posture::Kind::sights, 7));
    }
    CHECK(is(hands.point_at(nobody, 420), posture::Kind::drawn), "elsewhere for good");
    hands.point_at(7, 400);
    CHECK(is(hands.point_at(8, 380), posture::Kind::sights, 8), "somebody else");
}

TEST(social, a_temper_is_the_persons_own)
{
    CHECK(own_share(12, 0x1234) == own_share(12, 0x1234) && own_share(12, 0x1234) != own_share(13, 0x1234));
    float least = 1.f, greatest = 0.f;
    for (u16 id = 0; id < 1000; ++id)
    {
        const float own = own_share(id, 0xDEADBEEF);
        least = std::min(least, own);
        greatest = std::max(greatest, own);
    }
    CHECK(least >= 0.f && least < .05f && greatest < 1.f && greatest > .95f);

    Nature who{.own = 1.f, .mates = 3, .band = 4, .armed = true};
    CHECK(temper(who, temper_rules) == Temper::bold);
    who.friendly = true;
    CHECK(temper(who, temper_rules) == Temper::careful, "a friend");
    who.friendly = false;
    who.armed = false;
    CHECK(temper(who, temper_rules) == Temper::frightened, "without a weapon");
    who.armed = true;
    who.timid = true;
    CHECK(temper(who, temper_rules) == Temper::frightened, "of a timid community");

    Nature alone{.faction = .5f, .own = 1.f, .band = 2, .armed = true};
    CHECK(temper(alone, temper_rules) == Temper::careful, "alone with little behind him");
    alone.backed = true;
    CHECK(temper(alone, temper_rules) == Temper::bold, "called to help");

    for (u32 step = 0; step <= 20; ++step)
    {
        Nature with{.own = float(step) / 20.f, .band = 2, .armed = true};
        u8 before = u8(Temper::frightened);
        for (with.mates = 0; with.mates < 5; ++with.mates)
        {
            const u8 now = u8(temper(with, temper_rules));
            CHECK(now <= before, "%u mates make him no less bold", with.mates);
            before = now;
        }
    }
}

TEST(social, a_muzzle_leads_no_farther_than_words)
{
    Threatened person(Temper::bold, armed_stranger);
    CHECK(person.live(under_muzzle, 500.f) == Step::calm, "he has not taken it in yet");
    CHECK(person.live(under_muzzle, 300.f) == Step::notice);
    person.ladder.warn();
    CHECK(person.live(under_muzzle, 60000.f) == Step::word);
    CHECK(person.live(aimed_at, 2800.f) == Step::word, "the stand is counted from the sights on");
    CHECK(person.live(aimed_at, 400.f) == Step::stand);
}

TEST(social, nobody_fires_without_two_warnings)
{
    Threatened person(Temper::bold, armed_stranger);
    CHECK(person.live(aimed_at, 120000.f) == Step::stand);
    person.ladder.warn();
    CHECK(person.live(aimed_at, 120000.f) == Step::stand);
    person.ladder.warn();
    CHECK(person.live(aimed_at, 3500.f) == Step::stand, "he counts from the last warning");
    CHECK(person.live(aimed_at, 700.f) == Step::fight);

    for (const Climber& who : {Climber{.own = .5f, .last_step = 4, .armed = true},
             Climber{.own = .5f, .last_step = 5, .armed = true, .friendly = true},
             Climber{.own = .5f, .last_step = 5, .armed = true, .trader = true}, Climber{.own = .5f, .last_step = 5}})
    {
        Threatened other(Temper::bold, who);
        other.bring_to_the_edge();
        CHECK(other.live(aimed_at, 60000.f) == Step::stand);
    }
    Threatened companion(Temper::careful, {.own = .5f, .last_step = 2, .armed = true, .friendly = true});
    companion.bring_to_the_edge();
    CHECK(companion.live(aimed_at, 60000.f) == Step::word);

    Threatened late(Temper::bold, armed_stranger);
    late.bring_to_the_edge();
    Moment no_room = aimed_at;
    no_room.room = false;
    CHECK(late.live(no_room, 60000.f) == Step::stand, "enough fight already");
}

TEST(social, a_break_starts_the_count_anew)
{
    Threatened person(Temper::bold, armed_stranger);
    person.bring_to_the_edge();
    person.live(aimed_at, 3000.f);
    person.live(let_go, 500.f);
    CHECK(person.live(aimed_at, 3500.f) == Step::stand);
    CHECK(person.live(aimed_at, 700.f) == Step::fight);
}

TEST(social, people_act_when_they_are_not_watched)
{
    Moment unwatched = aimed_at;
    unwatched.watched = false;

    Threatened careful(Temper::careful, armed_stranger);
    careful.bring_to_the_edge();
    CHECK(careful.live(aimed_at, 30000.f) == Step::stand && !careful.calls);
    CHECK(careful.live(unwatched, 1600.f) == Step::unwatched);
    CHECK(careful.live(aimed_at, 600.f) == Step::stand, "and stop when they are");
    CHECK(!careful.calls, "the careful call nobody");

    Moment answered = unwatched;
    answered.answered = true;
    Threatened frightened(Temper::frightened, armed_stranger);
    frightened.bring_to_the_edge();
    frightened.live(unwatched, 1700.f);
    CHECK(frightened.live(answered, 60000.f) == Step::unwatched && frightened.calls == 1, "%u calls", frightened.calls);
    CHECK(frightened.live(unwatched, 200.f) == Step::stand && frightened.ladder.temper == Temper::bold, "nobody has come");

    Threatened trader(Temper::bold, {.own = .5f, .last_step = 4, .armed = true, .trader = true});
    trader.bring_to_the_edge();
    CHECK(trader.live(unwatched, 60000.f) == Step::unwatched && trader.calls == 1, "a trader calls whatever his temper");
}

TEST(social, a_bullet_brings_the_stand_at_once)
{
    Moment shot = aimed_at;
    shot.threat = Cause::shot;
    Threatened person(Temper::bold, armed_stranger);
    CHECK(person.live(shot, 100.f) == Step::stand);
    Threatened warned(Temper::bold, armed_stranger);
    warned.live(under_muzzle, 800.f);
    CHECK(warned.live(shot, 100.f) == Step::stand);

    // The memory of a burst that has gone past him is no reason to shoot.
    Threatened missed(Temper::bold, armed_stranger);
    missed.bring_to_the_edge();
    shot.under_fire = false;
    CHECK(missed.live(shot, 5000.f) == Step::stand);
    shot.under_fire = true;
    CHECK(missed.live(shot, 5000.f) == Step::fight, "one who goes on is answered");
}

TEST(social, each_step_calms_in_its_own_time)
{
    const auto calms = [](Threatened& person, float ms) {
        person.live(let_go, ms - 200.f);
        const bool early = person.over;
        person.live(let_go, 400.f);
        return !early && person.over;
    };
    Threatened muzzle(Temper::careful, armed_stranger);
    muzzle.live(under_muzzle, 800.f);
    CHECK(calms(muzzle, 1500.f));
    Threatened word(Temper::careful, armed_stranger);
    word.live(aimed_at, 2200.f);
    CHECK(word.ladder.step == u8(Step::word) && calms(word, 3000.f));
    Threatened stand(Temper::careful, armed_stranger);
    stand.bring_to_the_edge();
    CHECK(stand.ladder.step == u8(Step::stand) && calms(stand, 4000.f));

    Moment talk = aimed_at;
    talk.talks = true;
    Threatened talker(Temper::careful, armed_stranger);
    talker.bring_to_the_edge();
    talker.live(talk, 100.f);
    CHECK(talker.over, "a talk is peace");
}

TEST(social, who_remembers_begins_higher)
{
    Climber who = armed_stranger;
    who.manner = 1;
    Threatened warned(Temper::careful, who);
    CHECK(warned.live(aimed_at, 400.f) == Step::notice);
    CHECK(warned.live(aimed_at, 700.f) == Step::word);
    who.manner = 2;
    Threatened shot_at(Temper::careful, who);
    CHECK(shot_at.live(aimed_at, 400.f) == Step::word);
}

TEST(social, those_who_see_it_have_a_part)
{
    Moment beside = let_go;
    beside.ms = 100.f;
    Ladder ladder;
    ladder.temper = Temper::bold;
    ladder.go(Step::notice);
    const auto stands_by = [&](u8 principal, float ms) {
        Turn turn = Turn::goes_on;
        for (float passed = 0.f; passed < ms; passed += beside.ms)
            turn = mate(ladder, principal, beside, armed_stranger, ladder_rules, 800.f);
        return turn;
    };
    stands_by(2, 5000.f);
    CHECK(Step(ladder.step) == Step::notice, "words are no matter of his");
    stands_by(3, 5000.f);
    CHECK(Step(ladder.step) == Step::notice, "the bold wait until they are not watched");
    beside.watched = false;
    stands_by(3, 1700.f);
    CHECK(Step(ladder.step) == Step::stand);
    stands_by(5, 700.f);
    CHECK(Step(ladder.step) == Step::stand, "his own delay");
    stands_by(5, 200.f);
    CHECK(Step(ladder.step) == Step::fight);
    CHECK(stands_by(0, 100.f) == Turn::over);

    Ladder watcher;
    watcher.temper = Temper::frightened;
    watcher.go(u8(Onlooker::looks));
    for (u32 update = 0; update < 21; ++update)
        CHECK(bystander(watcher, true, beside, armed_stranger, 2000.f) == Turn::goes_on);
    CHECK(Onlooker(watcher.step) == Onlooker::leaves);
    CHECK(bystander(watcher, false, beside, armed_stranger, 2000.f) == Turn::over);
}

TEST(social, a_guard_speaks_draws_and_fires)
{
    Ladder ladder;
    ladder.temper = Temper::bold;
    ladder.cause = Cause::called;
    ladder.go(Step::notice);
    Moment now = aimed_at;
    now.ms = 100.f;
    const auto live = [&](bool running, bool arrived, float ms) {
        Turn turn = Turn::goes_on;
        for (float passed = 0.f; passed < ms && turn == Turn::goes_on; passed += now.ms)
            turn = guard(ladder, running, arrived, now, armed_stranger, ladder_rules);
        return turn;
    };
    live(true, false, 20000.f);
    CHECK(Step(ladder.step) == Step::notice, "on the way");
    live(true, true, 10000.f);
    CHECK(Step(ladder.step) == Step::word, "no more than words before the first is spoken");
    ladder.warn();
    live(true, true, 200.f);
    CHECK(Step(ladder.step) == Step::stand);
    live(true, true, 60000.f);
    CHECK(Step(ladder.step) == Step::stand);
    ladder.warn();
    live(true, true, 4200.f);
    CHECK(Step(ladder.step) == Step::fight);
    CHECK(fight(ladder, true, 10.f, now, ladder_rules) == Turn::goes_on, "a holster has to last");
    ladder.eased = 5000.f;
    CHECK(fight(ladder, true, 10.f, now, ladder_rules) == Turn::over);
    CHECK(fight(ladder, false, 10.f, now, ladder_rules) == Turn::goes_on && !ladder.eased);
    CHECK(fight(ladder, false, 61.f, now, ladder_rules) == Turn::over, "he has gone");

    ladder = {};
    ladder.cause = Cause::following;
    ladder.go(Step::notice);
    now.threat = Cause::none;
    CHECK(live(false, false, 29000.f) == Turn::goes_on && live(false, false, 2000.f) == Turn::over, "a way too long");
    ladder.go(Step::notice);
    CHECK(live(false, true, 5000.f) == Turn::goes_on && Step(ladder.step) == Step::word);
    CHECK(live(false, true, 2000.f) == Turn::over, "a word about following, and he goes back");
}

TEST(social, company_is_minded_by_the_clock)
{
    FollowClock clock;
    for (u8 step = 1; step <= 6; ++step)
    {
        const float begins = follow_rules.steps[step - 1];
        clock.pass(begins - .5f - clock.seconds, true, 6, follow_rules);
        CHECK(clock.step == step - 1, "before %g s", begins);
        clock.pass(1.f, true, 6, follow_rules);
        CHECK(clock.step == step, "after %g s", begins);
    }

    clock = {};
    clock.pass(23.f, true, 6, follow_rules);
    clock.pass(-5.f, true, 6, follow_rules);
    CHECK(clock.step == 3, "a step holds for a while");
    clock.pass(-3.f, true, 6, follow_rules);
    CHECK(clock.step == 2, "then he goes on and looks back");
    clock.pass(-30.f, true, 6, follow_rules);
    CHECK(!clock.step && !clock.seconds);

    clock.pass(100.f, false, 6, follow_rules);
    CHECK(!clock.step, "who is quiet is not noticed");
    clock.pass(.1f, true, 6, follow_rules);
    CHECK(clock.step == 1, "and begins with the first step");

    CHECK(last_follow(5) == 6 && last_follow(4) == 4 && last_follow(2) == 2);
    clock = {};
    clock.pass(1000.f, true, last_follow(4), follow_rules);
    CHECK(clock.step == 4 && clock.seconds == follow_rules.steps[3], "no farther than he may go");
}

TEST(social, company_is_judged_by_how_the_player_stands)
{
    const Company behind{.distance = 3.f, .he_walks = true, .player_walks = true, .behind = true, .same_way = true};
    CHECK(nuisance(behind, follow_rules).cause == Cause::following);
    Company beside = behind;
    beside.behind = false;
    CHECK(nuisance(beside, follow_rules).cause == Cause::none && nuisance(beside, follow_rules).rate < 0.f);
    Company near_by{.distance = 1.f};
    CHECK(nuisance(near_by, follow_rules).cause == Cause::crowding);
    near_by.queue = true;
    CHECK(nuisance(near_by, follow_rules).cause == Cause::none, "a queue");
    CHECK(nuisance({.distance = 3.f, .stared = true}, follow_rules).cause == Cause::staring);
    CHECK(nuisance({.distance = 14.f, .he_walks = true, .glass = true}, follow_rules).cause == Cause::staring);
}

TEST(social, what_is_remembered_goes_into_its_chunk)
{
    clear();
    xr_vector<u8> payload(3, 1);
    save(payload);
    CHECK(payload.empty(), "nobody remembers anything");

    remember(900, 0x1234, 1, was_warned, 6.f);
    remember(3, 0x5678, 2, has_fought, 1.f);
    remember(900, 0x1234, 2, has_fought, 1.f);
    CHECK(manner(900, 0x1234) == 2 && manner(3, 0x5678) == 2 && !manner(4, 0x5678));
    save(payload);
    xr_vector<u8> expected;
    add_record(expected, 3, 0x5678, 2, has_fought, 3600);
    add_record(expected, 900, 0x1234, 2, was_warned | has_fought, 6 * 3600);
    CHECK(payload == expected, "sorted by the id, the worse and the longer of two");

    clear();
    CHECK(!manner(3, 0x5678));
    CHECK(stage(payload) && manner(3, 0x5678) == 2);
    fade(900, 0x1234, 1.f);
    CHECK(!manner(3, 0x9999), "the number is another's now");
    save(payload);
    expected.clear();
    add_record(expected, 900, 0x1234, 2, was_warned | has_fought, 3600);
    CHECK(payload == expected);

    forget(900);
    save(payload);
    CHECK(payload.empty());
}

TEST(social, a_chunk_is_taken_as_far_as_it_is_sound)
{
    xr_vector<u8> payload, kept;
    add_record(payload, 5, 1, 1, was_warned, 60);
    add_record(payload, 6, 1, 1, was_warned, 60); // twice
    add_record(payload, 6, 2, 2, was_warned, 60);
    add_record(payload, 7, 1, 0, was_warned, 60); // no level
    add_record(payload, 8, 1, 3, was_warned, 60);
    add_record(payload, 9, 1, 1, 4, 60); // a flag of nobody's
    add_record(payload, 10, 1, 1, was_warned, 0); // no time left
    add_record(payload, nobody, 1, 1, was_warned, 60);
    CHECK(stage(payload));
    save(kept);
    xr_vector<u8> expected;
    add_record(expected, 5, 1, 1, was_warned, 60);
    CHECK(kept == expected);

    payload.pop_back();
    CHECK(!stage(payload) && !stage({}), "cut");
    clear();
}

TEST(social, the_shipped_settings_are_whole)
{
    std::ifstream file(
        GRIZZLY_TESTS_FOLDER "/../../packaging/dead-air-x64/compatibility/gamedata/configs/dead_air_x64_ai.ltx", std::ios::binary);
    std::string text(std::istreambuf_iterator<char>(file), {});
    CHECK(!text.empty());
    IReader reader(text.data(), text.size());
    const CInifile ini(&reader);

    struct Section
    {
        pcstr name;
        std::vector<pcstr> numbers;
    };
    for (const Section& section : {
             Section{"ai_social", {"near_m", "muzzle_m", "muzzle_ms", "sights_ms", "off_ms", "blade_m", "grenade_m", "hold_ms",
                 "see_m", "behind_m", "behind_ms", "watch_deg", "unwatched_ms", "rewatched_ms", "draw_ms", "mates_m",
                 "mates_max", "strangers_m", "strangers_max", "answer_max", "guards_come", "guards_wait_ms", "guard_talk_m",
                 "remember_h", "away_h", "manner_mult", "lookback_s", "lookback_m"}},
             Section{"ai_social_ladder", {"notice_ms", "word_ms", "stand_ms", "voiceless_ms", "warnings", "count_ms",
                 "calm_ms", "lost_ms", "shot_ms", "mate_delay_ms", "yield_ms", "fight_lost_ms", "fight_m"}},
             Section{"ai_social_follow", {"follow_m", "speed_min", "same_way", "behind", "crowd_m", "crowd_rate", "stare_m",
                 "stare_deg", "stare_rate", "glass_m", "glass_rate", "decay", "steps_s", "narrow_m", "trader_queue_m"}},
             Section{"ai_social_temper", {"rank", "mates", "hurt", "character", "backed", "bold_from", "timid_below"}},
             Section{"ai_social_glance", {"yaw_deg", "pitch_deg", "speed_deg", "spine", "shoulder", "head", "far_m"}}})
    {
        for (const pcstr key : section.numbers)
        {
            const bool there = ini.line_exist(section.name, key);
            CHECK(there, "[%s] %s", section.name, key);
            if (!there)
                continue;
            const pcstr value = ini.r_string(section.name, key);
            char* end = nullptr;
            std::strtod(value, &end);
            CHECK(end != value, "[%s] %s = %s", section.name, key, value);
        }
    }
    CHECK(ini.line_exist("ai_social", "never") && ini.line_exist("ai_social_temper", "timid"));

    const pcstr steps = ini.r_string("ai_social_follow", "steps_s");
    string64 item;
    CHECK(_GetItemCount(steps) == 6);
    for (int index = 1; index < _GetItemCount(steps); ++index)
    {
        const double before = std::atof(_GetItem(steps, index - 1, item));
        CHECK(std::atof(_GetItem(steps, index, item)) > before, "step %d", index);
    }

    CHECK(ini.line_exist("ai_comms_kinds", "threatened") && ini.line_exist("ai_comms_voice", "threatened"));
    CHECK(!std::strstr(ini.r_string("ai_script", "hostility_kinds"), "threatened"), "a call for the guards makes nobody hostile");
}
