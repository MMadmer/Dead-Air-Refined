// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The sound engine without a device: the meter against known signals, and the scenes of data/sound played twice into a recording.

#include "xrCore/xrCore.h"

#include "check.h"
#include "sound/SoundScene.h"

#include "Include/xrAPI/xrAPI.h"
#include "xrSound/Sound.h"
#include "xrSound/SoundAcoustics.h"
#include "xrSound/SoundCatalog.h"
#include "xrSound/SoundEvent.h"
#include "xrSound/SoundFindings.h"
#include "xrSound/SoundGeometry.h"
#include "xrSound/SoundMix.h"
#include "xrSound/SoundNames.h"
#include "xrSound/SoundRules.h"
#include "xrSound/SoundSelection.h"
#include "xrCore/AnyButLast.h"

#include "xrSound/SoundTypes.h"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <optional>
#include <span>

using namespace sound_check;

namespace
{
constexpr char TABLES[] = GRIZZLY_TESTS_FOLDER "/../../packaging/dead-air-x64/compatibility/gamedata/configs";

std::string scene(const char* name) { return std::string(GRIZZLY_TESTS_FOLDER "/data/sound/") + name + ".ltx"; }

Recording sines(std::initializer_list<float> levels, double hz, double seconds, double phase = 0.)
{
    Recording r{48000, unsigned(levels.size())};
    for (size_t i = 0, frames = size_t(seconds * r.rate); i < frames; ++i)
        for (const float db : levels)
            r.samples.push_back(
                float(std::pow(10., db / 20.) * std::sin(2. * std::numbers::pi * hz * double(i) / r.rate + phase)));
    return r;
}

// A table of the game as its file has it.
std::string text_of(const char* name)
{
    std::ifstream file(std::string(TABLES) + "/" + name, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), {});
}

SoundMixTable table_of(std::string text)
{
    IReader reader(text.data(), text.size());
    return SoundMixTable(CInifile(&reader));
}

SoundRules rules_of(std::string text, const SoundMixTable& mix)
{
    IReader reader(text.data(), text.size());
    return SoundRules(CInifile(&reader), mix);
}

// The tests share one engine with the scenes: what the program itself may have there stays.
struct Bench
{
    ISoundManager* sound{GEnv.Sound};
    ISoundScene* scene{DefaultSoundScene};
    Bench()
    {
        use_sounds_of(GRIZZLY_TESTS_FOLDER "/data/sound");
        use_tables_of(TABLES);
    }
    ~Bench()
    {
        GEnv.Sound = sound;
        DefaultSoundScene = scene;
    }
};
} // namespace

// The numbers of EBU Tech 3341 and ITU-R BS.1770: a sine of 1 kHz in both channels is as loud as its peak says.
TEST(sound, meter_reads_the_reference_loudness)
{
    CHECK_NEAR(measure(sines({-23, -23}, 1000, 5)).loudness, -23.f, .1f);
    CHECK_NEAR(measure(sines({-33, -33}, 1000, 5)).loudness, -33.f, .1f);
    CHECK_NEAR(measure(sines({0, -200}, 997, 5)).loudness, -3.01f, .1f);
    // Quiet passages are left out by the gate.
    Recording r = sines({-23, -23}, 1000, 10);
    const Recording quiet = sines({-50, -50}, 1000, 10);
    r.samples.insert(r.samples.end(), quiet.samples.begin(), quiet.samples.end());
    CHECK_NEAR(measure(r).loudness, -23.f, .1f);
}

// A sine of a quarter of the rate that is sampled beside its peaks.
TEST(sound, meter_finds_the_peak_between_samples)
{
    const Measurement m = measure(sines({-6}, 12000, 1, std::numbers::pi / 4.));
    CHECK_NEAR(m.true_peak, -6.f, .4f, "%.2f", m.true_peak);
}

TEST(sound, meter_tells_octaves_levels_and_starts)
{
    Recording r = sines({-20, -200}, 1000, 1);
    std::fill_n(r.samples.begin(), r.samples.size() / 2, 0.f);
    const Measurement m = measure(r);
    CHECK(m.onsets.size() == 1);
    CHECK_NEAR(m.onsets.empty() ? 0. : m.onsets[0], .5, .002);
    CHECK_NEAR(level(r, .6, .9, 0), -23.01f, .05f);
    CHECK_NEAR(m.channels[0].octaves[5], -26.02f, .3f, "%.2f", m.channels[0].octaves[5]);
    CHECK(m.channels[0].octaves[8] < -70.f && m.channels[1].level < -100.f);
}

TEST(sound, scenes_sound_as_they_say_and_the_same_every_time)
{
    const Bench bench;
    int scenes = 0;
    for (const auto& entry : std::filesystem::directory_iterator(GRIZZLY_TESTS_FOLDER "/data/sound"))
    {
        if (entry.path().extension() != ".ltx")
            continue;
        ++scenes;
        const std::string path = entry.path().string(), name = entry.path().stem().string();
        Recording first, second;
        Cost cost;
        const bool played = play(path.c_str(), first, cost) && play(path.c_str(), second, cost);
        CHECK(played, "%s", name.c_str());
        if (!played)
            continue;
        CHECK(first.samples == second.samples, "%s", name.c_str());
        for (const std::string& line : unmet(path.c_str(), first, measure(first)))
            CHECK(false, "%s: %s", name.c_str(), line.c_str());
    }
    CHECK(scenes > 10);
}

