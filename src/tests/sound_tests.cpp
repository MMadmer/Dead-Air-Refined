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
#include "xrSound/SoundMix.h"
#include "xrSound/SoundSelection.h"
#include "xrCore/AnyButLast.h"

#include "xrSound/SoundTypes.h"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <numbers>

using namespace sound_check;

namespace
{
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

SoundMixTable table_of(std::string text)
{
    IReader reader(text.data(), text.size());
    return SoundMixTable(CInifile(&reader));
}

// The tests share one engine with the scenes: what the program itself may have there stays.
struct Bench
{
    ISoundManager* sound{GEnv.Sound};
    ISoundScene* scene{DefaultSoundScene};
    Bench() { use_sounds_of(GRIZZLY_TESTS_FOLDER "/data/sound"); }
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
    xr_vector<Claim> claims;
    const auto chosen = [&claims](size_t voices) {
        std::vector<u32> numbers;
        const size_t count = choose(claims, voices);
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
        claims.push_back({ .importance = 1.f + i, .number = i, .kind = Kind::Debris });
    claims.push_back({ .importance = .1f, .number = 100 });
    const std::vector<u32> heard = chosen(64);
    CHECK(heard.size() == MOST[u32(Kind::Debris)] + 1 && heard.front() == 100 - MOST[u32(Kind::Debris)] &&
        heard.back() == 100);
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
        CHECK(choose(claims, 1) == 1, "frame %u", frame);
        changes += std::exchange(owner, claims[0].number) != claims[0].number ? 1 : 0;
    }
    CHECK(changes == 1, "%u", changes);
}

// Which bus a sound is on: by the word of a description, else by the closest name, else by the closest type, else with
// the rest; music and what is no music never change places.
TEST(sound, a_sound_goes_to_the_bus_that_names_it_closest)
{
    const SoundMixTable table = table_of("[mix]\nbuses = weapons, body, songs, world, spare\nrest = world\n"
                                         "[bus_weapons]\nnames = weapons\\*\ntypes = weapon\n"
                                         "[bus_body]\nnames = weapons\\knife\\*\ntypes = weapon_recharging, item\n"
                                         "[bus_songs]\nparent = music\nnames = music\\*\n[bus_world]\n"
                                         "[bus_spare]\nparent = nobody\n");
    const auto bus = [&table](pcstr name, u32 type, pcstr described = "", bool music = false) {
        return table.buses()[table.route(table.named(name, described), type, music)].name;
    };
    CHECK(bus("weapons\\ak\\shot", SOUND_TYPE_ITEM_USING) == "weapons");
    CHECK(bus("weapons\\knife\\draw", SOUND_TYPE_WEAPON_SHOOTING) == "body");
    CHECK(bus("mods\\shot", SOUND_TYPE_WEAPON_SHOOTING) == "weapons");
    CHECK(bus("mods\\reload", SOUND_TYPE_WEAPON_RECHARGING) == "body");
    CHECK(bus("mods\\hum", SOUND_TYPE_NO_SOUND) == "world");
    CHECK(bus("mods\\shot", SOUND_TYPE_WEAPON_SHOOTING, "body") == "body");
    CHECK(bus("mods\\shot", SOUND_TYPE_WEAPON_SHOOTING, "none") == "weapons");
    CHECK(bus("music\\menu", SOUND_TYPE_NO_SOUND, "", true) == "songs");
    CHECK(bus("music\\menu", SOUND_TYPE_NO_SOUND) == "world");
    CHECK(bus("mods\\menu", SOUND_TYPE_WEAPON, "", true) == "music");
    CHECK(table.buses()[table.find("spare")].parent == SoundMixTable::EFFECTS);
    CHECK(table.find("none") == SoundMixTable::NONE);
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
        mix.begin(volumes, .01f);
        mix.add(speech, { voice * voice / 2.f, voice }, 1.f);
        mix.add(rain, { shower * shower / 2.f, shower }, 1.f);
        mix.finish(range);
        return gain_to_decibels(mix.gains()[rain]);
    };
    CHECK_NEAR(tick(0.f, .1f), 0.f, 1e-3f);
    const float first = tick(.1f, .1f);
    CHECK(first < -1.f && first > -9.f, "%.2f", first);
    for (int i = 0; i < 50; ++i)
        tick(.1f, .1f);
    CHECK_NEAR(tick(.1f, .1f), -10.f, .1f);
    CHECK_NEAR(gain_to_decibels(mix.gains()[speech]), 0.f, 1e-3f);
    for (int i = 0; i < 200; ++i)
        tick(0.f, .1f);
    CHECK_NEAR(tick(0.f, .1f), 0.f, .1f);

    // At once down, and back in its own time.
    tick(2.f, 0.f);
    CHECK_NEAR(gain_to_decibels(mix.gains()[speech]), -12.04f, .05f);
    tick(0.f, 0.f);
    CHECK(gain_to_decibels(mix.gains()[speech]) < -10.f);

    // A change of the player's volume is a glide.
    volumes[rain] = 0.f;
    tick(0.f, .1f);
    CHECK(mix.restless() && mix.gains()[rain] > 0.f);
    for (int i = 0; i < 200; ++i)
        tick(0.f, .1f);
    CHECK(!mix.restless() && mix.gains()[rain] == 0.f);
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
    const std::string kept = (folder / "sounds.bin").string();
    std::filesystem::remove(kept);

    std::vector<SoundHeader> told(files.size());
    {
        SoundCatalog catalog;
        catalog.open(kept.c_str());
        CHECK(catalog.size() == 0);
        for (size_t i = 0; i < files.size(); ++i)
        {
            CHECK(catalog.describe(files[i].c_str(), told[i]), "%s", files[i].c_str());
            CHECK(told[i].frames && told[i].rate && (told[i].channels == 1 || told[i].channels == 2));
        }
        SoundHeader none;
        CHECK(!catalog.describe((files[0] + ".none").c_str(), none));
        catalog.close();
    }
    {
        SoundCatalog catalog;
        catalog.open(kept.c_str());
        CHECK(catalog.size() == files.size(), "%zu of %zu", catalog.size(), files.size());
        for (size_t i = 0; i < files.size(); ++i)
        {
            SoundHeader header;
            CHECK(catalog.describe(files[i].c_str(), header));
            CHECK(!std::memcmp(&header, &told[i], sizeof(header)), "%s", files[i].c_str());
        }
        catalog.close();
    }
    std::fstream(kept, std::ios::binary | std::ios::in | std::ios::out).seekp(40).put(char(0x5a));
    {
        SoundCatalog catalog;
        catalog.open(kept.c_str());
        CHECK(catalog.size() == 0);
        catalog.close();
    }
    std::filesystem::remove_all(folder);
}

// A check that cannot fail proves nothing: one scene held to what another expects.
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
