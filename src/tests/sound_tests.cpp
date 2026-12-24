// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The sound engine without a device: the meter against known signals, and the scenes of data/sound played twice into a recording.

#include "xrCore/xrCore.h"

#include "check.h"
#include "sound/SoundScene.h"

#include "xrSound/Sound.h"
#include "xrSound/SoundCatalog.h"
#include "xrSound/SoundSelection.h"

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