// Who sounds when more ask than there are voices.
TEST(sound, voices_go_to_the_most_important_and_stay)
{
    using namespace SoundSelection;
    const xr_vector<SoundLimit> limits{ { .name = "debris", .at_once = 12 } };
    xr_vector<Claim> claims;
    const auto chosen = [&claims, &limits](size_t voices) {
        std::vector<u32> numbers;
        const size_t count = choose(claims, voices, limits);
        for (size_t i = 0; i < count; ++i)
            numbers.push_back(claims[i].number);
        std::ranges::sort(numbers);
        return numbers;
    };
    const auto is = [](const std::vector<u32>& found, std::initializer_list<u32> wanted) {
        return std::ranges::equal(found, wanted);
    };

    claims = { { .importance = .1f, .number = 1 }, { .importance = .5f, .number = 2 }, { .importance = .3f, .number = 3 } };
    CHECK(is(chosen(2), { 2, 3 }));
    CHECK(is(chosen(8), { 1, 2, 3 }));
    // Of two alike the older one, and whoever has a voice keeps it against one a little louder but not against one twice
    // as loud - unless the voice is a new one.
    claims = { { .importance = .2f, .number = 2 }, { .importance = .2f, .number = 1 } };
    CHECK(is(chosen(1), { 1 }));
    claims = { { .importance = .25f, .number = 2 }, { .importance = .2f, .number = 1, .voiced = true } };
    CHECK(is(chosen(1), { 1 }));
    claims = { { .importance = .4f, .number = 2 }, { .importance = .2f, .number = 1, .voiced = true } };
    CHECK(is(chosen(1), { 2 }));
    claims = { { .importance = .4f, .number = 2 }, { .importance = .2f, .number = 1, .voiced = true, .kept = true } };
    CHECK(is(chosen(1), { 1 }));

    // A shower of casings leaves room for the rest, and the loudest of them are heard.
    claims.clear();
    for (u32 i = 0; i < 100; ++i)
        claims.push_back({ .importance = 1.f + i, .number = i, .limit = 0 });
    claims.push_back({ .importance = .1f, .number = 100 });
    const std::vector<u32> heard = chosen(64);
    CHECK(heard.size() == 13 && heard.front() == 88 && heard.back() == 100);
}

// Two sounds that change places in loudness sixty times a second do not change voices.
TEST(sound, voices_do_not_go_to_and_fro)
{
    using namespace SoundSelection;
    u32 owner = 0, changes = 0;
    for (u32 frame = 0; frame < 600; ++frame)
    {
        xr_vector<Claim> claims;
        for (u32 number = 1; number <= 2; ++number)
            claims.push_back({ .importance = (frame + number) % 2 ? .5f : .4f, .number = number, .voiced = owner == number });
        CHECK(choose(claims, 1, {}) == 1, "frame %u", frame);
        changes += std::exchange(owner, claims[0].number) != claims[0].number ? 1 : 0;
    }
    CHECK(changes == 1, "%u", changes);
}

// Which bus a sound is on: the first anybody asks for, music on one of the music's and nothing else there.
TEST(sound, a_sound_is_on_the_first_bus_that_fits)
{
    const SoundMixTable table = table_of("[mix]\nbuses = weapons, songs, spare\nplaces = hands\n[bus_weapons]\n"
                                         "[bus_songs]\nparent = music\n[bus_spare]\nparent = nobody\n[place_hands]\n");
    const auto bus = [&table](std::initializer_list<u8> asked, bool music = false) {
        return table.buses()[table.route(asked, music)].name;
    };
    constexpr u8 NONE = SoundMixTable::NONE;
    const u8 weapons = table.find("weapons"), songs = table.find("songs"), spare = table.find("spare");
    CHECK(bus({ NONE, weapons, spare }) == "weapons");
    CHECK(bus({ spare, weapons }) == "spare");
    CHECK(bus({ songs, weapons }) == "weapons");
    CHECK(bus({ NONE, songs }) == "effects");
    CHECK(bus({ weapons, songs }, true) == "songs");
    CHECK(bus({ weapons, NONE }, true) == "music");
    CHECK(bus({ SoundMixTable::MENU, weapons }) == "weapons");
    CHECK(table.buses()[spare].parent == SoundMixTable::EFFECTS);
    CHECK(table.find("none") == NONE && table.find_place("none") == NONE && table.find_place("hands") != NONE);
}

TEST(sound, a_sound_follows_the_rule_that_says_the_most_of_it)
{
    const SoundMixTable mix = table_of("[mix]\nbuses = weapons\n[bus_weapons]\n");
    const SoundRules rules = rules_of("[rule_shot]\nbus = weapons\n[rule_blade]\nbus = none\n[rule_reload]\n[rule_world]\n"
                                      "[names]\nweapons\\* = shot\nweapons\\knife\\* = blade\nweapons\\knife\\hum = world\n"
                                      "mods\\* = nobody\n[types]\nweapon = shot\nweapon_recharging = reload\n[otherwise]\n"
                                      "* = world\n",
        mix);
    const auto name = [&rules](u8 rule) {
        return rule == SoundRules::NONE ? xr_string("none") : rules.rules()[rule].name;
    };
    CHECK(name(rules.named("weapons\\ak\\reload")) == "shot");
    CHECK(name(rules.named("weapons\\knife\\draw")) == "blade");
    CHECK(name(rules.named("mods\\shot")) == "none");
    CHECK(name(rules.own("weapons\\knife\\hum")) == "world");
    CHECK(name(rules.own("weapons\\knife\\draw")) == "none");
    CHECK(name(rules.typed(SOUND_TYPE_WEAPON_SHOOTING)) == "shot");
    CHECK(name(rules.typed(SOUND_TYPE_WEAPON_RECHARGING)) == "reload");
    CHECK(name(rules.typed(SOUND_TYPE_NO_SOUND)) == "none");
    CHECK(name(rules.otherwise("mods\\shot")) == "world");
    CHECK(rules.rules()[rules.find("shot")].bus == mix.find("weapons"));
    CHECK(rules.rules()[rules.find("blade")].bus == SoundMixTable::NONE);
    CHECK(rules.find("") == SoundRules::NONE);

    // Without a table every sound has the one rule that changes nothing.
    const SoundRules nothing;
    CHECK(nothing.otherwise("mods\\shot") == 0 && nothing.rules().size() == 1);
    CHECK(nothing.rules()[0].change(-40.f, .1f) == 0.f);
    CHECK(nothing.rules()[0].whole.hold(3.f) == 3.f && nothing.rules()[0].silent.hold(300.f) == 300.f);
}

