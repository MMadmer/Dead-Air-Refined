// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The water on the ground (env/GroundWater.h): the clocks it comes and goes by, the showers that wet a part of a level,
// what is told of it at a place, and the chunk of a save.
#include "xrGame/StdAfx.h"

#include "xrEngine/env/GroundWater.h"
#include "xrEngine/env/Openness.h"
#include "xrGame/level/ground_water_game.h"

#include "check.h"

#include <algorithm>
#include <limits>

namespace
{
constexpr env::GroundSettings settings{};

env::GroundPlan plan_of(float cell, int width, int depth, const Fvector2& corner = {})
{
    env::GroundPlan plan;
    plan.corner = corner;
    plan.cell = cell;
    plan.width = width;
    plan.depth = depth;
    return plan;
}

// A mild day with a light wind and no sun: the measure of the drying.
env::GroundStep mild(float seconds, float rain = 0.f)
{
    env::GroundStep step;
    step.seconds = seconds;
    step.temperature = 15.f;
    step.wind_ms = 3.f;
    step.rain.Ask(rain);
    return step;
}

env::GroundGrid laid(const env::GroundPlan& plan = plan_of(8.f, 4, 4))
{
    env::GroundGrid grid;
    grid.Lay(plan);
    return grid;
}

// The grid as everybody else is told of it.
env::GroundWetFrame told(const env::GroundGrid& grid)
{
    const xr_shared_ptr<env::GroundCells> cells = xr_make_shared<env::GroundCells>();
    grid.Pack(*cells);
    env::GroundWetFrame wet;
    wet.plan = grid.Plan();
    wet.cells = cells;
    wet.most = wet.MostWithin({0.f, 0.f, 0.f}, 1.e6f);
    return wet;
}

env::GroundWet first_of(const env::GroundGrid& grid)
{
    const env::GroundWetFrame wet = told(grid);
    return wet.At({wet.plan.corner.x, 0.f, wet.plan.corner.y});
}

constexpr float one = 1.f / 255.f;
} // namespace

TEST(ground_water, wets_and_dries_by_its_clocks)
{
    env::GroundGrid grid = laid();
    grid.Pass(mild(4.f, 1.f), nullptr, settings);
    CHECK_NEAR(first_of(grid).film, 0.8f, one);
    CHECK_NEAR(first_of(grid).rain, 1.f, one);
    grid.Pass(mild(1.f, 1.f), nullptr, settings);
    CHECK_NEAR(first_of(grid).film, 1.f, one);
    grid.Pass(mild(40.f, 1.f), nullptr, settings);
    CHECK_NEAR(first_of(grid).soak, 0.5f, one);
    CHECK_NEAR(first_of(grid).pool, 0.25f, one);
    grid.Pass(mild(135.f, 1.f), nullptr, settings);
    CHECK_NEAR(first_of(grid).soak, 1.f, one);
    CHECK_NEAR(first_of(grid).pool, 1.f, one);

    grid.Pass(mild(30.f), nullptr, settings);
    CHECK_NEAR(first_of(grid).film, 0.5f, one);
    CHECK(first_of(grid).rain == 0.f);
    grid.Pass(mild(150.f), nullptr, settings);
    CHECK_NEAR(first_of(grid).film, 0.f, one);
    CHECK_NEAR(first_of(grid).soak, 0.5f, one);
    CHECK_NEAR(first_of(grid).pool, 0.7f, one);
    grid.Pass(mild(421.f), nullptr, settings);
    env::GroundCells cells;
    CHECK(!grid.Pack(cells));
    CHECK(std::all_of(cells.begin(), cells.end(), [](u32 word) { return !word; }));
}

// What stands in the rain is as wet after hours that were slept through as after the same hours lived.
TEST(ground_water, a_look_is_held_while_the_ground_dries)
{
    CHECK_NEAR(env::look_after(0.f, 0.6f, true, 10.f, 60.f, settings), 0.6f, 1e-6f);
    CHECK_NEAR(env::look_after(0.6f, 0.f, false, 10.f, 3600.f, settings), 0.6f, 1e-6f);
    float at_once = env::look_after(1.f, 0.1f, true, 10.f, 30.f, settings), by_steps = 1.f;
    for (int i = 0; i < 300; ++i)
        by_steps = env::look_after(by_steps, 0.1f, true, 10.f, 0.1f, settings);
    CHECK_NEAR(at_once, by_steps, 1e-3f);
    CHECK(at_once < 1.f && at_once >= 0.1f);
    CHECK(env::look_after(0.6f, 0.f, false, -5.f, 100000.f, settings) == 0.f);
}

TEST(ground_water, one_step_does_what_a_hundred_do)
{
    env::GroundGrid whole = laid(), parts = laid();
    for (const auto [seconds, rain] : {std::pair{70.f, 0.6f}, std::pair{45.f, 0.f}})
    {
        whole.Pass(mild(seconds, rain), nullptr, settings);
        for (int i = 0; i < 100; ++i)
            parts.Pass(mild(seconds / 100.f, rain), nullptr, settings);
        const env::GroundWet a = first_of(whole), b = first_of(parts);
        CHECK_NEAR(a.film, b.film, 2.f * one);
        CHECK_NEAR(a.soak, b.soak, 2.f * one);
        CHECK_NEAR(a.pool, b.pool, 2.f * one);
    }
}

