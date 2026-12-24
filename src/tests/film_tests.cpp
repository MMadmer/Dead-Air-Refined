// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The videos the system decodes (xrCore/Platform/VideoFile.h, xrEngine/da_media.h): the picture and the sound of
// data/video/film.mp4, a second long - red over blue for its first half, green for the other, a tone on the left. The
// Theora films the engine decodes itself (xrEngine/xrTheora_Surface.h): a sound one of any key frames, a damaged one.
// data/video/film.avi, the same pictures for a texture; data/video/frames.gif, three frames whose colours follow a rule.

#include "xrCore/xrCore.h"
#include "xrCore/Platform/VideoFile.h"

#include "xrEngine/da_media.h"
#include "xrEngine/GifFile.h"
#include "xrEngine/Platform/AviFrames.h"
#include "xrEngine/xrTheora_Surface.h"

#include "check.h"
#include "sound/SoundMeter.h"

#include <theora/theora.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <thread>
#include <vector>

namespace
{
constexpr char FILM[] = GRIZZLY_TESTS_FOLDER "/data/video/film.mp4";
constexpr u32 WIDTH = 128, HEIGHT = 72, FRAMES = 12;

Platform::FileBytes film(const char* name = FILM)
{
    std::ifstream file(name, std::ios::binary);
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

// The rule of frames.gif: what is seen at a place once that many of its frames lie over each other.
u32 ruled(const u32 frame, const u32 x, const u32 y)
{
    const auto packed = [](const u32 index, const u32 step) {
        return 0xff000000u | (index * 3 & 255) << 16 | (255 - index) << 8 | (index * step & 255);
    };
    if (frame == 0)
        return packed((x * 7919 + y * 104729 + x * y * 31) >> 3 & 255, 1);
    if (frame == 2 && x >= 9 && x < 49 && y >= 6 && y < 36 && (x - 9 + y - 6) % 5)
        if (const u32 index = ((x - 9) * 3 + (y - 6) * 5 + 34) & 255; index != 200)
            return packed(index, 1);
    return packed((x * 3 + y * 5 + 17) & 255, 5);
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

TEST(film, a_texture_goes_to_any_frame)
{
    Platform::AviFrames frames;
    if (!frames.open(film(GRIZZLY_TESTS_FOLDER "/data/video/film.avi")))
        return tests::skip("this system decodes no Microsoft Video 1");
    CHECK(frames.width() == WIDTH && frames.height() == HEIGHT, "%ux%u", frames.width(), frames.height());
    CHECK(frames.count() == FRAMES, "%u", frames.count());
    CHECK_NEAR(frames.rate(), double(FRAMES), .01);
    for (const u32 frame : {0u, 1u, 7u, 3u, 11u, 6u, 5u, 0u})
    {
        frames.show(frame);
        // From the bottom up, with blue in the lowest byte.
        const auto at = [&](const u32 x, const u32 y) {
            const u32 pixel = frames.pixels()[size_t(HEIGHT - 1 - y) * WIDTH + x];
            return colour(0xff000000u | (pixel & 0xff) << 16 | (pixel & 0xff00) | (pixel >> 16 & 0xff));
        };
        const Colour above = frame < FRAMES / 2 ? Colour::Red : Colour::Green;
        const Colour below = frame < FRAMES / 2 ? Colour::Blue : Colour::Green;
        CHECK(at(3, 3) == above && at(WIDTH - 4, 30) == above && at(3, 42) == below && at(WIDTH - 4, HEIGHT - 4) == below,
            "frame %u", frame);
    }
}

TEST(film, the_frames_of_a_gif_lie_over_each_other)
{
    const auto file = film(GRIZZLY_TESTS_FOLDER "/data/video/frames.gif");
    GifFile gif;
    CHECK(gif.Open(file.data));
    CHECK(gif.Width() == 61 && gif.Height() == 43 && gif.Frames().size() == 3);
    CHECK(gif.Frames()[0].delay == 70 && gif.Frames()[1].delay == 30 && gif.Frames()[2].delay == 0);
    CHECK(gif.Frames()[1].interlaced && !gif.Frames()[2].interlaced && gif.Frames()[2].transparent == 200);

    std::vector<u32> screen(size_t(gif.Width()) * gif.Height());
    for (u32 frame = 0; frame < 3; ++frame)
    {
        gif.Draw(gif.Frames()[frame], screen);
        u32 wrong = 0;
        for (u32 y = 0; y < gif.Height(); ++y)
            for (u32 x = 0; x < gif.Width(); ++x)
                wrong += screen[size_t(y) * gif.Width() + x] != ruled(frame, x, y);
        CHECK(!wrong, "%u pixels of frame %u", wrong, frame);
    }

    // Cut anywhere, it has the frames it has, and drawing them stays inside of the screen.
    for (size_t size = 0; size < file.data.size(); size += 61)
        if (GifFile cut; cut.Open(file.data.first(size)))
            for (const GifFile::Frame& frame : cut.Frames())
                cut.Draw(frame, screen);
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

namespace
{
constexpr u32 SIDE = 32, GREYS = 12, RATE = 10; // of a Theora film

struct TheoraFilm
{
    std::vector<u8> bytes;
    size_t first_page{}, headers{}; // where the page of the first header ends and where all three do
    u32 key_frames{};
};

// A film of a grain that stays, with a grey square in its middle that is lighter in each frame than in the one before it, and
// a key frame every `keys` frames: the encoder makes one of its own where all of the picture changes.
TheoraFilm theora_film(u32 keys, bool sound_tables = true)
{
    theora_info info;
    theora_info_init(&info);
    info.width = info.height = info.frame_width = info.frame_height = SIDE;
    info.fps_numerator = RATE;
    info.fps_denominator = info.aspect_numerator = info.aspect_denominator = 1;
    info.pixelformat = OC_PF_420;
    info.quality = 63;
    info.keyframe_frequency = info.keyframe_frequency_force = keys;
    theora_state encoder{};
    if (theora_encode_init(&encoder, &info))
        return {};

    TheoraFilm film;
    ogg_stream_state stream;
    ogg_stream_init(&stream, 1);
    const auto write_pages = [&]
    {
        ogg_page page;
        while (ogg_stream_flush(&stream, &page))
        {
            film.bytes.insert(film.bytes.end(), page.header, page.header + page.header_len);
            film.bytes.insert(film.bytes.end(), page.body, page.body + page.body_len);
        }
        return film.bytes.size();
    };
    ogg_packet packet;
    theora_encode_header(&encoder, &packet);
    ogg_stream_packetin(&stream, &packet);
    film.first_page = write_pages();

    // The second header: no name of the encoder, no comments.
    u8 comments[15]{0x81, 't', 'h', 'e', 'o', 'r', 'a'};
    ogg_packet second{};
    second.packet = comments;
    second.bytes = sizeof(comments);
    second.packetno = 1;
    ogg_stream_packetin(&stream, &second);
    theora_encode_tables(&encoder, &packet);
    if (!sound_tables)
        memset(packet.packet + 7, 0xff, packet.bytes - 7);
    ogg_stream_packetin(&stream, &packet);
    film.headers = write_pages();

    std::vector<u8> grey(SIDE * SIDE), colour(SIDE * SIDE / 4, u8(128));
    for (u32 frame = 0; frame < GREYS; ++frame)
    {
        for (u32 texel = 0; texel < grey.size(); ++texel)
        {
            const bool middle = texel % SIDE - SIDE / 4 < SIDE / 2 && texel / SIDE - SIDE / 4 < SIDE / 2;
            grey[texel] = u8(40 + (middle ? frame * 15 : 0) + texel * 7919 % 24);
        }
        yuv_buffer yuv{};
        yuv.y_width = yuv.y_height = yuv.y_stride = SIDE;
        yuv.uv_width = yuv.uv_height = yuv.uv_stride = SIDE / 2;
        yuv.y = grey.data();
        yuv.u = yuv.v = colour.data();
        theora_encode_YUVin(&encoder, &yuv);
        while (theora_encode_packetout(&encoder, frame + 1 == GREYS, &packet) > 0)
        {
            film.key_frames += theora_packet_iskeyframe(&packet) > 0;
            ogg_stream_packetin(&stream, &packet);
        }
    }
    write_pages();
    ogg_stream_clear(&stream);
    theora_clear(&encoder);
    return film;
}

// The file the bytes lie in, one of its own each time.
std::string theora_file(std::span<const u8> bytes)
{
    static u32 files;
    const std::string name = std::to_string(++files) + ".ogm";
    const std::filesystem::path folder = tests::scratch_path() / "gamedata" / "textures" / "theora";
    std::filesystem::create_directories(folder);
    std::ofstream(folder / name, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    tests::start_file_system();
    const std::string path = tests::scratch_folder() + "\\gamedata\\textures\\theora\\";
    FS.rescan_path(path.c_str(), true);
    return path + name;
}

// The grey of every frame, each asked for in the middle of its time.
std::vector<u32> greys(CTheoraSurface& film, u32 step = 1)
{
    film.DecodeToColour();
    film.Play(false, 1000);
    // The clock begins with the second picture.
    film.Update(1000);
    film.Update(1000);
    std::vector<u32> seen, pixels(SIDE * SIDE);
    for (u32 frame = 0; frame < GREYS; frame += step)
    {
        film.Update(1000 + frame * 1000 / RATE + 500 / RATE);
        film.DecompressFrame(pixels.data(), SIDE);
        seen.push_back(pixels[SIDE * SIDE / 2 + SIDE / 2] & 0xff);
    }
    return seen;
}
} // namespace

TEST(film, a_theora_film_plays_whatever_its_key_frames)
{
    for (const u32 keys : { 1u, 4u, 1000u })
    {
        const TheoraFilm made = theora_film(keys);
        // The last one has no key frame but the first.
        CHECK(made.key_frames == (keys < GREYS ? (GREYS + keys - 1) / keys : 1), "%u: %u", keys, made.key_frames);
        const std::string path = theora_file(made.bytes);
        for (const u32 step : { 1u, 5u })
        {
            CTheoraSurface film;
            CHECK(film.Load(path.c_str()), "%u", keys);
            if (!film.Valid())
                return;
            CHECK(film.Width(true) == SIDE && film.Height(true) == SIDE);
            const std::vector<u32> seen = greys(film, step);
            for (size_t frame = 1; frame < seen.size(); ++frame)
                CHECK(seen[frame] > seen[frame - 1] + 8 * step, "%u: %zu: %u, %u", keys, frame, seen[frame - 1], seen[frame]);
        }
    }
}

TEST(film, a_damaged_theora_film_is_refused)
{
    const TheoraFilm made = theora_film(4);
    const std::span<const u8> whole = made.bytes;
    const auto refused = [](pcstr what, std::span<const u8> bytes)
    {
        CTheoraSurface film;
        CHECK(!film.Load(theora_file(bytes).c_str()), "%s", what);
    };
    refused("nothing", {});
    refused("no pages", std::vector<u8>(10'000, u8('x')));
    refused("one header", whole.first(made.first_page));
    refused("half of the headers", whole.first((made.first_page + made.headers) / 2));
    refused("no frames", whole.first(made.headers));
    refused("broken tables", theora_film(4, false).bytes);

    // Every page is longer than that: none keeps its sum.
    std::vector<u8> hole(whole.begin(), whole.end());
    for (size_t at = made.headers; at < hole.size(); at += 20)
        hole[at] ^= 0x55;
    refused("no whole page of frames", hole);
}
