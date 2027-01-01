// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Who is free and who is not (docs/dead-air/LIFE.md, 5): the class of freedom follows from what
// a person has, and never from a list of names. A module that never heard of the life gets the same answers as the
// game.
#include "xrGame/StdAfx.h"

#include "xrGame/base/ai_space.h"
#include "xrGame/base/character_definitions.h"
#include "xrGame/base/factions.h"
#include "xrGame/base/object_factory.h"
#include "xrGame/alife/life_evidence.h"
#include "xrGame/alife/xrServer_Objects_ALife_Monsters.h"

#include "life_worlds.h"
#include "xrLife/Names.h"

#include <format>

namespace
{
using worlds::Freedom;
using worlds::Index;
using worlds::Rules;
namespace Evidence = life::fact::Evidence;

// ---- the table of LIFE.md, 5 ----------------------------------------------------------------------------------------

struct Says // the first row that holds decides
{
    u32 evidence;
    Freedom freedom;
};
constexpr Says table[]{
    {Evidence::SaysFixed, Freedom::Fixed},
    {Evidence::SaysTethered, Freedom::Tethered},
    {Evidence::SaysHousehold, Freedom::Household},
    {Evidence::SaysFree, Freedom::Free},
    {Evidence::Lame, Freedom::Fixed},
    {Evidence::Serves, Freedom::Fixed},
    {Evidence::Told, Freedom::Tethered},
    {Evidence::Leads, Freedom::Tethered},
    {Evidence::Placed, Freedom::Household},
};

Freedom meant(const u32 evidence, const bool household)
{
    for (const Says& row : table)
        if (evidence & row.evidence)
            return row.freedom;
    return household ? Freedom::Household : Freedom::Free;
}

std::string words_of(const u32 evidence)
{
    constexpr pcstr words[]{"says_fixed", "says_tethered", "says_household", "says_free", "lame", "serves", "told",
        "leads", "placed", "radio", "may_die", "may_not_die", "science", "newborn"};
    std::string text;
    for (size_t i = 0; i < std::size(words); ++i)
        if (evidence >> i & 1)
            text += (text.empty() ? "" : " ") + std::string(words[i]);
    return text;
}

// ---- a module -------------------------------------------------------------------------------------------------------

constexpr char common[] = R"(
[script]
current_server_entity_version = 9
[story_ids]
[spawn_story_ids]
[monsters_common]
stay_after_death_time_interval = 600
[qa_bruised]
burn_immunity = 1
[qa_ground]
0 = 255,255,255,255
[qa_person]
class = AI_STL
$spawn = qa
visual = a_visual
money = 100
max_item_mass = 50
character_profile = qa_wanderer
ef_creature_type = 1
ef_weapon_type = 1
ef_detector_type = 1
going_speed = 1
current_level_going_speed = 1
terrain = qa_ground
smart_terrain_choose_interval = 00:15:00
MaxHealthValue = 100
immunities_sect = qa_bruised
retreat_threshold = 0.5
eye_range = 50
rank = 1
health_value = 1
hit_power = 0.5
hit_type = burn
[profiles]
specific_characters_files = qa_characters
files = qa_profiles
[qa_trader]:qa_person
custom_data = qa\trader.ltx
[qa_mechanic]:qa_person
character_profile = qa_mechanic
[qa_wanderer]:qa_person
[qa_of_a_story]:qa_person
custom_data = qa\story.ltx
[qa_let_go]:qa_person
custom_data = qa\story.ltx
life_class = free
[qa_asked_for]:qa_person
[qa_served_by_a_job]:qa_person
[qa_unharmed_person]:qa_person
immunities_sect = qa_unharmed
[qa_described]:qa_person
life_class = household
life_may_die = true
life_succession = qa_heirs
[qa_squad]:qa_person
class = ON_OFF_G
faction = qa_people_of_a_module
npc = qa_wanderer
[qa_garrison]:qa_squad
story_id = qa_garrison_id
[qa_garrison_of_a_story]:qa_squad
story_id = qa_garrison_of_a_story_id
[qa_squad_of_a_task]:qa_squad
story_id = qa_squad_of_a_task_id
[qa_squad_of_a_list]:qa_squad
story_id = qa_squad_of_a_list_id
[qa_squad_of_a_death]:qa_squad
on_death = {+qa_known} qa_happens
)";

constexpr pcstr community = "qa_people_of_a_module";

void write(const std::filesystem::path& path, const std::string& text)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

// A value of the rows that ship, as the module would read it there.
std::string said_of(const std::string& section, const std::string& key)
{
    std::string found;
    worlds::each_line(worlds::shipped_text(), [&](const std::string& in, const std::string& line) {
        if (in == section && worlds::key_of(line) == key)
            found = line.substr(line.find('=') + 1, line.find(';') - line.find('=') - 1);
    });
    return found;
}

