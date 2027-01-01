// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The ground of a level for its snow (xrGame/level/SnowGround.h) and the entrances the snow is trodden down before
// (SnowOpenings.h), over small drawn places.
#include "xrGame/StdAfx.h"

#include "xrEngine/da_snow_field.h"
#include "xrGame/level/SnowGround.h"
#include "xrGame/level/SnowOpenings.h"

#include "check.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr int side = 48;
constexpr snow::Grid grid{side, side, 0.f, 0.f, 1.f};

bool within(float v, float from, float to) { return v >= from && v < to; }

// A place as the sky sees it, out of its height at every point and of the lowest floor there.
struct Drawn
{
    xr_vector<float> top, high, floor, walk;
    xr_vector<Fvector2> slope, high_at, terrain;
    xr_vector<u8> links;

    template <typename Height, typename Floor>
    Drawn(const Height& height, const Floor& under)
        : top(grid.size()), high(grid.size(), snow::no_surface), floor(grid.size()), walk(grid.size(), -flt_max),
          slope(grid.size()), high_at(grid.size()), terrain(grid.size(), Fvector2{1.f, 0.f}), links(grid.size(), 0)
    {
        for (int z = 0; z < side; ++z)
            for (int x = 0; x < side; ++x)
            {
                const size_t i = grid.at(x, z);
                const float cx = grid.cx(x), cz = grid.cz(z);
                top[i] = height(cx, cz);
                floor[i] = under(cx, cz);
                slope[i] = {(height(cx + 0.01f, cz) - height(cx - 0.01f, cz)) / 0.02f,
                    (height(cx, cz + 0.01f) - height(cx, cz - 0.01f)) / 0.02f};
                for (int k = 0; k < 9; ++k)
                {
                    const Fvector2 at{cx + float(k % 3 - 1) / 3.f, cz + float(k / 3 - 1) / 3.f};
                    if (const float y = height(at.x, at.y); y > high[i])
                    {
                        high[i] = y;
                        high_at[i] = at;
                    }
                }
            }
    }
    template <typename Height>
    explicit Drawn(const Height& height) : Drawn(height, height)
    {
    }

    snow::Ground ground() const
    {
        return snow::find_ground(grid,
            {.top = top,
                .slope = slope,
                .high = high,
                .high_at = high_at,
                .floor = floor,
                .terrain = terrain,
                .walk = walk,
                .links = links},
            *snow::g_ground_numbers);
    }
    // Whether all that the sky sees is the ground.
    void check_open(const snow::Ground& found) const
    {
        CHECK(found.texels == grid.size() && found.elevated == 0);
        CHECK(found.height == top);
        CHECK(std::ranges::count(found.stands, u8(1)) == 0);
    }
};
} // namespace

TEST(snow_ground, plain_is_ground)
{
    const Drawn plain([](float, float) { return 3.f; });
    const snow::Ground found = plain.ground();
    plain.check_open(found);
    CHECK(found.parts == 1);
}

TEST(snow_ground, slope_is_ground)
{
    const float rise = std::tan(deg2rad(40.f));
    const Drawn slope([rise](float x, float) { return rise * x; });
    const snow::Ground found = slope.ground();
    slope.check_open(found);
    CHECK(found.parts == 1);
}

TEST(snow_ground, street_with_kerbs_and_a_plaza_is_ground)
{
    // (the edges fall between the centres of the texels and their corners)
    const Drawn street([](float x, float z) {
        if (within(x, 10.3f, 30.3f) && within(z, 28.3f, 44.3f))
            return 0.75f;
        return z >= 20.3f ? 0.15f : 0.f;
    });
    const snow::Ground found = street.ground();
    street.check_open(found);
    CHECK(found.parts == 2);
}

TEST(snow_ground, house_stands_on_the_plain)
{
    const auto house = [](float x, float z) { return within(x, 20.f, 30.f) && within(z, 20.f, 32.f); };
    // With a floor inside, and as a box with nothing in it.
    for (const float floor : {0.f, 3.f})
    {
        const Drawn place([&](float x, float z) { return house(x, z) ? 3.f : 0.f; },
            [&](float x, float z) { return house(x, z) ? floor : 0.f; });
        const snow::Ground found = place.ground();
        CHECK(found.elevated == 120);
        for (int z = 0; z < side; ++z)
            for (int x = 0; x < side; ++x)
            {
                const size_t i = grid.at(x, z);
                CHECK(bool(found.stands[i]) == house(grid.cx(x), grid.cz(z)), "at %d %d", x, z);
                CHECK_NEAR(found.height[i], 0.f, 1e-4f, "at %d %d", x, z);
            }
    }
}

