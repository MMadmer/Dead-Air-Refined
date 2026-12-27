// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What of the library is seen as a volume: a camp fire that burns, goes out and steams, a blast, a level's fog.
#include "effects_stage.h"

#include "xrCore/xr_ini.h"
#include "xrEffects/Classic/Definitions.h"
#include "xrEffects/Classic/Fog.h"

#include <algorithm>
#include <cmath>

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
        const Drawn& drawn = show.drawn(Shown::Volume)[which];
        size = drawn.emitter->grid->cells;
        bricks = drawn.emitter->grid->bricks;
        all.resize(size_t(size[0]) * size[1] * size[2]);
        const u32* const words = show.records(Shown::Volume)[drawn.first].cells.data();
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

// All of a volume: its light with the height it comes from, and its soot, cells above the lowest.
struct Seen
{
    double light = 0, lit_at = 0, soot = 0, soot_at = 0;
};
Seen look_at(Stage_of& stage, const u32 which)
{
    Show show;
    show.make(stage.player, {});
    CHECK(show.drawn(Shown::Volume).size() > which, "%zu volumes", show.drawn(Shown::Volume).size());
    Seen seen;
    if (show.drawn(Shown::Volume).size() <= which)
        return seen;
    Volume cells(show, which);
    for (u32 y = 0; y < cells.size[1]; ++y)
    {
        const auto [light, soot] = cells.layer(y);
        seen.light += light;
        seen.lit_at += light * y;
        seen.soot += soot;
        seen.soot_at += soot * y;
    }
    seen.lit_at /= std::max(seen.light, 1e-9);
    seen.soot_at /= std::max(seen.soot, 1e-9);
    return seen;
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
    grid gas_far like fire_far { target = processor cells = (14, 20, 14) extent = (2.24, 3.36, 2.24) at = (0, 1.2, 0) }
    grid gas like fire { target = processor cells = (28, 40, 28) extent = (2.24, 3.36, 2.24) at = (0, 1.2, 0) }
    grid plume like fire_plume { target = processor cells = (24, 16, 24) extent = (14, 9.6, 14) at = (0, 4.2, 0) }
}
)");
    const Handle fire = stage.player.play("fire", {});
    // The lowest cell is 0.48 metres below the effect, a cell is 0.084 high.
    const auto look = [&](const char* const when) {
        const Seen flame = look_at(stage, 0), plume = look_at(stage, 1);
        const double height = flame.lit_at * 0.084 - 0.48;
        printf("    %s: light %.0f at %.2f m, soot %.0f, %.0f in the plume\n", when, flame.light, height, flame.soot, plume.soot);
        return std::array{flame.light, height, flame.soot, plume.soot};
    };
    stage.run(4.5f);
    const auto burns = look("burns");
    CHECK(burns[0] > 2000 && burns[1] > 0.1 && burns[1] < 0.8 && burns[2] > 100 && burns[3] > 3);
    stage.player.stop(fire);
    stage.run(1.5f);
    const auto dies = look("dies");
    CHECK(dies[0] < burns[0] * 0.01 && dies[2] > 100, "it goes on burning, or does not smoke");
    stage.run(20);
    CHECK(!stage.player.is_playing(fire), "it is still there");
}

TEST(effects_fires, a_blast_flashes_and_leaves_smoke)
{
    Stage_of stage(R"(
use "library/fires.effect"
effect blast {
    tick = 0.0333
    system.spawn { blast_begins(lasts = 2.6) }
    system.update { blast_goes() }
    emitter holds like fire_holds { }
    grid gas_far like fire_far { target = processor cells = (16, 24, 16) extent = (10.88, 16.32, 10.88) at = (0, 7.06, 0) }
    grid gas like blast { target = processor cells = (32, 48, 32) extent = (10.88, 16.32, 10.88) at = (0, 7.06, 0) }
}
)");
    const Handle blast = stage.player.play("blast", {});
    std::array<Seen, 3> seen;
    for (u32 i = 0; const float till : {0.2f, 0.5f, 0.9f})
    {
        stage.run(till);
        seen[i] = look_at(stage, 0);
        printf("    light %.0f, soot %.0f at %.2f m\n", seen[i].light, seen[i].soot, seen[i].soot_at * 0.34 - 1.1);
        ++i;
    }
    CHECK(seen[0].light > 1000 && seen[1].light < seen[0].light * 0.5 && seen[2].light < seen[0].light * 0.01);
    CHECK(seen[1].soot > 100 && seen[2].soot_at > seen[0].soot_at, "no smoke goes up");
    stage.run(1.5f);
    CHECK(!stage.player.is_playing(blast), "it is still there");
}

