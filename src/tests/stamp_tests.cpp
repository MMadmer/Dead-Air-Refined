// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The plants' shadow pictures (docs/dead-air/TREES.md "Shadows as cards"): a template's mesh stays inside its tile of the
// atlas from every side and at every height of the sun; a point read back from its picture by the rule of
// r3\da_tree_stamp.vs stands on the ray of light through the point it was, at its depth.
#include "xrCore/stdafx.h"

#include "Layers/Vulkan/Render/da_tree_stamps.h"

#include "check.h"

#include <array>
#include <random>
#include <vector>

namespace
{
using namespace xray::render;

using Point = std::array<float, 3>;
constexpr float kAtlasW = float(DA_STAMP_ROW * DA_STAMP_W), kAtlasH = float(8 * DA_STAMP_H);

struct Plant
{
    std::vector<Point> points;
    float low{1e9f}, high{-1e9f}, breadth{};

    explicit Plant(unsigned seed)
    {
        std::mt19937 random(seed);
        std::normal_distribution<float> wide(0.3f, 1.2f), tall(8.f, 3.f);
        for (int k = 0; k < 400; ++k)
            points.push_back({wide(random), tall(random), wide(random)});
        for (const Point& p : points)
        {
            low = std::min(low, p[1]);
            high = std::max(high, p[1]);
            for (int way = 0; way < 8; ++way)
            {
                const float turn = 0.78539816f * way;
                breadth = std::max(breadth, std::abs(p[0] * std::cos(turn) - p[2] * std::sin(turn)));
            }
        }
    }
};

// Where a point falls: the texels of its tile, its depth there.
Point tile_place(const float (&rows)[12], const Point& p, unsigned tile)
{
    const auto row = [&](int k) { return rows[k] * p[0] + rows[k + 1] * p[1] + rows[k + 2] * p[2] + rows[k + 3]; };
    return {(row(0) * 0.5f + 0.5f) * kAtlasW - float(tile % DA_STAMP_ROW * DA_STAMP_W),
        (0.5f - row(4) * 0.5f) * kAtlasH - float(tile / DA_STAMP_ROW * DA_STAMP_H), row(8)};
}
} // namespace

TEST(stamp, a_plant_stays_inside_its_tiles)
{
    for (unsigned seed = 1; seed < 9; ++seed)
    {
        const Plant plant(seed);
        for (const float height : {0.05f, 0.5f, 1.2f})
        {
            const float rise = std::tan(height);
            const StampBox box = stamp_box(plant.breadth, plant.low, plant.high, 0.f, rise);
            for (unsigned view = 0; view < DA_STAMP_VIEWS; ++view)
            {
                const unsigned tile = (seed - 1) * DA_STAMP_VIEWS + view;
                float rows[12];
                stamp_rows(box, rise, view, tile, kAtlasW, kAtlasH, rows);
                int spilled = 0;
                for (const Point& p : plant.points)
                {
                    const Point at = tile_place(rows, p, tile);
                    spilled += !(at[0] > 0.f && at[0] < DA_STAMP_W && at[1] > 0.f && at[1] < DA_STAMP_H && at[2] > 0.f && at[2] < 1.f);
                }
                CHECK(spilled == 0, "%d points outside view %u, the sun at %.2f", spilled, view, height);
            }
        }
    }
}

TEST(stamp, a_card_stands_where_the_light_carries_the_plant)
{
    const Plant plant(21);
    for (const float height : {0.1f, 0.7f, 1.15f})
        for (unsigned view = 0; view < DA_STAMP_VIEWS; ++view)
        {
            const float rise = std::tan(height), turn = 6.2831853f * view / DA_STAMP_VIEWS, ax = std::cos(turn), az = std::sin(turn);
            const StampBox box = stamp_box(plant.breadth, plant.low, plant.high, 0.f, rise);
            float rows[12];
            stamp_rows(box, rise, view, view, kAtlasW, kAtlasH, rows);
            float worst = 0.f;
            for (const Point& p : plant.points)
            {
                const Point at = tile_place(rows, p, view);
                // The card's place of that texel, and from it towards the sun as far as its depth says.
                const float side = (at[0] / DA_STAMP_W * 2.f - 1.f) * box.reach, tall = std::lerp(box.high, box.low, at[1] / DA_STAMP_H);
                const float off = (1.f - at[2] * 2.f) * box.reach;
                const Point back{-az * side + ax * off, tall + rise * off, ax * side + az * off};
                for (int k = 0; k < 3; ++k)
                    worst = std::max(worst, std::abs(back[k] - p[k]));
            }
            CHECK(worst < 0.002f, "%.4f m off in view %u, the sun at %.2f", worst, view, height);
        }
}
