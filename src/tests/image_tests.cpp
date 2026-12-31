// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The grid of lights over the picture (Deferred/da_light_grid_math.h): no cell misses a lamp that lights a point of it.
// The mips of a texture the preset leaves out (Image/gvk_image.h).

#include "xrCore/xrCore.h"

#include "Layers/Vulkan/Deferred/da_light_grid_math.h"
#include "Layers/Vulkan/Image/gvk_image.h"

#include "check.h"

namespace
{
namespace light_grid = xray::render::light_grid;

Fvector random_direction(tests::Random& random)
{
    Fvector d;
    do
        d.set(random(-1.f, 1.f), random(-1.f, 1.f), random(-1.f, 1.f));
    while (d.magnitude() < 0.1f || d.magnitude() > 1.f);
    return d.normalize();
}

light_grid::Light random_lamp(tests::Random& random, const Fvector& around, bool spot)
{
    light_grid::Light L{};
    const float reach = random(0.5f, 40.f);
    L.pos.set(around.x + random(-60.f, 60.f), around.y + random(-30.f, 30.f), around.z + random(-60.f, 60.f), 1.f / (reach * reach));
    const Fvector d = random_direction(random);
    L.dir.set(d.x, d.y, d.z, spot ? std::cos(random(0.05f, 1.4f)) : -2.f);
    L.info[0] = spot ? light_grid::kSpot : 0;
    return L;
}

// What a lamp lights: inside its sphere and, of a spot, its cone.
bool lights(const light_grid::Light& L, const Fvector& p)
{
    const float x = p.x - L.pos.x, y = p.y - L.pos.y, z = p.z - L.pos.z;
    const float d2 = x * x + y * y + z * z;
    if (d2 * L.pos.w >= 1.f)
        return false;
    return !(L.info[0] & light_grid::kSpot) || x * L.dir.x + y * L.dir.y + z * L.dir.z > L.dir.w * std::sqrt(d2);
}

Fvector corner_of(const Fvector4& level, u32 cell)
{
    const float size = 1.f / level.w;
    const u32 x = cell % light_grid::kCellsX, y = cell / light_grid::kCellsX % light_grid::kCellsY,
              z = cell / (light_grid::kCellsX * light_grid::kCellsY);
    return {level.x + float(x) * size, level.y + float(y) * size, level.z + float(z) * size};
}
} // namespace

TEST(image, a_light_grid_cell_misses_no_lamp_that_lights_a_point_of_it)
{
    tests::Random random;
    u32 lit = 0;
    for (u32 i = 0; i < 200000; ++i)
    {
        const Fvector camera = {random(-900.f, 900.f), random(-50.f, 80.f), random(-900.f, 900.f)};
        const Fvector4 levels[light_grid::kLevels] = {light_grid::level_frame(camera, 0), light_grid::level_frame(camera, 1)};
        const light_grid::Light L = random_lamp(random, camera, i % 4 != 0);
        // a point the lamp may light
        const float reach = 1.f / std::sqrt(L.pos.w), along = random(0.f, reach);
        const Fvector d = random_direction(random);
        const Fvector p = {L.pos.x + d.x * along, L.pos.y + d.y * along, L.pos.z + d.z * along};
        const u32 cell = light_grid::cell_of(p, levels[0], levels[1]);
        if (cell == light_grid::kNoCell || !lights(L, p))
            continue;
        ++lit;
        const u32 level = cell / light_grid::kCells;
        CHECK(light_grid::reaches(L, corner_of(levels[level], cell % light_grid::kCells), light_grid::kCellSize[level]));
    }
    CHECK(lit > 20000);
}

TEST(image, a_light_grid_cell_holds_its_points_and_the_camera_is_in_the_middle)
{
    tests::Random random;
    for (u32 i = 0; i < 20000; ++i)
    {
        const Fvector camera = {random(-900.f, 900.f), random(-50.f, 80.f), random(-900.f, 900.f)};
        const Fvector4 inner = light_grid::level_frame(camera, 0), outer = light_grid::level_frame(camera, 1);
        const Fvector p = {camera.x + random(-160.f, 160.f), camera.y + random(-80.f, 80.f), camera.z + random(-160.f, 160.f)};
        const u32 cell = light_grid::cell_of(p, inner, outer);
        const float away = std::max(std::max(_abs(p.x - camera.x), _abs(p.z - camera.z)) * .5f, _abs(p.y - camera.y));
        // half the levels' height, less the cell the lattice may take from a side
        CHECK((cell < light_grid::kCells) || away > 14.f);
        CHECK(cell != light_grid::kNoCell || away > 56.f);
        if (cell == light_grid::kNoCell)
            continue;
        const u32 level = cell / light_grid::kCells;
        const Fvector corner = corner_of(level ? outer : inner, cell % light_grid::kCells);
        const float size = light_grid::kCellSize[level], slack = 1e-3f;
        CHECK(p.x >= corner.x - slack && p.y >= corner.y - slack && p.z >= corner.z - slack);
        CHECK(p.x <= corner.x + size + slack && p.y <= corner.y + size + slack && p.z <= corner.z + size + slack);
    }
}

// The cone's sphere test takes cells it need not: how many keeps the walks short.
TEST(image, a_light_grid_takes_few_lamps_that_light_nothing_of_a_cell)
{
    tests::Random random;
    u32 taken = 0, needed = 0;
    for (u32 i = 0; i < 60; ++i)
    {
        const Fvector camera = {random(-900.f, 900.f), random(-50.f, 80.f), random(-900.f, 900.f)};
        const Fvector4 level = light_grid::level_frame(camera, 0);
        light_grid::Light L = random_lamp(random, camera, true);
        L.pos.x = camera.x + random(-10.f, 10.f), L.pos.y = camera.y + random(-5.f, 5.f), L.pos.z = camera.z + random(-10.f, 10.f);
        for (u32 cell = 0; cell < light_grid::kCells; ++cell)
        {
            const Fvector corner = corner_of(level, cell);
            if (!light_grid::reaches(L, corner, light_grid::kCellSize[0]))
                continue;
            ++taken;
            bool any = false;
            for (u32 s = 0; s < 64 && !any; ++s)
                any = lights(L, {corner.x + random(0.f, 2.f), corner.y + random(0.f, 2.f), corner.z + random(0.f, 2.f)});
            needed += any;
        }
    }
    CHECK(needed > 1000);
    CHECK(taken < needed * 2);
}

TEST(image, a_texture_loses_no_mip_under_the_side_it_keeps)
{
    gvk::image::DdsReadOptions options;
    options.skip_mips = 2;
    CHECK(gvk::image::skipped_mips(options, 12, 2048) == 2);
    CHECK(gvk::image::skipped_mips(options, 2, 2048) == 1);
    CHECK(gvk::image::skipped_mips(options, 1, 2048) == 0);

    options.kept_side = 512;
    CHECK(gvk::image::skipped_mips(options, 12, 2048) == 2);
    CHECK(gvk::image::skipped_mips(options, 11, 1024) == 1);
    CHECK(gvk::image::skipped_mips(options, 10, 512) == 0);
    CHECK(gvk::image::skipped_mips(options, 7, 64) == 0);
}
