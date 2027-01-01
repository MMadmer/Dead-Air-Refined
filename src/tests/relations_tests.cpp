// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Who is whose friend: the lists of the original game's configs, what they make of two people, what is remembered of deeds
// and how a save holds it.
#include "xrGame/StdAfx.h"

#include "xrGame/base/factions.h"
#include "xrGame/object/relation_registry.h"
#include "xrGame/base/relation_rules.h"
#include "xrGame/base/relations.h"
#include "xrGame/run/life_carry.h"
#include "xrLife/Team.h"
#include "xrLife/World.h"

#include "check.h"

#include <format>
#include <span>

namespace
{
bool mount()
{
    tests::make_evaluation_functions();
    if (!tests::mount_game(true))
        return false;
    tests::read_settings();
    read_factions();
    read_relation_rules();
    return true;
}

struct Peoples
{
    const RelationTable& table;
    bool are_teams;

    int size() const { return table.size(); }
    std::string name(int i) const { return table.name(i).c_str(); }
    int number(int i) const { return are_teams ? u8(table.number(i)) : table.number(i); }
    int relation(int from, int to) const { return table.relation(from, to); }
    int step(int value) const { return table.step(value); }
};

Peoples communities() { return {factions().communities, true}; }
Peoples monsters() { return {factions().monsters, true}; }
Peoples ranks() { return {factions().ranks, false}; }
Peoples reputations() { return {factions().reputations, false}; }
float sympathy(int i) { return factions().sympathy(i); }
int kill_points(int i) { return factions().kill_points(i); }

struct Someone
{
    u16 id;
    int community, rank, reputation;

    RELATION_REGISTRY::Person person() const
    {
        return {id, community, factions().ranks.step(rank), factions().reputations.step(reputation)};
    }
};
int attitude_of(const Someone& from, const Someone& to) { return RELATION_REGISTRY::GetAttitude(from.person(), to.person()); }
int type_of(const Someone& from, const Someone& to) { return RELATION_REGISTRY::GetRelationType(from.person(), to.person()); }
void change_person(u16 a, u16 b, int v) { RELATION_REGISTRY::ChangeGoodwill(a, b, v); }
void set_person(u16 a, u16 b, int v) { RELATION_REGISTRY::SetGoodwill(a, b, v); }
void change_community(int a, u16 b, int v) { RELATION_REGISTRY::ChangeCommunityGoodwill(a, b, v); }
void set_community(int a, u16 b, int v) { RELATION_REGISTRY::SetCommunityGoodwill(a, b, v); }
void set_relation(int a, int b, int v) { RELATION_REGISTRY::SetCommunityRelation(a, b, v); }
int of_person(u16 a, u16 b) { return RELATION_REGISTRY::GetGoodwill(a, b); }
int of_community(int a, u16 b) { return RELATION_REGISTRY::GetCommunityGoodwill(a, b); }
int of_relation(int a, int b) { return RELATION_REGISTRY::GetCommunityRelation(a, b); }

struct Feeling
{
    int from;
    int to;
    int value;
};

Relations made_of(std::span<const Feeling> people, std::span<const Feeling> communities)
{
    Relations made;
    for (const Feeling& f : people)
        made.set_person(u16(f.from), u16(f.to), f.value);
    for (const Feeling& f : communities)
        made.set_community(f.from, u16(f.to), f.value);
    return made;
}

std::string hex_of(Relations& relations)
{
    CMemoryWriter file;
    relations.save(file);
    std::string text;
    for (size_t i = 0; i < file.size(); ++i)
        text += std::format("{:02x}", file.pointer()[i]);
    return text + '\n';
}

std::string saved(std::span<const Feeling> people, std::span<const Feeling> communities)
{
    Relations made = made_of(people, communities);
    return hex_of(made);
}
} // namespace

namespace
{
u64 hash_of(const std::string& text)
{
    u64 h = 0xcbf29ce484222325;
    for (const char c : text)
        h = (h ^ u8(c)) * 0x100000001b3;
    return h;
}

// Values around every threshold a list may have.
constexpr int values[] = {-1000000, -2000, -1000, -500, -1, 0, 1, 99, 100, 299, 300, 599, 600, 899, 900, 1000, 2000, 5000,
    8000, 14000, 1000000};

std::string text_of(const Peoples& peoples)
{
    std::string text;
    for (int i = 0; i < peoples.size(); ++i)
    {
        text += std::format("{} {}", peoples.name(i), peoples.number(i));
        for (int j = 0; j < peoples.size(); ++j)
            text += std::format(" {}", peoples.relation(i, j));
        text += '\n';
    }
    return text;
}
} // namespace

