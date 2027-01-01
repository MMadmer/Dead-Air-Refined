// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The phases of an anomaly, its moments, forces and doses: the same by the time at any frame rate; and how a section makes one.
#include "xrCore/xrCore.h"

#include "xrGame/place/anomaly/Archetype.h"

#include "check.h"

#include <string>

using namespace anomaly;

namespace
{
constexpr u32 rates[]{ 20, 30, 60, 144, 240 };

// The frames of so many seconds; `frame` is given the ms of each.
template <typename Frame>
void play(u32 rate, u32 seconds, Frame&& frame)
{
    u32 before = 0;
    for (u32 i = 1; i <= rate * seconds; ++i)
    {
        const u32 now = u32(u64(i) * 1000 / rate);
        frame(now - before, now);
        before = now;
    }
}

constexpr Lengths lengths(u32 awaking, u32 blowout, u32 accumulate)
{
    return { endless, awaking, blowout, accumulate, endless };
}

CInifile read_ini(std::string& text)
{
    IReader reader(text.data(), text.size());
    return CInifile(&reader);
}

template <typename Kind>
u32 count_of(const Archetype& archetype)
{
    return u32(std::ranges::count_if(
        *archetype.emitters, [](const Emitter& emitter) { return std::holds_alternative<Kind>(emitter.what); }));
}
} // namespace

TEST(anomaly, phases_follow_one_another)
{
    CHECK(next_phase(Phase::Awaking, false) == Phase::Blowout);
    CHECK(next_phase(Phase::Blowout, true) == Phase::Accumulate);
    CHECK(next_phase(Phase::Accumulate, true) == Phase::Blowout);
    CHECK(next_phase(Phase::Accumulate, false) == Phase::Idle);
    CHECK(next_phase(Phase::Idle, true) == Phase::Idle);
}

TEST(anomaly, a_cycle_is_as_long_at_any_frame_rate)
{
    const Lengths of = lengths(100, 700, 1500);
    for (const u32 rate : rates)
    {
        Clock clock;
        clock.enter(Phase::Blowout, of);
        u32 blowouts = 0;
        play(rate, 220, [&](u32 dt, u32) {
            const Slice slice = clock.run(dt, of);
            if (!slice.last)
                return;
            blowouts += slice.phase == Phase::Blowout;
            clock.enter(next_phase(slice.phase, true), of);
        });
        CHECK(blowouts == 100, "%u blowouts at %u fps", blowouts, rate);
    }
}

TEST(anomaly, a_moment_comes_once)
{
    const Lengths of = lengths(10, 300, 100);
    constexpr u32 moments[]{ 0, 1, 150, 299 };
    for (const u32 rate : rates)
    {
        Clock clock;
        clock.enter(Phase::Blowout, of);
        u32 come[std::size(moments)]{}, never = 0, blowouts = 0;
        play(rate, 20, [&](u32 dt, u32) {
            const Slice slice = clock.run(dt, of);
            if (slice.phase == Phase::Blowout)
            {
                for (size_t i = 0; i < std::size(moments); ++i)
                    come[i] += slice.has(moments[i]);
                never += slice.has(300);
                blowouts += slice.last;
            }
            if (slice.last)
                clock.enter(next_phase(slice.phase, true), of);
        });
        CHECK(blowouts > 40);
        CHECK(!never, "the end of a phase is not a moment of it");
        for (size_t i = 0; i < std::size(moments); ++i)
            CHECK(come[i] == blowouts || come[i] == blowouts + 1, "%u ms: %u times in %u blowouts at %u fps", moments[i],
                come[i], blowouts, rate);
    }
}

TEST(anomaly, a_phase_that_is_over_waits_for_the_next)
{
    const Lengths of = lengths(100, 200, 100);
    Clock clock;
    clock.enter(Phase::Awaking, of);
    CHECK(clock.run(120, of).last);

    // The word of the next phase is late by a frame.
    const Slice waiting = clock.run(16, of);
    CHECK(!waiting.last && waiting.from == waiting.till && waiting.from == 100);

    clock.enter(Phase::Blowout, of);
    const Slice slice = clock.run(10, of);
    CHECK(slice.from == 0 && slice.till == 46, "%u", slice.till);
}

TEST(anomaly, what_was_long_ago_does_not_come_again)
{
    const Lengths of = lengths(100, 200, 100);
    Clock out;
    out.enter(Phase::Disabled, of);
    CHECK(out.run(16, of).has(0), "it goes out now");

    Clock cold;
    cold.rest_in(Phase::Disabled);
    const Slice slice = cold.run(16, of);
    CHECK(slice.phase == Phase::Disabled && !slice.last && !slice.has(0));
    CHECK(slice.meets(0, endless) && !slice.meets(0, 60000), "what lasts through the phase is there");
}

TEST(anomaly, what_lasts_lives_between_its_moments)
{
    const Slice slice{ Phase::Blowout, 100, 120 };
    CHECK(slice.meets(0, endless) && slice.meets(119, 200) && slice.meets(0, 101));
    CHECK(!slice.meets(120, 200) && !slice.meets(0, 100) && !slice.meets(110, 110));

    // A clock that stands: what began is there, what ended is not.
    const Slice here{ Phase::Blowout, 100, 100 };
    CHECK(here.meets(100, 200) && here.meets(0, 101));
    CHECK(!here.meets(0, 100) && !here.meets(101, 200) && !here.has(100));
}