TEST(sound, a_rule_brings_a_recording_no_farther_than_it_needs)
{
    const SoundRules rules = rules_of("[limits]\nraise = 10\nhighest = -1\nsilence = -60\n[rule_a]\nloudness = -20, 3\n"
                                      "min_distance = 4, 2\nmax_distance = 1, 50\n[rule_b]\nloudness = -20\n"
                                      "shared = on\n[rule_c]\n",
        SoundMixTable());
    const SoundRule &a = rules.rules()[rules.find("a")], &b = rules.rules()[rules.find("b")];
    CHECK_NEAR(a.change(-18.f, 1.f), 0.f, 1e-3f);
    CHECK_NEAR(a.change(-10.f, 1.f), -7.f, 1e-3f);
    CHECK_NEAR(a.change(-28.f, .1f), 5.f, 1e-3f);
    // By no more than the limits let it be raised: the decibels, and the wave's highest point.
    CHECK_NEAR(a.change(-50.f, .01f), 10.f, 1e-3f);
    CHECK_NEAR(a.change(-28.f, .7079f), 2.f, .01f);
    CHECK_NEAR(a.change(-28.f, 2.f), 0.f, 1e-3f);
    CHECK_NEAR(a.change(-70.f, .001f), 0.f, 1e-3f);
    CHECK_NEAR(b.change(-18.f, .1f), -2.f, 1e-3f);
    CHECK_NEAR(rules.rules()[rules.find("c")].change(-50.f, .1f), 0.f, 1e-3f);
    // Bounds that contradict one another are what the first of them says.
    CHECK(a.whole.hold(1.f) == 4.f && a.whole.hold(9.f) == 4.f);
    CHECK(a.silent.hold(1.f) == 4.f && a.silent.hold(99.f) == 50.f);
    CHECK(b.shared && !a.shared);
}

TEST(sound, what_is_not_there_has_its_like_and_what_is_broken_is_cut)
{
    const SoundRules rules = rules_of("[cuts]\na\\b = 0.5\na\\* = 0, 0.25\n[instead]\nold\\one = new\\two\n"
                                      "old\\many\\* = new\\*\nold\\gone* = $no_sound\n",
        SoundMixTable());
    CHECK(rules.cut("a\\b").head == .5f && rules.cut("a\\b").tail == 0.f);
    CHECK(rules.cut("a\\c").head == 0.f && rules.cut("a\\c").tail == .25f);
    CHECK(rules.cut("b\\c").head == 0.f && rules.cut("b\\c").tail == 0.f);
    CHECK(rules.instead("old\\one") == "new\\two");
    CHECK(rules.instead("old\\many\\three_1") == "new\\three_1");
    CHECK(rules.instead("old\\gone_1") == "$no_sound");
    CHECK(rules.instead("old\\two").empty());

    // Of a whole series: is there anything to ask for?
    CHECK(rules.replaces("old\\o") && rules.replaces("old\\many\\three_") && rules.replaces("old\\ma"));
    CHECK(!rules.replaces("old\\one_") && !rules.replaces("new\\two"));
}

TEST(sound, a_series_is_told_by_the_names_of_its_files)
{
    CHECK(SoundNames::number_of("0.ogg") == 0u && SoundNames::number_of("37.ogg") == 37u);
    for (const char* other : { "", ".ogg", "7", "07.ogg", "7a.ogg", "7.ogg.bak", "7.thm", "_7.ogg", "-7.ogg",
             "99999999999.ogg" })
        CHECK(!SoundNames::number_of(other), "%s", other);
}