TEST(relations, the_original_games_peoples_judge_as_recorded)
{
    if (!mount())
        return;
    std::string text = "communities\n" + text_of(communities());
    for (int i = 0; i < communities().size(); ++i)
        text += std::format("sympathy {} {}\n", communities().name(i), sympathy(i));
    text += "ranks\n" + text_of(ranks());
    for (int i = 0; i < ranks().size(); ++i)
        text += std::format("killed {} {}\n", ranks().name(i), kill_points(i));
    text += "reputations\n" + text_of(reputations()) + "monsters\n" + text_of(monsters());
    for (const int value : values)
        text += std::format("{} is rank {} and reputation {}\n", value, ranks().step(value), reputations().step(value));

    // What everybody thinks of everybody by who they are.
    const int count = communities().size();
    for (int from = -1; from < count; ++from)
    {
        std::string row;
        int types[3]{};
        for (int to = -1; to < count; ++to)
        {
            for (const int rank : values)
            {
                for (const int reputation : values)
                {
                    const int attitude = attitude_of({1, from, rank, reputation}, {2, to, -rank, reputation / 2});
                    row += std::format("{} ", attitude);
                    ++types[type_of({1, from, rank, reputation}, {2, to, -rank, reputation / 2})];
                }
            }
        }
        text += std::format("attitudes of {}: {} {} {} {:016x}\n", from < 0 ? "nobody" : communities().name(from), types[0], types[1],
            types[2], hash_of(row));
    }

    // What was done changes it: people and communities, by steps and at once, past the limits too.
    tests::Random random{7};
    std::string row;
    for (int i = 0; i < 4000; ++i)
    {
        const u16 from = u16(random.below(40)), to = u16(random.below(40));
        const int community = int(random.below(count)), value = int(random.below(8001)) - 4000;
        switch (random.below(5))
        {
        case 0: change_person(from, to, value); break;
        case 1: set_person(from, to, value); break;
        case 2: change_community(community, to, value); break;
        case 3: set_community(community, to, value); break;
        case 4: set_relation(community, int(random.below(count + 2)) - 1, value); break;
        }
        const int other = int(random.below(count));
        row += std::format("{} {} {} {} ", of_person(from, to), of_community(community, to), of_relation(community, other),
            attitude_of({from, community, value, -value}, {to, other, value / 3, value / 5}));
        if (i % 500 == 499)
        {
            text += std::format("after {} changes {:016x}\n", i + 1, hash_of(row));
            row.clear();
        }
    }
    tests::golden("relations/original.txt", text);

    const tests::Stopwatch watch;
    int sum = 0;
    for (int i = 0; i < 1000000; ++i)
        sum += attitude_of({u16(i % 40), i % count, i % 1000, i % 700}, {u16(i / 40 % 40), i / count % count, i % 900, i % 500});
    printf("    a million attitudes in %.1f ms (%d)\n", watch.ms(), sum);
}

TEST(relations, a_save_holds_them_in_order)
{
    // Who feels what about whom, given in no order.
    const Feeling people[] = {{300, 7, -1000}, {0, 65534, 5}, {300, 2, 400}, {7, 300, 1}, {0, 1, -1}};
    const Feeling communities[] = {{9, 0, 100}, {2, 0, -5000}, {-1, 300, 3}, {4, 12, 0}};
    std::string text = saved(people, communities);
    text += saved({}, {});
    tests::golden("relations/save.txt", text);
}

TEST(relations, what_is_read_of_a_save_is_written_the_same)
{
    tests::Random random{11};
    Relations made;
    for (int i = 0; i < 3000; ++i)
    {
        made.set_person(u16(random.below(300)), u16(random.below(300)), int(random.below(2001)) - 1000);
        made.set_community(int(random.below(20)) - 1, u16(random.below(300)), int(random.below(2001)) - 1000);
    }
    CMemoryWriter file;
    made.save(file);
    IReader reader(file.pointer(), file.size());
    Relations read = made_of(std::array{Feeling{1, 2, 3}}, {});
    read.load(reader);
    CHECK(reader.eof() && read.size() == made.size(), "%zu records of %zu", read.size(), made.size());
    CHECK(hex_of(read) == hex_of(made), "the same file");
}

TEST(relations, who_leaves_the_game_leaves_no_relations)
{
    const Feeling people[] = {{1, 2, 10}, {2, 1, 20}, {3, 2, 30}, {3, 1, 40}};
    const Feeling communities[] = {{0, 2, 50}, {5, 3, 60}, {2, 1, 70}};
    Relations made = made_of(people, communities);
    made.forget(2);
    CHECK(made.size() == 3 && !made.person(1, 2) && !made.person(2, 1) && !made.person(3, 2) && !made.community(0, 2), "%zu records left", made.size());
    CHECK(made.person(3, 1) == 40 && made.community(5, 3) == 60 && made.community(2, 1) == 70, "a community has the number of a person");
    CHECK(made.keep([](u16 id) { return id == 3; }) == 2, "what is about others is dropped");
    CHECK(made.size() == 1 && made.community(5, 3) == 60, "%zu records left", made.size());
}

