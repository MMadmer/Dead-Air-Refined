// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "xrCore/xrCore.h"
#include "xrCore/Math/Random32.hpp"
#include "xrEngine/perlin.h"
#include "xrParticles/noise.h"

#include "check.h"

#include <format>

// What is grown from a seed - grass, the spread of shots, spawns, the noise of cameras and particles - grows the same.
TEST(random, seeded_sequences_are_the_released_ones)
{
    std::string text;
    for (const s32 seed : {0, 1, 0x12071980, -5})
    {
        CRandom random(seed);
        text += std::format("seed {}\n", seed);
        for (int i = 0; i < 8; ++i)
            text += std::format("{} {} {} {:.9g} {:.9g} {:.9g}\n", random.randI(), random.randI(1000), random.randI(-7, 90),
                random.randF(), random.randF(-3.f, 11.f), random.randFs(2.f, 1.f));
        Fvector direction, point;
        direction.random_dir(random);
        point.random_point(Fvector{1.f, 2.f, 3.f}, random);
        text += std::format("{:.6g} {:.6g} {:.6g} {:.6g} {:.6g} {:.6g}\n", VPUSH(direction), VPUSH(point));
    }
    CRandom32 wide;
    wide.seed(19071980);
    for (int i = 0; i < 16; ++i)
        text += std::format("{} {}\n", wide.random(100), wide.random(0xffffffff));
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
    for (int i = 0; i < 24; ++i)
    {
        const float t = float(i) * 0.61f;
        text += std::format("{:.6g} {:.6g}\n", noise3(Fvector{t, 5.f - t, 0.3f * t}), fractalsum3(Fvector{t, t, 1.f}, 0.7f, 3));
    }
    tests::golden("random/noise.txt", text);
}
