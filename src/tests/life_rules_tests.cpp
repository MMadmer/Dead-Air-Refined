// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The rows of the life (docs/dead-air/MODDING.md): every row that ships is read without a fault, a
// value that is no good is said once and changes nothing, and whoever no row knows lives by the row of all the others.
#include "xrCore/xrCore.h"

#include "check.h"

#include "run/life_rules.h"
#include "xrLife/Names.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <numeric>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace
{
using life::EntryKind;
using life::May;
using life::none8;
using life::OutingKind;
using life::PairKind;
using life::Rules;

const std::filesystem::path shipped_data =
    std::filesystem::path(GRIZZLY_TESTS_FOLDER) / "../../packaging/dead-air-x64/compatibility/gamedata/configs";

std::string whole_file(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

struct Settings
{
    explicit Settings(const std::string& rows)
        : text(rows + '\n' + whole_file(shipped_data / "engine/life_measures.ltx")), reader(text.data(), text.size()), ini(&reader)
    {
    }
    std::string text;
    IReader reader;
    CInifile ini;
};

struct Reading
{
    std::shared_ptr<const Rules> rules;
    xr_vector<xr_string> faults;
};

Reading reading_of(const CInifile& ini, const xr_vector<xr_string>& communities)
{
    Reading reading;
    reading.rules = LifeRules::Read(ini, communities, reading.faults);
    return reading;
}

Reading reading_of(const std::string& rows, const xr_vector<xr_string>& communities)
{
    const Settings settings(rows);
    return reading_of(settings.ini, communities);
}

void without_faults(const Reading& reading, const char* const what)
{
    for (const xr_string& fault : reading.faults)
        CHECK(fault.empty(), "%s: %s", what, fault.c_str());
}

// What the sections of a table are named after, but for the one that fills the others.
xr_vector<xr_string> names_of(const CInifile& ini, const std::string_view table)
{
    xr_vector<xr_string> names;
    for (const CInifile::Sect* const section : ini.sections())
    {
        const std::string_view name = section->Name.c_str();
        if (name.starts_with(table) && name.substr(table.size()) != "default")
            names.emplace_back(name.substr(table.size()));
    }
    return names;
}

// The steps of rank begin where the ranks of the game do, and the life has an enemy where the game has one.
std::string shipped_rows()
{
    std::string rows = whole_file(shipped_data / "dead_air_x64_life.ltx");
    CHECK(!rows.empty(), "the shipped rows are not there");
    return rows + "\r\n[game_relations]\r\nrating = novice, 10, experienced, 20, seasoned, 25, veteran, 30, master\r\n"
                  "attitude_neutal_threshold = -700\r\n";
}

// Every hour of a day has something to do.
void days_are_full(const Rules& rules)
{
    for (const life::DayTable& table : rules.days)
        for (u32 hour = 0; hour < 24; ++hour)
        {
            const life::DayTable::Band& band = table.at(hour);
            const s64 weights = std::accumulate(std::begin(band.weights), std::end(band.weights), s64(0));
            CHECK(weights > 0, "%s has nothing to do at %u", table.name.c_str(), hour);
        }
}

// ---- invented rows --------------------------------------------------------------------------------------------------

const xr_vector<xr_string> three{"herons", "millers", "ferrymen"};

const std::string invented = R"([communities_relations]
herons = 0, -2000, 500
millers = -2000, 0, 100
ferrymen = 500, 100, 0

[life]
[life_faction_default]
[life_faction_herons]
[life_faction_millers]
[life_faction_ferrymen]
[life_pair_default]
drift = 300
[life_pair_herons_millers]
[life_squad_party]
[life_rank]
[life_calling_ferry]
[life_day_other]
0-12 = rests:1
12-24 = fishes:1
[life_day_usual]
0-24 = rests:1, outing:0.5
[life_activity_fishes]
[life_activity_rests]
[life_outing_fair]
kind = trade
[life_outing_visits]
kind = visit
[life_dream_house]
[life_origin_debts]
[life_family_default]
[life_family_hares]
[life_family_owls]
[life_hazard_hail]
[life_zone]
[life_curve_wane]
points = 0:1, 10:0.5
[life_curve_wave]
[life_region_hills]
[life_goods_bread]
[life_news]
)";

std::string with_lines(const std::string& rows, const std::string& section, const std::string& lines)
{
    const std::string head = "[" + section + "]\n";
    const size_t at = rows.find(head);
    CHECK(at != std::string::npos, "there is no %s", head.c_str());
    std::string changed = rows;
    return at == std::string::npos ? changed : changed.insert(at + head.size(), lines + "\n");
}

struct Slip
{
    const char* section;
    const char* key;
    const char* good;
    const char* bad;
    s64 (*value)(const Rules& rules);
};

// A key of every kind of value there is. (Rows of a table lie by their names: fishes, rests; fair, visits.)
constexpr Slip slips[]{
    {"life", "pace", "0.5", "fast", [](const Rules& r) { return s64(r.limit.pace); }},
    {"life", "tension_day", "-0.07", "0,07", [](const Rules& r) { return s64(r.limit.tension_day); }},
    {"life", "truce", "3d", "3w", [](const Rules& r) { return s64(r.limit.truce); }},
    {"life", "air_talks", "9", "-1", [](const Rules& r) { return s64(r.limit.air_talks); }},
    {"life", "air_enemies", "yes", "perhaps", [](const Rules& r) { return s64(r.limit.air_enemies); }},
    {"life", "manners", "yes", "2", [](const Rules& r) { return s64(r.limit.manners); }},
    {"life", "caravan_people", "7", "0", [](const Rules& r) { return s64(r.limit.caravan_people); }},
    {"life", "needs", "food:5h", "thirst:5h", [](const Rules& r) { return s64(r.needs_period[1]); }},
    {"life_faction_herons", "reach", "level", "moon", [](const Rules& r) { return s64(r.communities[0].reach); }},
    {"life_faction_herons", "council", "base", "3", [](const Rules& r) { return s64(r.communities[0].council); }},
    {"life_faction_herons", "lamps", "no", "perhaps", [](const Rules& r) { return s64(r.communities[0].lamps); }},
    {"life_faction_herons", "breaks_at", "0.6", "", [](const Rules& r) { return s64(r.communities[0].breaks_at); }},
    {"life_faction_herons", "people", "2-4", "4-2", [](const Rules& r) { return s64(r.communities[0].least); }},
    {"life_faction_herons", "day", "usual", "feast", [](const Rules& r) { return s64(r.communities[0].day); }},
    {"life_faction_herons", "callings", "ferry:5", "ferry:many",
        [](const Rules& r) { return s64(r.communities[0].callings[0]); }},
    {"life_faction_herons", "acts", "fair:never", "fair:sometimes",
        [](const Rules& r) { return s64(r.communities[0].acts[0]); }},
    {"life_faction_herons", "population", "wane", "wax",
        [](const Rules& r) { return s64(r.communities[0].population.count); }},
    {"life_faction_herons", "outposts", "0:1, 8:0.2", "8:0.2, 0:1",
        [](const Rules& r) { return s64(r.communities[0].outposts.count); }},
    {"life_faction_herons", "turns_into", "millers", "nobody",
        [](const Rules& r) { return s64(r.communities[0].turns_into); }},
    {"life_pair_herons_millers", "kind", "blood", "friends", [](const Rules& r) { return s64(r.pair(0, 1).kind); }},
    {"life_pair_herons_millers", "least", "-3000", "-9000", [](const Rules& r) { return s64(r.pair(1, 0).least); }},
    {"life_pair_default", "may_cross", "yes", "maybe", [](const Rules& r) { return s64(r.pair(0, 2).may_cross); }},
    {"life_pair_default", "enmity", "0.35", "old", [](const Rules& r) { return s64(r.pair(0, 2).enmity); }},
    {"life_squad_party", "least", "2", "two", [](const Rules& r) { return s64(r.squads[0].least); }},
    {"life_squad_party", "snipers", "yes", "2", [](const Rules& r) { return s64(r.squads[0].snipers); }},
    {"life_rank", "from", "0, 10, 20, 30", "0, 10, 20", [](const Rules& r) { return s64(r.steps[3].from); }},
    {"life_rank", "alone", "0.1, 0.2, 0.3, 0.4", "0.1, 0.2, 0.3, 4",
        [](const Rules& r) { return s64(r.steps[3].alone); }},
    {"life_rank", "leads", "no, no, no, no", "no, no, no, no, no",
        [](const Rules& r) { return s64(r.steps[3].leads); }},
    {"life_rank", "acts_2", "visits:asked", "stays:asked", [](const Rules& r) { return s64(r.steps[1].acts[1]); }},
    {"life_calling_ferry", "steps", "2-3", "0-3", [](const Rules& r) { return s64(r.callings[0].least_step); }},
    {"life_calling_ferry", "outings", "default:0", "default:none",
        [](const Rules& r) { return s64(r.callings[0].outings[0]); }},
    {"life_calling_ferry", "day", "usual", "feast", [](const Rules& r) { return s64(r.callings[0].day); }},
    {"life_activity_rests", "stay", "10m-20m", "20m-10m", [](const Rules& r) { return s64(r.activities[1].least); }},
    {"life_activity_rests", "hours", "6-11, 18-22", "6-11, 18-25",
        [](const Rules& r) { return s64(r.activities[1].hours); }},
    {"life_activity_rests", "show", "sits", "dances", [](const Rules& r) { return s64(r.activities[1].show); }},
    {"life_activity_rests", "traits", "company:0.2", "wit:0.2",
        [](const Rules& r) { return s64(r.activities[1].traits[3]); }},
    {"life_outing_visits", "weight", "1.5", "heavy", [](const Rules& r) { return s64(r.outings[1].weight); }},
    {"life_outing_visits", "pay", "100", "1.5", [](const Rules& r) { return s64(r.outings[1].pay); }},
    {"life_outing_visits", "meets", "rest:0.5", "rest", [](const Rules& r) { return s64(r.outings[1].meets[0]); }},
    {"life_outing_visits", "who", "herons:never", "herons:rarely",
        [](const Rules& r) { return s64(r.communities[0].acts[1]); }},
    {"life_dream_house", "aim", "debt", "moon", [](const Rules& r) { return s64(r.dreams[0].aim); }},
    {"life_dream_house", "amount", "5", "five", [](const Rules& r) { return s64(r.dreams[0].amount); }},
    {"life_origin_debts", "traits", "greed:20", "greed:200",
        [](const Rules& r) { return s64(r.origins[0].traits[1]); }},
    {"life_family_hares", "range", "100", "20000", [](const Rules& r) { return s64(r.families[0].range); }},
    {"life_family_hares", "courage", "-0.5", "-half", [](const Rules& r) { return s64(r.families[0].courage); }},
    {"life_family_hares", "hungry_after", "2h", "-2h", [](const Rules& r) { return s64(r.families[0].hungry_after); }},
    {"life_family_hares", "least_hardness", "0.5", "1.5",
        [](const Rules& r) { return s64(r.families[0].least_hardness); }},
    {"life_family_owls", "order", "1", "first", [](const Rules& r) { return s64(r.families[0].name == "owls"); }},
    {"life_hazard_hail", "harm", "0.2", "20%", [](const Rules& r) { return s64(r.hazards[0].harm); }},
    {"life_hazard_hail", "most_turned", "3", "300", [](const Rules& r) { return s64(r.hazards[0].most_turned); }},
    {"life_zone", "mark_half", "5d", "5 days", [](const Rules& r) { return s64(r.zone.mark_half); }},
    {"life_zone", "ceiling_days", "80", "0", [](const Rules& r) { return s64(r.zone.ceiling_days); }},
    {"life_curve_wave", "points", "0:1, 5:2", "0:1, 5",
        [](const Rules& r) { return s64(r.zone.curves[life::Curves::Wave].count); }},
    {"life_goods_bread", "a_day", "1.25", "1.2.5", [](const Rules& r) { return s64(r.goods[0].a_day); }},
    {"life_goods_bread", "artefact", "yes", "it is", [](const Rules& r) { return s64(r.goods[0].artefact); }},
    {"life_news", "killed", "weight:40", "weight:400",
        [](const Rules& r) { return s64(r.news[size_t(EntryKind::Killed)].weight); }},
    {"life_faction_herons", "cries", "no", "loud", [](const Rules& r) { return s64(r.communities[0].cries); }},
};
} // namespace

