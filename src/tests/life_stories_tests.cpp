// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The stories people write to each other (docs/dead-air/STORIES.md): every file that ships is read without a fault,
// says what it says in both languages of the game, and what a module adds, changes or takes away is there or gone.
#include "check.h"

#include "run/life_stories.h"
#include "alife/life_view.h"
#include "xrCore/Text/CodePage.h"
#include "xrLife/Map.h"
#include "xrLife/Names.h"

#include <filesystem>
#include <fstream>

namespace
{
using LifeStories::Source;

const std::filesystem::path shipped =
    std::filesystem::path(GRIZZLY_TESTS_FOLDER) / "../../packaging/dead-air-x64/compatibility/gamedata";

std::string read(const std::filesystem::path& file)
{
    std::ifstream stream(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), {}};
}

// The names a story may use are the sections of the settings.
template <typename Row>
void name_rows(const std::string& settings, const std::string& table, xr_vector<Row>& rows)
{
    const std::string head = "[life_" + table + "_";
    for (size_t at = settings.find(head); at != std::string::npos; at = settings.find(head, at + 1))
    {
        const size_t from = at + head.size(), to = settings.find(']', from);
        const std::string name = settings.substr(from, to - from);
        if ((at && settings[at - 1] != '\n') || name == "default")
            continue;
        rows.emplace_back().name = name.c_str();
    }
}

life::Rules named_rules()
{
    life::Rules rules;
    const std::string settings = read(shipped / "configs/dead_air_x64_life.ltx");
    name_rows(settings, "faction", rules.communities);
    name_rows(settings, "calling", rules.callings);
    name_rows(settings, "dream", rules.dreams);
    return rules;
}

// The stories of the game, and with `official` those of its official modules (addons/) after them.
xr_vector<Source> all_sources(const bool official)
{
    xr_vector<Source> sources;
    const auto take = [&](const xr_string& module, const std::filesystem::path& in, const std::filesystem::path& root) {
        const size_t first = sources.size();
        for (const auto& entry : std::filesystem::recursive_directory_iterator(in))
            if (entry.is_regular_file() && entry.path().extension() == ".storyasset")
            {
                const std::string name = std::filesystem::relative(entry.path(), root).generic_string();
                sources.push_back({module, name.c_str(), read(entry.path()).c_str()});
            }
        std::ranges::sort(sources.begin() + first, sources.end(), {}, &Source::file);
    };
    take({}, shipped / "stories", shipped);
    if (official)
        for (const auto& entry : std::filesystem::directory_iterator(shipped / "../../../../addons"))
            if (std::filesystem::exists(entry.path() / "mod.ltx"))
                take(entry.path().filename().string().c_str(), entry.path(), entry.path());
    return sources;
}

// Something is said beside what is put in, the `$words` of a text.
bool has_words(const std::string_view text)
{
    for (size_t i = 0; i < text.size(); ++i)
        if (text[i] == '$')
            while (i + 1 < text.size() && (isalnum(u8(text[i + 1])) || text[i + 1] == '_' || text[i + 1] == '.'))
                ++i;
        else if (isalpha(u8(text[i])))
            return true;
    return false;
}

const life::Story* named(const life::Rules& rules, const std::string_view name)
{
    const auto it =
        std::ranges::find_if(rules.stories, [&](const life::Story& one) { return std::string_view(one.name) == name; });
    return it == rules.stories.end() ? nullptr : &*it;
}

constexpr pcstr talk = R"(return {
    story = 1, on = "hunted", loud = 10, rest = "2d",
    cast = { one = { part = "saw" }, two = { later = true, tie = { one = 10 } } },
    lines = {
        { rus = { "Раз", "Два" }, eng = "One, $two", tells = true },
        { who = "two", after = {"5m", "1h"}, rus = "Три", eng = "Three", does = { "tie", "one", "two", 5 } },
    },
})";

life::Rules read_all(const xr_vector<Source>& sources, xr_vector<xr_string>& faults)
{
    life::Rules rules = named_rules();
    LifeStories::Read(rules, sources, faults);
    return rules;
}
} // namespace

TEST(life_stories, every_file_that_ships_is_whole)
{
    for (const bool official : {false, true})
    {
        const xr_vector<Source> sources = all_sources(official);
        xr_vector<xr_string> faults;
        const life::Rules rules = read_all(sources, faults);
        for (const xr_string& fault : faults)
            tests::fail(__FILE__, __LINE__, "a story", "%s", fault.c_str());
        // (A file that changes a story adds none.)
        const size_t own = std::ranges::count_if(sources,
            [](const Source& one) { return one.text.find("\n    edit = ") == xr_string::npos; });
        CHECK(rules.stories.size() == own, "%zu of %zu", rules.stories.size(), own);
    }
}

