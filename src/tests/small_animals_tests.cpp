// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Small animals (src/xrGame/level/small_animals_rules.h): what a config says of a kind, which places are theirs in a night,
// the effect made out of it, and how the flocks of the game's own config live.
#include "drawn_floor.h"
#include "effects_stage.h"

#include "xrCore/xr_ini.h"
#include "xrCrowd/Service.h"
#include "xrEffects/Play/Inspect.h"
#include "xrGame/level/small_animals_rules.h"

#include <cmath>
#include <format>
#include <fstream>
#include <map>
#include <memory>
#include <set>

using namespace tests::of_effects;
using tests::DrawnFloor;

namespace
{
using Lines = std::map<std::string, std::string>;

std::optional<Animals::Kind> read_kind(const Lines& lines, std::string& mistake)
{
    std::string text = "[kind]\n";
    for (const auto& [key, value] : lines)
        text += std::format("{} = {}\n", key, value);
    IReader reader(text.data(), text.size());
    const CInifile config(&reader);
    return Animals::Kind::read(config, "kind", mistake);
}

Lines least_said()
{
    return {{"behaviour", "animals.effect/on_ground"}, {"models", "some\\model"}, {"motions", "sits, eats"}, {"where", "ground"}};
}

// The kinds of the game, by the names [animals] gives them.
std::map<std::string, Animals::Kind> kinds_of_the_game()
{
    std::ifstream file(GRIZZLY_TESTS_FOLDER "/../../packaging/dead-air-x64/compatibility/gamedata/configs/dead_air_x64_animals.ltx", std::ios::binary);
    std::string text(std::istreambuf_iterator<char>(file), {});
    CHECK(!text.empty());
    IReader reader(text.data(), text.size());
    const CInifile config(&reader);
    std::map<std::string, Animals::Kind> kinds;
    if (!config.section_exist("animals"))
        return kinds;
    for (const auto& [name, section] : config.r_section("animals").Data)
    {
        std::string mistake;
        const std::optional<Animals::Kind> kind = Animals::Kind::read(config, section.c_str(), mistake);
        CHECK(kind, "%s: %s", name.c_str(), mistake.c_str());
        if (kind)
            kinds.emplace(name.c_str(), *kind);
    }
    return kinds;
}

// Forty metres of ground with a wall about it, open to the sky.
std::vector<std::string> field()
{
    constexpr size_t side = 80;
    std::vector<std::string> rows(side, "#" + std::string(side - 2, '.') + "#");
    rows.front() = rows.back() = std::string(side, '#');
    return rows;
}

// A flock in the middle of the field, with nobody near who sees it.
struct Flock
{
    static constexpr Fvector middle{20, 2, 20};

    EmptyWorld open_air;
    crowd::Service service{open_air};
    Stage_of stage;
    Handle effect;
    u32 emitter = no_slot;

    Flock(const Animals::Kind& kind, const float count) : stage(kind.effect_text(), {}, &service)
    {
        service.stand_on(std::make_unique<DrawnFloor>(field()));
        run(0.1f);
        effect = stage.player.play("any", {.place = {.position = middle}});
        CHECK(effect && stage.player.set(effect, "count", {&count, 1}));
        emitter = stage.player.emitter_of(effect, "flock");
        CHECK(emitter != no_slot);
        run(0.2f);
    }
    void run(const float seconds)
    {
        constexpr float dt = 1.f / 60;
        const Viewer viewer{.position = {-20, 2, 20}, .forward = {-1, 0, 0}, .right = {0, 0, 1}};
        for (float at = 0; at + dt * 0.5f < seconds; at += dt)
        {
            service.begin_tick(dt);
            stage.player.tick({.dt = dt, .viewer = viewer});
            service.end_tick();
        }
    }
    std::map<u32, Fvector> places() const
    {
        std::map<u32, Fvector> all;
        Inspector(stage.player).rows(effect, emitter, {"particle.id", "particle.position"}, [&](const std::span<const float> row) {
            all[u32(row[0])] = {row[1], row[2], row[3]};
        });
        return all;
    }
    u32 count_of(const std::string_view name) const // of those whose number under this name is above 0
    {
        u32 count = 0;
        Inspector(stage.player).rows(effect, emitter, {name}, [&](const std::span<const float> row) { count += row[0] > 0; });
        return count;
    }
};

float across(const Fvector& a, const Fvector& b) { return a.distance_to_xz(b); }
} // namespace