TEST(ground_water, dries_by_the_air_the_wind_and_the_sun)
{
    const auto soak_after = [](auto change)
    {
        env::GroundGrid grid = laid();
        grid.Pass(mild(90.f, 1.f), nullptr, settings);
        env::GroundStep step = mild(100.f);
        change(step);
        grid.Pass(step, nullptr, settings);
        return first_of(grid).soak;
    };
    const float usual = soak_after([](env::GroundStep&) {});
    CHECK(soak_after([](env::GroundStep& step) { step.temperature = 30.f; }) < usual - 0.05f);
    CHECK(soak_after([](env::GroundStep& step) { step.wind_ms = 8.f; }) < usual - 0.05f);
    const auto sunny = [](env::GroundStep& step) { step.to_sun = {0.6f, 0.8f, 0.f}; step.clear = 1.f; };
    CHECK(soak_after(sunny) < usual - 0.05f);
    // At night the clear sky brings nothing, and the frost holds what there is.
    CHECK_NEAR(soak_after([](env::GroundStep& step) { step.clear = 1.f; }), usual, one);
    CHECK_NEAR(soak_after([](env::GroundStep& step) { step.temperature = -3.f; }), 1.f, one);
}

TEST(ground_water, a_shower_wets_its_own_ground)
{
    env::GroundGrid grid = laid(plan_of(64.f, 100, 100, {-3200.f, -3200.f}));
    env::GroundStep step = mild(200.f, 0.15f);
    step.rain.clouds = 1.f;
    CHECK(step.rain.HasGaps());
    env::RainMap map;
    map.Fill(env::RainMap::CornerAbout({}, {}));
    grid.Pass(step, &map, settings);

    const env::GroundWetFrame wet = told(grid);
    u32 dry = 0;
    for (int row = 0; row < 100; ++row)
        for (int column = 0; column < 100; ++column)
        {
            const Fvector place{-3200.f + (float(column) + 0.5f) * 64.f, 0.f, -3200.f + (float(row) + 0.5f) * 64.f};
            const bool falls = step.rain.At(place.x, place.z, map) > 0.02f;
            CHECK((wet.At(place).film > 0.5f) == falls);
            dry += !falls;
        }
    CHECK(dry > 500 && dry < 9500, "%u of 10000 dry", dry);
}

TEST(ground_water, is_told_between_its_cells)
{
    auto cells = xr_make_shared<env::GroundCells>();
    // The film grows by ten to a column, the pool stands in one cell.
    for (u32 row = 0; row < 6; ++row)
        for (u32 column = 0; column < 8; ++column)
            cells->push_back(column * 10u | (row == 3 && column == 5 ? 200u << 16 : 0u));
    env::GroundWetFrame wet;
    wet.plan = plan_of(10.f, 8, 6, {100.f, -50.f});
    wet.cells = cells;
    CHECK_NEAR(wet.At({105.f, 3.f, -45.f}).film, 0.f, 1e-5f);
    CHECK_NEAR(wet.At({135.f, 3.f, -20.f}).film, 30.f * one, 1e-5f);
    CHECK_NEAR(wet.At({139.f, 3.f, -20.f}).film, 34.f * one, 1e-5f);
    // The edge goes on for ever, and what is no place is one.
    CHECK_NEAR(wet.At({1.e9f, 0.f, 1.e9f}).film, 70.f * one, 1e-5f);
    CHECK(wet.At({std::numeric_limits<float>::quiet_NaN(), 0.f, 0.f}).film <= 1.f);

    CHECK_NEAR(wet.At({155.f, 0.f, -15.f}).pool, 200.f * one, 1e-5f);
    CHECK_NEAR(wet.MostWithin({140.f, 0.f, -15.f}, 20.f).pool, 200.f * one, 1e-5f);
    CHECK(wet.MostWithin({115.f, 0.f, -15.f}, 20.f).pool == 0.f);

    env::GroundWetFrame alike;
    alike.alike = {0.1f, 0.2f, 0.3f, 0.4f};
    CHECK(alike.At({7.f, 0.f, 9.f}) == alike.alike);
    CHECK(alike.MostWithin({7.f, 0.f, 9.f}, 5.f) == alike.alike);
}

TEST(ground_water, plan_follows_the_level)
{
    CHECK(env::GroundPlan::Over(nullptr).Count() == 1);
    env::OpennessMap map;
    map.texel = 1.f;
    for (const auto [width, depth] : {std::pair{60, 40}, std::pair{1000, 700}, std::pair{2100, 900}, std::pair{6000, 300}})
    {
        map.width = width;
        map.depth = depth;
        const env::GroundPlan plan = env::GroundPlan::Over(&map);
        CHECK(plan.width >= 1 && plan.width <= 256 && plan.depth >= 1 && plan.depth <= 256);
        CHECK(plan.cell >= 8.f && (plan.cell <= 16.f || width > 4096));
        CHECK(float(plan.width) * plan.cell >= float(width) - 0.01f && float(plan.depth) * plan.cell >= float(depth) - 0.01f);
    }
}