// A story that goes on for days outlives somebody of its cast sooner or later: each of them has a word for the death of
// another, and one for an answer that never comes.
TEST(life_stories, a_long_story_has_a_word_for_a_death)
{
    xr_vector<xr_string> faults;
    const life::Rules rules = read_all(all_sources(true), faults);
    for (const life::Story& story : rules.stories)
    {
        if (!story.slow)
            continue;
        u32 mourn = 0, wonder = 0;
        for (u32 i = 0; i < story.remarks; ++i)
        {
            const life::Remark& line = rules.remarks[story.first_remark + i];
            mourn |= line.step == life::Turns::Dead ? 1u << line.role : 0;
            wonder |= line.step == life::Turns::Silence ? 1u << line.role : 0;
        }
        CHECK(std::popcount(mourn) > 1, "%s: dead", story.name.c_str());
        CHECK(std::popcount(wonder) > 1, "%s: silence", story.name.c_str());
    }
}

// An official module may be switched off in the middle of a game: what it changes are situations of the game, which
// stay, and what it adds bears its own name.
TEST(life_stories, the_game_has_its_situations_without_the_modules)
{
    xr_vector<xr_string> faults;
    const life::Rules with = read_all(all_sources(true), faults), without = read_all(all_sources(false), faults);
    CHECK(!without.stories.empty() && without.stories.size() < with.stories.size());
    for (const life::Story& story : without.stories)
        CHECK(named(with, std::string_view{story.name}), "%s is gone", story.name.c_str());
    for (const life::Story& story : with.stories)
        CHECK(named(without, std::string_view{story.name}) || story.name.find('/') != xr_string::npos, "%s",
            story.name.c_str());
}

TEST(life_stories, every_line_is_said_in_both_languages)
{
    for (const bool official : {false, true})
    {
        xr_vector<xr_string> faults;
        const life::Rules rules = read_all(all_sources(official), faults);
        for (const xr_string& id : rules.texts)
        {
            const xr_string rus = LifeStories::Text(id, "rus"), eng = LifeStories::Text(id, "eng");
            CHECK(!rus.empty() && !eng.empty(), "%s", id.c_str());
            CHECK(rus != eng || !has_words(eng), "%s is the same in both", id.c_str());
            // What the PDA shows without cutting it.
            CHECK(rus.size() <= 320 && eng.size() <= 320, "%s is too long", id.c_str());
            const bool english = std::ranges::all_of(eng, [](const char c) { return u8(c) < 0x80; });
            CHECK(english, "%s has letters no English font has: %s", id.c_str(), eng.c_str());
        }
    }
}

TEST(life_stories, a_file_becomes_rows)
{
    xr_vector<xr_string> faults;
    const life::Rules rules = read_all({{{}, "stories/a/talk.storyasset", talk}}, faults);
    CHECK(faults.empty(), "%s", faults.empty() ? "" : faults[0].c_str());
    const life::Story* const story = named(rules, "talk");
    CHECK(story);
    if (!story)
        return;
    CHECK(story->on == u8(life::EntryKind::Hunted));
    CHECK(story->loud == 10 && story->rest == 2 * life::day);
    CHECK(story->remarks == 2 && story->cast == 1);
    const life::Remark& second = rules.remarks[story->first_remark + 1];
    CHECK(second.least == 5 * life::minute && second.most == life::hour && second.effects == 1);
    CHECK(rules.remarks[story->first_remark].words.count == 2);
    CHECK(LifeStories::Text("talk/1/2", "rus") == Utf8ToPage("Два"));
    CHECK(LifeStories::Text("talk/1/2", "eng") == "One, $two");
    CHECK(LifeStories::Text("talk/2/1", "pol") == "Three");
}