// The tables the game ships: what the engine asks of them by name is there, and the sounds of a kind are of that kind,
// those the game does not have yet too.
TEST(sound, the_tables_of_the_game_are_whole)
{
    const SoundMixTable mix = table_of(text_of("dead_air_x64_sound_mix.ltx"));
    const SoundRules rules = rules_of(text_of("dead_air_x64_sound_rules.ltx"), mix);
    for (const pcstr name : { "shot", "shot_suppressed", "launch", "explosion", "reload", "draw", "holster", "handling", "click",
             "blade", "layer" })
        CHECK(rules.find(name) != SoundRules::NONE, "%s", name);
    for (const SoundRule& rule : std::span(rules.rules()).subspan(1))
        CHECK(rule.bus != SoundMixTable::NONE, "%s", rule.name.c_str());
    const auto at_once = [&mix](u32 type) {
        const u8 limit = mix.limit_of(type);
        return limit != SoundMixTable::NONE ? mix.limits()[limit].at_once : 0;
    };
    CHECK(at_once(SOUND_TYPE_WORLD_OBJECT_COLLIDING) == 12 && at_once(SOUND_TYPE_MONSTER_STEP) == 16);
    CHECK(!at_once(SOUND_TYPE_WEAPON_SHOOTING) && !at_once(SOUND_TYPE_MONSTER_TALKING) && !at_once(SOUND_TYPE_NO_SOUND));
    CHECK(mix.states().size() == 1 && mix.find_state(SoundStates::BREATH) == 0);

    const auto kind = [&rules](pcstr sound, u32 type = SOUND_TYPE_NO_SOUND) {
        for (const u8 rule : { rules.own(sound), rules.named(sound), rules.typed(type) })
            if (rule != SoundRules::NONE)
                return rules.rules()[rule].name;
        return rules.rules()[rules.otherwise(sound)].name;
    };
    constexpr std::pair<pcstr, pcstr> kinds[] = {
        { "characters_voice\\human_01\\stalker\\talk\\intros\\intro_1", "voice" },
        { "characters_voice\\human_01\\bandit\\fight\\attack\\attack_1", "voice_fight" },
        { "characters_voice\\human_01\\bandit\\fight\\death\\death_1", "voice_hurt" },
        { "monsters\\boar\\boar_idle_1", "creature" },
        { "monsters\\boar\\boar_eat_1", "creature_quiet" },
        { "material\\monsters\\giant_step1", "giant_step" },
        { "material\\human\\step\\grass1", "step" },
        { "weapons\\ak74\\ak74_shoot", "shot" },
        { "weapons\\ak74\\ak74_shot_sil", "shot_suppressed" },
        { "weapons\\ak74\\ak74_reload", "reload" },
        { "weapons\\ak74\\ak74_draw", "draw" },
        { "weapons\\ak74\\ak74_holster", "holster" },
        { "nature\\thunder_1", "thunder" },
        { "ambient\\background\\background_day", "bed" },
        { "anomaly\\electra_blast", "anomaly" },
    };
    for (const auto& [sound, rule] : kinds)
        CHECK(kind(sound) == rule, "%s follows %s", sound, kind(sound).c_str());
    CHECK(kind("mods\\boom", SOUND_TYPE_WEAPON_SHOOTING) == "shot");
    CHECK(kind("mods\\growl", SOUND_TYPE_MONSTER_ATTACKING) == "creature");
    CHECK(kind("mods\\hum") == "world");
}

// What is found in a recording is what the meter makes of it, where it is loud.
TEST(sound, a_recording_is_as_loud_as_its_loud_places)
{
    Recording r = sines({ -20 }, 997, 2);
    r.samples.resize(r.samples.size() * 3);
    const auto found = [&r] {
        std::vector<SoundLevel> slices(size_t(r.seconds() / SoundLevels::SLICE + .5));
        SoundLevels meter;
        meter.start(r.rate, 1);
        meter.measure(r.samples, slices);
        return SoundFindings::of(r.samples, r.rate, 1, slices);
    };
    CHECK_NEAR(found().loudness, -23.01f, .1f);
    CHECK_NEAR(found().peak, .1f, 1e-3f);
    CHECK_NEAR(found().ends, 0.f, 1e-3f);

    // A tenth of a second is as loud as with silence after it: a quarter of what it is by itself.
    r = sines({ -20 }, 997, .1);
    CHECK_NEAR(found().loudness, -23.01f - 6.02f, .3f);

    // The same tenth is as loud at the beginning of a longer one, at its end and in its middle.
    const std::vector<float> tenth = r.samples;
    for (const size_t at : { size_t(0), size_t(r.rate) / 2, size_t(r.rate) - tenth.size() })
    {
        r.samples.assign(r.rate, 0.f);
        std::ranges::copy(tenth, r.samples.begin() + ptrdiff_t(at));
        CHECK_NEAR(found().loudness, -23.01f - 6.02f, .3f);
    }
}

// A step at an end is let go and nothing else is touched.
TEST(sound, a_step_at_an_end_is_let_go)
{
    std::vector<float> samples(400, .5f);
    const float step[] = { .5f };
    SoundEdge::take_from_start(samples, 1, step);
    CHECK_NEAR(samples[0], 0.f, 1e-6f);
    CHECK(samples[SoundEdge::FRAMES] == .5f && samples.back() == .5f);
    SoundEdge::take_from_end(samples, 1, step);
    CHECK_NEAR(samples.back(), 0.f, 1e-6f);
    CHECK(samples[200] == .5f);
    for (size_t i = 1; i < samples.size(); ++i)
        CHECK(std::abs(samples[i] - samples[i - 1]) < .01f);

    // One shorter than the way out of a step stays within it.
    std::vector<float> few(20, .5f);
    SoundEdge::take_from_start(few, 2, std::array{ .5f, .5f }.data());
    CHECK_NEAR(few[0], 0.f, 1e-6f);
    CHECK_NEAR(few[1], 0.f, 1e-6f);
}

// What an editor has left at the ends of a file is found, and nothing is where there is nothing of the kind.
TEST(sound, broken_ends_are_found)
{
    const Bench bench;
    const auto ends = [](pcstr name) {
        string_path path;
        SoundFile file;
        CHECK(file.open(FS.update_path(path, "$game_sounds$", name)), "%s", name);
        return broken_ends(file);
    };
    const SoundCut cut = ends("broken.ogg");
    CHECK(cut.head >= 40 && cut.head < 48, "%u", u32(cut.head));
    CHECK(cut.tail >= 40 && cut.tail < 48, "%u", u32(cut.tail));
    for (const pcstr whole : { "tone.ogg", "noise.ogg", "burst.ogg", "stereo.ogg", "cut_wave.ogg" })
        CHECK(ends(whole) == SoundCut(), "%s", whole);
}