struct Service // a calling that serves the player and is known by a mark on the map
{
    std::string calling, mark;
};
Service service()
{
    Service found;
    worlds::each_line(worlds::shipped_text(), [&](const std::string& section, const std::string& line) {
        constexpr std::string_view head = "life_calling_";
        if (!found.mark.empty() || !section.starts_with(head) || worlds::key_of(line) != "marks")
            return;
        const std::vector<std::string> marks = worlds::items_of(line.substr(line.find('=') + 1));
        if (!marks.empty() && worlds::items_of(said_of(section, "service")) == std::vector<std::string>{"yes"})
            found = {section.substr(head.size()), marks.front()};
    });
    return found;
}

const std::shared_ptr<const Rules>& module_rules()
{
    static const std::shared_ptr<const Rules> rules = [] {
        const std::filesystem::path configs = tests::scratch_path() / "gamedata/configs";
        const std::string mark = service().mark;
        write(configs / "qa/trader.ltx", std::format("[logic]\ntrade = qa\\goods.ltx\nlevel_spot = {}\n", mark));
        write(configs / "qa/story.ltx", "[story_object]\nstory_id = qa_somebody\n");
        write(configs / "qa/lists.ltx", "[logic@qa_asks]\non_info = {=qa_is_there(qa_asked_for)} walker@qa\n"
            "[qa_jobs@counter]\nsuitable = {=qa_is_named(qa_served_by_a_job)} true\ntrade = qa\\goods.ltx\n"
            "[qa_births]\nspawn_num = {=qa_is_there(qa_wanderer) =!squad_exist(qa_garrison_id)} 0, 1\n"
            "[qa_posts]\nsuitable = {=target_squad_name(qa_garrison_id) !surge_started} true\n"
            "[qa_posts_of_a_story]\nsuitable = {=target_squad_name(qa_garrison_of_a_story_id) -qa_known} true\n"
            "[qa_sees]\non_info = {=squad_exist(qa_squad_of_a_list_id)} walker@qa\n");
        write(tests::scratch_path() / "gamedata/scripts/qa_task.script",
            "-- 'qa_garrison_id'\nfunction is_open() return squad_exist(nil, nil, {\"qa_squad_of_a_task_id\"}) end\n");
        constexpr pcstr person = "<specific_character id=\"{0}\" no_random=\"1\">\n<name>{0}</name>\n"
            "<class>{0}</class>\n<community>{1}</community>\n<rank>2000</rank>\n<reputation>0</reputation>\n"
            "<mechanic_mode>{2}</mechanic_mode>\n</specific_character>\n";
        std::string characters, profiles;
        for (const int mechanic : {0, 1})
        {
            const std::string id = mechanic ? "qa_mechanic" : "qa_wanderer";
            characters += std::vformat(person, std::make_format_args(id, community, mechanic));
            profiles += std::format("<character id=\"{0}\">\n<class>{0}</class>\n"
                "<specific_character>{0}</specific_character>\n</character>\n", id);
        }
        constexpr pcstr file = "<?xml version=\"1.0\" encoding=\"windows-1251\"?>\n<xml>\n{}</xml>\n";
        write(configs / "gameplay/qa_characters.xml", std::vformat(file, std::make_format_args(characters)));
        write(configs / "gameplay/qa_profiles.xml", std::vformat(file, std::make_format_args(profiles)));

        tests::make_evaluation_functions();
        tests::start_file_system();
        g_object_factory = xr_new<CObjectFactory>();
        xr_vector<xr_string> communities;
        std::string relations = "[game_relations]\ncommunities = ";
        for (const life::Community& row : worlds::described_rows().rules->communities)
            communities.push_back(row.name);
        communities.emplace_back(community);
        for (const xr_string& name : communities)
            relations += std::format("{}{}, 0", &name == communities.data() ? "" : ", ", name.c_str());
        relations += "\nrating = novice, 499, experienced, 4999, veteran, 10499, master\nreputation = terrible, 0, great\n[qa_unharmed]\n";
        for (u32 i = 0; i < u32(ALife::eHitTypeMax); ++i)
            relations += std::format("{}_immunity = 0\n", ALife::g_cafHitType2String(ALife::EHitType(i)));
        tests::set_settings(worlds::shipped_text() + common + relations);
        // (Its start sorts the classes of the factory anew.)
        ai();
        read_factions();
        read_characters();
        LifeEvidence::Learn({&LifeRules::FamilyOf, &LifeRules::CommunityOf, &LifeRules::SquadKindOf,
            &LifeRules::CallingOf, &LifeRules::SourceAt, &LifeRules::RegionOf, &LifeRules::IsNeutral,
            &LifeRules::NeverFalls, &LifeRules::IsRadio});
        xr_vector<xr_string> faults;
        return LifeRules::Read(*pSettings, communities, faults);
    }();
    return rules;
}