// ---- what ships -----------------------------------------------------------------------------------------------------

TEST(life_rules, the_shipped_rows_are_read_without_a_fault)
{
    const Settings shipped(shipped_rows());
    const xr_vector<xr_string> communities = names_of(shipped.ini, "life_faction_");
    CHECK(communities.size() > 10, "%zu communities", communities.size());
    const Reading reading = reading_of(shipped.ini, communities);
    without_faults(reading, "dead_air_x64_life.ltx");
    const Rules& r = *reading.rules;

    const auto table = [&](const char* const name, const auto& rows) {
        const xr_vector<xr_string> names = names_of(shipped.ini, name);
        CHECK(!names.empty() && rows.size() == names.size(), "%s: %zu rows of %zu", name, rows.size(), names.size());
        for (const auto& row : rows)
            CHECK(std::ranges::find(names, row.name) != names.end(), "%s%s", name, row.name.c_str());
    };
    table("life_faction_", r.communities);
    table("life_squad_", r.squads);
    table("life_calling_", r.callings);
    table("life_day_", r.days);
    table("life_activity_", r.activities);
    table("life_outing_", r.outings);
    table("life_dream_", r.dreams);
    table("life_origin_", r.origins);
    table("life_family_", r.families);
    table("life_hazard_", r.hazards);
    table("life_goods_", r.goods);
    for (const life::Community& community : r.communities)
    {
        CHECK(community.known, "%s", community.name.c_str());
        CHECK(community.population.count && community.outposts.count, "%s", community.name.c_str());
        CHECK(community.day < r.days.size(), "%s", community.name.c_str());
    }
}