TEST(animals, hours)
{
    const std::optional<HourRange> night = HourRange::read("21-5"), day = HourRange::read("5.5-19");
    CHECK(night && day);
    if (!night || !day)
        return;
    CHECK(night->holds(21) && night->holds(23) && night->holds(0) && night->holds(3) && !night->holds(5) && !night->holds(12));
    CHECK(day->holds(5.5f) && day->holds(12) && !day->holds(5) && !day->holds(19) && !day->holds(23));
    const HourRange always, round_the_clock{7, 7};
    CHECK(always.holds(0) && always.holds(23.9f) && round_the_clock.holds(3) && round_the_clock.holds(7));

    // A night has one number on both sides of midnight.
    constexpr double fifth = 5 * 24;
    CHECK(night->round_of(fifth + 23) == night->round_of(fifth + 24 + 3));
    CHECK(night->round_of(fifth + 24 + 23) == night->round_of(fifth + 23) + 1);

    for (const pcstr broken : {"", "21", "-", "21-", "-5", "21-25", "-1-5", "night", "21-5-6", "21 5"})
        CHECK(!HourRange::read(broken), "%s", broken);
}

TEST(animals, a_kind_is_read)
{
    std::string mistake;
    const std::optional<Animals::Kind> least = read_kind(least_said(), mistake);
    CHECK(least, "%s", mistake.c_str());
    if (least)
    {
        CHECK(least->lengths == std::vector<float>(2, 1.f) && least->fewest == 1 && least->greatest == 1 && least->most == 1);
        CHECK(least->lives_on("any_level") && least->likes(true) && least->likes(false) && least->hours.holds(4) && !least->is_shy());
        CHECK(least->appears_at(20) && least->appears_at(60) && !least->appears_at(19) && !least->appears_at(61) && least->reach() > 60);
    }

    Lines more = least_said();
    more.insert({{"count", "3, 7"}, {"levels", "l01_escape, L02_Garbage"}, {"sky", "closed"}, {"hours", "21-5"}, {"lengths", "0.5"},
        {"distance", "5, 30"}, {"voice", "monsters\\rat\\idle_"}, {"voice_every", "4, 9"}, {"user.speed", "2.5"}});
    const std::optional<Animals::Kind> kind = read_kind(more, mistake);
    CHECK(kind, "%s", mistake.c_str());
    if (kind)
    {
        CHECK(kind->fewest == 3 && kind->greatest == 7 && kind->lengths.size() == 2 && kind->lengths[0] == 0.5f && kind->lengths[1] == 1);
        CHECK(kind->lives_on("l02_garbage") && !kind->lives_on("l03_agroprom") && kind->likes(false) && !kind->likes(true));
        CHECK(kind->numbers.size() == 1 && kind->numbers[0].first == "speed" && kind->numbers[0].second == 2.5f);
        CHECK(kind->voice_least == 4 && kind->voice_most == 9 && !kind->hours.holds(12));
    }
}

TEST(animals, a_mistake_is_named)
{
    const auto refused = [](const Lines& lines, const std::string_view part) {
        std::string mistake;
        CHECK(!read_kind(lines, mistake) && mistake.contains(part), "%.*s: %s", int(part.size()), part.data(), mistake.c_str());
    };
    for (const auto& [key, value] : least_said())
    {
        Lines lines = least_said();
        lines.erase(key);
        refused(lines, std::format("'{}' is missing", key));
    }
    constexpr std::pair<pcstr, pcstr> wrong[]{{"behaviour", "on_ground"}, {"behaviour", "animals.effect"}, {"behaviour", "../animals.effect/on_ground"},
        {"where", "sea"}, {"sky", "blue"}, {"count", "5"}, {"count", "9, 4"}, {"count", "0, 4"}, {"count", "1, 100"}, {"hours", "21"},
        {"distance", "60, 20"}, {"distance", "10, 900"}, {"chance", "2"}, {"most", "0"}, {"lengths", "1, 0"}, {"lengths", "1, 1, 1"},
        {"voice_every", "9"}, {"rush_speed", "fast"}, {"wary_radus", "3"}, {"user.count", "3"}, {"user.length_0", "3"}, {"user.speed", "fast"}};
    for (const auto& [key, value] : wrong)
    {
        Lines lines = least_said();
        lines[key] = value;
        refused(lines, key);
    }

    std::string text = "[other]\n", mistake;
    IReader reader(text.data(), text.size());
    const CInifile config(&reader);
    CHECK(!Animals::Kind::read(config, "kind", mistake) && mistake.contains("no such section"));
}