TEST(anomaly, forces_are_the_same_at_any_frame_rate)
{
    for (const u32 rate : rates)
    {
        Steps steps;
        u32 whole = 0;
        float share = 0.f;
        play(rate, 10, [&](u32 dt, u32) {
            steps.run(dt);
            whole += steps.whole();
            share += steps.share();
        });
        CHECK(whole >= 599 && whole <= 600, "%u hits at %u fps", whole, rate);
        CHECK_NEAR(share, 600.f, 1.f, "at %u fps", rate);
    }

    Steps late;
    late.run(5000);
    CHECK(late.whole() == g_rules->most_steps && late.share() == float(g_rules->most_steps));
}

TEST(anomaly, a_dose_goes_by_the_time)
{
    for (const u32 rate : rates)
    {
        u32 given = 0, portions = 0;
        play(rate, 10, [&](u32, u32 now) { portions += portions_due(given, now, 100, 3); });
        CHECK(portions == 100, "%u portions at %u fps", portions, rate);
    }

    // One that bursts seldom owes no more than three, and its next one is due in time.
    u32 given = 1000;
    CHECK(portions_due(given, 2050, 100, 3) == 3);
    CHECK(given == 2000);
    CHECK(!portions_due(given, 2099, 100, 3));
    CHECK(portions_due(given, 2100, 100, 3) == 1);
}

TEST(anomaly, strength_falls_to_the_edge)
{
    CHECK_NEAR(strength_at(0.f, 4.f, 1.f), 1.f, 1e-6f);
    CHECK_NEAR(strength_at(2.f, 4.f, 1.f), 0.75f, 1e-6f);
    CHECK_NEAR(strength_at(2.f, 4.f, 2.f), 0.5f, 1e-6f);
    CHECK_NEAR(strength_at(3.9f, 4.f, 5.f), 0.f, 1e-6f);
    CHECK_NEAR(strength_at(4.f, 4.f, 0.f), 0.f, 1e-6f);
    CHECK_NEAR(strength_at(0.f, 0.f, 1.f), 0.f, 1e-6f);
}

TEST(anomaly, a_section_makes_an_archetype)
{
    std::string text = R"([test_zone]
awaking_time = 0
blowout_time = 1000
accamulate_time = 500
blowout_explosion_time = 200
disable_time = 10000
disable_time_small = -1
hit_type = burn
effective_radius = 0.5
attenuation = 2
ignore_small = true
idle_particles = test\idle
idle_sound = test\idle
idle_light = on
idle_light_anim = test_track
idle_light_range = 6
idle_light_height = 0.5
blowout_particles = test\blowout
blowout_particles_time = 150
blowout_wind = on
blowout_wind_time_start = 100
blowout_wind_time_peak = 300
blowout_wind_time_end = 5000
blowout_wind_power = 0.5
hit_small_particles = test\small
hit_big_particles = test\big
disabled_particles = test\out
disabled_sound = test\out
emitters = test_steam, test_flash, test_nowhere

[test_steam]
kind = particles
particles = test\steam
phases = accumulate, idle
from = 100
till = -1
offset = 0, 2, 0

[test_flash]
kind = flash
phases = blowout
from = 200
light_color = 1, 0.5, 0.25
light_range = 9
light_time = 0.4
)";
    const CInifile ini = read_ini(text);
    const Archetype zone(ini, "test_zone");

    CHECK(zone.lengths == lengths(1, 1000, 500), "what a phase begins with is always shown");
    CHECK(zone.burst == 200 && !zone.once);
    CHECK(zone.answers_for == 10000 && zone.answers_small_for == endless);
    CHECK(zone.ignores_small && !zone.ignores_big && !zone.ignores_dead);
    CHECK(zone.hit_type == ALife::eHitTypeBurn);
    CHECK(!zone.power && !zone.steady_power && !zone.births);
    CHECK(zone.air && *zone.air == 0.5f);
    CHECK(!xr_strcmp(zone.strike.of(true), "test\\small") && !xr_strcmp(zone.strike.of(false), "test\\big"));

    CHECK(zone.emitters->size() == 10);
    CHECK(count_of<ParticlesEmitter>(zone) == 4 && count_of<SoundEmitter>(zone) == 2);
    CHECK(count_of<GlowEmitter>(zone) == 1 && count_of<FlashEmitter>(zone) == 1);
    CHECK(count_of<WindEmitter>(zone) == 1 && count_of<BlastEmitter>(zone) == 1);

    for (const Emitter& emitter : *zone.emitters)
    {
        if (const GlowEmitter* glow = std::get_if<GlowEmitter>(&emitter.what))
        {
            CHECK(glow->range == 6.f && !glow->fire && emitter.offset.y == 0.5f);
            CHECK(emitter.phases == while_enabled && emitter.till == endless);
        }
        // The wind falls before the blowout is over.
        if (const WindEmitter* wind = std::get_if<WindEmitter>(&emitter.what))
            CHECK(emitter.from == 100 && wind->rise == 200 && wind->fall == 699, "%u", wind->fall);
        if (emitter.phases == only(Phase::Disabled))
            CHECK(!emitter.from && !emitter.till, "it is set off as the zone goes out and does not last");
    }

    const Emitter& steam = zone.emitters->at(8);
    CHECK(steam.phases == (only(Phase::Accumulate) | only(Phase::Idle)));
    CHECK(steam.from == 100 && steam.till == endless && steam.offset.y == 2.f);
    const Emitter& flash = zone.emitters->at(9);
    CHECK(flash.phases == only(Phase::Blowout) && flash.from == 200 && !flash.till);
    CHECK(std::get<FlashEmitter>(flash.what).color.g == 0.5f);
}

TEST(anomaly, every_phase_has_its_word)
{
    for (u32 i = 0; i < u32(Phase::Count); ++i)
        CHECK(phase_by_name(name_of(Phase(i))) == Phase(i));
    CHECK(phase_by_name("sleep") == Phase::Count);
}