// Lines inside a line are where the story goes on when that line was said; what stands after it is of the others.
TEST(life_stories, a_line_leads_to_lines_of_its_own)
{
    constexpr pcstr file = R"(return { story = 1, cast = { a = {}, b = { no = { with = "a" } } }, lines = {
        { to = "b", eng = "0", does = { "tie", "a", "b", 5 } },
        {
            { who = "b", eng = "1", lines = {
                { eng = "2" },
                { { eng = "3", when = { chance = 50 }, lines = { { eng = "4" } } }, { eng = "5" } },
                { eng = "6" } } },
            { who = "b", eng = "7", ends = true },
            { eng = "8" },
        },
        { eng = "9" } } })";
    xr_vector<xr_string> faults;
    const life::Rules rules = read_all({{{}, "stories/fork.storyasset", file}}, faults);
    CHECK(faults.empty(), "%s", faults.empty() ? "" : faults[0].c_str());
    const auto line = [&](const std::string_view text) {
        return std::ranges::find_if(rules.remarks,
            [&](const life::Remark& one) { return LifeStories::Text(rules.texts[one.words.first], "eng") == text; });
    };
    // Whom each leads to when it was said, and when nobody said anything.
    const std::pair<pcstr, std::pair<pcstr, pcstr>> ways[]{{"0", {"1", "1"}}, {"1", {"2", "9"}}, {"2", {"3", "3"}},
        {"3", {"4", "6"}}, {"4", {"", ""}}, {"5", {"6", "6"}}, {"6", {"", ""}}, {"7", {"", "9"}}, {"8", {"9", "9"}},
        {"9", {"", ""}}};
    for (const auto& [from, to] : ways)
    {
        const auto it = line(from);
        CHECK(it != rules.remarks.end(), "%s", from);
        if (it == rules.remarks.end())
            continue;
        const auto leads = [&](const u8 step, const std::string_view text) {
            return text.empty() ? !step : line(text) != rules.remarks.end() && line(text)->step == step;
        };
        CHECK(leads(it->next, to.first) && leads(it->passed, to.second), "%s: %u and %u", from, it->next, it->passed);
    }
    CHECK(LifeStories::Text("fork/2.1.2.1.1/1", "eng") == "4");

    faults.clear();
    xr_string both = file;
    both.replace(both.find("eng = \"1\","), 10, "eng = \"1\", ends = true,");
    read_all({{{}, "stories/fork.storyasset", both}}, faults);
    CHECK(faults.size() == 1, "a line that ends the story and goes on");
}

// One line in the words of whoever says it: what it does is the same, and its own words are for all the others.
TEST(life_stories, a_line_has_voices)
{
    const auto file = [](const xr_string& voices) {
        return R"(return { story = 1, cast = { a = {}, b = { no = { with = "a" } } }, lines = {
            { to = "b", eng = "Hello", does = { "tie", "a", "b", 5 }, voices = { )" + voices + R"( } },
            { who = "b", eng = "Bye", when = { chance = 50 } } } })";
    };
    xr_vector<xr_string> faults;
    const life::Rules rules = read_all({{{}, "stories/voices.storyasset",
        file(R"({ as = { rank = "novice", tie = { b = 20 } }, eng = { "Hi", "Hey, $b" } },
            { when = { b = { wounded = true }, hour = {22, 5} }, eng = "Quiet" })")}}, faults);
    CHECK(faults.empty(), "%s", faults.empty() ? "" : faults[0].c_str());
    const life::Story* const story = named(rules, "voices");
    CHECK(story);
    if (!story)
        return;
    const life::Remark& line = rules.remarks[story->first_remark];
    CHECK(line.voices == 2 && line.words.count == 1 && line.effects == 1 && !line.terms);
    const auto voice = [&](const u32 i) -> const life::Voice& { return rules.voices[line.first_voice + i]; };
    CHECK(voice(0).terms == 2 && voice(0).words.count == 2 && voice(1).terms == 2 && voice(1).words.count == 1);
    const auto asks = [&](const u32 i, const u32 term) { return rules.terms[voice(i).first_term + term]; };
    // one rank is that rank alone
    CHECK(asks(0, 0).what == life::Ask::Step && !asks(0, 0).a && !asks(0, 0).least && !asks(0, 0).most);
    CHECK(asks(0, 1).what == life::Ask::Tie);
    CHECK(asks(1, 0).what == life::Ask::Wounded && asks(1, 0).a == 1);
    CHECK(LifeStories::Text(rules.texts[voice(0).words.first + 1], "eng") == "Hey, $b");
    CHECK(LifeStories::Text(rules.texts[voice(1).words.first], "eng") == "Quiet");
    const life::Remark& last = rules.remarks[story->first_remark + 1];
    CHECK(!last.voices && last.terms == 1 && rules.terms[last.first_term].what == life::Ask::Chance);

    for (const pcstr wrong : {R"({ eng = "Whose?" })", R"({ as = {}, eng = "Whose?" })", R"({ as = { rank = "novice" } })",
             R"({ as = { rank = "novice" }, to = "b", eng = "To whom?" })", R"("Hello")"})
    {
        faults.clear();
        read_all({{{}, "stories/voices.storyasset", file(wrong)}}, faults);
        CHECK(faults.size() == 1, "%s", wrong);
    }
}

// What happens again is told again; what nothing caused, and what goes on for days, is lived through once in a game.
TEST(life_stories, a_story_of_its_own_is_told_once)
{
    const auto file = [](const xr_string& head) {
        return "return { story = 1, " + head + R"(cast = { a = {}, b = { no = { with = "a" } } }, lines = {
            { to = "b", eng = "One", does = { "tie", "a", "b", 5 } } } })";
    };
    xr_vector<xr_string> faults;
    const life::Rules rules = read_all({{{}, "stories/own.storyasset", file("")},
        {{}, "stories/caused.storyasset", file("on = \"emission\", ")},
        {{}, "stories/chain.storyasset", file("on = \"emission\", long = true, ")},
        {{}, "stories/asked.storyasset", file("rest = \"9d\", ")}}, faults);
    CHECK(faults.empty(), "%s", faults.empty() ? "" : faults[0].c_str());
    const auto rest = [&](const pcstr name) {
        const life::Story* const story = named(rules, name);
        return story ? story->rest : life::Time(0);
    };
    CHECK(rest("own") == life::never && rest("chain") == life::never);
    CHECK(rest("caused") == 12 * life::hour && rest("asked") == 9 * life::day);
}

