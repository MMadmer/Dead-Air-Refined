// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The fluids of the library: gas goes up where it is hot and is neither pressed nor torn, water keeps its volume and comes
// to rest, a liquid of particles fills its box from below, ripples go round and calm down.
#include "effects_stage.h"

#include <algorithm>
#include <cmath>
#include <functional>

using namespace tests::of_effects;

namespace
{
// The four numbers each sprite shows as its material, one emitter after the other.
struct Seen
{
    Show show;

    explicit Seen(Stage_of& stage) { show.make(stage.player, {}); }
    void each(const u32 of, const std::function<void(const Fvector& place, const std::array<float, 4>& numbers)>& act) const
    {
        const Drawn& drawn = show.drawn(Shown::Sprites)[of];
        for (const Record& record : show.records(Shown::Sprites).subspan(drawn.first, drawn.count))
            act(record.place(), {record.half(12, 0), record.half(12, 1), record.half(13, 0), record.half(13, 1)});
    }
};
} // namespace

TEST(effects_fluids, gas_rises)
{
    Stage_of stage(R"(
use "library/fluids.effect"
effect smoke {
    grid gas_far like gas_far { cells = (12, 24, 12) extent = (2, 4, 2) }
    grid gas like gas {
        cells = (24, 48, 24)
        extent = (2, 4, 2)
        emitter.spawn { emitter.rise = 3 emitter.smoke_fades = 0 }
        cell.spawn { solid_ball(center = (0.2, 0, 0), radius = 0.3) cell.left = 0 cell.had = 0 }
        stage feed { gas_ball(center = (0, -1.5, 0), radius = 0.3, smoke = 1, fuel = 1, heat = 0.5) }
        stage before (before = follow) { cell.had = is_past_end() ? 0 : cell.apart }
        stage check (after = follow) {
            let grows = (flow_above() - cell.flow) * per_cell()
            cell.left = cell.low.x + cell.high.x + cell.low.y > 0 && !is_past_end() ? grows.x + grows.y + grows.z - cell.burnt * emitter.burning_swells / engine.dt : 0
        }
        sprites { sort = none material = (cell.smoke, cell.heat, cell.left, cell.had) color = (cell.solid, cell.flow) }
    }
}
)");
    stage.player.play("smoke", {.place = {.position = {0, 2, 0}}});
    float before = 0;
    for (u32 second = 0; second < 3; ++second)
    {
        stage.run(1);
        double smoke = 0, height = 0, left = 0, had = 0, hottest = 0, within = 0;
        Seen(stage).each(0, [&](const Fvector& place, const std::array<float, 4>& numbers) {
            smoke += numbers[0];
            height += numbers[0] * place.y;
            hottest = std::max(hottest, double(numbers[1]));
            left += numbers[2] * numbers[2];
            had += numbers[3] * numbers[3];
            if (place.distance_to({0.2f, 2, 0}) < 0.2f)
                within += numbers[0];
        });
        height /= std::max(smoke, 1e-9);
        printf("    after %u s: smoke %.2f at %.2f m, heat %.2f, divergence %.4f of %.4f, %.4f in the ball\n", second + 1, smoke, height, hottest, std::sqrt(left), std::sqrt(had), within);
        CHECK(std::isfinite(smoke) && smoke > 1 && height > before + 0.05 && hottest < 10, "%f %f %f", smoke, height, hottest);
        CHECK(left < had * 0.04, "%f of %f", left, had);
        before = float(height);
    }
}

TEST(effects_fluids, water_keeps_its_volume)
{
    Stage_of stage(R"(
use "library/fluids.effect"
effect pool {
    grid water like water {
        cells = (64, 32)
        extent = (16, 8)
        cell.spawn {
            cell.bottom = cell.index.x > 40 ? 0.3 : 0
            cell.depth = cell.position.x < -4 ? 1 : 0
        }
        sprites { sort = none material = (cell.depth, cell.bottom, cell.flow.x, cell.foam) }
    }
}
)");
    stage.player.play("pool", {});
    stage.run(1 / 60.f);
    double whole = 0;
    Seen(stage).each(0, [&](const Fvector&, const std::array<float, 4>& numbers) { whole += numbers[0]; });
    for (const float seconds : {1.f, 60.f})
    {
        stage.run(seconds);
        double sum = 0, fastest = 0, lowest = 1e9, highest = -1e9, least = 1e9;
        Seen(stage).each(0, [&](const Fvector&, const std::array<float, 4>& numbers) {
            sum += numbers[0];
            least = std::min(least, double(numbers[0]));
            fastest = std::max(fastest, double(std::abs(numbers[2])));
            if (numbers[0] > 0.01f)
            {
                lowest = std::min(lowest, double(numbers[0] + numbers[1]));
                highest = std::max(highest, double(numbers[0] + numbers[1]));
            }
        });
        printf("    after %g s: %.3f of %.3f, level %.3f to %.3f, %.3f m/s\n", seconds, sum, whole, lowest, highest, fastest);
        CHECK(std::abs(sum - whole) < whole * 2e-3 && least >= 0, "%f of %f, %f", sum, whole, least);
        if (seconds > 10)
            CHECK(highest - lowest < 0.02 && fastest < 0.05, "%f %f", highest - lowest, fastest);
        else
            CHECK(fastest > 0.5, "%f", fastest);
    }
}

