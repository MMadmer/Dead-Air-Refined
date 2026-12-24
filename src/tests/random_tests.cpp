// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// Random numbers and the tables of noise: sequences by a seed are those of the released engine, ranges are even, and every thread
// has a stream of its own.

#include "xrCore/xrCore.h"
#include "xrCore/Math/Random32.hpp"
#include "xrEngine/perlin.h"
#include "xrParticles/noise.h"

#include "check.h"

#include <array>
#include <format>
#include <thread>

// What is grown from a seed - grass, the spread of shots, spawns, the noise of cameras and particles - grows the same.
TEST(random, seeded_sequences_are_the_released_ones)
{
    std::string text;
    for (const s32 seed : {0, 1, 0x12071980, -5})
    {
        LegacyRandom random(seed);
        text += std::format("seed {}\n", seed);
        for (int i = 0; i < 8; ++i)
        {
            // (One after another: a compiler takes the arguments of a call in an order of its own.)
            const float around = random.randFs(2.f, 1.f), between = random.randF(-3.f, 11.f), one = random.randF();
            const s32 from = random.randI(-7, 90), below = random.randI(1000);
            text += std::format("{} {} {} {:.9g} {:.9g} {:.9g}\n", random.next(), below, from, one, between, around);
        }
        Fvector direction, point;
        direction.random_dir(random);
        point.random_point(Fvector{1.f, 2.f, 3.f}, random);
        text += std::format("{:.6g} {:.6g} {:.6g} {:.6g} {:.6g} {:.6g}\n", VPUSH(direction), VPUSH(point));
    }
    CRandom32 wide;
    wide.seed(19071980);
    for (int i = 0; i < 16; ++i)
    {
        const u32 any = wide.random(0xffffffff);
        text += std::format("{} {}\n", wide.random(100), any);
    }
    tests::golden("random/sequences.txt", text);
}

TEST(random, noise_tables_are_the_released_ones)
{
    std::string text;
    for (const int seed : {1, 1234, 77})
    {
        CPerlinNoise1D one(seed);
        CPerlinNoise2D two(seed);
        CPerlinNoise3D three(seed);
        for (int i = 0; i < 12; ++i)
        {
            const float t = float(i) * 0.37f;
            text += std::format("{:.6g} {:.6g} {:.6g}\n", one.Get(t), two.Get(t, 1.3f - t), three.Get(t, 2.f * t, -t));
        }
    }
    const particles::Noise& noise = particles::Noise::shared();
    for (int i = 0; i < 24; ++i)
    {
        const float t = float(i) * 0.61f;
        text += std::format("{:.6g} {:.6g}\n", noise.fractal_sum({t, 5.f - t, 0.3f * t}, 1.f, 1), noise.fractal_sum({t, t, 1.f}, 0.7f, 3));
    }
    tests::golden("random/noise.txt", text);
}

TEST(random, a_stream_gives_the_numbers_of_pcg32)
{
    Pcg32 stream(42, 54);
    for (const u32 number : {0xa15c02b7u, 0x7b47f409u, 0xba1d3330u, 0x83d2f293u, 0xbfa4784bu, 0xcbed606eu})
        CHECK(stream.next() == number);
}

TEST(random, every_number_of_a_range_is_as_likely)
{
    RandomStream random(1);
    std::array<u32, 10> tenths{};
    std::array<u32, 7> sevenths{};
    u32 rare = 0;
    for (u32 i = 0; i < 700'000; ++i)
    {
        const float unit = random.randF();
        CHECK(unit >= 0.f && unit < 1.f);
        ++tenths[static_cast<size_t>(unit * 10.f)];
        ++sevenths[random.randI(7)];
        rare += random.randF() < 1.f / 100'000.f;
    }
    for (const u32 count : tenths)
        CHECK(count > 68'500 && count < 71'500);
    for (const u32 count : sevenths)
        CHECK(count > 98'500 && count < 101'500);
    CHECK(rare > 0 && rare < 25);
}

TEST(random, an_empty_range_gives_its_start)
{
    RandomStream random(1);
    CHECK(random.randI(0) == 0);
    CHECK(random.randI(-4) == 0);
    CHECK(random.randI(5, 5) == 5);
    CHECK(random.randI(5, 2) == 5);
    CHECK(random.randIs(0, 3) == 3);
    LegacyRandom legacy(1);
    CHECK(legacy.randI(0) == 0);
}

TEST(random, every_thread_has_a_stream_of_its_own)
{
    std::array<std::array<s32, 8>, 3> drawn;
    for (auto& numbers : drawn)
    {
        std::thread([&numbers] {
            for (s32& number : numbers)
                number = ::Random.randI(1'000'000'000);
        }).join();
    }
    CHECK(drawn[0] != drawn[1]);
    CHECK(drawn[1] != drawn[2]);
    CHECK(drawn[0] != drawn[2]);
}