TEST(life_rules, the_shipped_rows_leave_no_gap)
{
    const Settings shipped(shipped_rows());
    const Reading reading = reading_of(shipped.ini, names_of(shipped.ini, "life_faction_"));
    const Rules& r = *reading.rules;
    days_are_full(r);

    CHECK(r.steps.size() == life::Limits::steps && r.steps[0].from == 0);
    for (size_t i = 1; i < r.steps.size(); ++i)
        CHECK(r.steps[i].from > r.steps[i - 1].from + 1, "step %zu", i);
    CHECK(r.steps[1].from == 10 && r.steps[2].from == 25 && r.steps[3].from == 30, "the ranks of the game");
    CHECK(r.limit.hostile_below == -700, "the border of the game");
    // Any number of rows may be a Go; of every other kind the core asks for one.
    for (u32 kind = u32(OutingKind::Trade); kind <= u32(OutingKind::Study); ++kind)
        CHECK(r.outing(OutingKind(kind)) != none8, "outing %u", kind);
    CHECK(r.goods.size() == std::size(life::names::goods));
    for (size_t i = 0; i < r.goods.size(); ++i)
        CHECK(r.goods[i].name == life::names::goods[i], "%s lies at %zu", r.goods[i].name.c_str(), i);
    CHECK(std::ranges::count(r.hazards, true, &life::Hazard::emission) == 1);
    for (u32 i = 0; i < life::Curves::Count; ++i)
        CHECK(r.zone.curves[i].count > 1, "curve %u", i);
    for (size_t kind = 1; kind < r.news.size(); ++kind)
        CHECK(r.news[kind].weight > 0, "%s", life::names::entries[kind]);
    for (const life::Activity& activity : r.activities)
        CHECK(activity.seats != 0, "%s is done nowhere", activity.name.c_str());

    const size_t count = r.communities.size();
    CHECK(r.pairs.size() == count * count);
    for (size_t a = 0; a < count; ++a)
        for (size_t b = 0; b < count; ++b)
        {
            const life::Pair& pair = r.pair(u8(a), u8(b));
            CHECK((a == b) == (pair.kind == PairKind::Own) && pair.least <= pair.most, "%s and %s",
                r.communities[a].name.c_str(), r.communities[b].name.c_str());
        }
}

