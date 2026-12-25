// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The loops of loading that go over whole registers: each is held to the plain way of doing the same.
#include "xrCore/xrCore.h"
#include "xrCore/Compression/rt_compressor_prefix.h"
#include "xrEngine/grizzly_splash_picture.h"
#include "xrSound/SoundLevels.h"

#include "check.h"

#include <algorithm>
#include <numbers>
#include <random>
#include <vector>

namespace
{
using Bytes = std::vector<u8>;

// What an instruction of LZO stands after.
enum class After
{
    Match,
    FewLiterals,
    Run
};

// Makes a stream of every kind of instruction and the text it stands for.
class Packer
{
    std::mt19937& m_dice;
    After m_after{ After::Match };

    size_t any(size_t from, size_t until) { return std::uniform_int_distribution<size_t>(from, until)(m_dice); }

    void literals(size_t count)
    {
        for (; count; --count)
        {
            text.push_back(u8(any(0, 255)));
            stream.push_back(text.back());
        }
    }
    // A length the first byte has no room for.
    void longer(size_t length)
    {
        for (; length > 255; length -= 255)
            stream.push_back(0);
        stream.push_back(u8(length));
    }

public:
    Bytes text, stream;

    explicit Packer(std::mt19937& dice) : m_dice(dice)
    {
        const size_t first = any(1, 238);
        stream.push_back(u8(17 + first));
        literals(first);
        m_after = first < 4 ? After::FewLiterals : After::Run;
    }

    void run()
    {
        if (m_after != After::Match)
            return;
        const size_t count = any(0, 9) ? any(4, 40) : any(41, 1500);
        if (count > 18)
        {
            stream.push_back(0);
            longer(count - 18);
        }
        else
            stream.push_back(u8(count - 3));
        literals(count);
        m_after = After::Run;
    }

    void match()
    {
        const size_t few = any(0, 3);
        // As often among the last bytes, where a match runs into itself, as anywhere.
        size_t offset = any(1, std::min<size_t>(any(0, 1) ? 40 : 0xbfff, text.size()));
        size_t length = any(0, 9) ? any(3, 40) : any(41, 1500);
        const bool of_run = m_after == After::Run;
        if (m_after != After::Match && !any(0, 3) && (!of_run || text.size() > 0xc00))
        {
            const size_t place = any(0, of_run ? 0x3ff : std::min<size_t>(0x3ff, text.size() - 1));
            offset = place + (of_run ? 0x801 : 1);
            length = of_run ? 3 : 2;
            stream.push_back(u8(few | (place & 3) << 2));
            stream.push_back(u8(place >> 2));
        }
        else if (offset <= 0x800 && length <= 8)
        {
            stream.push_back(u8((length - 1) << 5 | ((offset - 1) & 7) << 2 | few));
            stream.push_back(u8((offset - 1) >> 3));
        }
        else
        {
            const bool far_off = offset > 0x4000;
            const size_t place = far_off ? offset - 0x4000 : offset - 1, most = far_off ? 9 : 33;
            const size_t kind = far_off ? 16 | ((place >> 11) & 8) : 32;
            stream.push_back(u8(kind | (length <= most ? length - 2 : 0)));
            if (length > most)
                longer(length - most);
            stream.push_back(u8((place & 63) << 2 | few));
            stream.push_back(u8(place >> 6));
        }
        for (; length; --length)
            text.push_back(text[text.size() - offset]);
        literals(few);
        m_after = few ? After::FewLiterals : After::Match;
    }

