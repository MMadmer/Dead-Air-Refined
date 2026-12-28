// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "../fuzz.h"

#include "run/life_stories.h"

FUZZ(stories)
{
    life::Rules rules;
    rules.communities.emplace_back().name = "stalker";
    rules.callings.emplace_back().name = "hunter";
    rules.dreams.emplace_back().name = "home";
    xr_vector<xr_string> faults;
    const std::string text = fuzz::text(bytes);
    LifeStories::Read(
        rules, xr_vector<LifeStories::Source>{{{}, "a.storyasset", xr_string(text.data(), text.size())}}, faults);
}

SEEDS(stories)
{
    seeds.add(R"(return { story = 1, call = "visit", pay = 5, cast = { a = { rank = "veteran", tie = { helper = 5 } } },
    when = { hour = {20, 4}, chance = 5 }, lines = { { eng = {"$a.first", "$place"}, does = {"mark", "beasts"},
    stirs = { "hunt", chance = 5, when = { reader = { calling = "hunter" } } } } }, nobody = { eng = "a" } })");
    seeds.add(R"(return { story = 1, on = "killed", long = true, cast = { a = { part = "saw" }, b = { later = true } },
    lines = { { rus = "a", tells = true },
    { { who = "b", after = {"1h", "2d"}, eng = "b", ends = true }, { eng = "c" } } }, face = { eng = "d" } })");
    seeds.add(R"(return { story = 1, event = "x", when = { amount = {1, 9}, by = "beast" }, cast = { a = {}, other = {} },
    parts = { p = { eng = {"b", "$place"}, stalker = { eng = "c" } } },
    lines = { { eng = "$p $other.faction.by_one, $thing, $beasts.whom_one" } } })");
    seeds.add(R"(return { story = 1, offer = {"goods", "killer"}, cast = { a = {}, b = { within = { a = "1h" } } },
    lines = { { who = "b", eng = "$a" } } })");
}