TEST(snow_ground, stump_and_car_are_objects)
{
    const Drawn place(
        [](float x, float z) {
            if (within(x, 10.25f, 10.75f) && within(z, 10.25f, 10.75f))
                return 0.6f; // a stump in the middle of a texel
            if (within(x, 14.f, 14.34f) && within(z, 10.f, 10.34f))
                return 0.6f; // and one in the corner of another
            if (within(x, 30.f, 32.f) && within(z, 20.f, 26.f))
                return z < 24.f ? 1.4f : 0.9f;
            return 0.f;
        },
        [](float, float) { return 0.f; });
    const snow::Ground found = place.ground();
    CHECK(found.stands[grid.at(10, 10)] == 1);
    CHECK(found.stands[grid.at(14, 10)] == 1);
    CHECK(found.stands[grid.at(30, 21)] == 1);
    CHECK(found.stands[grid.at(31, 25)] == 1);
    CHECK(std::ranges::count(found.stands, u8(1)) == 2 + 12);
    for (const float y : found.height)
        CHECK_NEAR(y, 0.f, 1e-4f);
}

TEST(snow_ground, house_dug_into_a_hill_is_a_house)
{
    const float rise = std::tan(deg2rad(25.f)), roof = rise * 28.f;
    const auto house = [](float x, float z) { return within(x, 16.f, 28.f) && within(z, 20.f, 28.f); };
    // The slope runs on to the roof at its upper edge.
    const Drawn place([&](float x, float z) { return house(x, z) ? roof : rise * z; },
        [&](float x, float z) { return house(x, z) ? rise * 20.f : rise * z; });
    const snow::Ground found = place.ground();
    for (int z = 0; z < side; ++z)
        for (int x = 0; x < side; ++x)
        {
            const size_t i = grid.at(x, z);
            if (!house(grid.cx(x), grid.cz(z)))
            {
                CHECK(!found.stands[i] && found.height[i] == place.top[i], "at %d %d", x, z);
                continue;
            }
            if (z >= 26)
                continue; // where the roof comes down to the slope
            CHECK(found.stands[i] == 1, "at %d %d", x, z);
            CHECK_NEAR(found.height[i], rise * grid.cz(z), 0.5f, "at %d %d", x, z);
        }
}

TEST(snow_ground, what_is_seen_goes_before_what_is_described)
{
    const auto house = [](float x, float z) { return within(x, 20.f, 30.f) && within(z, 20.f, 30.f); };
    Drawn place([&](float x, float z) { return house(x, z) ? 3.f : 0.f; }, [](float, float) { return 0.f; });
    std::ranges::fill(place.terrain, Fvector2{-0.5f, -0.5f});
    const snow::Ground found = place.ground();
    CHECK(found.elevated == 100);
    for (const float y : found.height)
        CHECK_NEAR(y, 0.f, 1e-3f);
}

TEST(snow_ground, terrace_is_ground_where_the_ai_climbs_to_it)
{
    // Three steps of half a metre up to a terrace of 1.5 m, higher than one is told by itself.
    const auto stairs = [](float x, float z) { return within(x, 20.f, 22.f) && within(z, 17.f, 20.f); };
    Drawn place([&](float x, float z) {
        if (within(x, 14.f, 30.f) && within(z, 20.f, 32.f))
            return 1.5f;
        return stairs(x, z) ? 0.5f * std::floor(z - 16.f) : 0.f;
    });
    const size_t middle = grid.at(22, 26);
    CHECK(place.ground().stands[middle] == 1);

    place.walk = place.top;
    for (int x = 20; x < 22; ++x)
        for (int z = 16; z < 20; ++z)
            place.links[grid.at(x, z)] = snow::links_high_z;
    const snow::Ground found = place.ground();
    CHECK(found.stands[middle] == 0);
    CHECK(found.height[middle] == 1.5f);
}

