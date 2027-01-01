// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Artefacts and detectors: what a section says of an artefact, the overrides scripts leave for one, a detector's signal
// and lamp.
#include "xrCore/xrCore.h"

#include "xrGame/base/artefact_def.h"
#include "xrGame/base/artefact_overrides.h"
#include "xrGame/base/detector_def.h"
#include "xrGame/item/detector_signal.h"

#include "check.h"

#include <limits>
#include <string>

namespace
{
template <typename Def>
Def read_def(std::string text, const pcstr section)
{
    IReader reader(text.data(), text.size());
    const CInifile ini(&reader);
    return Def(ini, section);
}

SArtefactOverrideSaveState record_of(const u16 id, const u32 section, const ArtefactValue value, const float number)
{
    SArtefactOverrideSaveState record;
    record.objectId = id;
    record.sectionChecksum = section;
    record.changedMask = 1u << u32(value);
    record.values[u32(value)] = number;
    return record;
}
} // namespace

TEST(artefact, a_section_of_one_line_is_enough)
{
    const auto def = read_def<ArtefactDef>("[stone]\naf_rank = 2\n", "stone");
    CHECK(def.rank == 2);
    CHECK(!def.hides && !def.glow.on && !def.becomes_anomaly());
    CHECK(!def.particles.size());
    CHECK(def.powers.health == 0.f && def.carry_weight == 0.f);
    CHECK(def.immunities.GetHitImmunity(ALife::eHitTypeBurn) == 1.f, "%g",
        def.immunities.GetHitImmunity(ALife::eHitTypeBurn));
}

TEST(artefact, one_that_lives_by_a_battery_is_idle_without_it)
{
    const auto plain = read_def<ArtefactDef>("[stone]\naf_rank = 2\n", "stone");
    CHECK(plain.works(false) && plain.works(true));
    const auto device = read_def<ArtefactDef>("[device]\nuse_energy = true\n", "device");
    CHECK(!device.works(false) && device.works(true));
}

TEST(artefact, the_way_to_an_anomaly_is_read_stage_by_stage)
{
    const auto def = read_def<ArtefactDef>(R"([stone]
artefact_activation_seq = stone_way
lights_enabled = true
trail_light_color = 0.5, 0.25, 1
trail_light_range = 3
health_restore_speed = 0.0004
[stone_way]
starting = 2.5, "affects\start", 0.2, 0.3, 0.4, 5, "anomaly\start", idle
flying = 3, "", 0, 0, 0, 0, "", ""
spawning = 1, 2, 3
[artefact_spawn_zones]
stone = zone_mine, 2.5, 0.75
)",
        "stone");

    CHECK(def.becomes_anomaly());
    CHECK(!xr_strcmp(def.anomaly.section, "zone_mine"), "%s", def.anomaly.section.c_str());
    CHECK_NEAR(def.anomaly.radius, 2.5f, 1e-6f, "radius");
    CHECK_NEAR(def.anomaly.power, 0.75f, 1e-6f, "power");

    const ArtefactDef::Stage& start = def.stages[ArtefactDef::Starting];
    CHECK_NEAR(start.time, 2.5f, 1e-6f, "time");
    CHECK(!xr_strcmp(start.sound, "affects\\start"), "%s", start.sound.c_str());
    CHECK_NEAR(start.color.g, 0.3f, 1e-6f, "colour");
    CHECK_NEAR(start.range, 5.f, 1e-6f, "range");
    CHECK(!xr_strcmp(start.particles, "anomaly\\start"), "%s", start.particles.c_str());
    CHECK(!xr_strcmp(start.motion, "idle"), "%s", start.motion.c_str());

    CHECK(def.stages[ArtefactDef::Flying].time == 3.f);
    CHECK(!def.stages[ArtefactDef::Flying].sound.size());
    // One left out and one of a wrong length pass at once.
    CHECK(def.stages[ArtefactDef::Waiting].time == 0.f);
    CHECK(def.stages[ArtefactDef::Spawning].time == 0.f);

    CHECK(def.glow.on && !def.glow.shadow);
    CHECK_NEAR(def.glow.color.r, 0.5f, 1e-6f, "glow");
    CHECK_NEAR(def.glow.range, 3.f, 1e-6f, "glow");
    CHECK_NEAR(def.powers.health, 0.0004f, 1e-9f, "health");
}

TEST(artefact, every_value_has_the_name_its_entity_gives_it)
{
    for (u32 place = 0; place < artefactOverrideValueCount; ++place)
        CHECK(artefact_value_named(artefact_value_names[place]) == ArtefactValue(place));
    CHECK(artefact_value_named("additional_inventory_weight") == ArtefactValue::CarryWeight);
    CHECK(artefact_value_named("fire_wound_immunity") == ArtefactValue(artefactOverrideValueCount - 1));
    CHECK(!artefact_value_named("condition"));
}

