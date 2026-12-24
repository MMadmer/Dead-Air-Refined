// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The sound of a film on its way through the mixer (xrSound/SoundFeed.h, SoundFilms.h), without a device: what is fed is
// what is heard, in two channels, on the bus of the music; how far the listener has come is told; what goes fades out.

#include "xrSound/stdafx.h"

#include "check.h"
#include "sound/SoundMeter.h"

#include "xrSound/SoundFeed.h"
#include "xrSound/SoundMixer.h"

#include <array>
#include <cmath>
#include <memory>
#include <numbers>
#include <vector>

namespace
{
constexpr u32 RATE = 48000;
constexpr float TONE = 440.f;
constexpr float LOUD = .25f;

std::array<float, 2> brought_to_two(u32 channels, u32 speakers, const std::vector<float>& frame)
{
    SoundFeed feed(RATE, channels, speakers);
    feed.put(frame.data(), 1);
    std::array<float, 2> out{};
    feed.take(out.data(), 1);
    return out;
}

// A film whose sound is a tone, and the mixer that plays it.
struct Cinema
{
    SoundMixTable table;
    SoundMixer mixer{ table };
    std::shared_ptr<SoundFeed> feed = std::make_shared<SoundFeed>(RATE, 2, 0);
    sound_check::Recording recording{ .rate = RATE, .channels = 2 };
    u64 given{};

    Cinema() { CHECK(mixer.open_offline(RATE, 2)); }

    void give()
    {
        std::vector<float> samples(size_t(feed->room()) * 2);
        for (size_t frame = 0; frame < samples.size() / 2; ++frame, ++given)
            samples[frame * 2] = samples[frame * 2 + 1] =
                LOUD * float(std::sin(2. * std::numbers::pi * TONE * double(given) / RATE));
        feed->put(samples.data(), u32(samples.size() / 2));
    }

    void listen(double seconds, bool fed = true)
    {
        const u32 frames = RATE / 20;
        for (u32 left = u32(std::lround(seconds * 20.)); left; --left)
        {
            if (fed)
                give();
            recording.samples.resize(recording.samples.size() + size_t(frames) * 2);
            mixer.render(recording.samples.data() + recording.samples.size() - size_t(frames) * 2, frames);
        }
    }

    void hold(bool held)
    {
        mixer.next().music_held = held;
        mixer.publish();
    }
};
} // namespace

TEST(sound_feed, every_speaker_is_heard_on_its_side)
{
    // One channel is heard in both, two are as they are.
    CHECK(brought_to_two(1, 0, { .5f }) == (std::array{ .5f, .5f }));
    CHECK(brought_to_two(2, 0, { .5f, -.25f }) == (std::array{ .5f, -.25f }));
    // Of six: the front, the centre, the low frequencies, the back.
    CHECK(brought_to_two(6, 0, { 1.f, 0.f, 0.f, 0.f, 0.f, 0.f }) == (std::array{ 1.f, 0.f }));
    const std::array centre = brought_to_two(6, 0x3f, { 0.f, 0.f, 1.f, 0.f, 0.f, 0.f });
    CHECK_NEAR(centre[0], .7071f, 1e-4f);
    CHECK_NEAR(centre[1], .7071f, 1e-4f);
    CHECK(brought_to_two(6, 0x3f, { 0.f, 0.f, 0.f, 1.f, 0.f, 0.f }) == (std::array{ 0.f, 0.f }));
    CHECK_NEAR(brought_to_two(6, 0x3f, { 0.f, 0.f, 0.f, 0.f, 0.f, 1.f })[1], .7071f, 1e-4f);
    // The same six with the last two at the sides, and a mask that names too few of them.
    CHECK_NEAR(brought_to_two(6, 0x60f, { 0.f, 0.f, 0.f, 0.f, 1.f, 0.f })[0], .7071f, 1e-4f);
    CHECK_NEAR(brought_to_two(6, 0x4, { 0.f, 0.f, 0.f, 0.f, 1.f, 0.f })[0], .7071f, 1e-4f);
}