// The loudness and the peak a sound is known by before it is heard are those of the meter.
TEST(sound, levels_ahead_are_those_of_the_meter)
{
    const Recording r = sines({ -12 }, 997, 1);
    std::vector<SoundLevel> slices(50);
    SoundLevels levels;
    levels.start(r.rate, 1);
    levels.measure(r.samples, slices);
    const SoundLevel level = level_ahead(slices, .5f, .1f, false);
    CHECK_NEAR(energy_to_loudness(level.energy), -15.01f, .1f);
    CHECK_NEAR(gain_to_decibels(level.peak), -12.f, .1f);
    CHECK(level_ahead(slices, 1.1f, .1f, false).energy == 0.f);
    CHECK(level_ahead(slices, .99f, .1f, true).energy > 0.f);

    const Recording between = sines({ -6 }, 12000, .1, std::numbers::pi / 4.);
    std::vector<SoundLevel> few(5);
    levels.start(between.rate, 1);
    levels.measure(between.samples, few);
    CHECK_NEAR(gain_to_decibels(few[2].peak), -6.f, .5f, "%.2f", gain_to_decibels(few[2].peak));
}

TEST(sound, a_range_brings_the_loud_and_the_quiet_nearer)
{
    const SoundRange range{ .loud = -20.f, .loud_ratio = 2.f, .quiet = -40.f, .quiet_ratio = 2.f, .raise = 4.f };
    CHECK_NEAR(range.change(-10.f), -5.f, 1e-3f);
    CHECK_NEAR(range.change(-30.f), 0.f, 1e-3f);
    CHECK_NEAR(range.change(-44.f), 2.f, 1e-3f);
    CHECK_NEAR(range.change(-80.f), 4.f, 1e-3f);
}

// The mix by itself, ten milliseconds a tick.
TEST(sound, the_mix_steps_back_and_stays_under_its_ceiling)
{
    const SoundMixTable table = table_of("[mix]\nbuses = speech, world, rain\nducking = speech\n[bus_speech]\n"
                                         "[bus_world]\n[bus_rain]\nparent = world\n"
                                         "[duck_speech]\nby = speech\nof = world\nfrom = -40\nfull = -30\n"
                                         "amount = 10\nattack = 0.02\nrelease = 0.2\n");
    SoundMix mix(table);
    const u8 speech = table.find("speech"), rain = table.find("rain");
    const SoundRange range{ .ceiling = -6.f };
    SoundMix::Gains volumes;
    volumes.fill(1.f);
    const auto tick = [&](float voice, float shower) {
        mix.begin(volumes, {}, .01f);
        mix.add(speech, { voice * voice / 2.f, voice }, 1.f);
        mix.add(rain, { shower * shower / 2.f, shower }, 1.f);
        mix.finish(range);
        return gain_to_decibels(mix.buses().gains[rain]);
    };
    CHECK_NEAR(tick(0.f, .1f), 0.f, 1e-3f);
    const float first = tick(.1f, .1f);
    CHECK(first < -1.f && first > -9.f, "%.2f", first);
    for (int i = 0; i < 50; ++i)
        tick(.1f, .1f);
    CHECK_NEAR(tick(.1f, .1f), -10.f, .1f);
    CHECK_NEAR(gain_to_decibels(mix.buses().gains[speech]), 0.f, 1e-3f);
    for (int i = 0; i < 200; ++i)
        tick(0.f, .1f);
    CHECK_NEAR(tick(0.f, .1f), 0.f, .1f);

    // At once down, and back in its own time.
    tick(2.f, 0.f);
    CHECK_NEAR(gain_to_decibels(mix.buses().gains[speech]), -12.04f, .05f);
    tick(0.f, 0.f);
    CHECK(gain_to_decibels(mix.buses().gains[speech]) < -10.f);

    // A change of the player's volume is a glide.
    volumes[rain] = 0.f;
    tick(0.f, .1f);
    CHECK(mix.restless() && mix.buses().gains[rain] > 0.f);
    for (int i = 0; i < 200; ++i)
        tick(0.f, .1f);
    CHECK(!mix.restless() && mix.buses().gains[rain] == 0.f);
}