TEST(artefact, an_override_waits_for_its_artefact)
{
    constexpr u32 stone = 11, shard = 12;
    WaitingArtefactOverrides waiting;
    waiting.stage({record_of(5, stone, ArtefactValue::Health, 0.5f), record_of(6, stone, ArtefactValue::Weight, 2.f),
        record_of(7, stone, ArtefactValue::Power, 1.f)});

    CHECK(waiting.find(5, stone));
    CHECK(!waiting.find(5, shard));
    const auto taken = waiting.take(5, stone);
    CHECK(taken && taken->values[u32(ArtefactValue::Health)] == 0.5f);
    CHECK(!waiting.take(5, stone));

    // The id has gone to an artefact of another section: the record is nobody's.
    CHECK(!waiting.take(6, shard));
    CHECK(!waiting.find(6, stone));

    waiting.forget(7);
    CHECK(!waiting.find(7, stone));

    waiting.keep(record_of(8, stone, ArtefactValue::Health, 1.f));
    waiting.stage({record_of(9, stone, ArtefactValue::Health, 1.f)});
    CHECK(!waiting.find(8, stone));
    CHECK(waiting.find(9, stone));
}

TEST(artefact, an_override_that_says_nothing_or_no_number_is_not_kept)
{
    SArtefactOverrideSaveState record = record_of(5, 1, ArtefactValue::Health, 1.f);
    CHECK(record.valid());

    record.values[u32(ArtefactValue::Power)] = std::numeric_limits<float>::quiet_NaN();
    CHECK(record.valid());
    record.changedMask |= 1u << u32(ArtefactValue::Power);
    CHECK(!record.valid());

    CHECK(!record_of(5, 1, ArtefactValue::Health, std::numeric_limits<float>::infinity()).valid());
    CHECK(!record_of(u16(-1), 1, ArtefactValue::Health, 1.f).valid());

    record = record_of(5, 1, ArtefactValue::Health, 1.f);
    record.changedMask = ~SArtefactOverrideSaveState::known_mask;
    CHECK(!record.valid());

    WaitingArtefactOverrides waiting;
    waiting.keep(record);
    CHECK(!waiting.find(5, 1));
}

TEST(detector, a_lamp_burns_as_long_as_it_is_in_the_hands_unless_its_section_says_otherwise)
{
    const auto plain = read_def<DetectorDef>("[lamp]\nlight_enabled = true\n", "lamp");
    CHECK(plain.lamp.on && plain.lamp.lit_once_up && plain.lamp.out_on_the_way_down);
    CHECK(!plain.lamp.in_hands_only && !plain.lamp.by_torch && !plain.aims);

    const auto early = read_def<DetectorDef>(
        "[lamp]\nlight_enabled = true\nlight_enable_from_idle = false\nlight_disable_from_idle = false\n", "lamp");
    CHECK(early.lamp.on && !early.lamp.lit_once_up && !early.lamp.out_on_the_way_down);

    const auto dark = read_def<DetectorDef>("[device]\naf_radius = 30\nparticles = none\n", "device");
    CHECK(!dark.lamp.on && dark.reach == 30.f && !dark.particles.size());

    CHECK(read_def<DetectorDef>("[device]\nhud = device_hud\n[device_hud]\nanm_zoom = aim\n", "device").aims);
}

TEST(detector, the_torch_shines_for_the_lamps_that_say_so)
{
    CHECK(read_def<DetectorDef>("[my_lamp]\nlight_by_torch = true\n", "my_lamp").lamp.by_torch);
    CHECK(!read_def<DetectorDef>("[my_lamp]\nlight_enabled = true\n", "my_lamp").lamp.by_torch);
}

TEST(detector, the_nearer_the_thing_the_more_often_and_the_higher_it_sounds)
{
    const detector::Tone at_it = detector::tone_at(0.05f, 2.f, 0.f);
    const detector::Tone half_way = detector::tone_at(0.05f, 2.f, 0.5f);
    const detector::Tone at_the_end = detector::tone_at(0.05f, 2.f, 1.f);
    CHECK_NEAR(at_it.period, 0.05f, 1e-6f, "period");
    CHECK_NEAR(half_way.period, 0.5375f, 1e-6f, "period");
    CHECK_NEAR(at_the_end.period, 2.f, 1e-6f, "period");
    CHECK_NEAR(at_it.pitch, 1.4f, 1e-6f, "pitch");
    CHECK_NEAR(at_the_end.pitch, 0.9f, 1e-6f, "pitch");
}

TEST(detector, a_signal_comes_once_a_period)
{
    for (const u32 rate : {30u, 60u, 144u})
    {
        detector::SignalClock clock{.period = 0.5f};
        u32 signals = 0;
        for (u32 frame = 0; frame < rate * 10; ++frame)
            signals += clock.due(1.f / float(rate));
        CHECK(signals >= 18 && signals <= 20, "%u signals in ten seconds at %u frames", signals, rate);
    }
}