const life::Map& nowhere()
{
    static const std::unique_ptr<const life::Map> map = [] {
        auto made = std::make_unique<life::Map>();
        life::Alone alone;
        made->finish(alone);
        return made;
    }();
    return *map;
}

life::fact::PersonHere evidence_of(const Rules& rules, const pcstr section, const std::string& own = {})
{
    CSE_ALifeHumanStalker person(section);
    if (!own.empty())
        person.m_ini_string = own.c_str();
    return LifeEvidence::Person(rules, nowhere(), person);
}

Freedom freedom_of(const life::fact::PersonHere& here) { return life::people::freedom(here.evidence, false); }
} // namespace

TEST(life_people, the_table_of_evidence)
{
    static_assert(Evidence::Newborn == 1 << 13);
    for (u32 evidence = 0; evidence < 1u << 14; ++evidence)
        for (const bool household : {false, true})
            CHECK(life::people::freedom(u16(evidence), household) == meant(evidence, household), "%s%s",
                words_of(evidence).c_str(), household ? ", of a household" : "");
}

TEST(life_people, a_trader_of_a_module)
{
    const Rules& rules = *module_rules();
    const life::fact::PersonHere here = evidence_of(rules, "qa_trader");
    CHECK(here.evidence & Evidence::Serves && freedom_of(here) == Freedom::Fixed, "%s",
        words_of(here.evidence).c_str());
    CHECK(here.community == rules.community_named(community) && here.community != life::none8, "he has no community");
    CHECK(here.calling < rules.callings.size() && rules.callings[here.calling].name == service().calling.c_str(),
        "his calling is not that of his mark on the map");
    CHECK(rules.callings[std::min<size_t>(here.calling, rules.callings.size() - 1)].service);
    CHECK(here.section && here.rank == 2000 && here.health == 100 && !here.online);
    CHECK(!rules.communities[here.community].known, "nobody has described his faction");
}

TEST(life_people, others_of_a_module)
{
    const Rules& rules = *module_rules();
    struct Case
    {
        pcstr section;
        u32 evidence;
        Freedom freedom;
    };
    constexpr Case cases[]{
        {"qa_wanderer", 0, Freedom::Free},
        {"qa_mechanic", Evidence::Serves, Freedom::Fixed},
        {"qa_of_a_story", Evidence::Told, Freedom::Tethered},
        {"qa_let_go", Evidence::Told | Evidence::SaysFree, Freedom::Free},
        {"qa_asked_for", Evidence::Told, Freedom::Tethered},
        {"qa_served_by_a_job", Evidence::Told | Evidence::Serves, Freedom::Fixed},
        {"qa_unharmed_person", Evidence::MayNotDie, Freedom::Free},
        {"qa_described", Evidence::SaysHousehold | Evidence::MayDie, Freedom::Household},
    };
    for (const Case& one : cases)
    {
        const life::fact::PersonHere here = evidence_of(rules, one.section);
        CHECK(here.evidence == one.evidence, "%s: %s instead of %s", one.section, words_of(here.evidence).c_str(),
            words_of(one.evidence).c_str());
        CHECK(freedom_of(here) == one.freedom, "%s: the class %u", one.section, u32(freedom_of(here)));
    }
    CHECK(evidence_of(rules, "qa_described").succession == "qa_heirs");
}

// A garrison that only its own births ask about is no story.
TEST(life_people, squads_of_a_module)
{
    const Rules& rules = *module_rules();
    constexpr std::pair<pcstr, bool> cases[]{{"qa_squad", false}, {"qa_garrison", false},
        {"qa_garrison_of_a_story", true}, {"qa_squad_of_a_task", true}, {"qa_squad_of_a_list", true},
        {"qa_squad_of_a_death", true}};
    for (const auto& [section, asked] : cases)
    {
        CSE_ALifeOnlineOfflineGroup squad(section);
        squad.init();
        const life::fact::SquadHere here = LifeEvidence::Squad(rules, nowhere(), squad);
        CHECK(!!(here.flags & life::Flags::Asked) == asked, "%s", section);
    }
}

// The keys an author may write into the object itself.
TEST(life_people, words_of_an_author)
{
    const Rules& rules = *module_rules();
    const std::string radio = worlds::items_of(said_of("life", "radio_things")).front();
    const life::fact::PersonHere here = evidence_of(rules, "qa_wanderer",
        std::format("[life]\nlife_class = tethered\nlife_calling = {}\nlife_traits = {} 40, {} -20\n",
            service().calling, life::names::traits[0], life::names::traits[2]));
    CHECK(here.evidence == Evidence::SaysTethered && freedom_of(here) == Freedom::Tethered, "%s",
        words_of(here.evidence).c_str());
    CHECK(here.calling < rules.callings.size() && rules.callings[here.calling].name == service().calling.c_str());
    CHECK(here.said_traits == 0b101 && here.traits[0] == 40 && here.traits[2] == -20);
    CHECK(!radio.empty() && LifeRules::IsRadio(*pSettings, radio.c_str()));
}