// One text for every killing: who, where and by what is put in, in the words of whoever writes.
TEST(life_stories, a_text_fits_what_happened)
{
    constexpr pcstr file = R"(return {
        story = 1, on = "killed",
        cast = { witness = { part = "saw" }, victim = {} },
        parts = {
            cry = { eng = "help!", bandit = { eng = "boys!" } },
            wounds = { eng = "blood loss.", rifle = { eng = "$player saw the bullets." } },
        },
        lines = { { eng = "$victim.first died $place, $count of them. $cry $wounds", tells = true } },
    })";
    xr_vector<xr_string> faults;
    const auto rules = std::make_shared<life::Rules>(read_all({{{}, "stories/deaths.storyasset", file}}, faults));
    CHECK(faults.empty(), "%s", faults.empty() ? "" : faults[0].c_str());
    if (rules->stories.empty())
        return;
    const auto community = [&](const std::string_view name) {
        return u8(std::ranges::find(rules->communities, name, [](const life::Community& one) {
            return std::string_view(one.name);
        }) - rules->communities.begin());
    };

    const auto state = std::make_shared<life::State>();
    state->text.push_back(0);
    const auto person = [&](const life::Serial serial, const pcstr name, const std::string_view faction) {
        life::Person one;
        one.serial = serial;
        one.marks = life::Marks::Alive;
        one.community = community(faction);
        state->people.push_back(one);
        state->pasts.emplace_back().name = u32(state->text.size());
        state->text.insert(state->text.end(), name, name + xr_strlen(name) + 1);
    };
    person(11, "Ivan Tikhiy", "stalker");
    person(12, "Oleg Fast", "bandit");
    person(13, "Petr Long", "stalker");
    state->index();

    life::Said said;
    said.number = 5;
    said.who = 11;
    said.text = rules->remarks[rules->stories[0].first_remark].words.first;
    said.amount = 3;
    said.place = 7;
    said.cast[0] = 11, said.cast[2] = 12, said.cast[3] = 13;
    LifeStories::Ear ear{.language = "eng", .player = "Marked One"};
    ear.where = [](const life::Index place, life::Index) {
        return place == 7 ? xr_string("by the mill") : xr_string();
    };
    const LifeView::World world{state, rules, std::make_shared<life::Map>()};
    const auto reads = [&](const pcstr wanted) {
        const xr_string line = LifeStories::Say(world, said, ear);
        CHECK(line == wanted, "%s", line.c_str());
    };
    reads("Petr died by the mill, 3 of them. Help! Blood loss.");
    ear.arm = [](const life::Serial who) { return who == 12 ? xr_string("rifle") : xr_string(); };
    reads("Petr died by the mill, 3 of them. Help! Marked One saw the bullets.");
    said.who = 12;
    reads("Petr died by the mill, 3 of them. Boys! Marked One saw the bullets.");
}