// The camp fires the game's own presets make: each of them burns, on the ground and in the air.
TEST(effects_fires, the_presets_burn)
{
#ifdef __SANITIZE_ADDRESS__
    return tests::skip("the camp fire has gone through the same code, and this takes minutes there");
#else
    std::string configs = library_file("../configs/dead_air_x64_fire.ltx").value_or("");
    IReader reader(configs.data(), configs.size());
    const CInifile rules(&reader);
    classic::Definitions all;
    for (const auto& item : rules.r_section("shader_fire").Data)
    {
        classic::Sprite sprite;
        sprite.name = item.first.c_str();
        sprite.most = 1;
        all.add(std::move(sprite));
    }
    all.resolve_fluids(rules);
    for (const std::string preset : {"campfire", "campfire_big", "fireplace"})
    {
        std::string why, text = classic::written(all, "da_fire\\" + preset + "\\far", false, why);
        for (const std::string_view grid : {"like fire_far {", "like fire {", "like fire_plume {"})
        {
            const size_t at = text.find(grid);
            CHECK(at != text.npos, "%s has no grid", preset.c_str());
            text.insert(at + grid.size(), " target = processor");
        }
        Stage_of stage(text);
        for (const float height : {0.f, 3.f})
        {
            const Handle fire = stage.player.play("fire", {.place = {.position = {0, height, 0}}});
            // A flame flickers: the least of several looks.
            stage.run(3);
            double least = 1e9, light = 0;
            for (u32 i = 0; i < 8; ++i)
            {
                stage.run(0.25f);
                const Seen seen = look_at(stage, 0);
                least = std::min(least, seen.light);
                light += seen.light / 8;
            }
            printf("    %s at %.0f m: light %.0f, %.0f at the least\n", preset.c_str(), height, light, least);
            // One of a fireplace is a small one; nothing burns in the air but on a little of its fuel.
            CHECK(least > (height > 0 ? 0 : preset == "fireplace" ? 40 : 4000), "%s does not burn", preset.c_str());
            stage.player.remove(fire);
        }
    }
#endif
}

// What a level's fog volume says is poured where it says: this one falls from the middle of the ceiling round a solid box.
TEST(effects_fires, a_fog_of_a_level)
{
    std::string profile = "[volume]\nEmittersNum = 2\nHemi = 1\nDecay = 0.98\nGravityBuoyancy = -0.001\n"
                          "[emitter00]\nType = SimpleGaussian\nPosition = 32, 10, 32\nRadius = 0.15\nSigma = 1\nFlowDirection = 0, 1, 0\n"
                          "FlowSpeed = 0.2\nDensity = 0.8\nApplyDensity = 1\nApplyImpulse = 1\n"
                          "[emitter01]\nType = SimpleDraught\nWorldPosition = 12, 1, 5\nRadius = 0.2\nSigma = 1\nFlowDirection = 1, 0, 0\nFlowSpeed = 0.1\n"
                          "Density = 1\nApplyDensity = 0\nApplyImpulse = 1\nDraughtPeriod = 5\nDraughtPhase = 0\nDraughtAmp = 0.5\n";
    IReader reader(profile.data(), profile.size());
    Fmatrix box, solid;
    box.setHPB(0.5f, 0, 0);
    box.i.mul(8);
    box.j.mul(4);
    box.k.mul(8);
    box.c = {10, 2, 5};
    solid = Fidentity;
    solid.c = {10, 1, 5};
    std::string text = effects::classic::written_fog(CInifile(&reader), box, {&solid, 1});
    // On the processor, where the test can look at it.
    for (const std::string_view grid : {"like fog_far {", "like fog {"})
        text.insert(text.find(grid) + grid.size(), " target = processor");
    Stage_of stage(text);
    const Fmatrix place = effects::classic::place_of_fog(box);
    CHECK_NEAR(place.i.magnitude(), 1.f, 1e-5f, "the scale stays");
    stage.player.play("fog", {.place = {.position = place.c}});
    stage.run(1);
    const Seen early = look_at(stage, 0);
    stage.run(4);
    const Seen late = look_at(stage, 0);
    printf("    fog %.1f, then %.1f, %.1f cells high, then %.1f\n", early.soot, late.soot, early.soot_at, late.soot_at);
    CHECK(early.soot > 1 && late.soot > early.soot && late.soot_at < early.soot_at, "it does not fall");
}
