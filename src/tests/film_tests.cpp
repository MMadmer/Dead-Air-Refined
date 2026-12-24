// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The videos the system decodes (xrCore/Platform/VideoFile.h, xrEngine/da_media.h): the picture and the sound of
// data/video/film.mp4, a second long - red over blue for its first half, green for the other, a tone on the left.

#include "xrCore/xrCore.h"
#include "xrCore/Platform/VideoFile.h"

#include "xrEngine/da_media.h"

#include "check.h"
#include "sound/SoundMeter.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <thread>
#include <vector>

namespace
{
constexpr char FILM[] = GRIZZLY_TESTS_FOLDER "/data/video/film.mp4";
constexpr u32 WIDTH = 128, HEIGHT = 72, FRAMES = 12;

Platform::FileBytes film()
{
    std::ifstream file(FILM, std::ios::binary);
    const auto bytes = std::make_shared<const std::vector<u8>>(
        std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    return { *bytes, bytes };
}

enum class Colour
{
    Red,
    Green,
    Blue,
    Other,
};

Colour colour(u32 pixel)
{
    const u32 red = pixel & 0xff, green = pixel >> 8 & 0xff, blue = pixel >> 16 & 0xff;
    const auto is = [](u32 much, u32 a, u32 b) { return much > 200 && a < 60 && b < 60; };
    return pixel >> 24 != 0xff     ? Colour::Other :
        is(red, green, blue)       ? Colour::Red :
        is(green, red, blue)       ? Colour::Green :
        is(blue, red, green)       ? Colour::Blue :
                                     Colour::Other;
}

bool red_over_blue(const u32* pixels)
{
    return colour(pixels[0]) == Colour::Red && colour(pixels[WIDTH * 30 + WIDTH - 1]) == Colour::Red &&
        colour(pixels[WIDTH * 42]) == Colour::Blue && colour(pixels[WIDTH * HEIGHT - 1]) == Colour::Blue;
}

bool green(const u32* pixels)
{
    return colour(pixels[0]) == Colour::Green && colour(pixels[WIDTH * HEIGHT - 1]) == Colour::Green;
}

// When the picture turned from red over blue to green and back, until it has begun again: the time goes on five times as
// fast as it does. Decoding goes beside it and may only be late.
std::vector<u32> turns(CDaMediaSource& source)
{
    std::vector<u32> at;
    for (u32 time = 1000; at.size() < 4 && time < 30'000; time += 10)
    {
        source.Update(time);
        const auto* pixels = reinterpret_cast<const u32*>(source.Pixels());
        if (source.Width() == WIDTH && source.Height() == HEIGHT &&
            (at.size() % 2 ? green(pixels) : red_over_blue(pixels)))
            at.push_back(time);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return at;
}
} // namespace

TEST(film, the_picture_is_read_frame_by_frame)
{
    Platform::VideoPicture picture;
    if (!picture.open(film()))
        return tests::skip("this system decodes no H.264");
    CHECK(picture.width() == WIDTH && picture.height() == HEIGHT, "%ux%u", picture.width(), picture.height());
    CHECK_NEAR(picture.length(), 1., .05);

    std::vector<u32> pixels(WIDTH * HEIGHT);
    for (int loop = 0; loop < 2; ++loop)
    {
        u32 frames = 0;
        bool right = true;
        while (picture.next() == Platform::VideoStep::Next)
        {
            CHECK_NEAR(picture.time(), double(frames) / FRAMES, 1e-3);
            right = picture.copy(pixels.data()) && right &&
                (frames < FRAMES / 2 ? red_over_blue(pixels.data()) : green(pixels.data()));
            ++frames;
        }
        CHECK(frames == FRAMES, "%u", frames);
        CHECK(right);
        CHECK(picture.rewind());
    }
}

TEST(film, the_sound_is_read_to_its_end)
{
    Platform::VideoSound sound;
    if (!sound.open(film()))
        return tests::skip("this system decodes no AAC");
    sound_check::Recording recording;
    CHECK(sound.next() == Platform::VideoStep::Next);
    const double first = sound.time();
    do
        recording.samples.insert(recording.samples.end(), sound.samples().begin(), sound.samples().end());
    while (sound.next() == Platform::VideoStep::Next);
    CHECK(sound.rate() == 48000 && sound.channels() == 2, "%u, %u", sound.rate(), sound.channels());
    CHECK_NEAR(first, 0., .05);
    CHECK_NEAR(recording.seconds(), 1., .1);
    CHECK_NEAR(sound_check::pitch(recording, .2, .8, 0), 440.f, 1.f);
    CHECK_NEAR(sound_check::level(recording, .2, .8, 0), -9.03f, .5f);
    CHECK(sound_check::level(recording, .2, .8, 1) < -40.f);
    CHECK(sound.rewind() && sound.next() == Platform::VideoStep::Next);
    CHECK_NEAR(sound.time(), first, 1e-3);
}

TEST(film, what_is_no_video_is_refused)
{
    const auto text = std::make_shared<const std::vector<u8>>(1000, u8('x'));
    Platform::VideoPicture picture;
    CHECK(!picture.open({ *text, text }));
    Platform::VideoSound sound;
    CHECK(!sound.open({ *text, text }));
}

TEST(film, a_texture_and_a_film_go_by_the_time_and_begin_again)
{
    if (Platform::VideoPicture picture; !picture.open(film()))
        return tests::skip("this system decodes no H.264");
    const std::filesystem::path folder = tests::scratch_path() / "gamedata" / "textures" / "ui";
    std::filesystem::create_directories(folder);
    std::filesystem::copy_file(FILM, folder / "film.mp4", std::filesystem::copy_options::overwrite_existing);
    tests::start_file_system();
    FS.rescan_path((tests::scratch_folder() + "\\gamedata\\textures\\").c_str(), true);
    string_path name;
    CHECK(da_media_resolve("ui\\film", name) == DaMediaKind::Video);

    // A texture knows its size at once, a film with its first picture.
    CDaMediaSource* texture = CDaMediaSource::Open(DaMediaKind::Video, name);
    CDaMediaSource* silent = CDaMediaSource::OpenFilm(name, true);
    CHECK(texture && silent);
    if (!texture || !silent)
        return;
    CHECK(texture->Width() == WIDTH && texture->Height() == HEIGHT);
    CHECK(!silent->Width() && !silent->Height());
    for (CDaMediaSource* source : { texture, silent })
    {
        const std::vector<u32> at = turns(*source);
        CHECK(at.size() == 4, "%zu", at.size());
        for (size_t turn = 1; turn < at.size(); ++turn)
            CHECK(at[turn] - at[0] >= turn * 500 - 10, "%zu: %u", turn, at[turn] - at[0]);
    }
    xr_delete(texture);
    xr_delete(silent);
}