namespace
{
env::GroundWetFrame spotted(const env::GroundPlan& plan, u32 seed)
{
    tests::Random random{seed};
    auto cells = xr_make_shared<env::GroundCells>(plan.Count());
    for (u32& word : *cells)
        word = random.below(256) | random.below(256) << 8 | random.below(256) << 16;
    env::GroundWetFrame wet;
    wet.plan = plan;
    wet.cells = cells;
    wet.most = {1.f, 1.f, 1.f, 0.f};
    wet.look = 0.6f;
    return wet;
}
} // namespace

TEST(ground_water, comes_back_out_of_a_save)
{
    const env::GroundWetFrame wet = spotted(plan_of(12.f, 37, 21, {-200.f, 70.f}), 3);
    const env::SavedGround saved = env::save_ground(wet, {12.5f, -900.f}, 1234567890123ull);
    xr_vector<u8> payload;
    GroundGame::Write(saved, payload);
    env::SavedGround read;
    CHECK(GroundGame::Read(payload, read));
    CHECK(read.game_ms == saved.game_ms && read.plan == saved.plan && read.cells == saved.cells);
    CHECK(read.drift.x == 12.5f && read.drift.y == -900.f);
    CHECK_NEAR(read.look, 0.6f, one);

    env::GroundGrid grid = laid(read.plan);
    grid.Put(read);
    env::GroundCells cells;
    grid.Pack(cells);
    CHECK(cells == *wet.cells);

    // A level whose grid is another one now has the same ground.
    env::GroundWetFrame smooth = spotted(plan_of(16.f, 20, 20), 5);
    auto slope = xr_make_shared<env::GroundCells>();
    for (u32 i = 0; i < 400; ++i)
        slope->push_back(i % 20 * 12 | i / 20 * 12 << 8);
    smooth.cells = slope;
    env::GroundGrid finer = laid(plan_of(8.f, 40, 40));
    finer.Put(env::save_ground(smooth, {}, 0));
    const env::GroundWetFrame again = told(finer);
    for (const Fvector& place : {Fvector{60.f, 0.f, 90.f}, Fvector{161.f, 0.f, 33.f}, Fvector{250.f, 0.f, 250.f}})
    {
        CHECK_NEAR(again.At(place).film, smooth.At(place).film, 0.01f);
        CHECK_NEAR(again.At(place).soak, smooth.At(place).soak, 0.01f);
    }
}

TEST(ground_water, a_dry_level_takes_no_room)
{
    env::GroundWetFrame dry;
    dry.plan = plan_of(8.f, 200, 200);
    xr_vector<u8> payload;
    GroundGame::Write(env::save_ground(dry, {}, 5), payload);
    CHECK(payload.size() < 64, "%zu bytes", payload.size());
    env::SavedGround read;
    CHECK(GroundGame::Read(payload, read));
    CHECK(read.cells.empty() && read.plan == dry.plan);

    // Wet all over it packs to next to nothing.
    dry.alike = dry.most = {1.f, 1.f, 1.f, 1.f};
    payload.clear();
    GroundGame::Write(env::save_ground(dry, {}, 5), payload);
    CHECK(payload.size() < 4096, "%zu bytes", payload.size());
    CHECK(GroundGame::Read(payload, read) && read.cells.size() == 120000 && read.cells.back() == 255);
}

TEST(ground_water, damaged_chunks_are_refused)
{
    xr_vector<u8> payload;
    GroundGame::Write(env::save_ground(spotted(plan_of(12.f, 30, 20), 9), {}, 77), payload);
    env::SavedGround read;
    for (size_t size = 0; size < payload.size(); size += 1 + size / 20)
        CHECK(!GroundGame::Read({payload.data(), size}, read), "%zu of %zu bytes", size, payload.size());
    xr_vector<u8> longer = payload;
    longer.push_back(0);
    CHECK(!GroundGame::Read(longer, read));

    const auto refused = [&](const env::GroundPlan& plan)
    {
        env::SavedGround bad;
        bad.plan = plan;
        xr_vector<u8> bytes;
        GroundGame::Write(bad, bytes);
        return !GroundGame::Read(bytes, read);
    };
    CHECK(refused(plan_of(12.f, 0, 4)));
    CHECK(refused(plan_of(12.f, 4, 300)));
    CHECK(refused(plan_of(0.f, 4, 4)));
    CHECK(refused(plan_of(std::numeric_limits<float>::infinity(), 4, 4)));
    CHECK(refused(plan_of(12.f, 4, 4, {std::numeric_limits<float>::quiet_NaN(), 0.f})));
    CHECK(!refused(plan_of(12.f, 4, 4)));
}