TEST(life_rules, what_the_shipped_rows_say_is_in_both_languages)
{
    const Settings shipped(shipped_rows());
    const Reading reading = reading_of(shipped.ini, names_of(shipped.ini, "life_faction_"));
    for (const char* const language : {"rus", "eng"})
    {
        std::set<std::string> known;
        for (const auto& entry : std::filesystem::directory_iterator(shipped_data / "text" / language))
        {
            const std::string text = whole_file(entry.path()), head = "<string id=\"";
            for (size_t at = text.find(head); at != std::string::npos; at = text.find(head, at + 1))
                known.insert(text.substr(at + head.size(), text.find('"', at + head.size()) - at - head.size()));
        }
        for (const xr_string& text : reading.rules->texts)
            CHECK(text.empty() || known.contains(text.c_str()), "%s: %s", language, text.c_str());
    }
}

// ---- what is written badly ------------------------------------------------------------------------------------------

TEST(life_rules, a_bad_value_is_said_once_and_the_default_stands)
{
    const Reading usual = reading_of(invented, three);
    without_faults(usual, "the invented rows");
    for (const Slip& slip : slips)
    {
        const std::string head = std::string("[") + slip.section + "] " + slip.key + " = ";
        const auto with_value = [&](const char* const value) {
            return reading_of(with_lines(invented, slip.section, std::string(slip.key) + " = " + value), three);
        };
        const s64 before = slip.value(*usual.rules);
        const Reading good = with_value(slip.good), bad = with_value(slip.bad);
        without_faults(good, head.c_str());
        CHECK(slip.value(*good.rules) != before, "%s%s is not read", head.c_str(), slip.good);
        CHECK(slip.value(*bad.rules) == before, "%s%s gives %lld and not %lld", head.c_str(), slip.bad,
            static_cast<long long>(slip.value(*bad.rules)), static_cast<long long>(before));
        CHECK(bad.faults.size() == 1, "%s%s: %zu faults", head.c_str(), slip.bad, bad.faults.size());
        if (!bad.faults.empty())
            CHECK(bad.faults.front().starts_with(head.c_str()), "%s%s: %s", head.c_str(), slip.bad,
                bad.faults.front().c_str());
    }
}

