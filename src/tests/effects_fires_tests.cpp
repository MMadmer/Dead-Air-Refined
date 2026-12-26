// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The fires of the library: a bed of wood burns as high as a camp fire does, its smoke goes on above the box of the flame,
// and told to stop it goes out, steams for a while and is over.
#include "effects_stage.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

using namespace tests::of_effects;

namespace
{
// What a volume shows: of each cell the light it sends, how dense it is and its color.
struct Volume
{
    std::array<u32, 3> size{}, bricks{};
    std::vector<std::array<float, 8>> all; // along x, then y, then z

    Volume(const Show& show, const u32 which)
    {
        const Drawn& drawn = show.drawn(Shown::Field)[which];
        size = drawn.emitter->grid->cells;
        bricks = drawn.emitter->grid->bricks;
        all.resize(size_t(size[0]) * size[1] * size[2]);
        const u32* const words = show.records(Shown::Field)[drawn.first].cells.data();
        for (u32 z = 0; z < size[2]; ++z)
            for (u32 y = 0; y < size[1]; ++y)
                for (u32 x = 0; x < size[0]; ++x)
                {
                    const u32 page = x / 4 + (y / 4 + z / 4 * bricks[1]) * bricks[0], lane = x % 4 + y % 4 * 4 + z % 4 * 16;
                    for (u32 i = 0; i < 8; ++i)
                        at(x, y, z)[i] = half_of(words[(size_t(page) * 64 + lane) * 4 + i / 2] >> i % 2 * 16 & 0xffff);
                }
    }
    std::array<float, 8>& at(const u32 x, const u32 y, const u32 z) { return all[(size_t(z) * size[1] + y) * size[0] + x]; }

    // Of a layer of cells, all of it: the light and the soot.
    std::pair<double, double> layer(const u32 y)
    {
        double light = 0, soot = 0;
        for (u32 z = 0; z < size[2]; ++z)
            for (u32 x = 0; x < size[0]; ++x)
            {
                light += at(x, y, z)[0];
                soot += at(x, y, z)[3];
            }
        return {light, soot};
    }
};

// For looking at while a fire is made: FIRE_PICTURE=<folder> writes what is seen from the side.
void picture(Volume& cells, const std::string& name)
{
    char* folder = nullptr;
    size_t length = 0;
    _dupenv_s(&folder, &length, "FIRE_PICTURE");
    if (!folder)
        return;
    std::string text = std::format("P6\n{} {}\n255\n", cells.size[0], cells.size[1]);
    for (u32 y = cells.size[1]; y--;)
        for (u32 x = 0; x < cells.size[0]; ++x)
        {
            std::array<float, 3> light{};
            float left = 1;
            for (u32 z = 0; z < cells.size[2]; ++z)
            {
                const auto& it = cells.at(x, y, z);
                const float metres = 2.24f / float(cells.size[0]) * (name[0] == 'p' ? 6.f : 1.f), kept = std::exp(-it[3] * metres);
                for (u32 i = 0; i < 3; ++i)
                    light[i] += left * (it[i] * metres + 0.25f * std::pow(it[4 + i], 2.2f) * (1 - kept));
                left *= kept;
            }
            const float brightest = 1 + std::max({light[0], light[1], light[2]}) / 1.3f;
            for (u32 i = 0; i < 3; ++i)
                text += char(u8(std::clamp(std::pow((light[i] / brightest + left * 0.03f) * 0.8f, 1 / 2.2f), 0.f, 1.f) * 255));
        }
    const std::string path = std::string(folder) + "/" + name + ".ppm";
    free(folder);
    if (FILE* file = nullptr; !fopen_s(&file, path.c_str(), "wb"))
    {
        fwrite(text.data(), 1, text.size(), file);
        fclose(file);
    }
}
} // namespace

TEST(effects_fires, a_camp_fire_burns_and_goes_out)
{
    Stage_of stage(R"(
use "library/fires.effect"
effect fire {
    tick = 0.0333
    system.spawn { fire_begins() }
    system.update { fire_goes() }
    emitter holds like fire_holds { }
    grid gas_far like fire_far { target = processor cells = (28, 42, 28) extent = (2.24, 3.36, 2.24) at = (0, 1.2, 0) }
    grid gas like fire { target = processor cells = (56, 84, 56) extent = (2.24, 3.36, 2.24) at = (0, 1.2, 0) }
    grid plume like fire_plume { target = processor cells = (48, 32, 48) extent = (14, 9.6, 14) at = (0, 4.2, 0) }
}
)");
    const Handle fire = stage.player.play("fire", {});
    Show show;
    const auto look = [&](const char* const when) {
        show.make(stage.player, {});
        const auto fields = show.drawn(Shown::Field);
        CHECK(fields.size() == 2, "%zu", fields.size());
        double light = 0, soot = 0, height = 0, above = 0;
        for (u32 i = 0; i < fields.size(); ++i)
        {
            Volume cells(show, i);
            const bool is_flame = cells.size[0] == 56;
            picture(cells, std::format("{}_{}", is_flame ? "flame" : "plume", when));
            double whole = 0, lit = 0, sooty = 0;
            for (u32 y = 0; y < cells.size[1]; ++y)
            {
                const auto [of_light, of_soot] = cells.layer(y);
                whole += of_soot;
                lit += of_light;
                sooty += of_light * y;
            }
            if (is_flame)
                light = lit, soot = whole, height = sooty / std::max(lit, 1e-9) * 0.04 - 0.48;
            else
                above = whole;
        }
        printf("    %s: light %.0f at %.2f m, soot %.0f, %.0f in the plume\n", when, light, height, soot, above);
        return std::array{light, height, soot, above};
    };
    for (u32 i = 1; i <= 4; ++i)
    {
        stage.run(1.5f);
        look(std::format("burns_{}", i).c_str());
    }
    stage.player.stop(fire);
    stage.run(1.5f);
    look("dying");
    stage.run(4);
    look("smoulders");
    stage.run(16);
    CHECK(!stage.player.is_playing(fire), "it is still there");
}
