// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How a pack orders itself (src/xrGame/creature/ai/monsters/pack.h): the same leader, numbers and ways whatever order its members
// joined in, and the built-in roles against their rule written out as code.
#include "Common/Common.hpp"
#include "xrEngine/stdafx.h"

#include "xrGame/creature/ai/monsters/brain_rows.h"
#include "xrGame/creature/ai/monsters/pack.h"

#include "check.h"

#include <algorithm>
#include <map>
#include <random>
#include <string>
#include <vector>

namespace
{
Pack::Roles roles_of(std::span<const RowText::Row> rows)
{
    Pack::Roles roles;
    for (const RowText::Row& row : rows)
    {
        Pack::Role role;
        xr_string mistake;
        CHECK(Pack::read(row, role, mistake), "%s: %s", row.name, mistake.c_str());
        roles.put(std::move(role));
    }
    return roles;
}

std::vector<Pack::Body> some_pack(std::mt19937& chance, size_t count)
{
    std::uniform_real_distribution<float> place(-40.f, 40.f);
    std::vector<Pack::Body> pack;
    for (size_t i = 0; i < count; ++i)
        pack.push_back({u16(100 + i * 7), true, {place(chance), place(chance) * .1f, place(chance)}});
    return pack;
}

xr_vector<Pack::Approach> shared(std::vector<Pack::Body> pack, const Fvector& enemy, const Pack::Roles& roles)
{
    xr_vector<Pack::Approach> approaches;
    Pack::share_approaches(pack, enemy, roles.items(), approaches);
    return approaches;
}

// The rule in code: the nearest straight on, the farthest from behind, the others in turn from the nearest, each to the
// next step round the enemy on its side.
std::map<u16, Fvector> ring_by_rule(std::vector<Pack::Body> pack, const Fvector& enemy)
{
    std::ranges::sort(pack, {}, [&](const Pack::Body& body) { return body.position.distance_to(enemy); });
    const float step = PI_MUL_2 / pack.size();
    float ahead, pitch;
    Fvector().sub(enemy, pack.front().position).getHP(ahead, pitch);

    std::map<u16, Fvector> ways;
    ways[pack.front().id].setHP(ahead, pitch);
    if (pack.size() > 1)
        ways[pack.back().id].setHP(ahead + PI, pitch);

    float right = step, left = step;
    const auto taken = [](float turn) { return turn >= PI || fsimilar(turn, PI, PI / 60.f); };
    for (size_t i = 1; i + 1 < pack.size(); ++i)
    {
        float heading, unused;
        Fvector().sub(enemy, pack[i].position).getHP(heading, unused);
        bool to_left = angle_normalize_signed(heading - ahead) <= 0;
        if (taken(to_left ? left : right))
            to_left = !to_left;
        ways[pack[i].id].setHP(to_left ? ahead - left : ahead + right, pitch);
        (to_left ? left : right) += step;
    }
    return ways;
}
} // namespace

TEST(pack, built_in_roles_surround_as_the_rule_says)
{
    const Pack::Roles roles = roles_of(BrainRows::pack);
    std::mt19937 chance(1);
    for (u32 round = 0; round < 400; ++round)
    {
        const std::vector<Pack::Body> pack = some_pack(chance, 1 + round % 9);
        const Fvector enemy{float(round % 17), 1.f, float(round % 5)};
        const std::map<u16, Fvector> expected = ring_by_rule(pack, enemy);
        const xr_vector<Pack::Approach> approaches = shared(pack, enemy, roles);
        CHECK(approaches.size() == pack.size());
        for (const Pack::Approach& approach : approaches)
            CHECK(approach.direction.similar(expected.at(approach.id), 1e-5f), "%u of %zu", approach.id, pack.size());
        CHECK(!xr_strcmp(approaches[0].role->name, "lead"));
        if (pack.size() > 1)
            CHECK(!xr_strcmp(approaches[1].role->name, "rear"));
        if (pack.size() > 2)
            CHECK(!xr_strcmp(approaches.back().role->name, "flank"));
    }
}