TEST(life_rules, one_bad_word_leaves_the_rest_of_its_list)
{
    const auto one_fault = [](const Reading& reading, const char* const words) {
        CHECK(reading.faults.size() == 1, "%zu faults of %s", reading.faults.size(), words);
        if (!reading.faults.empty())
            CHECK(std::strstr(reading.faults.front().c_str(), words), "%s", reading.faults.front().c_str());
    };
    const Reading seats = reading_of(with_lines(invented, "life_activity_rests", "seats = bed, hammock, fire"), three);
    one_fault(seats, "hammock");
    CHECK(seats.rules->activities[1].seats == (1u << u32(life::SeatKind::Bed) | 1u << u32(life::SeatKind::Fire)));

    const Reading joins = reading_of(with_lines(invented, "life_faction_herons", "joins = strangers, ferrymen"), three);
    one_fault(joins, "strangers");
    CHECK(joins.rules->communities[0].joins == life::community_bit(2));

    const Reading meets =
        reading_of(with_lines(invented, "life_outing_visits", "meets = rest:0.5, food:some, pay:1"), three);
    one_fault(meets, "food:some");
    const auto& met = meets.rules->outings[1].meets;
    CHECK(met[0] == 500 && met[1] == 0 && met[3] == 1000);

    // Of a day an hour nobody understands, an occupation nobody has, a weight that is none.
    for (const char* const line : {"25-30 = rests:1", "3-4 = sings:1", "3-4 = rests:much"})
    {
        const Reading day = reading_of(with_lines(invented, "life_day_usual", line), three);
        one_fault(day, "[life_day_usual]");
        CHECK(day.rules->days[1].at(12).weights[1] == 1000 && day.rules->days[1].at(12).outing == 500, "%s", line);
    }
}

TEST(life_rules, slips_of_the_pen_are_said)
{
    struct Written
    {
        const char* section; // null: the lines are a section of their own
        const char* lines;
        const char* fault;
    };
    constexpr Written written[]{
        {"life_zone", "colour = red", "[life_zone] colour: there is no such key"},
        {"life_faction_millers", "population_ = wane", "[life_faction_millers] population_: there is no such key"},
        {nullptr, "[life_weather_rain]\n", "[life_weather_rain] belongs to no table"},
        {nullptr, "[life_faction_strangers]\n", "[life_faction_strangers] is of a community the game does not have"},
        {nullptr, "[life_pair_herons_strangers]\n",
            "[life_pair_herons_strangers] does not name two communities of the game"},
        {nullptr, "[life_day_short]\n6-8 = rests:1\n", "[life_day_short] leaves out hours of the day"},
        {nullptr, "[life_goods_c]\n[life_goods_d]\n[life_goods_e]\n[life_goods_f]\n[life_goods_g]\n[life_goods_h]\n",
            "[life_goods_h] is one row too many"},
    };
    for (const auto& [section, lines, fault] : written)
    {
        const Reading reading =
            reading_of(section ? with_lines(invented, section, lines) : invented + lines, three);
        CHECK(reading.faults.size() == 1, "%s: %zu faults", lines, reading.faults.size());
        if (!reading.faults.empty())
            CHECK(reading.faults.front().starts_with(fault), "%s", reading.faults.front().c_str());
        CHECK(reading.rules->goods.size() <= life::Limits::goods);
        days_are_full(*reading.rules);
    }
    without_faults(reading_of(invented + "[lifeless]\ncolour = grey\n", three), "a section of somebody else");
}

TEST(life_rules, no_rows_at_all_are_enough_to_live_by)
{
    const Reading reading = reading_of(std::string("[nothing]\n"), three);
    const Rules& r = *reading.rules;
    CHECK(r.communities.size() == 3 && r.pairs.size() == 9 && r.steps.size() == life::Limits::steps);
    CHECK(!r.activities.empty() && !r.days.empty() && r.news.size() == size_t(EntryKind::Count) && !r.texts.empty());
    for (const life::Community& community : r.communities)
        CHECK(!community.known && community.day < r.days.size() && community.least <= community.most);
}

