// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The shadow of the volumes of effects (SmokeShade.h): where its map lies, which volumes come onto it, how the smoke of a line
// is kept and what part of the view's air a volume is in.
#include "xrCore/xrCore.h"
#include "Layers/Vulkan/Render/SmokeShade.h"

#include "check.h"

#include <array>
#include <cmath>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace xray::render;

namespace
{
const Fvector ways[]{{0.3f, -0.8f, 0.5f}, {0, -1, 0}, {0.001f, -1, 0}, {-0.9f, -0.05f, 0.1f}, {0, -0.3f, -1}};

effects::GridBox box_at(const Fvector& corner, const float side)
{
    // Turned and leaning, as an effect may be.
    return {corner, Fvector{0.8f, 0, 0.6f}.mul(side), Fvector{0, 1, 0}.mul(side * 1.5f), Fvector{-0.6f, 0.1f, 0.8f}.mul(side)};
}

std::vector<Fvector> corners(const effects::GridBox& box)
{
    std::vector<Fvector> all;
    for (u32 corner = 0; corner < 8; ++corner)
    {
        Fvector& p = all.emplace_back(box.corner);
        for (const auto& [bit, edge] : {std::pair{1u, &box.x}, {2u, &box.y}, {4u, &box.z}})
            if (corner & bit)
                p.add(*edge);
    }
    return all;
}

smoke::Caster caster(const u32 volume, const float size, const float at, const float width)
{
    smoke::Caster it;
    it.volume = volume;
    it.size = size;
    it.range.least = {at, 0, 0};
    it.range.greatest = {at + width, width, width};
    return it;
}

std::string shader(const std::string& name)
{
    std::ifstream file(GRIZZLY_TESTS_FOLDER "/../../packaging/dead-air-x64/compatibility/gamedata/shaders/r3/" + name, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}
} // namespace

TEST(smoke_shade, space_of_the_light_is_square_and_goes_back)
{
    for (const Fvector& way : ways)
    {
        const smoke::LightSpace space(way);
        CHECK_NEAR(space.right.magnitude(), 1, 1e-5f);
        CHECK_NEAR(space.up.magnitude(), 1, 1e-5f);
        CHECK_NEAR(space.along.magnitude(), 1, 1e-5f);
        CHECK_NEAR(space.right.dotproduct(space.up), 0, 1e-5f);
        CHECK_NEAR(space.right.dotproduct(space.along), 0, 1e-5f);
        CHECK_NEAR(space.up.dotproduct(space.along), 0, 1e-5f);
        const Fvector place{120.f, -7.f, 431.f};
        CHECK(space.from(space.to(place)).distance_to(place) < 1e-3f);
    }
}

TEST(smoke_shade, map_holds_what_casts)
{
    for (const Fvector& way : ways)
        for (const float side : {0.5f, 4.f, 60.f})
        {
            const smoke::LightSpace space(way);
            const effects::GridBox boxes[]{box_at({310.f, 12.f, -90.f}, side), box_at({316.f, 14.f, -83.f}, side * 0.5f)};
            smoke::Range all;
            for (const effects::GridBox& box : boxes)
                all.take(smoke::range_of(box, space));
            const smoke::Map map(all, 0.2f, 512);
            CHECK(map.texel >= 0.2f - 1e-4f && map.texel <= smoke::g_texel_sizes->coarsest, "%f", map.texel);
            const Fmatrix matrix = map.matrix(space);
            for (const effects::GridBox& box : boxes)
            {
                const Irect rect = map.rect(smoke::range_of(box, space));
                CHECK(rect.lt.x >= 1 && rect.lt.y >= 1 && rect.rb.x <= 511 && rect.rb.y <= 511);
                for (const Fvector& corner : corners(box))
                {
                    Fvector at;
                    matrix.transform_tiny(at, corner);
                    // Inside with a texel to spare, on the texels the box is drawn to, as far along the light as the space has it.
                    CHECK(std::min(at.x, at.y) > 1 / 512.f && std::max(at.x, at.y) < 511 / 512.f, "%f %f", at.x, at.y);
                    CHECK(at.x * 512 >= float(rect.lt.x) - 0.05f && at.x * 512 <= float(rect.rb.x) + 0.05f);
                    CHECK(at.y * 512 >= float(rect.lt.y) - 0.05f && at.y * 512 <= float(rect.rb.y) + 0.05f);
                    CHECK_NEAR(at.z, space.to(corner).z - map.corner.z, 1e-2f);
                }
            }
        }
}

TEST(smoke_shade, map_stays_on_its_lattice)
{
    smoke::Range range;
    range.least = {10, 20, 0};
    range.greatest = {40, 45, 8};
    const smoke::Map first(range, 0.1f, 256);
    for (u32 i = 1; i < 50; ++i)
    {
        const float moved = float(i) * 0.037f;
        smoke::Range now = range;
        now.least.add(Fvector{moved, -moved, 0});
        now.greatest.add(Fvector{moved, -moved, 0});
        const smoke::Map map(now, 0.1f, 256);
        CHECK_NEAR(map.texel, first.texel, 1e-6f);
        const float steps = (map.corner.x - first.corner.x) / map.texel;
        CHECK_NEAR(steps, std::round(steps), 1e-2f);
    }
    // The texel goes by half octaves and never beyond the coarsest.
    for (float width = 1; width < smoke::Map::widest(256); width *= 1.07f)
    {
        range.greatest.x = range.least.x + width;
        range.greatest.y = range.least.y + 1;
        const float texel = smoke::Map(range, 0.01f, 256).texel, step = std::log2(texel) * 2;
        CHECK_NEAR(step, std::round(step), 1e-3f, "%f metres", width);
        CHECK(texel >= smoke::g_texel_sizes->finest && texel <= smoke::g_texel_sizes->coarsest, "%f metres", width);
    }
}

TEST(smoke_shade, without_smoke_every_place_is_outside)
{
    const Fmatrix matrix = smoke::nowhere();
    for (const Fvector& place : {Fvector{0, 0, 0}, Fvector{-900, 40, 1200}, Fvector{1e6f, -1e6f, 1e6f}})
    {
        Fvector at;
        matrix.transform_tiny(at, place);
        CHECK(at.x < 0 && at.y < 0);
    }
    // The shader knows it by the first row.
    CHECK(matrix.i.x == 0 && matrix.j.x == 0 && matrix.k.x == 0);
}

TEST(smoke_shade, greatest_come_onto_the_map_first)
{
    std::vector<smoke::Caster> all{caster(0, 0.1f, 0, 10), caster(1, 0.9f, 20, 10), caster(2, 0.5f, 500, 10), caster(3, 0.3f, 40, 10), caster(4, 0.05f, 30, 1)};
    smoke::choose(all, 4, 60);
    CHECK(all.size() == 4);
    const u32 order[]{1, 2, 3, 0};
    const bool on_map[]{true, false, true, true}; // what stands apart leaves the room to the others
    for (u32 i = 0; i < 4; ++i)
        CHECK(all[i].volume == order[i] && all[i].on_map == on_map[i], "%u: %u", i, all[i].volume);

    // One that is wider than the map casts nothing on it.
    std::vector<smoke::Caster> wide{caster(0, 5, 0, 100)};
    smoke::choose(wide, 4, 60);
    CHECK(!wide[0].on_map);
    smoke::choose(wide, 0, 60);
    CHECK(wide.empty());

    CHECK_NEAR(smoke::share_of(0.04f, 0.04f), 0, 1e-6f);
    CHECK_NEAR(smoke::share_of(0.06f, 0.04f), 0.5f, 1e-5f);
    CHECK_NEAR(smoke::share_of(3, 0.04f), 1, 1e-6f);
}

TEST(smoke_shade, shadow_from_outside_is_in_sight)
{
    // In sight is what lies under x = 10, its front looks out.
    Fplane side;
    side.n.set(1, 0, 0);
    side.d = -10;
    const Fvector toward{-1, 0, 0}, away{1, 0, 0}, down{0, -1, 0};
    CHECK(smoke::in_sight({5, 0, 0}, 1, down, 100, &side, 1));
    CHECK(smoke::in_sight({10.5f, 0, 0}, 1, down, 100, &side, 1));
    CHECK(!smoke::in_sight({30, 0, 0}, 1, down, 100, &side, 1));
    CHECK(smoke::in_sight({30, 0, 0}, 1, toward, 100, &side, 1));
    CHECK(!smoke::in_sight({30, 0, 0}, 1, away, 100, &side, 1));
    CHECK(!smoke::in_sight({130, 0, 0}, 1, toward, 100, &side, 1));
}

TEST(smoke_shade, layers_join)
{
    // Two even layers of one density that touch are one.
    const smoke::Layer near_sun{2, 0, 2}, behind{4, 2, 6};
    for (const smoke::Layer& it : {smoke::joined(near_sun, behind), smoke::joined(behind, near_sun)})
    {
        CHECK_NEAR(it.depth, 6, 1e-5f);
        CHECK_NEAR(it.begin, 0, 1e-4f);
        CHECK_NEAR(it.end, 6, 1e-4f);
    }
    // Two that stand apart keep their depth and stay between the ends of both.
    const smoke::Layer apart = smoke::joined({0.1f, -20, -19}, {3, 40, 44});
    CHECK_NEAR(apart.depth, 3.1f, 1e-5f);
    CHECK(apart.begin >= -20 && apart.end <= 44 && apart.begin < apart.end, "%f %f", apart.begin, apart.end);

    CHECK_NEAR(behind.before(1), 0, 1e-6f);
    CHECK_NEAR(behind.before(4), 2, 1e-5f);
    CHECK_NEAR(behind.before(60), 4, 1e-6f);
    CHECK_NEAR(smoke::Layer{}.before(5), 0, 1e-6f);
}

TEST(smoke_shade, light_goes_deeper_than_the_straight_way)
{
    CHECK_NEAR(smoke::through(0), 1, 1e-6f);
    float before = 1;
    for (float depth = 0.05f; depth < 16; depth += 0.05f)
    {
        const float now = smoke::through(depth);
        CHECK(now < before && now >= std::exp(-depth), "%f", depth);
        before = now;
    }
}

TEST(smoke_shade, air_of_the_view_in_groups)
{
    constexpr float nearest = 0.1f, reach = 199.9f;
    const auto depth_of = [&](const float slice) { return nearest + (slice / smoke::Air::slices) * (slice / smoke::Air::slices) * reach; };
    const smoke::Air::Part part = smoke::Air::part(Irect{}.set(5, 9, 6, 17), depth_of(10.5f), depth_of(12.5f), nearest, reach);
    const std::array<u32, 3> first{4, 8, 8}, groups{1, 3, 2};
    CHECK(part.first == first && part.groups == groups, "%u %u %u, %u %u %u", part.first[0], part.first[1], part.first[2], part.groups[0], part.groups[1], part.groups[2]);
    // From the eye to beyond the end: all slices and no more.
    const smoke::Air::Part all = smoke::Air::part(Irect{}.set(0, 0, 160, 90), -3, 900, nearest, reach);
    CHECK(all.first[2] == 0 && all.groups[2] == smoke::Air::slices / smoke::Air::group && all.groups[0] == 40 && all.groups[1] == 23);
    // Behind the eye, beyond the end and out of the picture there is nothing.
    CHECK(!smoke::Air::part(Irect{}.set(0, 0, 160, 90), -9, -2, nearest, reach).groups[0]);
    CHECK(!smoke::Air::part(Irect{}.set(0, 0, 160, 90), 250, 300, nearest, reach).groups[0]);
    CHECK(!smoke::Air::part(Irect{}.set(160, 0, 160, 90), 3, 5, nearest, reach).groups[0]);
}

TEST(smoke_shade, shaders_have_the_same_numbers)
{
    constexpr u32 group = smoke::Air::group;
    CHECK(shader("da_effect_volume_air.cs").contains(std::format("[numthreads({0}, {0}, {0})]", group)));
    const std::string shadow = shader("da_smoke_shadow.h");
    CHECK(shadow.contains("max(exp(-depth), 0.6f * exp(-0.3f * depth))"));
    CHECK(shadow.contains("max(ends.y - ends.x, 0.1f)"));
}