    void end() { stream.insert(stream.end(), { 17, 0, 0 }); }
};

// The same stream byte by byte: false when something is wrong with it.
bool unpack_plainly(const Bytes& stream, size_t room, Bytes& text)
{
    size_t at = 0;
    bool sound = true;
    const auto next = [&]() -> size_t {
        if (at < stream.size())
            return stream[at++];
        sound = false;
        return 0;
    };
    const auto longer = [&](size_t length) {
        while (sound)
        {
            if (const size_t more = next())
                return length + more;
            length += 255;
        }
        return size_t(0);
    };
    const auto literals = [&](size_t count) {
        sound = sound && count <= stream.size() - at && count <= room - text.size();
        for (; sound && count; --count)
            text.push_back(stream[at++]);
    };
    const auto match = [&](size_t offset, size_t length) {
        sound = sound && offset <= text.size() && length <= room - text.size();
        for (; sound && length; --length)
            text.push_back(text[text.size() - offset]);
    };

    After after = After::Match;
    if (!stream.empty() && stream[0] > 17)
    {
        const size_t count = next() - 17;
        literals(count);
        after = count < 4 ? After::FewLiterals : After::Run;
    }
    while (sound)
    {
        const size_t token = next();
        size_t last = token; // the byte that says how many literals follow
        if (token < 16 && after == After::Match)
        {
            literals(token ? token + 3 : longer(18));
            after = After::Run;
            continue;
        }
        if (token < 16)
            match((token >> 2) + (next() << 2) + (after == After::Run ? 0x801 : 1), after == After::Run ? 3 : 2);
        else if (token >= 64)
            match(((token >> 2) & 7) + (next() << 3) + 1, (token >> 5) + 1);
        else
        {
            const size_t few = token & (token >= 32 ? 31 : 7);
            const size_t length = few ? few + 2 : longer(token >= 32 ? 33 : 9);
            last = next();
            size_t offset = (last >> 2) + (next() << 6);
            if (token >= 32)
                ++offset;
            else
            {
                offset += (token & 8) << 11;
                if (!offset)
                    return sound && at == stream.size();
                offset += 0x4000;
            }
            match(offset, length);
        }
        literals(last & 3);
        after = last & 3 ? After::FewLiterals : After::Match;
    }
    return false;
}

// The engine's answer for a text of so many bytes, with a mark behind it that must stay.
bool unpack(const Bytes& stream, size_t room, Bytes& text)
{
    constexpr size_t BEHIND = 64;
    constexpr u8 MARK = 0xa5;
    text.assign(room + BEHIND, MARK);
    const bool whole = rtc_decompress(text.data(), room, stream.data(), stream.size()) == room;
    CHECK(std::all_of(text.begin() + ptrdiff_t(room), text.end(), [](u8 byte) { return byte == MARK; }), "written past the end");
    text.resize(room);
    return whole;
}

// The meter of a sound written as the formulas are.
struct PlainMeter
{
    struct Filter
    {
        double b0, b1, b2, a1, a2;
        double x1{}, x2{}, y1{}, y2{};

        double pass(double x)
        {
            const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
            x2 = x1, x1 = x;
            y2 = y1, y1 = y;
            return y;
        }
    };
    static constexpr int TAPS = 12;
    Filter shelf, rumble;
    std::array<double, TAPS> last{};

    explicit PlainMeter(u32 rate)
    {
        const auto warped = [rate](double frequency) { return std::tan(std::numbers::pi * frequency / rate); };
        double k = warped(1681.974450955533), q = .7071752369554196, a0 = 1. + k / q + k * k;
        const double high = std::pow(10., 3.999843853973347 / 20.), band = std::pow(high, .4996667741545416);
        shelf = { (high + band * k / q + k * k) / a0, 2. * (k * k - high) / a0, (high - band * k / q + k * k) / a0,
            2. * (k * k - 1.) / a0, (1. - k / q + k * k) / a0 };
        k = warped(38.13547087602444), q = .5003270373238773, a0 = 1. + k / q + k * k;
        rumble = { 1., -2., 1., 2. * (k * k - 1.) / a0, (1. - k / q + k * k) / a0 };
    }

    void hear(double x, double& energy, double& peak)
    {
        const double heard = rumble.pass(shelf.pass(x));
        energy += heard * heard;
        std::copy(last.begin() + 1, last.end(), last.begin());
        last.back() = x;
        const double beside = std::max(std::abs(last[TAPS / 2 - 1]), std::abs(last[TAPS / 2]));
        peak = std::max(peak, beside);
        if (beside <= peak * .5)
            return;
        for (const double part : { .25, .5, .75 })
        {
            double value = 0., sum = 0.;
            for (int i = 0; i < TAPS; ++i)
            {
                const double away = i - (TAPS / 2 - 1 + part), turned = std::numbers::pi * away;
                const double window = std::cos(turned / TAPS), weight = std::sin(turned) / turned * window * window;
                value += last[size_t(i)] * weight;
                sum += weight;
            }
            peak = std::max(peak, std::abs(value / sum));
        }
    }
};
} // namespace