// ---- whom no row knows ----------------------------------------------------------------------------------------------

TEST(life_rules, an_unknown_community_lives_by_the_row_of_the_others)
{
    std::string rows = with_lines(invented, "life_faction_default",
        "acts = default:always, fair:asked\nreach = home\npeople = 2-3\ncallings = ferry:4\nday = usual\n"
        "population = wane\noutposts = wane\nbreaks_at = 0.2\nradio = no\nturns_into = millers");
    rows = with_lines(rows, "life_outing_visits", "who = default:never, herons:always");
    rows = with_lines(rows, "life_faction_herons", "reach = level");
    xr_vector<xr_string> communities = three;
    communities.push_back("Strangers");
    const Reading reading = reading_of(rows, communities);
    without_faults(reading, "with strangers");
    const Rules& r = *reading.rules;
    CHECK(r.communities.size() == 4 && r.pairs.size() == 16);

    const life::Community& strangers = r.communities[3];
    CHECK(!strangers.known && r.communities[1].known);
    CHECK(strangers.reach == life::Reach::Home && r.communities[0].reach == life::Reach::Level);
    CHECK(strangers.least == 2 && strangers.most == 3 && strangers.callings[0] == 4000 && strangers.day == 1);
    CHECK(strangers.population.count == 2 && strangers.outposts.count == 2 && strangers.breaks_at == 200);
    CHECK(!strangers.radio && strangers.turns_into == 1);
    // The harder of what both rows say of all the others.
    CHECK(strangers.acts[0] == May::Asked && strangers.acts[1] == May::Never);
    CHECK(r.communities[0].acts[1] == May::Always);

    // Nobody has said what he thinks of them: neither a friend nor an enemy, and it may drift only so far.
    for (u8 other = 0; other < 3; ++other)
        for (const life::Pair& pair : {r.pair(3, other), r.pair(other, 3)})
            CHECK(pair.kind == PairKind::Neutral && pair.relation == 0 && pair.least == -300 && pair.most == 300,
                "with %s", r.communities[other].name.c_str());
    CHECK(r.pair(3, 3).kind == PairKind::Own);
    CHECK(r.pair(0, 1).kind == PairKind::War && r.pair(0, 1).least == -2300 && r.pair(0, 1).most == -1700);
}

TEST(life_rules, an_unknown_community_among_the_shipped)
{
    const Settings shipped(shipped_rows());
    xr_vector<xr_string> communities = names_of(shipped.ini, "life_faction_");
    communities.push_back("strangers");
    const Reading reading = reading_of(shipped.ini, communities);
    without_faults(reading, "the shipped rows with strangers");
    const Rules& r = *reading.rules;
    const u8 index = r.community_named("strangers");
    CHECK(index + size_t(1) == communities.size());
    if (index >= r.communities.size())
        return;
    const life::Community& strangers = r.communities[index];
    CHECK(!strangers.known && strangers.day < r.days.size() && strangers.least <= strangers.most);
    CHECK(strangers.population.count && strangers.outposts.count);
    CHECK(std::accumulate(std::begin(strangers.callings), std::end(strangers.callings), s64(0)) > 0);
    CHECK(std::ranges::count(std::span(strangers.acts).first(r.outings.size()), May::Always) > 0);
    CHECK(std::ranges::count(std::span(strangers.acts).first(r.outings.size()), May::Never) > 0,
        "they do what only a faction does");
    for (size_t other = 0; other < r.communities.size(); ++other)
    {
        const life::Pair& pair = r.pair(index, u8(other));
        CHECK((other == index) == (pair.kind == PairKind::Own) && pair.least <= pair.most, "with %s",
            r.communities[other].name.c_str());
    }
}

namespace
{
// Things of an invented game for the rows above.
const std::string things = R"([hare_grey]
class = C_HARE
species = hare
ph_mass = 4
[owl_old]
class = C_BIRD
species = eagle
[stoat]
class = C_STOAT
species = Hare
[mole]
class = C_MOLE
species = mole
ph_mass = 3.6
[gnat]
class = C_GNAT
species = gnat
ph_mass = 0.01
[ghost]
class = C_GHOST
species = ghost
[wanderer]
class = C_MAN
species = human
character_profile = wanderer
ph_mass = 80
[warden]
class = C_WARDEN
species = hare
[stone]
class = C_THING
ph_mass = 4
[heap]
cost = 1
[miller_one]
class = C_MAN
species = human
character_profile = miller
community = Millers
[pack_mixed]
npc = gnat, owl_old, mole
[pack_drawn]
npc_random = hare_grey, hare_grey
npc_in_squad = 2, 3
[three_millers]
npc = miller_one, miller_one, miller_one
[many_millers]
faction = millers
npc = miller_one
npc_random = miller_one
npc_in_squad = 6, 9
[one_heron]
faction = herons
npc = wanderer
[named_party]
faction = herons
npc = wanderer
[of_nobody]
faction = strangers
npc = wanderer
)";