// The life begins with what the game has, be it of the config or a change of this game, and no state of a save, whatever
// it says, moves the relations of the game.
TEST(relations, the_life_takes_them_from_the_game_and_leaves_them_as_they_are)
{
    if (!mount())
        return;
    const RelationTable& table = factions().communities;
    const int count = table.size();
    const auto rules = std::make_shared<life::Rules>();
    for (int i = 0; i < count; ++i)
        rules->communities.emplace_back().name = table.name(i).c_str();
    rules->pairs.resize(size_t(count) * count);
    for (int i = 0; i < count * count; ++i)
        rules->pairs[i].relation = s16(table.relation(i / count, i % count));
    xr_vector<xr_string> faults;
    rules->settle(faults);
    set_relation(0, 1, table.relation(0, 1) + 7);

    const auto wrong_of = [&](const life::State& state) {
        int wrong = state.relations.size() == size_t(count) * count ? 0 : count * count;
        for (int i = 0; !wrong && i < count * count; ++i)
            wrong += state.relations[i].value != table.relation(i / count, i % count);
        return wrong;
    };
    int hostile = 0;
    for (int i = 0; i < count * count; ++i)
        hostile += table.relation(i / count, i % count) < rules->limit.hostile_below;
    CHECK(hostile, "nobody is anybody's enemy in the config");

    life::Alone alone;
    const std::string before = text_of(communities());
    LifeView::World fresh{.rules = rules, .map = std::make_shared<life::Map>()};
    xr_vector<life::Fact> census;
    LifeTurns::CensusOfPlaces(fresh, life::day, census);
    life::World begun(fresh.rules, fresh.map);
    begun.compose({.seed = 1, .now = life::day, .fresh = true}, census, alone);
    CHECK(!wrong_of(*begun.publish()), "the relations of a life that begins");

    // What 1.7.0 saved: a state that knows of no relation at all.
    const auto saved = std::make_shared<life::State>(*begun.publish());
    std::ranges::fill(saved->relations, life::Relation{.at = life::day});
    LifeView::World loaded{.state = saved, .rules = rules, .map = std::make_shared<life::Map>()};
    census.clear();
    LifeTurns::CensusOfPlaces(loaded, life::day, census);
    CHECK(text_of(communities()) == before, "a load has changed the relations of the game");
    life::World resumed(loaded.rules, loaded.map);
    resumed.resume(life::State(*saved), census, alone);
    CHECK(!wrong_of(*resumed.publish()), "the relations of a life that goes on");
}

TEST(relations, a_reset_leaves_the_config_alone)
{
    if (!mount())
        return;
    const std::string before = text_of(communities());
    set_relation(0, 1, factions().communities.relation(0, 1) + 7);
    RELATION_REGISTRY::SetCommunityGoodwill(1, 0, -500);
    RELATION_REGISTRY::SetGoodwill(5, 0, -500);
    RELATION_REGISTRY::Reset();
    CHECK(text_of(communities()) == before, "what a game has made of the communities is still there");
    CHECK(!RELATION_REGISTRY::GetCommunityGoodwill(1, 0) && !RELATION_REGISTRY::GetGoodwill(5, 0), "the player is still remembered");
}

TEST(relations, a_config_with_mistakes_is_read_as_far_as_it_goes)
{
    tests::set_settings(R"([story_ids]
[spawn_story_ids]
[game_relations]
communities = actor, 0, stalker, 1, bandit, 2, half
rating = novice, 100, master, 200
[communities_relations]
actor = 0, 5
nobody = 1, 2, 3
stalker = 1, 2, 3, 4, 5
[communities_sympathy]
bandit = 0.5
[rank_relations]
novice = 1, 2
master = 3, 4
[action_points]
personal_goodwill_limits = 10, -10
enemy_kill_goodwill = 7
free_friend_attack_reputation = -3
)");
    const Factions read(*pSettings);
    CHECK(read.communities.size() == 4 && read.communities.find("half") == 3 && !read.communities.number(3), "%d communities", read.communities.size());
    CHECK(read.communities.relation(0, 1) == 5 && !read.communities.relation(0, 2) && read.communities.relation(1, 2) == 3, "a short row and a long one");
    CHECK(!read.communities.relation(2, 1) && !read.communities.relation(-1, 0) && !read.communities.relation(0, 4), "a row that is missing, places outside");
    CHECK(read.sympathy(2) == 0.5f && !read.sympathy(0) && !read.sympathy(-1) && !read.sympathy(4), "the sympathy");
    CHECK(!read.reputations.size() && read.reputations.step(5) == RelationTable::none && !read.reputations.relation(-1, -1), "a list that is missing");
    CHECK(read.ranks.step(-5) == 0 && read.ranks.step(99) == 0 && read.ranks.step(100) == 1 && read.ranks.step(200) == 1, "the last step has no end");
    CHECK(!read.kill_points(0) && !read.monsters.size(), "a section that is missing");

    const RelationRules rules(*pSettings);
    CHECK(rules.person.apply(50) == 10 && rules.person.apply(-50) == -10, "the limits the wrong way round");
    CHECK(rules.kill.by_relation[ALife::eRelationTypeEnemy].goodwill == 7 && !rules.kill.by_relation[ALife::eRelationTypeFriend].goodwill, "a kill");
    CHECK(rules.attack.by_relation[ALife::eRelationTypeFriend].reputation == -3 && !rules.attack_in_danger.by_relation[0].reputation, "an attack");
}