// A text comes back from every kind of instruction, and its beginning alone does too.
TEST(simd_load, a_packed_text_comes_back)
{
    std::mt19937 dice(1);
    for (u32 round = 0; round < 300; ++round)
    {
        Packer packer(dice);
        for (u32 i = dice() % 400; i; --i)
            dice() % 3 ? packer.match() : packer.run();
        packer.end();
        const Bytes& text = packer.text;
        Bytes got;
        CHECK(unpack_plainly(packer.stream, text.size(), got) && got == text, "the stand itself, round %u", round);
        CHECK(unpack(packer.stream, text.size(), got) && got == text, "%zu bytes of round %u", text.size(), round);
        CHECK(!unpack(packer.stream, text.size() - 1, got) && !unpack(packer.stream, text.size() + 1, got));

        Bytes window(1 + dice() % text.size());
        CHECK(rtc_decompress_prefix(window.data(), window.size(), packer.stream.data(), packer.stream.size()) == window.size());
        CHECK(std::equal(window.begin(), window.end(), text.begin()), "a window of %zu bytes, round %u", window.size(), round);
    }
}

// What is wrong with a stream is refused, and nothing is written past the end.
TEST(simd_load, a_broken_stream_is_refused)
{
    std::mt19937 dice(2);
    u32 refused = 0, taken = 0;
    for (u32 round = 0; round < 6000; ++round)
    {
        Packer packer(dice);
        for (u32 i = dice() % 60; i; --i)
            dice() % 3 ? packer.match() : packer.run();
        packer.end();
        Bytes stream = packer.stream;
        for (u32 i = 1 + dice() % 3; i; --i)
            stream[dice() % stream.size()] = u8(dice() % 4 ? dice() : 0);
        if (dice() % 8 == 0)
            stream.resize(dice() % stream.size());

        Bytes wanted, got;
        const size_t most = packer.text.size() + dice() % 200;
        const bool whole = unpack_plainly(stream, most, wanted);
        // (When it is whole, a text of its own length is asked for.)
        const size_t room = whole ? wanted.size() : most;
        CHECK(unpack(stream, room, got) == whole, "round %u", round);
        CHECK(!whole || got == wanted, "round %u", round);
        ++(whole ? taken : refused);
    }
    CHECK(refused > 1000 && taken > 1000, "%u refused, %u taken: the streams say little", refused, taken);
}

TEST(simd_load, levels_of_a_sound_are_those_of_the_formulas)
{
    std::mt19937 dice(3);
    std::uniform_real_distribution<float> noise(-1.f, 1.f);
    for (const u32 channels : { 1u, 2u })
    {
        constexpr u32 RATE = 44100;
        constexpr size_t FRAMES = 20011, SLICES = 37; // no slice is of a round length
        std::vector<float> samples(FRAMES * channels);
        for (size_t i = 0; i < samples.size(); ++i)
        {
            const float t = float(i / channels) / RATE;
            samples[i] = std::exp(-std::fmod(t, .2f) * 20.f) * noise(dice) * .4f + .3f * std::sin(t * 9000.f + float(i % channels));
        }
        std::vector<SoundLevel> slices(SLICES);
        SoundLevels levels;
        levels.start(RATE, channels);
        levels.measure(samples, slices);

        std::vector<PlainMeter> meters(channels, PlainMeter(RATE));
        for (size_t s = 0; s < SLICES; ++s)
        {
            const size_t from = FRAMES * s / SLICES, until = FRAMES * (s + 1) / SLICES;
            double energy = 0., peak = 0.;
            for (u32 c = 0; c < channels; ++c)
                for (size_t frame = from; frame < until; ++frame)
                    meters[c].hear(samples[frame * channels + c], energy, peak);
            energy /= double(until - from);
            CHECK_NEAR(slices[s].energy / energy, 1., 2e-6, "slice %zu of %u channels", s, channels);
            CHECK_NEAR(slices[s].peak / peak, 1., 2e-6, "slice %zu of %u channels", s, channels);
        }
    }
}