TEST(effects_fluids, a_liquid_fills_its_box)
{
    Stage_of stage(R"(
use "library/fluids.effect"
effect bath {
    grid liquid like liquid {
        cells = (16, 16, 16)
        extent = (2, 2, 2)
        sprites { sort = none material = (cell.mass, 0, 0, 0) }
    }
    emitter drops like drops {
        most = 8192
        emitter.update { spawn_burst(count = 8192) }
        particle.spawn { particle.position = engine.position + random((-1, -0.5, -1), (0, 0.5, 1)) }
        sprites { sort = none material = (length(particle.velocity), 0, 0, 0) }
    }
}
)");
    stage.player.play("bath", {.place = {.position = {0, 1, 0}}});
    for (const float seconds : {0.5f, 8.f})
    {
        stage.run(seconds);
        std::vector<float> heights;
        double fastest = 0, right = 0;
        bool are_within = true;
        Seen(stage).each(1, [&](const Fvector& place, const std::array<float, 4>& numbers) {
            heights.push_back(place.y);
            fastest += numbers[0];
            right += place.x > 0;
            are_within &= std::abs(place.x) <= 1 && std::abs(place.z) <= 1 && place.y >= 0;
        });
        std::ranges::sort(heights);
        const float middle = heights[heights.size() / 2], top = heights[heights.size() * 98 / 100];
        printf("    after %g s: %zu drops, the middle at %.3f m, the top at %.3f, %.3f m/s, %.0f%% to the right\n", seconds, heights.size(), middle, top, fastest / double(heights.size()),
            right / double(heights.size()) * 100);
        CHECK(heights.size() == 8192 && are_within, "%zu", heights.size());
        // Half of the box is two cubic metres on a floor of four square metres.
        if (seconds > 1)
            CHECK(std::abs(middle - 0.25f) < 0.05f && std::abs(top - 0.5f) < 0.12f && std::abs(right / 8192 - 0.5) < 0.05, "%f %f %f", middle, top, right / 8192);
    }
}

TEST(effects_fluids, grains_lie_in_a_heap)
{
    float heights[2];
    for (const bool rubs : {false, true})
    {
        const std::string friction = rubs ? "0.6" : "0";
        Stage_of stage(R"(
use "library/fluids.effect"
effect heap {
    emitter grains like grains {
        emitter.update { spawn_rate(per_second = 1000) life_cycle(loops = once, duration = 1.5) }
        particle.spawn {
            particle.position = engine.position + (0, 2, 0) + random((-0.15, -0.1, -0.15), (0.15, 0.1, 0.15))
            particle.from = particle.position
        }
        stage touch (pairs = 0.1, repeat = 5) { rub_grains(friction = )" + friction + R"() }
        stage land { land_grains(height = 0, friction = )" + friction + R"() }
        sprites { sort = none material = (length(particle.velocity), 0, 0, 0) }
    }
}
)");
        stage.player.play("heap", {});
        stage.run(8);
        std::vector<Fvector> places;
        double fastest = 0;
        Seen(stage).each(0, [&](const Fvector& place, const std::array<float, 4>& numbers) {
            places.push_back(place);
            fastest += numbers[0];
        });
        float least = 1, highest = 0, widest = 0, lowest = 1;
        for (size_t i = 0; i < places.size(); ++i)
        {
            highest = std::max(highest, places[i].y);
            lowest = std::min(lowest, places[i].y);
            widest = std::max(widest, std::hypot(places[i].x, places[i].z));
            for (size_t k = 0; k < i; ++k)
                least = std::min(least, places[i].distance_to(places[k]));
        }
        printf("    friction %s: %zu grains, %.2f m high, %.2f m wide, the nearest two %.3f m apart, %.4f m/s\n", friction.c_str(), places.size(), highest, widest, least,
            fastest / double(std::max<size_t>(places.size(), 1)));
        CHECK(places.size() > 1400 && least > 0.05f && lowest > 0.045f, "%zu %f %f", places.size(), least, lowest);
        if (rubs)
            CHECK(fastest / double(places.size()) < 0.05, "%f", fastest / double(places.size()));
        heights[rubs] = highest;
    }
    CHECK(heights[1] > heights[0] * 2, "%f and %f", heights[0], heights[1]);
}

TEST(effects_fluids, ripples_go_round)
{
    Stage_of stage(R"(
use "library/fluids.effect"
effect puddle {
    grid ripples like ripples {
        cells = (64, 64)
        extent = (4, 4)
        sprites { sort = none material = (cell.height * 100, 0, 0, 0) }
    }
    emitter foot {
        ages = false motion = none
        emitter.update { spawn_burst(count = 1) }
        particle.spawn { particle.position = engine.position pour(ripples.height, 0.05, particle.position) }
    }
}
)");
    stage.player.play("puddle", {});
    const auto farthest = [&] {
        double away = 0, highest = 0;
        Seen(stage).each(0, [&](const Fvector& place, const std::array<float, 4>& numbers) {
            highest = std::max(highest, double(std::abs(numbers[0])));
            if (std::abs(numbers[0]) > 0.02f)
                away = std::max(away, double(place.magnitude()));
        });
        printf("    %.2f m away, %.3f cm high\n", away, highest);
        return std::pair{away, highest};
    };
    stage.run(0.5f);
    const auto [near_by, high] = farthest();
    stage.run(0.75f);
    const auto [further, lower] = farthest();
    CHECK(near_by > 0.25 && near_by < 0.7 && further > near_by + 0.35 && lower < high, "%f %f, %f %f", near_by, high, further, lower);
    stage.run(20);
    CHECK(farthest().second < 0.02);
}