// Who comes slowly makes them walk away, who comes fast makes them run.
TEST(animals, what_frightens_them)
{
    Animals::Kind kind;
    CHECK(!kind.is_shy() && kind.runs_within(10) == 0 && kind.wary_within(10) == 0 && kind.wary_within(1) == 0);
    kind.wary_radius = 7;
    kind.rush_radius = 9;
    CHECK(kind.is_shy() && kind.rush_speed == 3);
    CHECK(kind.wary_within(1.4f) == 7 && kind.runs_within(1.4f) > 0 && kind.runs_within(1.4f) < 2);
    CHECK(kind.wary_within(5) == 0 && kind.runs_within(5) == 9);
}

TEST(animals, places_of_a_night)
{
    using Animals::Cell;
    const Cell cell{1, 2, 3, -4, 5}, tomorrow{1, 2, 4, -4, 5};
    Animals::Drawn first = cell.flock(1), again = cell.flock(3), above = cell.flock(5), next = tomorrow.flock(1);
    const u32 key = first.next();
    CHECK(key == again.next() && first.share() == again.share(), "one storey has one flock");
    CHECK(key != above.next() && key != next.next());
    CHECK(Cell::number_at(-0.1f) == -1 && Cell::number_at(0) == 0 && Cell::number_at(31.9f) == 0 && Cell::number_at(32) == 1);

    constexpr float chance = 0.35f;
    u32 lucky = 0;
    std::set<u32> keys;
    for (s32 x = -50; x < 50; ++x)
        for (s32 z = -50; z < 50; ++z)
        {
            const Cell one{1, 2, 3, x, z};
            Animals::Drawn drawn = one.flock(0);
            keys.insert(drawn.next());
            lucky += drawn.share() < chance;
        }
    CHECK(lucky > 3250 && lucky < 3750, "%u of 10000", lucky);
    CHECK(keys.size() > 9990, "%zu numbers of 10000", keys.size());
}

// Every kind of the game's own config is an effect without a mistake, and the examples in the file of the behaviours as well.
TEST(animals, effects_are_made)
{
    const std::map<std::string, Animals::Kind> kinds = kinds_of_the_game();
    CHECK(kinds.size() == 3 && kinds.contains("crows") && kinds.contains("dump_rats") && kinds.contains("cellar_rats"));
    for (const auto& [name, kind] : kinds)
    {
        const Stage_of stage(kind.effect_text());
        const auto effect = stage.effects.find("any");
        CHECK(effect != stage.effects.end() && effect->second, "%s", name.c_str());
    }
    const Stage_of stage(library_file("animals.effect").value_or(""));
    for (const pcstr name : {"crows", "rats"})
        CHECK(stage.effects.contains(name) && stage.effects.find(name)->second, "%s", name);
}

TEST(animals, rats_keep_to_their_place)
{
    const std::map<std::string, Animals::Kind> kinds = kinds_of_the_game();
    if (!kinds.contains("dump_rats"))
        return;
    Flock flock(kinds.at("dump_rats"), 8);
    const DrawnFloor floor(field());
    CHECK(flock.stage.player.particles_of(flock.effect) == 8);
    u32 off = 0, strayed = 0;
    for (u32 i = 0; i < 60; ++i)
    {
        flock.run(0.5f);
        for (const auto& [id, place] : flock.places())
        {
            off += floor.node_under(place) == Nav::Floor::None || std::abs(place.y - place.x * 0.1f) > 0.25f;
            strayed += across(place, Flock::middle) > 8;
        }
    }
    CHECK(!off && !strayed, "%u times off the ground, %u times away", off, strayed);
    CHECK(flock.stage.player.particles_of(flock.effect) == 8 && !flock.count_of("particle.fear"));
}