// The splash is the emblem's formula at every pixel, to a step of its colour.
TEST(simd_load, the_splash_is_drawn_by_its_formula)
{
    constexpr int WIDTH = 131, HEIGHT = 80;
    constexpr float UNIT = HEIGHT * .5f;
    SplashPicture picture(WIDTH, HEIGHT);
    const auto light = [](float distance, int channel) {
        constexpr float hot[]{ .93f, .8f, 1.f }, neon[]{ .55f, .16f, 1.f };
        const float core = std::clamp((.0072f + 1.f / UNIT - distance) / (2.f / UNIT), 0.f, 1.f);
        const float glow = .6f * std::exp(-distance / .011f) + .24f * std::exp(-distance / .05f);
        return (core * hot[channel] + glow * neon[channel]) * 1.5f;
    };
    for (const auto& [t, brightness] : { std::pair(.5f, 1.f), std::pair(1.f, 1.f), std::pair(SplashPicture::lit_at(), .55f) })
    {
        for (const float before : { .1f, .05f, 0.f })
            picture.trace(t - before);
        picture.colour(brightness);
        int worst = 0;
        for (int p = 0; p < WIDTH * HEIGHT; ++p)
        {
            const float x = (float(p % WIDTH) + .5f - WIDTH * .5f) / UNIT, y = (HEIGHT * .5f - float(p / WIDTH) - .5f) / UNIT;
            float nearest = 1e9f;
            for (const GrizzlyStroke& s : grizzly_strokes)
            {
                const float grown = std::clamp((t - s.start) / grizzly_stroke_seconds, 0.f, 1.f);
                if (grown <= 0.f)
                    continue;
                const float sx = (s.x1 - s.x0) * grown, sy = (s.y1 - s.y0) * grown;
                const float h = std::clamp(((x - s.x0) * sx + (y - s.y0) * sy) / std::max(sx * sx + sy * sy, 1e-8f), 0.f, 1.f);
                nearest = std::min(nearest, std::hypot(x - s.x0 - sx * h, y - s.y0 - sy * h));
            }
            for (int c = 0; c < 3; ++c)
            {
                const int wanted = int((1.f - std::exp(-light(nearest, c) * brightness)) * 255.f + .5f);
                worst = std::max(worst, std::abs(wanted - int((picture.pixels()[p] >> (16 - 8 * c)) & 255)));
            }
        }
        CHECK(worst <= 1, "%d steps away at the second %.2f", worst, t);
    }
}

TEST(simd_load, only_latin_capitals_are_lowered)
{
    std::mt19937 dice(4);
    for (size_t length = 0; length < 70; ++length)
        for (u32 round = 0; round < 40; ++round)
        {
            std::string text(length + 20, 'Q');
            for (size_t i = 0; i < length; ++i)
                text[i] = char(1 + dice() % 255);
            text[length] = 0;
            std::string wanted = text;
            for (size_t i = 0; i < length; ++i)
                if (wanted[i] >= 'A' && wanted[i] <= 'Z')
                    wanted[i] = char(wanted[i] + 32);
            xr_strlwr(text.data());
            CHECK(text == wanted, "%zu letters", length);
        }
}

TEST(simd_load, a_section_is_read_by_the_number_of_its_line)
{
    std::string text = "[things]\n";
    for (int i = 0; i < 40; ++i)
        text += "name_" + std::to_string(i * 7 % 40) + " = " + std::to_string(i) + "\n";
    IReader reader(text.data(), text.size());
    const CInifile ini(&reader);
    pcstr name{}, value{};
    int line = 0;
    for (const auto& [key, held] : ini.r_section("things").Data)
    {
        CHECK(ini.r_line("things", line, &name, &value), "line %d", line);
        CHECK(!xr_strcmp(name, key.c_str()) && !xr_strcmp(value, held.c_str()), "line %d: '%s'", line, name);
        ++line;
    }
    CHECK(line == 40 && !ini.r_line("things", 40, &name, &value) && !ini.r_line("things", -1, &name, &value));
}

TEST(simd_load, a_text_is_read_line_by_line)
{
    std::mt19937 dice(5);
    for (u32 round = 0; round < 200; ++round)
    {
        std::string text;
        std::vector<std::string> lines;
        for (u32 i = 1 + dice() % 30; i; --i)
        {
            lines.emplace_back(1 + dice() % 60, char('a' + i % 26));
            text += lines.back() + (dice() % 2 ? "\r\n" : "\n");
        }
        if (dice() % 2)
            text.erase(text.find_last_not_of("\r\n") + 1);
        IReader reader(text.data(), text.size());
        for (const std::string& line : lines)
        {
            xr_string got;
            reader.r_string(got);
            CHECK(std::string_view(got) == line, "round %u: '%s'", round, got.c_str());
        }
        CHECK(reader.eof());
    }
}