// A state comes over its seconds, muffles what it speaks of with all that belongs to it, and is gone without a trace.
TEST(sound, a_state_of_the_mix_comes_and_goes)
{
    const SoundMixTable table = table_of("[mix]\nbuses = voices, inner, world, rain\nstates = stunned, talk\n[bus_voices]\n"
                                         "[bus_inner]\n[bus_world]\n[bus_rain]\nparent = world\n"
                                         "[state_stunned]\nenter = 0\nleave = 0.5\nbus_inner = 1.5\nothers = 0.25, 0.01\n"
                                         "[state_talk]\nenter = 1\nbus_rain = 0.5, 0.5\nbus_nobody = 0\n");
    SoundMix mix(table);
    const u8 voices = table.find("voices"), inner = table.find("inner"), world = table.find("world"), rain = table.find("rain");
    const u8 stunned = table.find_state("stunned"), talk = table.find_state("talk");
    CHECK(table.find_state("none") == SoundMixTable::NONE && table.states()[talk].changes.size() == 1);
    SoundMix::Gains volumes;
    volumes.fill(1.f);
    SoundMix::Shares wanted{};
    const auto run = [&](u32 ticks) -> const SoundMix::Buses& {
        while (ticks--)
        {
            mix.begin(volumes, wanted, .01f);
            mix.finish({});
        }
        return mix.buses();
    };
    CHECK(run(1).gains[world] == 1.f && mix.buses().highs[rain] == 1.f && !mix.restless());

    wanted[stunned] = 1.f;
    const SoundMix::Buses& now = run(1);
    CHECK_NEAR(now.gains[world], .25f, 1e-4f);
    CHECK_NEAR(now.gains[rain], .25f, 1e-4f);
    CHECK_NEAR(now.gains[voices], .25f, 1e-4f);
    CHECK_NEAR(now.highs[rain], .01f, 1e-4f);
    CHECK_NEAR(now.gains[inner], 1.5f, 1e-4f);
    CHECK(now.highs[inner] == 1.f);
    CHECK_NEAR(mix.meters().states[stunned], 1.f, 1e-6f);

    // The other one on top of it: half way in half of its time, in decibels.
    wanted[talk] = 1.f;
    run(50);
    CHECK(mix.restless());
    CHECK_NEAR(now.gains[rain], .25f * std::sqrt(.5f), 1e-3f);
    CHECK_NEAR(now.gains[world], .25f, 1e-4f);

    wanted = {};
    run(25);
    CHECK_NEAR(now.gains[voices], .5f, 1e-3f);
    run(100);
    CHECK(!mix.restless() && now.gains[rain] == 1.f && now.highs[rain] == 1.f && now.gains[inner] == 1.f);
}

// The breath held for an aim hushes everything in the game's own table, and lets go of all of it.
TEST(sound, a_held_breath_hushes_and_lets_go)
{
    const SoundMixTable table = table_of(text_of("dead_air_x64_sound_mix.ltx"));
    const u8 breath = table.find_state(SoundStates::BREATH);
    CHECK(breath != SoundMixTable::NONE);
    if (breath == SoundMixTable::NONE)
        return;
    SoundMix mix(table);
    SoundMix::Gains volumes;
    volumes.fill(1.f);
    SoundMix::Shares wanted{};
    const auto run = [&](const float share) {
        wanted[breath] = share;
        for (int tick = 0; tick < 100; ++tick)
        {
            mix.begin(volumes, wanted, .01f);
            mix.finish({});
        }
    };
    const auto all_at = [&](const float level) {
        for (size_t bus = 0; bus < table.buses().size(); ++bus)
            if (const bool world = table.root(u8(bus)) == SoundMixTable::EFFECTS; std::abs(mix.buses().gains[bus] - (world ? level : 1.f)) > 1e-4f)
                return false;
        return !mix.restless();
    };
    const auto& changes = table.states()[breath].changes;
    CHECK(changes.size() == 1 && changes[0].bus == SoundMixTable::EFFECTS && changes[0].volume < 1.f);
    run(1.f);
    CHECK(all_at(changes[0].volume));
    run(0.f);
    CHECK(all_at(1.f));
}

// Any recording may follow any other, but not itself.
TEST(sound, a_recording_does_not_follow_itself)
{
    AnyButLast takes;
    u32 last = u32(-1), seen = 0;
    for (int i = 0; i < 1000; ++i)
    {
        const u32 take = takes.next(5);
        CHECK(take < 5 && take != last, "%u after %u", take, last);
        seen |= 1u << take;
        last = take;
    }
    CHECK(seen == 31);
    CHECK(takes.next(1) == 0 && takes.next(1) == 0);
    takes.played(1);
    CHECK(takes.next(2) == 0);
    // A list that has become shorter.
    takes.played(7);
    CHECK(takes.next(3) < 3);
}

// What an author writes of an event, in whatever order and case.
TEST(sound, an_event_is_read_as_it_is_written)
{
    const std::string folder = GRIZZLY_TESTS_FOLDER "/data/sound/";
    XMS::Assets::SoundEvent event;
    const bool read = XMS::Assets::ReadSoundEvent((folder + "engine.sndevent").c_str(), event);
    CHECK(read && event.layers.size() == 2 && event.moments.size() == 1);
    if (!read || event.layers.size() != 2 || event.moments.size() != 1)
        return;
    CHECK(event.settle.contains("rpm") && event.min_distance == 20.f && event.max_distance == 200.f);
    CHECK(event.ai_distance < 0.f && event.bus.empty());

    const auto &low = event.layers[0], &high = event.layers[1];
    CHECK(low.sound == "tone_long" && low.random_start && high.sound == "tone" && !high.random_start);
    CHECK(low.shape.fades.size() == 1 && low.shape.pitches.size() == 1 && low.shape.gains.empty());
    CHECK(low.shape.fades[0].out.x == 2000.f && low.shape.fades[0].out.y == 3000.f && low.shape.fades[0].in.y < 0.f);
    CHECK(low.shape.pitches[0].points[0].x == 0.f && low.shape.pitches[0].points[1].y == 1.f);
    CHECK(high.shape.pitches[0].by == "rpm" && high.shape.fades[0].in.x == 2000.f);

    const auto& gear = event.moments[0];
    CHECK(gear.when == "gear" && gear.sounds.size() == 2 && gear.shape.gain == .5f);
    CHECK(gear.vary_pitch == .05f && gear.vary_level == 3.f);
    CHECK(!XMS::Assets::ReadSoundEvent((folder + "event.ltx").c_str(), event));
}