namespace
{
// A building of 14 x 11 m on a plain: its walls stand 0.3 m inside the edge of its roof.
struct Building
{
    xr_vector<float> base = xr_vector<float>(grid.size(), 0.f);
    xr_vector<u8> roofed = xr_vector<u8>(grid.size(), 0), links = xr_vector<u8>(grid.size(), 0);

    Building()
    {
        for (int z = 20; z < 31; ++z)
            for (int x = 20; x < 34; ++x)
                roofed[grid.at(x, z)] = 1;
    }

    // `open` says where the front wall has a hole: (x, metres over the ground).
    template <typename Open>
    snow::Openings openings(const Open& open, bool other_walls = true) const
    {
        const snow::OpeningNumbers& numbers = *snow::g_opening_numbers;
        xr_vector<snow::Front> fronts = snow::find_fronts(grid, base, roofed);
        for (snow::Front& front : fronts)
            for (u32 place = 0; place < snow::Front::places; ++place)
                for (u32 height = 0; height < snow::Front::heights; ++height)
                {
                    const Fvector from = front.from(grid, place, numbers.heights[height]), way = front.direction();
                    float& free = front.free[place][height];
                    free = numbers.reach;
                    const auto meet = [&free](bool wall, float at) {
                        if (wall && at > 0.f)
                            free = std::min(free, at);
                    };
                    if (way.z != 0.f)
                    {
                        meet(!open(from.x, from.y), (20.3f - from.z) / way.z);
                        meet(other_walls, (30.7f - from.z) / way.z);
                    }
                    else
                    {
                        meet(other_walls, (20.3f - from.x) / way.x);
                        meet(other_walls, (33.7f - from.x) / way.x);
                    }
                }
        return snow::find_openings(grid, fronts, roofed, links, numbers);
    }
};
} // namespace

TEST(snow_ground, door_and_low_window_are_openings)
{
    const Building building;
    const snow::Openings found = building.openings(
        [](float x, float y) { return within(x, 25.f, 26.f) || (within(x, 30.f, 31.f) && y > 0.5f); });
    CHECK(found.count == 2);
    CHECK(found.samples.size() == 6);
    for (const snow::Opening& opening : found.samples)
    {
        CHECK_NEAR(opening.at.y, 20.3f, 0.01f);
        // Trodden down at the door, a hand under the sill at the window.
        CHECK_NEAR(opening.depth, opening.at.x < 28.f ? 0.08f : 0.35f, 0.001f);
    }
}

TEST(snow_ground, wall_and_colonnade_have_no_openings)
{
    const Building building;
    CHECK(building.openings([](float, float) { return false; }).count == 0);
    CHECK(building.openings([](float x, float) { return std::fmod(x - 20.f, 3.f) > 0.4f; }, false).count == 0);
    // A side the building has not.
    CHECK(building.openings([](float x, float) { return within(x, 22.f, 32.f); }).count == 0);
}

TEST(snow_ground, snow_rises_from_a_door)
{
    const Building building;
    const snow::OpeningNumbers& numbers = *snow::g_opening_numbers;
    const snow::Openings found = building.openings([](float x, float) { return within(x, 25.f, 26.f); });
    const xr_vector<u8> clear = snow::clear_before(grid, found.samples, numbers);
    CHECK(clear[grid.at(25, 19)] == 8);
    CHECK_NEAR(clear[grid.at(25, 15)], 100.f * (numbers.trodden + numbers.rise * (4.8f - numbers.pad)), 1.f);
    for (int z = 19; z > 0; --z)
        CHECK(clear[grid.at(25, z - 1)] >= clear[grid.at(25, z)], "at %d", z);
    CHECK(clear[grid.at(5, 5)] == da_snow_no_limit);
}

TEST(snow_ground, clearance_is_read_between_the_texels)
{
    SSnowField field;
    field.dim_x = 2;
    field.dim_z = 1;
    field.clear = {8, 43};
    CHECK_NEAR(da_snow_clear_at(field, 0.5f, 0.5f), 0.08f, 1e-5f);
    CHECK_NEAR(da_snow_clear_at(field, 1.f, 0.5f), 0.255f, 1e-5f);
    CHECK_NEAR(da_snow_clear_at(field, 9.f, 0.5f), 0.43f, 1e-5f);
}