std::string rows_with_things()
{
    std::string rows = with_lines(invented, "life",
        "not_beasts = C_WARDEN, C_ACTOR\nneutral = mill_yard\nnever_falls = weir, old_ferry\nradio_things = horn");
    rows = with_lines(rows, "life_family_hares", "classes = C_HARE\nspecies = hare\nmass = 4\nweight = 2");
    rows = with_lines(rows, "life_family_owls", "sections = owl_old\nspecies = owl\nmass = 2");
    rows = with_lines(rows, "life_family_default", "range = 123\nhours = 20-4\nhungry_after = 9h");
    rows = with_lines(rows, "life_squad_party", "squads = named_party");
    rows = with_lines(rows, "life_calling_ferry", "people = miller_one\nmarks = anchor");
    rows = with_lines(rows, "life_faction_herons", "sources = weir, mill_yard");
    rows = with_lines(rows, "life_faction_ferrymen", "sources = weir");
    rows = with_lines(rows, "life_region_hills", "levels = slope, crest\nterrains = bay_tower");
    return rows + "[life_squad_band]\nfactions = millers\npeople = 3-5\n[life_squad_lone]\npeople = 1\n" + things;
}
} // namespace

TEST(life_rules, an_unknown_species_finds_its_kin)
{
    const Settings settings(rows_with_things());
    const Reading reading = reading_of(settings.ini, three);
    without_faults(reading, "with things");
    const Rules& r = *reading.rules;
    const u8 hares = r.family_named("hares"), owls = r.family_named("owls");
    CHECK(hares == 0 && owls == 1);

    const std::pair<const char*, u8> kin[]{
        {"hare_grey", hares}, // by its class
        {"owl_old", owls},    // by its section, whatever its class and species are
        {"stoat", hares},     // by its species
        {"mole", hares},      // by its mass alone
        {"gnat", owls},
        {"ghost", none8},     // nothing is known of it
        {"wanderer", none8},  // he has a character
        {"warden", none8},    // the row of the world says so
        {"stone", none8},
        {"heap", none8},
        {"no_such_thing", none8},
        {"pack_mixed", hares}, // by the strongest of it
        {"pack_drawn", hares},
        {"three_millers", none8},
    };
    for (const auto& [section, family] : kin)
        CHECK(LifeRules::FamilyOf(r, settings.ini, section) == family, "%s is of %u", section,
            u32(LifeRules::FamilyOf(r, settings.ini, section)));
    CHECK(LifeRules::FamilyOf(r, settings.ini, nullptr) == none8);

    // Whatever a family leaves out is in the row of the others.
    for (const life::Family& family : r.families)
        CHECK(family.range == 123 && family.hungry_after == 9 * life::hour && !(family.hours >> 12 & 1) &&
            (family.hours >> 23 & 1), "%s", family.name.c_str());
    CHECK(r.families[hares].weight == 2000 && r.families[owls].weight == 1000);
}

TEST(life_rules, an_unknown_species_among_the_shipped)
{
    const Settings settings(shipped_rows() +
        "\r\n[mole_large]\r\nclass = C_MOLE\r\nspecies = mole\r\nph_mass = 90\r\n"
        "[mole_small]\r\nclass = C_MOLE\r\nspecies = mole\r\nph_mass = 5\r\n");
    const Reading reading = reading_of(settings.ini, names_of(settings.ini, "life_faction_"));
    without_faults(reading, "the shipped rows with a mole");
    const Rules& r = *reading.rules;
    const u8 heavy = LifeRules::FamilyOf(r, settings.ini, "mole_large");
    const u8 light = LifeRules::FamilyOf(r, settings.ini, "mole_small");
    CHECK(heavy < r.families.size() && light < r.families.size() && heavy != light, "families %u and %u", u32(heavy),
        u32(light));
    for (const u8 index : {heavy, light})
        if (index < r.families.size())
        {
            const life::Family& family = r.families[index];
            CHECK(family.hours && family.range && family.weight > 0 && family.growth > 0 && family.hungry_after,
                "%s", family.name.c_str());
        }
}