TEST(sound_feed, a_second_of_it_goes_round)
{
    SoundFeed feed(100, 1, 0);
    std::vector<float> in(100), out(200);
    CHECK(feed.room() == 100);
    float next = 0.f, expected = 0.f;
    for (int round = 0; round < 5; ++round)
    {
        const u32 frames = feed.room();
        for (u32 i = 0; i < frames; ++i)
            in[i] = next++;
        feed.put(in.data(), frames);
        CHECK(!feed.room() && feed.ahead() == 100);
        feed.take(out.data(), 70);
        bool same = true;
        for (u32 i = 0; i < 70; ++i, ++expected)
            same = same && out[i * 2] == expected && out[i * 2 + 1] == expected;
        CHECK(same);
    }
    CHECK(feed.room() == 70);
    feed.put(nullptr, 70);
    feed.take(out.data(), 100);
    CHECK(out[29 * 2] == expected + 29.f && out[30 * 2] == 0.f && out[99 * 2] == 0.f);
}

TEST(sound_feed, a_film_is_heard_as_it_is_and_tells_how_far)
{
    Cinema cinema;
    CHECK(cinema.mixer.play_film(cinema.feed));
    cinema.listen(1.);
    const double first = cinema.feed->heard();
    CHECK_NEAR(first, 1., .06);
    cinema.listen(1.);
    CHECK_NEAR(cinema.feed->heard() - first, 1., 1e-3);

    for (int channel = 0; channel < 2; ++channel)
    {
        CHECK_NEAR(sound_check::level(cinema.recording, .5, 2., channel), -15.05f, .3f);
        CHECK_NEAR(sound_check::pitch(cinema.recording, .5, 2., channel), TONE, .5f);
    }
    // Nothing is lost or heard twice between two blocks.
    CHECK(sound_check::largest_step(cinema.recording, .1, 2.) < LOUD * TONE * 6.3f / RATE * 1.1f);
}

TEST(sound_feed, a_film_that_lacks_samples_waits_for_them)
{
    Cinema cinema;
    CHECK(cinema.mixer.play_film(cinema.feed));
    cinema.give();
    cinema.listen(2., false);
    // The whole blocks of it were heard, and the picture stands at their end.
    const double stood = cinema.feed->heard();
    CHECK_NEAR(stood, 1., .06);
    cinema.listen(.5, false);
    CHECK_NEAR(cinema.feed->heard(), stood, 1e-6);
    CHECK(sound_check::level(cinema.recording, 1.2, 2.5) < -100.f);
    cinema.listen(1.);
    CHECK_NEAR(cinema.feed->heard() - stood, 1., .06);
    CHECK(sound_check::level(cinema.recording, 2.7, 3.4) > -20.f);
}

TEST(sound_feed, a_film_stands_with_the_music)
{
    Cinema cinema;
    CHECK(cinema.mixer.play_film(cinema.feed));
    cinema.listen(.5);
    cinema.hold(true);
    cinema.listen(.2);
    const double stood = cinema.feed->heard();
    cinema.listen(1.);
    CHECK_NEAR(cinema.feed->heard(), stood, 1e-6);
    CHECK(sound_check::level(cinema.recording, .7, 1.7) < -100.f);
    cinema.hold(false);
    cinema.listen(1.);
    CHECK_NEAR(cinema.feed->heard() - stood, 1., .06);
}

TEST(sound_feed, a_film_that_goes_fades_out_and_leaves_its_place)
{
    Cinema cinema;
    CHECK(cinema.mixer.play_film(cinema.feed));
    cinema.listen(1.);
    cinema.feed->leave(.25f);
    cinema.listen(.5, false);
    CHECK(sound_check::level(cinema.recording, 1., 1.05) > -20.f);
    CHECK(sound_check::level(cinema.recording, 1.3, 1.5) < -100.f);
    CHECK(sound_check::largest_step(cinema.recording, 1., 1.5) < LOUD * TONE * 6.3f / RATE * 1.1f);
    CHECK(cinema.feed.use_count() == 1);

    std::vector<std::shared_ptr<SoundFeed>> films;
    for (u32 i = 0; i < SoundFilms::VOICES; ++i)
        CHECK(cinema.mixer.play_film(films.emplace_back(std::make_shared<SoundFeed>(RATE, 2, 0))));
    CHECK(!cinema.mixer.play_film(std::make_shared<SoundFeed>(RATE, 2, 0)));
    // One that goes before it was heard leaves its place as well.
    films[0]->leave(.25f);
    cinema.listen(.1, false);
    CHECK(cinema.mixer.play_film(std::make_shared<SoundFeed>(RATE, 2, 0)));
}