// What is known of a person decides in the core too, and nobody who is protected dies by himself.
TEST(life_people, in_the_world)
{
    static const worlds::Ground ground = worlds::ground_of(worlds::invented_rows());
    life::Alone alone;
    worlds::Game game(ground, {.seed = 51}, alone);
    const std::shared_ptr<const life::State> first = game.state;
    u32 of_class[4]{};
    for (const life::Fact& told : game.started)
    {
        const auto* const here = std::get_if<life::fact::PersonHere>(&told.what);
        const Index i = here ? first->person_of(here->object) : life::none;
        if (!here)
            continue;
        CHECK(i != life::none, "person %u was not taken over", u32(here->object));
        if (i == life::none)
            continue;
        const life::Person& person = first->people[i];
        const bool household = person.company != life::none &&
            first->companies[person.company].flags & life::Flags::Household;
        ++of_class[size_t(person.freedom)];
        CHECK(person.freedom == meant(here->evidence, household), "person %u: %s", u32(here->object),
            words_of(here->evidence).c_str());
    }
    CHECK(of_class[size_t(Freedom::Fixed)] && of_class[size_t(Freedom::Tethered)] && of_class[size_t(Freedom::Free)],
        "%u are fixed, %u tethered, %u free", of_class[3], of_class[2], of_class[0]);

    game.live(20 * life::day);
    for (size_t i = 0; i < first->people.size(); ++i)
    {
        const life::Person& person = first->people[i];
        const u16 evidence = first->pasts[i].evidence;
        const bool harmless = evidence & Evidence::MayNotDie ||
            (person.freedom >= Freedom::Tethered && !(evidence & Evidence::MayDie));
        CHECK(!person.alive() || !harmless || game.state->person(person.serial) != life::none,
            "person %u, whom nothing may kill, is gone", person.serial);
    }
}

// Everybody the installed game can make, against the table that was reviewed.
TEST(life_people_installed, the_whole_population)
{
    if (!tests::game_folder())
        return tests::skip("needs --game");
    tests::make_evaluation_functions();
    if (!tests::mount_game())
        return tests::skip("needs an installed game");
    tests::read_settings();
    if (!pSettings->section_exist("life"))
        return tests::skip("the installed game has no rows of the life yet");
    g_object_factory = xr_new<CObjectFactory>();
    ai();
    read_factions();
    read_characters();
    LifeEvidence::Learn({&LifeRules::FamilyOf, &LifeRules::CommunityOf, &LifeRules::SquadKindOf, &LifeRules::CallingOf,
        &LifeRules::SourceAt, &LifeRules::RegionOf, &LifeRules::IsNeutral, &LifeRules::NeverFalls,
        &LifeRules::IsRadio});
    const std::shared_ptr<const Rules> rules = LifeRules::Read();

    std::string text;
    u32 of_class[4]{}, all = 0;
    for (const CInifile::Sect* const section : std::as_const(*pSettings).sections())
    {
        const pcstr name = section->Name.c_str();
        if (!pSettings->line_exist(name, "character_profile") || !pSettings->line_exist(name, "class") ||
            !pSettings->line_exist(name, "$spawn"))
            continue;
        const pcstr of = pSettings->r_string(name, "class");
        if (!of || strncmp(of, "AI_STL", 6))
            continue;
        ::Random.seed(1); // (his character may be drawn)
        const life::fact::PersonHere here = evidence_of(*rules, name);
        const Freedom freedom = freedom_of(here);
        CHECK(freedom == meant(here.evidence, false), "%s", name);
        ++of_class[size_t(freedom)];
        ++all;
        constexpr pcstr classes[]{"free", "household", "tethered", "fixed"};
        text += std::format("{}\t{} {} {}\n", name, classes[size_t(freedom)],
            here.calling < rules->callings.size() ? rules->callings[here.calling].name.c_str() : "-",
            words_of(here.evidence));
    }
    CHECK(all && of_class[size_t(Freedom::Free)] && of_class[size_t(Freedom::Fixed)] &&
        of_class[size_t(Freedom::Tethered)], "of %u people %u are free, %u tethered, %u fixed", all, of_class[0],
        of_class[2], of_class[3]);
    const std::filesystem::path recorded = std::filesystem::path(tests::golden_folder()) / "life/people.txt";
    if (!tests::recording() && !std::filesystem::exists(recorded))
        return tests::skip("golden/life/people.txt is not recorded yet");
    tests::golden_list("life/people.txt", text);
}