// ---- the names of the game ------------------------------------------------------------------------------------------

TEST(life_rules, squads_and_people_find_their_rows)
{
    const Settings settings(rows_with_things());
    const Reading reading = reading_of(settings.ini, three);
    const Rules& r = *reading.rules;

    const std::pair<const char*, u8> communities[]{{"three_millers", 1}, {"many_millers", 1}, {"one_heron", 0},
        {"of_nobody", none8}, {"pack_mixed", none8}, {"heap", none8}};
    for (const auto& [squad, community] : communities)
        CHECK(LifeRules::CommunityOf(r, settings.ini, squad) == community, "%s", squad);

    CHECK(r.squads.size() == 3 && r.squads[0].name == "band" && r.squads[1].name == "lone");
    const std::pair<const char*, u8> kinds[]{{"three_millers", 0}, {"one_heron", 1}, {"named_party", 2},
        {"many_millers", none8}, // more than any row takes
        {"of_nobody", none8}, {"pack_mixed", none8}};
    for (const auto& [squad, kind] : kinds)
        CHECK(LifeRules::SquadKindOf(r, settings.ini, squad) == kind, "%s is %u", squad,
            u32(LifeRules::SquadKindOf(r, settings.ini, squad)));

    CHECK(LifeRules::CallingOf(r, settings.ini, "miller_one", nullptr) == 0);
    CHECK(LifeRules::CallingOf(r, settings.ini, "wanderer", "anchor") == 0);
    CHECK(LifeRules::CallingOf(r, settings.ini, nullptr, "anchor") == 0);
    CHECK(LifeRules::CallingOf(r, settings.ini, "wanderer", "") == none8);
    CHECK(LifeRules::CallingOf(r, settings.ini, nullptr, nullptr) == none8);
}

TEST(life_rules, terrains_and_levels_find_their_rows)
{
    const Settings settings(rows_with_things());
    const Reading reading = reading_of(settings.ini, three);
    const Rules& r = *reading.rules;
    CHECK(LifeRules::SourceAt(r, settings.ini, "weir") == (life::community_bit(0) | life::community_bit(2)));
    CHECK(LifeRules::SourceAt(r, settings.ini, "mill_yard") == life::community_bit(0));
    CHECK(LifeRules::SourceAt(r, settings.ini, "old_ferry") == 0 && LifeRules::SourceAt(r, settings.ini, nullptr) == 0);

    CHECK(LifeRules::RegionOf(settings.ini, "bay_tower", "bay") == "hills", "a terrain of another level");
    CHECK(LifeRules::RegionOf(settings.ini, "barn", "crest") == "hills");
    CHECK(LifeRules::RegionOf(settings.ini, "barn", "bay") == "bay", "a level no row names is a region");

    CHECK(LifeRules::IsNeutral(settings.ini, "mill_yard") && !LifeRules::IsNeutral(settings.ini, "weir"));
    CHECK(LifeRules::NeverFalls(settings.ini, "old_ferry") && !LifeRules::NeverFalls(settings.ini, "mill_yard"));
    CHECK(LifeRules::IsRadio(settings.ini, "horn") && !LifeRules::IsRadio(settings.ini, "bell"));
    for (const auto asked : {&LifeRules::IsNeutral, &LifeRules::NeverFalls, &LifeRules::IsRadio})
        CHECK(!asked(settings.ini, nullptr));
}

// What a module lays over the rows: a value, a row more, a row less.
TEST(life_rules, a_module_adds_and_takes_away)
{
    Settings settings(invented);
    CHECK(!settings.ini.xms_set_line("life_faction_millers", "breaks_at", "0.7"));
    settings.ini.xms_set_line("life_family_boars", "courage", "0.4");
    settings.ini.xms_set_line("life_outing_wanders", "goal", "camp");
    CHECK(settings.ini.xms_remove_section("life_family_hares"));
    const Reading reading = reading_of(settings.ini, three);
    without_faults(reading, "with a module");
    const Rules& r = *reading.rules;
    CHECK(r.communities[1].breaks_at == 700 && r.communities[0].breaks_at == life::Community().breaks_at);
    CHECK(r.family_named("hares") == none8);
    const u8 boars = r.family_named("boars");
    CHECK(boars < r.families.size() && r.families[boars].courage == 400);
    CHECK(r.outings.size() == 3 && r.outing(OutingKind::Go) == 2 && r.outings[2].goal == life::Kinds::Camp);
    for (const life::Community& community : r.communities)
        CHECK(community.acts[2] == May::Always, "%s may not do what a module brings", community.name.c_str());
}