TEST(pack, the_order_of_joining_changes_nothing)
{
    const Pack::Roles roles = roles_of(BrainRows::pack);
    const Fvector enemy{3.f, 0.f, -2.f};
    std::mt19937 chance(2);
    for (u32 round = 0; round < 200; ++round)
    {
        std::vector<Pack::Body> pack = some_pack(chance, 2 + round % 7);
        // Two as far as each other, and one that does not live.
        pack[1].position = pack[0].position;
        const u16 named = round % 3 ? pack.back().id : Pack::no_id;
        pack[round % pack.size()].alive = false;

        const u16 leader = Pack::leader_of(pack, named);
        std::vector<Pack::Body> ordered = pack;
        Pack::order_by_distance(ordered, enemy);
        const xr_vector<Pack::Approach> approaches = shared(pack, enemy, roles);

        std::ranges::shuffle(pack, chance);
        CHECK(Pack::leader_of(pack, named) == leader);
        const xr_vector<Pack::Approach> again = shared(pack, enemy, roles);
        Pack::order_by_distance(pack, enemy);
        CHECK(std::ranges::equal(pack, ordered, {}, &Pack::Body::id, &Pack::Body::id));
        CHECK(std::ranges::equal(again, approaches, {}, &Pack::Approach::id, &Pack::Approach::id));
        for (size_t i = 0; i < again.size(); ++i)
            CHECK(again[i].direction.similar(approaches[i].direction, 1e-6f));
    }
}

TEST(pack, the_leader_is_the_named_one_while_it_lives)
{
    Pack::Body pack[] = {{30, true, {}}, {10, true, {}}, {20, true, {}}};
    CHECK(Pack::leader_of(pack, Pack::no_id) == 10);
    CHECK(Pack::leader_of(pack, 30) == 30);
    pack[0].alive = false;
    CHECK(Pack::leader_of(pack, 30) == 10);
    pack[1].alive = false;
    CHECK(Pack::leader_of(pack, 30) == 20);
    pack[2].alive = false;
    CHECK(Pack::leader_of(pack, 30) == Pack::no_id);
    CHECK(Pack::leader_of({}, 30) == Pack::no_id);
}

TEST(pack, roles_of_a_config_take_whom_they_say)
{
    constexpr RowText::Row rows[] = {
        {"biter", "100,front,nearest,2"},
        {"ambush", "50, behind, farthest, 1"},
        {"cutter", "10, side, nearest, 1"},
    };
    const Pack::Roles roles = roles_of(rows);
    const Fvector enemy{};
    // Coming from the south, one after another; the one that cuts across stands to the west.
    const std::vector<Pack::Body> pack = {
        {1, true, {0.f, 0.f, -5.f}},
        {2, true, {0.f, 0.f, -10.f}},
        {3, true, {-15.f, 0.f, 0.f}},
        {4, true, {0.f, 0.f, -20.f}},
        {5, true, {0.f, 0.f, -30.f}},
    };
    const xr_vector<Pack::Approach> approaches = shared(pack, enemy, roles);
    CHECK(approaches.size() == 4);
    const auto way_of = [&](u16 id) {
        const auto found = std::ranges::find(approaches, id, &Pack::Approach::id);
        return found == approaches.end() ? Fvector{} : found->direction;
    };
    CHECK(way_of(1).similar({0.f, 0.f, 1.f}, 1e-5f));
    CHECK(way_of(2).similar({0.f, 0.f, 1.f}, 1e-5f));
    CHECK(way_of(3).similar({1.f, 0.f, 0.f}, 1e-5f));
    CHECK(way_of(5).similar({0.f, 0.f, -1.f}, 1e-5f));
    CHECK(way_of(4).similar({}, 1e-6f)); // nobody is left to give it a role
}

TEST(pack, a_wrong_role_says_what_is_wrong)
{
    const auto refused = [](pcstr words, pcstr part) {
        Pack::Role role;
        xr_string mistake;
        CHECK(!Pack::read({"row", words}, role, mistake), "%s", words);
        CHECK(mistake.find(part) != mistake.npos, "%s: %s", words, mistake.c_str());
    };
    refused("", "priority");
    refused("1, above, nearest", "above");
    refused("1, front", "nearest");
    refused("1, front, first", "nearest");
    refused("1, front, nearest, 0", "how many");
    refused("1, front, nearest, all", "how many");
}