// What a module says of the mix goes over the game's own table of it, line by line.
TEST(sound, a_mix_of_a_module_goes_over_the_games)
{
    std::string text = text_of("dead_air_x64_sound_mix.ltx");
    IReader reader(text.data(), text.size());
    CInifile ini(&reader);
    const auto lay = [&ini](const std::string& path) {
        XMS::Assets::SoundMix mix;
        CHECK(XMS::Assets::ReadSoundMix(path.c_str(), mix), "%s", path.c_str());
        SoundMixTable::lay_over(ini, mix);
    };
    const SoundMixTable before(ini);
    lay(GRIZZLY_TESTS_FOLDER "/data/sound/dream.sndmix");
    const SoundMixTable mix(ini);
    CHECK(mix.buses().size() == before.buses().size() + 1 && mix.states().size() == before.states().size() + 1);
    CHECK(mix.limits().size() == before.limits().size() + 1);
    const u8 cave = mix.find("cave"), radio = mix.find("radio"), inner = mix.find("inner");
    const u8 state = mix.find_state("dream");
    CHECK(cave != SoundMixTable::NONE && state != SoundMixTable::NONE);
    if (cave == SoundMixTable::NONE || state == SoundMixTable::NONE)
        return;
    CHECK(mix.buses()[cave].parent == mix.find("world") && mix.buses()[cave].room == .5f);
    CHECK_NEAR(mix.buses()[cave].volume, decibels_to_gain(-6.f), 1e-4f);
    CHECK_NEAR(mix.buses()[radio].volume, decibels_to_gain(-2.f), 1e-4f);
    CHECK(mix.buses()[radio].slider == before.buses()[radio].slider && mix.buses()[radio].crossfade == .8f);
    const SoundState& dream = mix.states()[state];
    CHECK(dream.enter == 1.5f && dream.leave == 3.f);
    const auto change = [&dream](const u8 bus) { return *std::ranges::find(dream.changes, bus, &SoundState::Change::bus); };
    CHECK(change(inner).volume == 1.f && change(inner).highs == 1.f && change(cave).highs == .5f);
    CHECK(change(mix.find("weapons")).volume == .4f && change(mix.find("weapons")).highs == .2f);
    CHECK(mix.limits()[mix.find_limit("debris")].at_once == 4 && mix.limits()[mix.find_limit("flies")].at_once == 2);
    CHECK(mix.limit_of(SOUND_TYPE_WORLD_OBJECT_COLLIDING) == mix.find_limit("debris"));
    // A module's limit goes over the game's own of the same type; a name is one in any case of its letters.
    CHECK(mix.limit_of(SOUND_TYPE_MONSTER_STEP) == mix.find_limit("flies"));
    CHECK(mix.find_state("Dream") == state && mix.find("CAVE") == cave);
    // What says nothing changes nothing.
    CHECK(mix.buses()[cave].flat_room == 0.f && mix.buses()[cave].fade_out == 0.f);

    // With the official module there are all the states the game goes into by itself.
    lay(GRIZZLY_TESTS_FOLDER "/../../addons/dead_air_refined/gamedata/sounds/dead_air_refined.sndmix");
    const SoundMixTable official(ini);
    for (const pcstr state : { SoundStates::STUNNED, SoundStates::PSI, SoundStates::PAUSE, SoundStates::TALK, SoundStates::BREATH })
        CHECK(official.find_state(state) != SoundMixTable::NONE, "%s", state);
}

// The two ways samples reach a voice, and the 16 bits a shared one is kept in, are told apart by nobody.
TEST(sound, a_shared_sound_is_the_streamed_one)
{
    const Bench bench;
    Recording shared, streamed;
    Cost cost;
    CHECK(play(scene("shared").c_str(), shared, cost) && play(scene("streamed").c_str(), streamed, cost));
    float apart = 0.f;
    for (size_t i = 0, count = size_t(1.9 * shared.rate) * shared.channels; i < count; ++i)
        apart = std::max(apart, std::abs(shared.samples[i] - streamed.samples[i]));
    CHECK(apart > 0.f && apart < 1.5f / 32768.f, "%.2f steps of 16 bits", apart * 32768.f);
}