TEST(life_stories, scripts_and_bases_begin_stories_too)
{
    xr_vector<xr_string> faults;
    const life::Rules rules = read_all({
        {{}, "stories/again.storyasset", R"(return { story = 1, event = "work", when = { amount = {2, 9} },
            cast = { teller = {}, other = {} }, lines = { { eng = "$other has work" } } })"},
        {{}, "stories/base.storyasset", R"(return { story = 1, offer = {"goods", "nest"},
            cast = { giver = {}, teller = { within = { giver = "3h" } } },
            lines = { { who = "teller", eng = "$giver seeks people" } } })"},
        {{}, "stories/head.storyasset", R"(return { story = 1, offer = "killer",
            cast = { giver = {}, teller = {}, wanted = {} }, lines = { { who = "teller", eng = "$wanted" } } })"},
        {{}, "stories/fight.storyasset", R"(return { story = 1, call = "attacked", cast = { asker = {} },
            lines = { { { when = { by = "beast", foes = {1, 1} }, eng = "$beasts.whom_one" },
                { eng = "$faction.by" } } } })"},
    }, faults);
    CHECK(faults.empty(), "%s", faults.empty() ? "" : faults[0].c_str());
    CHECK(rules.events.size() == 1 && rules.events[0] == "work");
    const life::Story *const again = named(rules, "again"), *const base = named(rules, "base");
    const life::Story *const head = named(rules, "head"), *const fight = named(rules, "fight");
    CHECK(again && base && head && fight);
    if (!again || !base || !head || !fight)
        return;
    CHECK(again->event == 1 && again->cast == 0b1001 && !base->event);
    CHECK(base->offer == (1 << u32(life::OfferKind::Goods) | 1 << u32(life::OfferKind::Nest)));
    CHECK(rules.remarks[base->first_remark].role == 2 && head->cast == 0b1101);
    CHECK(fight->urgent && rules.remarks[fight->first_remark].terms == 2);
}

TEST(life_stories, a_module_adds_changes_and_takes_away)
{
    xr_vector<xr_string> faults;
    const xr_vector<Source> sources{
        {{}, "stories/talk.storyasset", talk},
        {{}, "stories/other.storyasset", talk},
        {"mod", "mine/own.storyasset", talk},
        {"mod", "change.storyasset", R"(return { story = 1, edit = "talk", loud = 70 })"},
        {"mod", "gone.storyasset", R"(return { story = 1, edit = "other", off = true })"},
    };
    const life::Rules rules = read_all(sources, faults);
    CHECK(faults.empty(), "%s", faults.empty() ? "" : faults[0].c_str());
    CHECK(rules.stories.size() == 2);
    CHECK(named(rules, "mod/own"));
    CHECK(!named(rules, "other"));
    const life::Story* const changed = named(rules, "talk");
    CHECK(changed && changed->loud == 70 && changed->remarks == 2);
}

TEST(life_stories, a_file_with_a_fault_is_left_out_and_named)
{
    constexpr pcstr broken[]{
        "return { story = 1 }",
        "return { story = 99, cast = { a = {} }, lines = { { rus = \"a\", eng = \"a\" } } }",
        "return { story = 1, cast = { a = {} }, lines = { { rus = \"a\", eng = \"a\" } } }", // nothing comes of it
        "return { story = 1, call = \"nothing\", cast = { a = {} }, lines = { { eng = \"a\" } } }",
        "return { story = 1, call = \"visit\", cast = { a = { corage = 5 } }, lines = { { eng = \"a\" } } }",
        "return { story = 1, call = \"visit\", cast = { a = {} }, lines = { { eng = \"$nobody\" } } }",
        "return { story = 1, call = \"visit\", cast = { a = {} }, lines = { { who = \"b\", eng = \"a\" } } }",
        "return { story = 1, call = \"visit\", cast = { a = {} }, lines = { { does = { \"tie\", \"a\" }, eng = \"a\" } "
        "} }",
        "return { story = 1, edit = \"none\", loud = 5 }",
        "return { story = 1, on = \"killed\", event = \"x\", cast = { a = {} }, "
        "lines = { { tells = true, eng = \"a\" } } }",
        "return { story = 1, call = \"visit\", cast = { a = {} }, parts = { place = { eng = \"b\" } }, "
        "lines = { { eng = \"a\" } } }",
        "return { story = 1, call = \"visit\", cast = { a = {} }, "
        "parts = { b = { rifle = { eng = \"b\" }, eng = \"c\" } }, lines = { { eng = \"$b\" } } }",
        "return { story = 1, call = \"visit\", cast = { a = { later = true } }, lines = { { eng = \"a\" } } }",
        "return { story = 1, call = \"sale\", good = \"arms\", cast = { a = {} }, lines = { { eng = \"a\" } } }",
        "return os.exit()",
    };
    for (const pcstr text : broken)
    {
        xr_vector<xr_string> faults;
        const life::Rules rules =
            read_all({{{}, "stories/broken.storyasset", text}, {{}, "stories/talk.storyasset", talk}}, faults);
        CHECK(rules.stories.size() == 1 && named(rules, "talk"), "%s", text);
        CHECK(faults.size() == 1 && faults[0].find("broken") != xr_string::npos, "%s", text);
    }
}