TEST(animals, rats_run_from_danger)
{
    const std::map<std::string, Animals::Kind> kinds = kinds_of_the_game();
    if (!kinds.contains("dump_rats"))
        return;
    Flock flock(kinds.at("dump_rats"), 8);
    flock.run(3);
    const Fvector danger{Flock::middle.x + 6, 2, Flock::middle.z};
    const std::map<u32, Fvector> before = flock.places();
    CHECK(flock.stage.player.call(flock.effect, flock.emitter, "frightened", danger, 0, 1) == 8);
    flock.run(1);
    float way = 0;
    u32 nearer = 0;
    const std::map<u32, Fvector> after = flock.places();
    CHECK(after.size() == 8 && flock.count_of("particle.fear") == 8);
    for (const auto& [id, place] : after)
        if (const auto known = before.find(id); known != before.end())
        {
            way += across(place, known->second) / 8;
            nearer += across(place, danger) < across(known->second, danger) - 0.2f;
        }
    // They walk half a metre in a second.
    CHECK(way > 1, "%f m in a second", way);
    CHECK(!nearer, "%u ran at it", nearer);
}

// The bullet stops the one it meets first; when their hour is over, those left run off and the flock ends.
TEST(animals, rats_are_shot_one_by_one)
{
    const std::map<std::string, Animals::Kind> kinds = kinds_of_the_game();
    if (!kinds.contains("dump_rats"))
        return;
    const Animals::Kind& kind = kinds.at("dump_rats");
    Flock flock(kind, 8);
    flock.run(3);
    const std::map<u32, Fvector> places = flock.places();
    CHECK(places.size() == 8);
    if (places.empty())
        return;
    const Fvector at = places.begin()->second;
    const u32 hit = flock.stage.player.call_along(flock.effect, flock.emitter, "shot", {at.x, at.y, at.z - 5}, {at.x, at.y, at.z + 5}, kind.hit_radius, 1);
    CHECK(places.contains(hit));
    CHECK(flock.stage.player.call_along(flock.effect, flock.emitter, "shot", {at.x, at.y + 5, at.z - 5}, {at.x, at.y + 5, at.z + 5}, kind.hit_radius, 1) ==
        no_slot);
    flock.run(1);
    CHECK(flock.count_of("particle.dead") == 1);
    const std::map<u32, Fvector> later = flock.places();
    if (const auto one = later.find(hit), was = places.find(hit); one != later.end() && was != places.end())
        CHECK(across(one->second, was->second) < 0.5f);

    flock.stage.player.stop(flock.effect);
    flock.run(10);
    CHECK(flock.stage.player.particles_of(flock.effect) == 1, "the dead one lies on");
    flock.run(130);
    CHECK(!flock.stage.player.is_playing(flock.effect));
}

TEST(animals, crows_circle_and_scatter)
{
    const std::map<std::string, Animals::Kind> kinds = kinds_of_the_game();
    if (!kinds.contains("crows"))
        return;
    Flock flock(kinds.at("crows"), 5);
    flock.run(30);
    const auto farthest = [&flock] {
        float most = 0;
        for (const auto& [id, place] : flock.places())
            most = std::max(most, across(place, Flock::middle));
        return most;
    };
    u32 low = 0;
    for (u32 i = 0; i < 20; ++i)
    {
        flock.run(0.5f);
        for (const auto& [id, place] : flock.places())
            low += place.y < Flock::middle.y + 4;
    }
    CHECK(!low && farthest() < 30, "%u times low, %f m away", low, farthest());

    CHECK(flock.stage.player.call(flock.effect, flock.emitter, "frightened", Flock::middle, 0, 1) == 5);
    flock.run(8);
    CHECK(farthest() > 30, "%f m away", farthest());

    // One that is hit falls to the ground and stays there.
    const std::map<u32, Fvector> places = flock.places();
    if (places.empty())
        return;
    const Agent one{flock.effect, flock.emitter, places.begin()->first};
    CHECK(flock.stage.player.call(one, "shot", Flock::middle, 1));
    flock.run(10);
    const auto lies = flock.stage.player.get(one, "lies"), place = flock.stage.player.get(one, "position");
    CHECK(lies && (*lies)[0] == 1 && place && std::abs((*place)[1]) < 0.3f);
    CHECK(flock.count_of("particle.dead") == 1);

    flock.stage.player.stop(flock.effect);
    flock.run(200);
    CHECK(!flock.stage.player.is_playing(flock.effect));
}