// What the catalog kept from an earlier run is what the files say, and a spoilt one is as good as none.
TEST(sound, catalog_keeps_what_the_files_say)
{
    const Bench bench;
    std::vector<xr_string> files;
    for (const auto& entry : std::filesystem::directory_iterator(GRIZZLY_TESTS_FOLDER "/data/sound"))
        if (entry.path().extension() == ".ogg")
        {
            string_path path;
            files.push_back(FS.update_path(path, "$game_sounds$", entry.path().filename().string().c_str()));
        }
    CHECK(files.size() > 5);

    const auto folder = std::filesystem::temp_directory_path() / "grizzly_sound_tests";
    std::filesystem::create_directories(folder);
    std::string kept = (folder / "sounds.bin").string();
    xr_strlwr(kept.data()); // as the file system knows its files
    FS.file_delete(kept.c_str());

    std::vector<SoundHeader> told(files.size());
    {
        SoundCatalog catalog;
        catalog.open(kept.c_str(), "");
        CHECK(catalog.size() == 0);
        for (size_t i = 0; i < files.size(); ++i)
        {
            CHECK(catalog.describe(files[i].c_str(), told[i]), "%s", files[i].c_str());
            CHECK(told[i].frames && told[i].rate && (told[i].channels == 1 || told[i].channels == 2));
            // Of all but the last something is found.
            if (i + 1 < files.size())
                catalog.learn(files[i].c_str(), { .loudness = -float(i), .cut = { u16(i), 0 } });
        }
        SoundHeader none;
        CHECK(!catalog.describe((files[0] + ".none").c_str(), none));
        catalog.close();
    }
    {
        SoundCatalog catalog;
        catalog.open(kept.c_str(), "");
        CHECK(catalog.size() == files.size(), "%zu of %zu", catalog.size(), files.size());
        for (size_t i = 0; i < files.size(); ++i)
        {
            SoundHeader header;
            std::optional<SoundFindings> found;
            CHECK(catalog.describe(files[i].c_str(), header, &found));
            CHECK(!std::memcmp(&header, &told[i], sizeof(header)), "%s", files[i].c_str());
            CHECK(found.has_value() == (i + 1 < files.size()), "%s", files[i].c_str());
            if (found)
                CHECK(found->loudness == -float(i) && found->cut.head == i, "%s", files[i].c_str());
        }
        catalog.close();
    }
    std::fstream(kept, std::ios::binary | std::ios::in | std::ios::out).seekp(40).put(char(0x5a));
    {
        SoundCatalog catalog;
        catalog.open(kept.c_str(), "");
        CHECK(catalog.size() == 0);
        catalog.close();
    }
    // Nobody names a sound, and still all are read, a few at a time, and written when the time has come.
    FS.file_delete(kept.c_str());
    {
        const bool on_the_spot = std::exchange(SoundJob::on_the_spot, true);
        string_path sounds;
        SoundCatalog catalog;
        catalog.open(kept.c_str(), FS.update_path(sounds, "$game_sounds$", ""));
        double now = 0.;
        for (u32 i = 0; i < 100; ++i)
            catalog.update(now += .1);
        CHECK(catalog.size() == files.size(), "%zu of %zu", catalog.size(), files.size());
        CHECK(!std::filesystem::exists(kept));
        catalog.update(now += 10.);
        CHECK(std::filesystem::exists(kept));

        // What is learnt every now and then does not put the writing off for good.
        FS.file_delete(kept.c_str());
        for (u32 i = 0; i < 14; ++i)
        {
            catalog.learn(files[0].c_str(), { .loudness = -float(i) });
            catalog.update(now += 5.);
        }
        CHECK(std::filesystem::exists(kept));
        catalog.close();
        SoundJob::on_the_spot = on_the_spot;
    }
    std::filesystem::remove_all(folder);
}

// Whoever walks along a street of parked cars forgets nothing he knows of it, in whatever order the game names them and
// however many there are; one of them that moves is noticed, by whole metres or hair by hair.
TEST(sound, only_what_moves_changes_the_level)
{
    constexpr float REACH = 40.f;
    std::vector<SoundObstacle> street(200);
    for (u32 i = 0; i < street.size(); ++i)
    {
        street[i].thing = i;
        street[i].box.m_rotate.identity();
        street[i].box.m_translate = { float(i) - 50.f, 0.f, i % 2 ? 3.f : -3.f };
        street[i].box.m_halfsize = { .4f, .7f, 1.f };
    }
    SoundGeometry geometry;
    u32 times = 0;
    const auto state_at = [&](float x) {
        const Fvector here{ x, 1.5f, 0.f };
        std::vector<SoundObstacle> near_him;
        for (const SoundObstacle& one : street)
            if (one.box.m_translate.distance_to(here) < REACH)
                near_him.push_back(one);
        if (++times % 2)
            std::ranges::reverse(near_him);
        CHECK(near_him.size() > 48, "%zu", near_him.size());
        geometry.set_obstacles(near_him, here, REACH);
        return geometry.state();
    };
    u32 known = state_at(0.f);
    for (float x = 0.f; x < 60.f; x += .5f)
        CHECK(state_at(x) == known, "at %.1f", x);

    // The box at 60 m, the last place he stood at.
    Fvector& moved = street[110].box.m_translate;
    moved.y += 1.f;
    CHECK(state_at(60.f) != known);
    known = geometry.state();
    CHECK(state_at(60.f) == known);
    u32 changes = 0;
    for (int i = 0; i < 20; ++i)
    {
        moved.y += .005f;
        changes += state_at(60.f) != known ? 1 : 0;
        known = geometry.state();
    }
    CHECK(changes >= 3 && changes <= 5, "%u", changes);
    street.erase(street.begin() + 111);
    CHECK(state_at(60.f) != known);
}

// A check that cannot fail proves nothing: one scene held to what another expects.
// Where a description's values were written into the file, another comment names what the recording said before.
TEST(sound, a_recording_keeps_its_own_word_beside_a_description)
{
    const Bench bench;
    SoundCatalog catalog;
    string_path path;
    SoundHeader said, silent;
    CHECK(catalog.describe(FS.update_path(path, "$game_sounds$", "recorded_said.ogg"), said));
    CHECK(!said.stated && said.recorded_min == 2.f && said.recorded_max == 40.f && said.recorded_volume == 0.5f);
    CHECK(catalog.describe(FS.update_path(path, "$game_sounds$", "burst.ogg"), silent));
    CHECK(silent.stated ? silent.recorded_max == silent.max_distance : std::isnan(silent.recorded_max));
}

TEST(sound, a_wrong_scene_is_told)
{
    const Bench bench;
    Recording recording;
    Cost cost;
    CHECK(play(scene("flat_mono").c_str(), recording, cost));
    CHECK(!unmet(scene("side_stereo").c_str(), recording, measure(recording)).empty());
}

TEST(sound_bench, crowd)
{
    const Bench bench;
    for (const char* output : {"stereo", "headphones", "5.1", "7.1"})
    {
        Recording recording;
        Cost cost;
        CHECK(play(scene("crowd").c_str(), recording, cost, output));
        printf("  %-10s %3u voices: the engine %.2f ms, the mixer %.1f ms for a second of sound\n", output, cost.voices,
            cost.engine_ms, cost.mixer_ms);
    }
}
