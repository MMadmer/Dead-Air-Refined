// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A small made world for the suites of the life (docs/dead-air/LIFE.md, 17): rows, ground, people and
// beasts, and a game that answers what the core asks for. The rows are those that ship, among the communities of the
// game when --game gives an installed one or a tree of its configs, else among invented ones.
#pragma once

#include "check.h"

#include "run/life_rules.h"
#include "run/life_stories.h"
#include "xrLife/Reading.h"
#include "xrLife/Record.h"
#include "xrLife/Systems.h"
#include "xrLife/World.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <queue>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

namespace worlds
{
namespace fact = life::fact;
namespace intent = life::intent;
using life::Beginning;
using life::Cause;
using life::Communities;
using life::community_bit;
using life::Community;
using life::Company;
using life::Dice;
using life::EntryKind;
using life::Fact;
using life::Freedom;
using life::HazardPhase;
using life::Index;
using life::Intent;
using life::May;
using life::nobody;
using life::none;
using life::none8;
using life::Outing;
using life::OutingKind;
using life::PairKind;
using life::Person;
using life::Rules;
using life::SeatKind;
using life::Serial;
using life::State;
using life::Time;
using life::Urgency;
using life::Way;
using life::World;
using life::day;
using life::hour;
using life::minute;
using life::whole;

namespace Kinds = life::Kinds;
namespace Marks = life::Marks;
namespace Evidence = life::fact::Evidence;
namespace Limits = life::Limits;
namespace CompanyFlags = life::Flags;
namespace PlaceFlags = life::PlaceFlags;

// ---- threads --------------------------------------------------------------------------------------------------------

// So many threads that wait between two questions; this one is among them.
class Threads final : public life::Team
{
public:
    explicit Threads(const u32 count)
    {
        for (u32 i = 1; i < count; ++i)
            m_threads.emplace_back([this] { wait(); });
    }
    ~Threads() override
    {
        {
            const std::lock_guard lock(m_lock);
            m_over = true;
        }
        m_begin.notify_all();
        for (std::thread& thread : m_threads)
            thread.join();
    }

private:
    void go(const size_t count, const void* context, Run* run) override
    {
        {
            const std::lock_guard lock(m_lock);
            m_context = context;
            m_run = run;
            m_count = count;
            m_next = 0;
            m_busy = m_threads.size();
            ++m_round;
        }
        m_begin.notify_all();
        work();
        std::unique_lock lock(m_lock);
        m_end.wait(lock, [this] { return !m_busy; });
    }

    void work()
    {
        for (size_t i = m_next++; i < m_count; i = m_next++)
            m_run(m_context, i);
    }

    void wait()
    {
        u64 done = 0;
        for (;;)
        {
            {
                std::unique_lock lock(m_lock);
                m_begin.wait(lock, [&] { return m_over || m_round != done; });
                if (m_over)
                    return;
                done = m_round;
            }
            work();
            const std::lock_guard lock(m_lock);
            if (!--m_busy)
                m_end.notify_one();
        }
    }

    std::vector<std::thread> m_threads;
    std::mutex m_lock;
    std::condition_variable m_begin, m_end;
    const void* m_context = nullptr;
    Run* m_run = nullptr;
    size_t m_count = 0, m_busy = 0;
    std::atomic<size_t> m_next{0};
    u64 m_round = 0;
    bool m_over = false;
};

inline u32 all_threads() { return std::max(std::thread::hardware_concurrency(), 2u); }

// Runs `run(i)` for every i below `count`, each on some thread.
template <typename Function>
void side_by_side(const size_t count, const Function& run)
{
    Threads threads(std::min(all_threads(), u32(count)));
    threads.each(count, run);
}

// ---- rows -----------------------------------------------------------------------------------------------------------

inline std::string whole_file(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

inline const std::filesystem::path shipped_gamedata =
    std::filesystem::path(GRIZZLY_TESTS_FOLDER) / "../../packaging/dead-air-x64/compatibility/gamedata";

inline const std::string& shipped_text()
{
    static const std::string text = whole_file(shipped_gamedata / "configs/dead_air_x64_life.ltx") + "\r\n" +
        whole_file(shipped_gamedata / "configs/engine/life_measures.ltx");
    return text;
}

// What the rows ask of the game's own relations.
inline constexpr const char* relations_asked = "\n[game_relations]\n"
    "rating = novice, 499, trainee, 1499, experienced, 2999, professional, 4999, veteran, 7499, expert, 10499, master, "
    "13999, legend\nattitude_neutal_threshold = -999\n";

// Each line of a text with the section it stands in; the head of a section is a line of it.
template <typename Function>
void each_line(const std::string& text, const Function& run)
{
    std::string section;
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);)
    {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.starts_with('['))
            section = line.substr(1, line.find(']') - 1);
        run(section, line);
    }
}

inline std::string key_of(const std::string& line) { return line.substr(0, line.find_first_of(" \t=")); }

// The items of a list with commas between them.
inline std::vector<std::string> items_of(const std::string& list)
{
    std::vector<std::string> items;
    std::istringstream parts(list);
    for (std::string item; std::getline(parts, item, ',');)
    {
        const size_t first = item.find_first_not_of(" \t\r");
        if (first != std::string::npos)
            items.push_back(item.substr(first, item.find_last_not_of(" \t\r") - first + 1));
    }
    return items;
}

struct Squads // the row [life_squad_*]: whose squads of which size are of this kind
{
    Communities of = 0;
    u32 least = 1, most = 0xff;
};

inline u8 squad_kind(const std::vector<Squads>& squads, const u8 community, const u32 people)
{
    for (size_t i = 0; i < squads.size(); ++i)
        if (squads[i].of & community_bit(community) && people >= squads[i].least && people <= squads[i].most)
            return u8(i);
    return u8(squads.size() - 1); // of whoever no row names
}

struct Rows
{
    std::shared_ptr<const Rules> rules;
    std::vector<Squads> squads; // by Rules::squads
    xr_vector<xr_string> faults;
};

// What the patches of the official modules set of the rows that ship: a module of stories brings its own pace.
inline std::string patched(std::string text)
{
    for (const auto& module : std::filesystem::directory_iterator(shipped_gamedata / "../../../../addons"))
        for (std::error_code none_there;
            const auto& patch : std::filesystem::directory_iterator(module.path() / "patch", none_there))
            each_line(whole_file(patch.path()), [&](const std::string& section, const std::string& line) {
                const std::string of = section.starts_with("life_module_") ? "life" : section;
                const size_t head = line.contains('=') && !line.starts_with(';') && of.starts_with("life") ?
                    text.find("\n[" + of + ']') : std::string::npos;
                const size_t at = head == std::string::npos ? head : text.find('\n' + key_of(line) + ' ', head);
                if (at != std::string::npos)
                    text.replace(at + 1, text.find('\n', at + 1) - at - 1, line);
            });
    return text;
}

// The stories of the game and, after them, those of the official modules (addons/).
inline const std::vector<LifeStories::Source>& shipped_stories()
{
    static const std::vector<LifeStories::Source> all = [] {
        std::vector<LifeStories::Source> files;
        using std::filesystem::path;
        const auto take = [&](const xr_string& module, const path& in, const path& root) {
            const size_t first = files.size();
            for (const auto& entry : std::filesystem::recursive_directory_iterator(in))
                if (entry.is_regular_file() && entry.path().extension() == ".storyasset")
                    files.push_back({module, std::filesystem::relative(entry.path(), root).generic_string().c_str(),
                        whole_file(entry.path()).c_str()});
            std::ranges::sort(files.begin() + first, files.end(), {}, &LifeStories::Source::file);
        };
        take({}, shipped_gamedata / "stories", shipped_gamedata);
        for (const auto& entry : std::filesystem::directory_iterator(shipped_gamedata / "../../../../addons"))
            if (std::filesystem::exists(entry.path() / "mod.ltx"))
                take(entry.path().filename().string().c_str(), entry.path(), entry.path());
        return files;
    }();
    return all;
}

inline Rows rows_of(std::string text, const xr_vector<xr_string>& communities)
{
    text += relations_asked;
    IReader reader(text.data(), text.size());
    const CInifile settings(&reader);
    Rows rows;
    // A story that names a community these rows do not have stays out.
    const auto rules = std::make_shared<Rules>(*LifeRules::Read(settings, communities, rows.faults));
    xr_vector<xr_string> left_out;
    LifeStories::Read(*rules, shipped_stories(), left_out);
    rows.rules = rules;
    for (const life::SquadKind& kind : rows.rules->squads)
    {
        const std::string section = std::string("life_squad_") + kind.name.c_str();
        const auto said = [&](const char* const key) -> std::string {
            const pcstr value =
                settings.line_exist(section.c_str(), key) ? settings.r_string(section.c_str(), key) : nullptr;
            return value ? value : "";
        };
        Squads& row = rows.squads.emplace_back();
        for (const std::string& name : items_of(said("factions")))
            row.of |= community_bit(rows.rules->community_named(name.c_str()));
        if (const std::string people = said("people"); !people.empty())
        {
            const size_t to = people.find('-');
            row.least = u32(std::strtoul(people.c_str(), nullptr, 10));
            row.most = to == std::string::npos ? row.least : u32(std::strtoul(people.c_str() + to + 1, nullptr, 10));
        }
    }
    return rows;
}

// Two that rob, two at war, one that guards, one that measures, one nobody has a word for and those who are turned into
// the last: what the mechanism knows of a community, among names no game has.
inline const std::string& invented_factions()
{
    static const std::string text = R"(
[communities_relations]
settlers = 300, 0, 0, -1000, 0, 0, -1000, -1000, 0
wardens = 0, 300, -1000, -1000, 0, 0, -1000, -1000, 0
league = 0, -1000, 300, 0, -1000, 0, -1000, -1000, 0
raiders = -1000, -1000, 0, 300, -1000, -1000, -1000, -1000, 0
garrison = 0, 0, -1000, -1000, 300, 0, -1000, -1000, 0
scholars = 0, 0, 0, -1000, 0, 300, -1000, -1000, 0
devoted = -1000, -1000, -1000, -1000, -1000, -1000, 300, 300, 0
hollow = -1000, -1000, -1000, -1000, -1000, -1000, 300, 300, 0
keepers = 0, 0, 0, 0, 0, 0, 0, 0, 0

[life_faction_default]
acts = default:always, toll:never, caravan:never, raid:never
reach = near
council = none
people = 1-3
callings = hunter:15, seeker:25, guard:35, courier:5, guide:5, novice:10, craft:5
day = free
population = people
outposts = outposts
breaks_at = 0.35
turns_into = hollow

[life_faction_settlers]
acts = default:always, patrol:never, relief:asked, toll:never, raid:never
reach = anywhere
joins = wardens, league, raiders
people = 1-2
callings = hunter:20, seeker:35, guard:10, courier:10, guide:5, novice:15, craft:5
breaks_at = 0.3

[life_faction_wardens]
acts = default:always, search:never, guide:never, leaving:asked, toll:never, study:never
beyond = patrol, hunt, raid
council = faction
joins = settlers
people = 2-3
callings = hunter:30, guard:55, courier:5, novice:5, craft:5
day = order
breaks_at = 0.45
warns = yes
pays_toll = no
outer_posts_at_night = no
wages = yes

[life_faction_league]
acts = default:always, hunt:asked, toll:never, study:never
beyond = trade
council = faction
joins = settlers
people = 2-3
callings = hunter:15, seeker:25, guard:35, courier:10, guide:5, novice:5, craft:5

[life_faction_raiders]
acts = default:always, search:asked, patrol:never, guide:never, relief:asked, hunt:never, toll:always, )"
        R"(missing:asked, caravan:never, raid:asked, study:never
council = base
joins = settlers
people = 1-4
callings = seeker:10, guard:65, courier:5, novice:15, craft:5
breaks_at = 0.25
pays_toll = no

[life_faction_garrison]
acts = default:never, patrol:always, relief:always, hunt:asked, toll:asked, missing:always, raid:always, answer:asked
reach = home
titled = yes
council = faction
people = 4-5
callings = guard:95, craft:5
day = order
breaks_at = 0.45
open = no
warns = yes
pays_toll = no
wages = yes

[life_faction_scholars]
acts = default:never, trade:asked, search:always, study:always, missing:asked, answer:asked
people = 1-4
callings = scientist:40, guard:55, craft:5
day = science
breaks_at = 0.3
newcomers = 0.5
wages = yes

[life_faction_devoted]
acts = default:never, patrol:always, relief:always, raid:always
reach = home
beyond = raid
council = faction
people = 2-4
callings = guard:95, craft:5
day = order
population = 0:1
outposts = 0:1
breaks_at = 2
spared = yes
speaks = no
open = no
needs = no
pays_toll = no

[life_faction_hollow]
acts = default:never
reach = level
people = 3-4
callings =
population = 0:1
breaks_at = 2
newcomers = 0.5
spared = yes
lamps = no
radio = no
speaks = no
open = no
needs = no
pays_toll = no
turns_into =

[life_faction_keepers]
acts = default:never
reach = level
people = 1-1
callings =
day = service
newcomers = 0

[life_pair_default]
drift = 300
may_cross = no
enmity = 0.2
[life_pair_raiders_settlers]
kind = prey
enmity = 0.3
[life_pair_raiders_scholars]
kind = prey
[life_pair_wardens_league]
kind = war
enmity = 0.45
[life_pair_raiders_wardens]
kind = war
enmity = 0.4
[life_pair_devoted_default]
kind = blood
enmity = 0.45
[life_pair_hollow_default]
kind = blood
[life_pair_devoted_hollow]
kind = neutral
)";
    return text;
}

inline const std::string& invented_kinds()
{
    static const std::string text = R"(
[life_squad_pair]
order = 10
factions = settlers
acts = default:always, patrol:never, toll:never, caravan:asked, raid:never
[life_squad_gang]
order = 10
factions = raiders, league
[life_squad_section]
order = 10
factions = wardens
least = 2
[life_squad_detail]
order = 10
factions = garrison
people = 3-99
least = 3
[life_squad_sentries]
order = 30
factions = garrison
people = 1-2
acts = default:never
[life_squad_party]
order = 20
factions = scholars
guards_needed = yes
[life_squad_circle]
order = 10
factions = devoted
[life_squad_crowd]
order = 10
factions = hollow
acts = default:never
leader = no
[life_squad_others]
order = 1000

[life_family_default]
hours = 0-24
growth = 0.05
range = 400
hungry_after = 12h
[life_family_grazers]
hours = 5-20
carrion = yes
growth = 0.12
weight = 1
hungry_after = 14h
prey = yes
[life_family_hounds]
eats = grazers, gnawers
carrion = yes
people = yes
weight = 0.7
growth = 0.12
range = 600
courage = -0.2
[life_family_gnawers]
weight = 0.2
growth = 0.15
prey = yes
[life_family_lurkers]
hours = 20-6
eats = grazers, hounds
people = yes
weight = 3
growth = 0.05
courage = 0.4
least_hardness = 0.3
[life_family_brutes]
eats = grazers
weight = 8
growth = 0.03
courage = 0.8
rare = yes
holds_ground = yes
migrates = no
least_hardness = 0.6
)";
    return text;
}

// The rows that ship without those that name communities and species, among the invented ones.
inline Rows invented_rows()
{
    std::string text = invented_factions() + invented_kinds();
    each_line(shipped_text(), [&](const std::string& section, const std::string& line) {
        const bool names = section.starts_with("life_faction_") || section.starts_with("life_pair_") ||
            section.starts_with("life_squad_") || section.starts_with("life_family_");
        if (const std::string key = key_of(line); !names && key != "who" && key != "factions")
            text += line + '\n';
    });
    return rows_of(text,
        {"settlers", "wardens", "league", "raiders", "garrison", "scholars", "devoted", "hollow", "keepers"});
}

// The rows that ship for the communities they name themselves, in the order of the file and without relations: what the
// frame says of each can be read without a game.
inline const Rows& described_rows()
{
    static const Rows rows = [] {
        constexpr std::string_view head = "life_faction_";
        xr_vector<xr_string> communities;
        each_line(shipped_text(), [&](const std::string& section, const std::string& line) {
            if (line.starts_with('[') && section.starts_with(head) && section != "life_faction_default")
                communities.emplace_back(section.c_str() + head.size());
        });
        return rows_of(shipped_text(), communities);
    }();
    return rows;
}

// The text of the relations of the game --game gives: of the installed one, or of a tree of its configs.
inline std::string relations_of_the_game()
{
    const char* const folder = tests::game_folder();
    if (!folder)
        return {};
    for (const char* const place : {"configs", "gamedata/configs"})
        if (std::string text = whole_file(std::filesystem::path(folder) / place / "creatures/game_relations.ltx");
            !text.empty())
            return text;
    if (!tests::mount_game())
        return {};
    IReader* reader = FS.r_open("$game_config$", "creatures" DELIMITER "game_relations.ltx");
    if (!reader)
        return {};
    std::string text(static_cast<const char*>(reader->pointer()), reader->length());
    FS.r_close(reader);
    return text;
}

inline Rows rows_of_the_game(const std::string& relations)
{
    xr_vector<xr_string> communities;
    std::string text = patched(shipped_text()) + "\n[communities_relations]\n";
    each_line(relations, [&](const std::string& section, const std::string& line) {
        const size_t equals = line.find('=');
        if (equals == std::string::npos || line.starts_with(';'))
            return;
        if (section == "communities_relations")
            text += line + '\n';
        else if (section == "game_relations" && key_of(line) == "communities")
        {
            const std::vector<std::string> items = items_of(line.substr(equals + 1, line.find(';') - equals - 1));
            for (size_t i = 0; i < items.size(); i += 2) // a name and its team
                communities.emplace_back(items[i].c_str());
        }
    });
    return rows_of(text, communities);
}

inline const Rows& rows()
{
    static const Rows all = [] {
        const std::string relations = relations_of_the_game();
        Rows read = relations.empty() ? invented_rows() : rows_of_the_game(relations);
        for (const xr_string& fault : read.faults)
            CHECK(fault.empty(), "%s", fault.c_str());
        return read;
    }();
    return all;
}

// The same rows with some numbers changed.
template <typename Change>
Rows changed(const Rows& rows, const Change& change)
{
    const auto rules = std::make_shared<Rules>(*rows.rules);
    change(*rules);
    return {rules, rows.squads, {}};
}

// ---- the ground -----------------------------------------------------------------------------------------------------

struct Size
{
    u32 columns = 3, rows = 3; // levels, the first row at the edge of the Zone, the last at its centre
    u32 places = 9;            // of a level, 9 at least and 12 at most
};

constexpr Time begins = life::origin_days * day + 9 * hour;

// The rows, the map, who lives there and what the birth lines of the terrains admit.
struct Ground
{
    std::shared_ptr<const Rules> rules;
    std::vector<Squads> squads;
    std::shared_ptr<const life::Map> map;
    xr_vector<u8> lines;     // [place * (communities + families)]
    xr_vector<Fact> census;
    u16 objects = 0;         // the numbers up to it are given

    [[nodiscard]] size_t columns() const { return rules->communities.size() + rules->families.size(); }
    [[nodiscard]] std::span<const u8> lines_of(const Index place) const
    {
        return std::span(lines).subspan(place * columns(), columns());
    }
    [[nodiscard]] u8 kind_of(const u8 community, const u32 people) const
    {
        return squad_kind(squads, community, people);
    }
};

inline bool hostile(const Rules& rules, const u8 a, const u8 b)
{
    return a != b && rules.pair(a, b).relation < rules.limit.hostile_below;
}

// What a game tells of its land before it tells who is there: where the player is, who likes whom, what the terrains
// admit and whose they are.
inline void tell_of_the_land(Ground& ground, const std::span<const u8> owners, const u8 player)
{
    const Rules& r = *ground.rules;
    const life::Map& m = *ground.map;
    const auto add = [&ground](fact::Any what) { ground.census.push_back({begins, std::move(what)}); };
    add(fact::Options{});
    add(fact::PlayerAt{.vertex = m.places[0].vertex, .place = 0, .level = 0, .community = player, .step = 1});
    for (u8 a = 0; a < r.communities.size(); ++a)
        for (u8 b = 0; b < r.communities.size(); ++b)
            add(fact::Relations{a, b, r.pair(a, b).relation});
    for (Index i = 0; i < m.places.size(); ++i)
    {
        const std::span<const u8> admitted = ground.lines_of(i);
        add(fact::Lines{.place = i, .admitted = {admitted.begin(), admitted.end()}});
        add(fact::Owner{i, owners[i]});
    }
}

// Who is the first of a squad, beyond what they all are.
struct Somebody
{
    u16 evidence = 0;
    u8 calling = none8;
    bool named = false; // data name who comes for his role
};

class GroundMaker
{
public:
    GroundMaker(const Rows& rows, const Size& size) : m_rows(rows), m_size(size), m_map(std::make_shared<life::Map>())
    {
        sort_out();
    }

    Ground make(life::Team& team)
    {
        for (u32 row = 0; row < m_size.rows; ++row)
            for (u32 column = 0; column < m_size.columns; ++column)
                level(row, column);
        roads();
        m_map->communities = u8(rules().communities.size());
        marks();
        m_map->finish(team);

        m_ground.rules = m_rows.rules;
        m_ground.squads = m_rows.squads;
        m_ground.map = m_map;
        lines();
        census();
        return std::move(m_ground);
    }

private:
    static constexpr u32 across = 6;   // points along a side of a level
    static constexpr u32 apart = 90;   // metres between two of them
    static constexpr u32 stride = 640; // from level to level
    static constexpr u32 passage = stride - (across - 1) * apart;
    static constexpr u32 middle = across / 2;

    [[nodiscard]] const Rules& rules() const { return *m_rows.rules; }

    // Who goes out and lives in the south, who is spared and lives in the north, who only stands about.
    void sort_out()
    {
        const Rules& r = rules();
        for (size_t i = 0; i < r.communities.size(); ++i)
        {
            const Community& row = r.communities[i];
            if (!row.known || row.newcomers <= 0)
                continue;
            const auto acts = std::span(row.acts).first(r.outings.size());
            const bool goes = std::ranges::any_of(acts, [](const May may) { return may != May::Never; });
            (!goes ? m_idle : row.spared ? m_inner : m_outer).push_back(u8(i));
        }
    }

    // The next of them beside whom `owner` can live, or the next he cannot.
    [[nodiscard]] u8 neighbour(const u8 owner, const size_t from, const bool enemy) const
    {
        for (size_t i = 0; i < m_outer.size(); ++i)
            if (const u8 one = m_outer[(from + i) % m_outer.size()];
                one != owner && hostile(rules(), owner, one) == enemy)
                return one;
        return owner;
    }

    void level(const u32 row, const u32 column)
    {
        const u32 number = u32(m_map->levels.size());
        const u32 first_vertex = u32(m_map->vertices.size());
        const u32 last = std::max(m_size.rows, 2u) - 1;
        life::Level& here = m_map->levels.emplace_back();
        here.name = xr_string("level_") + std::to_string(number).c_str();
        here.id = u8(number + 1);
        here.hardness = u8(5 + 80 * row / last);
        here.region = Index(number);
        here.from_centre = u16(whole * (last - std::min(row, last)) / last);
        here.first_place = Index(m_map->places.size());
        here.places = Index(m_size.places);
        m_map->regions.push_back({here.name});

        for (u32 z = 0; z < across; ++z)
            for (u32 x = 0; x < across; ++x)
            {
                life::Vertex& vertex = m_map->vertices.emplace_back();
                vertex.level = Index(number);
                vertex.x = float(column * stride + x * apart);
                vertex.z = float(row * stride + z * apart);
                vertex.node = u32(m_map->vertices.size());
            }

        const bool north = row == last && !m_inner.empty();
        const u8 lord = north && column % 2 == 0 ? m_inner[column / 2 % m_inner.size()] :
                                                   m_outer[number % m_outer.size()];
        const u8 guest = neighbour(lord, number + 2, number % 3 == 2), other = neighbour(lord, number + 4, false);
        constexpr u16 base = Kinds::Base | Kinds::Camp | Kinds::Shelter;
        place(first_vertex + 14, u16(number ? base : base | Kinds::Neutral), 12, lord);
        place(first_vertex + 4, Kinds::Camp | Kinds::Shelter, 6, lord);
        place(first_vertex + 31, Kinds::Camp, 5, guest);
        place(first_vertex + 19, Kinds::Outpost, 5, lord);
        place(first_vertex + 1, Kinds::Outpost, 5, number % 2 ? other : none8);
        place(first_vertex + 34, Kinds::Field, 4, none8);
        place(first_vertex + 24, Kinds::Lair, 8, none8);
        if (row && number % 2 == 0 && !m_idle.empty())
            place(first_vertex + 11, Kinds::Camp, 6, m_idle[number / 2 % m_idle.size()]);
        else
            place(first_vertex + 11, Kinds::Lair | Kinds::Field, 8, none8);
        if (!row)
            place(first_vertex + 3, Kinds::Source, 8, none8, sources(m_outer));
        else if (row == last && !column)
            place(first_vertex + 29, Kinds::Lair | Kinds::Source, 8, none8, sources(m_inner) | sources(m_idle));
        else
            place(first_vertex + 29, Kinds::Lair, 8, none8);
        constexpr u32 more[]{27, 6, 22};
        for (u32 i = 9; i < m_size.places; ++i)
            place(first_vertex + more[i - 9], u16(i == 9 ? Kinds::Field : i == 10 ? Kinds::Lair : Kinds::Camp), 8,
                i == 11 ? lord : none8);
    }

    [[nodiscard]] static Communities sources(const std::vector<u8>& communities)
    {
        Communities mask = 0;
        for (const u8 one : communities)
            mask |= community_bit(one);
        return mask;
    }

    void place(const u32 vertex, const u16 kinds, const u8 room, const u8 owner, const Communities enter = 0)
    {
        const u32 number = u32(m_map->places.size());
        const life::Vertex& point = m_map->vertices[vertex];
        life::Place& here = m_map->places.emplace_back();
        const life::Level& land = m_map->levels[point.level];
        here.name = land.name + "_place_" + std::to_string(number - land.first_place).c_str();
        here.object = u16(60000 - number);
        here.vertex = Index(vertex);
        here.level = here.region = point.level;
        here.kinds = kinds;
        here.room = room;
        here.sources = enter;
        here.x = point.x;
        here.z = point.z;
        here.first_seat = u32(m_map->seats.size());
        m_owners.push_back(owner);

        // Beds, fires, posts, ways, lookouts, counters, benches, shelters, of collectors, open ground.
        static constexpr u8 seats[][size_t(SeatKind::Count)]{
            {12, 10, 6, 4, 1, 2, 8, 14, 0, 8},
            {7, 7, 2, 0, 0, 0, 3, 7, 0, 5},
            {3, 3, 4, 2, 1, 0, 1, 0, 0, 3},
            {0, 0, 0, 0, 0, 0, 0, 0, 6, 4},
            {0, 0, 2, 0, 0, 0, 0, 0, 0, 6},
        };
        const u32 kind = kinds & Kinds::Base ? 0 : kinds & Kinds::Camp ? 1 : kinds & Kinds::Outpost ? 2 :
            kinds & Kinds::Field ? 3 : 4;
        for (u32 k = 0; k < u32(SeatKind::Count); ++k)
        {
            here.seats_of[k] = seats[kind][k];
            for (u32 i = 0; i < seats[kind][k]; ++i)
            {
                life::Seat& seat = m_map->seats.emplace_back();
                seat.place = Index(number);
                seat.kind = SeatKind(k);
                seat.group = u8(i / 4);
                seat.outer = seat.kind == SeatKind::Post && i % 3 == 0;
                seat.x = here.x + float(i % 5);
                seat.z = here.z + float(k);
                seat.node = u32(m_map->seats.size());
                seat.name = (k << 8 | i) + 1;
                ++here.seats;
            }
        }
    }

    void roads()
    {
        std::vector<std::vector<life::Edge>> ways(m_map->vertices.size());
        const auto join = [&](const u32 a, const u32 b, const u32 metres) {
            ways[a].push_back({.to = Index(b), .length = u16(metres)});
            ways[b].push_back({.to = Index(a), .length = u16(metres)});
        };
        constexpr u32 points = across * across;
        for (u32 number = 0; number < m_map->levels.size(); ++number)
        {
            const u32 first = number * points;
            for (u32 z = 0; z < across; ++z)
                for (u32 x = 0; x < across; ++x)
                {
                    if (x + 1 < across)
                        join(first + z * across + x, first + z * across + x + 1, apart);
                    if (z + 1 < across)
                        join(first + z * across + x, first + (z + 1) * across + x, apart);
                }
            if ((number + 1) % m_size.columns)
                join(first + middle * across + across - 1, first + points + middle * across, passage);
            if (number + m_size.columns < m_map->levels.size())
                join(first + (across - 1) * across + middle, first + m_size.columns * points + middle, passage);
        }
        for (size_t i = 0; i < ways.size(); ++i)
        {
            m_map->vertices[i].first_edge = u32(m_map->edges.size());
            m_map->vertices[i].edges = u16(ways[i].size());
            m_map->edges.insert(m_map->edges.end(), ways[i].begin(), ways[i].end());
        }
    }

    void marks()
    {
        const size_t count = rules().communities.size();
        for (size_t place = 0; place < m_map->places.size(); ++place)
            for (size_t i = 0; i < count; ++i)
                m_map->marks.push_back(m_owners[place] == i ? 10 : m_map->places[place].kinds & Kinds::Field ? 8 : 4);
    }

    // So many squads of its owner a place admits, and so many packs of two or three families a lair.
    void lines()
    {
        const Rules& r = rules();
        const size_t communities = r.communities.size(), families = r.families.size(), columns = m_ground.columns();
        const size_t apart_by = std::max<size_t>(families / 3, 2);
        m_ground.lines.assign(m_map->places.size() * columns, 0);
        for (size_t i = 0; i < m_map->places.size(); ++i)
        {
            const life::Place& place = m_map->places[i];
            u8* const row = m_ground.lines.data() + i * columns;
            if (const u8 owner = m_owners[i]; owner != none8)
                row[owner] = place.kinds & Kinds::Base ? 6 : place.kinds & Kinds::Camp ? 4 : 2;
            if (!(place.kinds & Kinds::Lair))
                continue;
            for (size_t f = 0; f < families; ++f)
                if ((f + i) % apart_by == 0 && r.families[f].least_hardness <= m_map->levels[place.level].hardness)
                    row[communities + f] = r.families[f].rare ? 3 : 8;
        }
    }

    // ---- who lives there

    void add(fact::Any what) { m_ground.census.push_back({begins, std::move(what)}); }

    void squad(const u8 community, const Index place, const u32 people, const Somebody& first = {})
    {
        const Rules& r = rules();
        const u32 hardness = m_map->levels[m_map->places[place].level].hardness;
        const s32 shares[Limits::steps]{std::max(100 - 2 * s32(hardness), 5), 60, 20 + s32(hardness) / 2,
            3 + s32(hardness) / 2};
        const u32 step = std::min(m_dice.among(shares), Limits::steps - 1);
        const u16 object = ++m_ground.objects;
        add(fact::SquadHere{.object = object, .section = 100u + community, .community = community,
            .kind = m_ground.kind_of(community, people), .vertex = m_map->places[place].vertex, .place = place,
            .home = place});
        for (u32 i = 0; i < people; ++i)
        {
            const u32 own = step && m_dice.chance(300) ? step - 1 : step, from = r.steps[own].from;
            const u32 to = own + 1 < Limits::steps ? r.steps[own + 1].from : from + 3000;
            fact::PersonHere here;
            here.object = ++m_ground.objects;
            here.squad = object;
            here.section = 1000u + community * 4u + own;
            here.community = community;
            here.rank = u16(from + m_dice.below(to - from));
            here.evidence = r.communities[community].radio ? Evidence::Radio : 0;
            here.purse = 500 + m_dice.below(2500 * (own + 1));
            here.home = place;
            here.name = xr_string("Person ") + std::to_string(here.object).c_str();
            here.profile = xr_string("profile_") + std::to_string(here.object % 8).c_str();
            if (!i)
            {
                here.evidence = u16(here.evidence | first.evidence);
                here.calling = first.calling;
                if (first.named)
                    here.succession = "somebody_for_a_role";
            }
            add(std::move(here));
        }
    }

    void census()
    {
        const Rules& r = rules();
        tell_of_the_land(m_ground, m_owners, m_outer.front());

        std::vector<u8> services, leaders;
        for (size_t i = 0; i < r.callings.size(); ++i)
            (r.callings[i].leads ? leaders : services).push_back(u8(i));
        std::erase_if(services, [&](const u8 i) { return !r.callings[i].service; });
        for (Index i = 0; i < m_map->places.size(); ++i)
        {
            const u8 owner = m_owners[i];
            if (owner == none8)
                continue;
            const Community& row = r.communities[owner];
            const u16 kinds = m_map->places[i].kinds;
            const bool base = kinds & Kinds::Base;
            for (u32 n = base ? 4 : kinds & Kinds::Camp ? 2 : 1; n--;)
            {
                Somebody first;
                if (base && !n && !leaders.empty())
                    first = {.evidence = Evidence::Leads, .calling = leaders.front()};
                squad(owner, i, u32(m_dice.between(row.least, row.most)), first);
            }
            if (!base || !row.speaks || services.empty())
                continue;
            const u32 number = m_map->places[i].level;
            squad(owner, i, 1, {.evidence = Evidence::Serves, .calling = services[number % services.size()]});
            squad(owner, i, 1, {.evidence = u16(Evidence::Serves | (number % 2 ? Evidence::MayDie : 0)),
                .calling = services[(number + 1) % services.size()], .named = number % 2 != 0});
        }
        packs();
    }

    // At its beginning the Zone feeds a share of what the lines admit.
    void packs()
    {
        const Rules& r = rules();
        for (size_t f = 0; f < r.families.size(); ++f)
        {
            std::vector<Index> room;
            for (Index i = 0; i < m_map->places.size(); ++i)
                room.insert(room.end(), m_ground.lines_of(i)[r.communities.size() + f], i);
            const size_t count = (room.size() * r.zone.curves[life::Curves::Beasts](0) + whole / 2) / whole;
            for (size_t i = 0; i < count; ++i)
            {
                const Index lair = room[i * room.size() / count];
                add(fact::SquadHere{.object = ++m_ground.objects, .section = 300u + u32(f), .family = u8(f),
                    .count = u8(r.families[f].rare ? 1 : 2 + m_dice.below(4)),
                    .strength = u8(m_map->levels[m_map->places[lair].level].hardness / 34),
                    .vertex = m_map->places[lair].vertex, .place = lair, .home = lair});
            }
        }
    }

    const Rows& m_rows;
    Size m_size;
    std::shared_ptr<life::Map> m_map;
    std::vector<u8> m_owners; // by place
    std::vector<u8> m_outer, m_inner, m_idle;
    Dice m_dice{0x6c697665, 1, 1};
    Ground m_ground;
};

inline Ground ground_of(const Rows& rows, const Size& size = {})
{
    Threads team(all_threads());
    return GroundMaker(rows, size).make(team);
}

inline const Ground& ground()
{
    static const Ground made = ground_of(rows());
    return made;
}

// Who is there with an option of the numbers of people: free squads are fewer, or some of them are there twice.
inline xr_vector<Fact> populated(const Ground& ground, const s32 option, u16& objects)
{
    objects = ground.objects;
    if (option == whole)
        return ground.census;
    constexpr u16 rooted = Evidence::SaysFixed | Evidence::SaysTethered | Evidence::Serves | Evidence::Told |
        Evidence::Leads | Evidence::Lame;
    std::set<u16> stay;
    for (const Fact& fact : ground.census)
        if (const auto* person = std::get_if<fact::PersonHere>(&fact.what); person && person->evidence & rooted)
            stay.insert(person->squad);

    Dice dice{0x636f756e74, u32(option), 0};
    std::map<u16, u16> twins; // of a squad there twice: the other's number; 0 of one that is left out
    s32 due = whole / 2;
    xr_vector<Fact> census;
    for (const Fact& fact : ground.census)
    {
        if (const auto* squad = std::get_if<fact::SquadHere>(&fact.what);
            squad && squad->community != none8 && !stay.contains(squad->object))
        {
            due += option;
            const s32 count = due / whole;
            due %= whole;
            if (!count)
            {
                twins[squad->object] = 0;
                continue;
            }
            if (count > 1)
            {
                fact::SquadHere twin = *squad;
                twin.object = twins[squad->object] = ++objects;
                census.push_back({fact.time, twin});
            }
        }
        else if (const auto* person = std::get_if<fact::PersonHere>(&fact.what))
        {
            if (const auto twin = twins.find(person->squad); twin != twins.end())
            {
                if (!twin->second)
                    continue;
                fact::PersonHere other = *person;
                other.object = ++objects;
                other.squad = twin->second;
                other.name = xr_string("Person ") + std::to_string(other.object).c_str();
                other.purse += dice.below(500);
                census.push_back({fact.time, std::move(other)});
            }
        }
        census.push_back(fact);
    }
    return census;
}

// ---- a state --------------------------------------------------------------------------------------------------------

// Who is there, as the game would tell of the objects that belong to a state out of a save.
inline xr_vector<Fact> census_of(const State& s)
{
    xr_vector<Fact> census;
    for (const Company& c : s.companies)
        if (c.way != Way::Gone && c.object != 0xffff)
            census.push_back({s.now, fact::SquadHere{.object = c.object, .section = c.crc, .community = c.community,
                .family = c.family, .kind = c.kind, .count = c.count, .strength = c.strength, .vertex = c.vertex,
                .place = c.place, .goal = c.goal, .flags = c.flags, .home = c.home}});
    for (size_t i = 0; i < s.people.size(); ++i)
    {
        const Person& p = s.people[i];
        if (!p.alive() || p.object == 0xffff)
            continue;
        const life::Past& past = s.pasts[i];
        fact::PersonHere here;
        here.object = p.object;
        here.squad = p.company < s.companies.size() ? s.companies[p.company].object : u16(0xffff);
        here.section = past.section_crc;
        here.community = p.community;
        here.calling = p.calling;
        here.rank = p.rank;
        here.health = p.health;
        here.online = p.marks & Marks::Online;
        here.evidence = past.evidence;
        here.purse = p.purse;
        here.home = p.home;
        here.name = s.name(past.name);
        here.profile = s.name(past.profile);
        here.succession = s.name(past.successor);
        census.push_back({s.now, std::move(here)});
    }
    return census;
}

// The sum of a state without what a save may write anew: where in the pool a name lies, what is left in rows that are
// free, and events nobody waits for any more.
inline u64 likeness(State s)
{
    xr_vector<char> text(1);
    const auto moved = [&](u32& at) {
        const xr_string name = s.name(at);
        at = name.empty() ? 0 : u32(text.size());
        if (!name.empty())
            text.insert(text.end(), name.c_str(), name.c_str() + name.size() + 1);
    };
    for (size_t i = 0; i < s.people.size(); ++i)
    {
        if (s.people[i].serial == nobody)
        {
            const u8 generation = s.people[i].generation;
            s.people[i] = {};
            s.people[i].generation = generation;
            s.pasts[i] = {};
        }
        moved(s.pasts[i].name);
        moved(s.pasts[i].profile);
        moved(s.pasts[i].successor);
    }
    for (life::Departed& gone : s.departed)
        moved(gone.name);
    for (life::Vacancy& vacancy : s.vacancies)
        moved(vacancy.section);
    for (life::Entry& entry : s.journal)
        if (entry.kind == EntryKind::Told)
            moved(entry.about);
    s.text = std::move(text);

    for (size_t i = 0; i < s.companies.size(); ++i)
    {
        if (s.companies[i].way != Way::Gone)
            continue;
        const u8 generation = s.companies[i].generation;
        s.companies[i] = {};
        s.companies[i].way = Way::Gone;
        s.companies[i].generation = generation;
        s.routes[i] = {};
        s.known[i] = {};
    }
    std::erase_if(s.events, [&](const life::Event& event) {
        if (event.kind == life::EventKind::Occupation)
            return event.who >= s.people.size() || s.people[event.who].generation != event.generation;
        return (event.kind == life::EventKind::Leg || event.kind == life::EventKind::Stay) &&
            (event.who >= s.companies.size() || s.companies[event.who].generation != event.generation ||
                s.companies[event.who].way == Way::Gone);
    });
    return life::hash(s);
}

// Puts a state through the bytes of a save into another life, with who is there as the game would find them. With
// `refused` the reason goes there: a test speaks on its first thread alone. `was`: the map it was saved with, when that is
// not the one of `world`.
inline bool load(World& world, const State& state, life::Team& team, xr_string* const refused = nullptr,
    const life::Map* const was = nullptr)
{
    life::record::Bytes bytes;
    life::record::write(state, {}, world.rules(), was ? *was : world.map(), {}, bytes);
    State read;
    life::record::Pending pending;
    xr_vector<u8> asleep;
    xr_string why;
    const bool good = life::record::read(bytes, world.rules(), world.map(), read, pending, asleep, why);
    if (refused)
        *refused = why;
    else
        CHECK(good, "the save is refused: %s", why.c_str());
    if (!good)
        return false;
    const xr_vector<Fact> census = census_of(read);
    world.resume(std::move(read), census, team);
    return true;
}

inline u32 living(const State& s) { return u32(std::ranges::count_if(s.people, &Person::alive)); }
inline u32 count_told(const State& s, const EntryKind kind)
{
    return u32(std::ranges::count(s.journal, kind, &life::Entry::kind));
}
inline u32 packs(const State& s)
{
    return u32(std::ranges::count_if(
        s.companies, [](const Company& c) { return c.way != Way::Gone && c.family != none8; }));
}

// `unheard`: nobody answers for days what this world asks for, and a birth that waits too long is no fault of it.
inline void in_order(const World& world, const char* const when, const bool unheard = false)
{
    for (const xr_string& fault : world.check())
        if (!unheard || fault.find("has no answer") == xr_string::npos)
            CHECK(fault.empty(), "%s: %s", when, fault.c_str());
}

// Asks the parts of the core something about a state that nobody changes.
template <typename Question>
auto ask(const State& state, const Rules& rules, const life::Map& map, const Question& question)
{
    life::Alone alone;
    xr_vector<Intent> nothing;
    const life::Life life{const_cast<State&>(state), rules, map, alone, nothing};
    return question(life);
}

// ---- the game -------------------------------------------------------------------------------------------------------

struct Course // of a run
{
    u64 seed = 1;
    s32 speed = whole, people = whole, beasts = whole;
    Time slice = 30 * minute; // between two calls of the core
    bool walks = true;        // the player walks from base to base, and sits in each; else he stands at the first
    bool hazards = true;      // somebody tells the hour of the next one
    bool lines = true;        // the terrains admit somebody
};

constexpr float in_sight = 150.f; // metres: the game puts off whoever would appear nearer to the player

// Answers what the core wants done as the bridge of the game does, and tells it where the player is.
class Game
{
public:
    Game(const Ground& ground, const Course& course, life::Team& team, const xr_vector<Fact>* const census = nullptr)
        : world(ground.rules, ground.map), m_ground(ground), m_course(course), m_team(team),
          m_dice(course.seed ^ 0x67616d65, 1, 0)
    {
        started = census ? *census : populated(ground, course.people, m_object);
        if (census)
            m_object = ground.objects;
        if (!course.lines)
            for (Fact& fact : started)
                if (auto* const lines = std::get_if<fact::Lines>(&fact.what))
                    std::ranges::fill(lines->admitted, u8(0));
        beginning = {.seed = course.seed, .start = s64(begins) * 1000, .now = begins, .fresh = true,
            .speed = course.speed, .people = course.people, .beasts = course.beasts};
        world.compose(beginning, started, team);
        for (Index i = 0; i < map().places.size(); ++i)
            if (map().places[i].kinds & Kinds::Base)
                m_bases.push_back(i);
        m_vertex = map().places[0].vertex;
        m_leaves = begins + 6 * hour;
        look();
    }

    // One call of the core. Afterwards `said` holds what it wanted, `state` what was published.
    void step()
    {
        const Time until = world.now() + m_course.slice;
        entered.insert(entered.end(), m_facts.begin(), m_facts.end());
        world.step(m_facts, until, m_team);
        m_facts.clear();
        look();
    }

    template <typename Watch>
    void live(const Time length, const Watch& watch)
    {
        for (const Time end = world.now() + length; world.now() < end;)
        {
            step();
            watch(*this);
        }
    }
    void live(const Time length)
    {
        live(length, [](const Game&) {});
    }

    void tell(fact::Any what) { m_facts.push_back({world.now(), std::move(what)}); }

    [[nodiscard]] const Ground& ground() const { return m_ground; }
    [[nodiscard]] const Rules& rules() const { return *m_ground.rules; }
    [[nodiscard]] const life::Map& map() const { return *m_ground.map; }
    [[nodiscard]] const Course& course() const { return m_course; }
    [[nodiscard]] const Fvector& camera() const { return m_camera; }
    [[nodiscard]] Index camera_place() const { return m_path.empty() ? m_bases[m_base] : none; }
    [[nodiscard]] Index camera_level() const { return map().vertices[m_vertex].level; }

    World world;
    Beginning beginning;
    xr_vector<Fact> started;           // the census of the beginning
    xr_vector<Fact> entered;           // every fact since, each with the moment it was entered at
    xr_vector<Intent> said;            // by the last step
    std::shared_ptr<const State> state, before; // after it, and before it
    u32 put_off = 0;                   // births the core wanted in sight of the player
    std::vector<u32> taken;            // offers the player took and has not met yet

private:
    void look()
    {
        said.clear();
        world.take(said);
        before = std::move(state);
        state = world.publish();
        for (const Intent& one : said)
            std::visit([&](const auto& what) { on(one, what); }, one.what);
        walk();
        if (m_course.hazards)
            forecast();
    }

    [[nodiscard]] u16 number()
    {
        constexpr u16 last = 55000; // above it lie the terrains
        do
            m_object = u16(m_object % last + 1);
        while (state->person_of(m_object) != none || state->company_of(m_object) != none);
        return m_object;
    }

    void on(const Intent&, const auto&) {}

    void on(const Intent& said_so, const intent::Bear& bear)
    {
        const Index from = bear.from != none ? bear.from : bear.place;
        const Index vertex = from != none ? map().places[from].vertex : none;
        if (vertex == none || distance(vertex) < in_sight)
        {
            ++put_off;
            tell(fact::Void{.intent = said_so.number});
            return;
        }
        fact::SquadHere squad{.object = number(), .vertex = vertex, .place = from, .answers = said_so.number,
            .home = bear.place};
        if (bear.family != none8)
        {
            const life::Place& lair = map().places[bear.place != none ? bear.place : from];
            squad.section = 300u + bear.family;
            squad.family = bear.family;
            squad.count = u8(rules().families[bear.family].rare ? 1 : 2 + m_dice.below(4));
            squad.strength = u8(map().levels[lair.level].hardness / 34);
            tell(squad);
            return;
        }
        const auto birth = std::ranges::find(state->births, said_so.number, &life::Birth::intent);
        const bool role = birth != state->births.end() && birth->vacancy < state->vacancies.size();
        const Community& row = rules().communities[bear.community];
        const u32 people = role ? 1 : u32(m_dice.between(row.least, row.most));
        squad.section = 100u + bear.community;
        squad.community = bear.community;
        squad.kind = m_ground.kind_of(bear.community, people);
        tell(squad);
        const u32 hardness = map().levels[map().places[from].level].hardness;
        for (u32 i = 0; i < people; ++i)
        {
            const u32 step = std::min(m_dice.below(3) + hardness / 45, Limits::steps - 1);
            fact::PersonHere here;
            here.object = number();
            here.squad = squad.object;
            here.section = 1000u + bear.community * 4u + step;
            here.community = bear.community;
            here.rank = u16(rules().steps[step].from + m_dice.below(1000));
            here.evidence = u16(Evidence::Newborn | (row.radio ? Evidence::Radio : 0) | (role ? Evidence::Serves : 0));
            here.calling = role ? state->vacancies[birth->vacancy].calling : none8;
            here.purse = 500 + m_dice.below(1500);
            here.home = bear.place;
            here.name = xr_string("Newcomer ") + std::to_string(++m_newcomers).c_str();
            here.profile = xr_string("profile_") + std::to_string(m_newcomers % 8).c_str();
            tell(std::move(here));
        }
    }

    // A squad of his own where the journal says that it happened.
    [[nodiscard]] u16 alone(const Intent& said_so, const EntryKind kind, const u8 community)
    {
        fact::SquadHere squad{.object = number(), .section = 100u + community, .community = community,
            .kind = m_ground.kind_of(community, 1)};
        for (size_t i = state->journal.size(); i--;)
            if (const life::Entry& entry = state->journal[i]; entry.kind == kind && entry.who == said_so.serial)
            {
                squad.vertex = entry.vertex;
                squad.place = entry.place;
                break;
            }
        tell(squad);
        return squad.object;
    }

    void on(const Intent& said_so, const intent::Turn& turn)
    {
        if (state->person(said_so.serial) == none)
            return;
        const u16 body = number(), squad = alone(said_so, EntryKind::Turned, turn.community);
        tell(fact::Done{.intent = said_so.number, .serial = said_so.serial, .object = body,
            .section = 1000u + turn.community * 4u});
        tell(fact::Member{body, squad});
    }

    void on(const Intent& said_so, const intent::Join& join)
    {
        const Index person = state->person(said_so.serial);
        if (person == none || join.squad != 0xffff || state->people[person].company != none)
            return;
        tell(fact::Member{state->people[person].object, alone(said_so, EntryKind::Joined, join.community)});
    }

    void on(const Intent&, const intent::AskLines& asked)
    {
        const std::span<const u8> lines = m_ground.lines_of(asked.place);
        fact::Lines answer{.place = asked.place, .admitted = {lines.begin(), lines.end()}};
        if (!m_course.lines)
            std::ranges::fill(answer.admitted, u8(0));
        tell(std::move(answer));
    }

    void on(const Intent& said_so, const intent::Ask&)
    {
        const Index company = state->company_keyed(said_so.key);
        const Index at = company != none ? state->companies[company].place : none;
        if (at == none)
            return;
        const life::Level& land = map().levels[map().places[at].level];
        tell(fact::Chose{said_so.object, Index(land.first_place + m_dice.below(land.places))});
    }

    // One offer in five he takes, and does in two days what was asked for.
    void on(const Intent&, const intent::OfferMade& offer)
    {
        if (offer.key % 5)
            return;
        taken.push_back(offer.key);
        m_promised.emplace_back(world.now() + 2 * day, offer.key);
        tell(fact::Offered{.key = offer.key, .taken = true});
    }

    // ---- the player

    [[nodiscard]] float distance(const Index vertex) const
    {
        const life::Vertex& there = map().vertices[vertex];
        return m_camera.distance_to(Fvector().set(there.x, there.y, there.z));
    }

    void walk()
    {
        const Time now = world.now();
        while (!m_promised.empty() && m_promised.front().first <= now)
        {
            tell(fact::Offered{.key = m_promised.front().second, .done = true});
            std::erase(taken, m_promised.front().second);
            m_promised.pop_front();
        }
        if (m_course.walks && m_path.empty() && now >= m_leaves)
        {
            m_base = (m_base + 1) % m_bases.size();
            m_path = way(m_vertex, map().places[m_bases[m_base]].vertex);
            m_walked = 0;
        }
        else if (!m_path.empty())
            m_walked += u32(u64(m_course.slice) * rules().limit.pace / whole);
        while (!m_path.empty())
        {
            const u32 length = life::read::metres(map(), m_vertex, m_path.front());
            if (m_walked < length)
                break;
            m_walked -= length;
            m_vertex = m_path.front();
            m_path.pop_front();
            m_leaves = now + 12 * hour;
        }

        const life::Vertex& at = map().vertices[m_vertex];
        m_camera.set(at.x, at.y, at.z);
        if (!m_path.empty())
        {
            const life::Vertex& to = map().vertices[m_path.front()];
            const u32 length = std::max(life::read::metres(map(), m_vertex, m_path.front()), 1u);
            m_camera.lerp(Fvector().set(at.x, at.y, at.z), Fvector().set(to.x, to.y, to.z),
                float(m_walked) / float(length));
        }
        const bool night = life::hour_of(now) < 6;
        const fact::PlayerAt here{.vertex = m_vertex, .place = camera_place(), .level = at.level,
            .community = state->player.community, .step = 1, .asleep = night && m_path.empty()};
        const life::Player& known = state->player;
        if (known.vertex != here.vertex || known.place != here.place || known.asleep != here.asleep)
            tell(here);
    }

    [[nodiscard]] std::deque<Index> way(const Index from, const Index to) const
    {
        std::vector<u32> metres(map().vertices.size(), ~0u);
        std::vector<Index> before(map().vertices.size(), none);
        std::priority_queue<std::pair<u32, Index>, std::vector<std::pair<u32, Index>>, std::greater<>> open;
        metres[from] = 0;
        open.emplace(0u, from);
        while (!open.empty())
        {
            const auto [walked, at] = open.top();
            open.pop();
            if (walked != metres[at])
                continue;
            for (const life::Edge& edge : map().ways(at))
                if (walked + edge.length < metres[edge.to])
                {
                    metres[edge.to] = walked + edge.length;
                    before[edge.to] = at;
                    open.emplace(metres[edge.to], edge.to);
                }
        }
        std::deque<Index> path;
        if (metres[to] != ~0u)
            for (Index at = to; at != from; at = before[at])
                path.push_front(at);
        return path;
    }

    // ---- the sky

    void forecast()
    {
        for (size_t i = 0; i < state->hazards.size(); ++i)
        {
            const life::HazardState& hazard = state->hazards[i];
            const bool quiet = hazard.phase == HazardPhase::Quiet || hazard.phase == HazardPhase::Over;
            if (!quiet || hazard.hour != life::never)
                continue;
            const s32 often = std::max(life::read::curve(*state, rules(), life::Curves::Interval), 100);
            const Time pause = Time(life::part(m_dice.between(s32(30 * hour), s32(60 * hour)), often));
            tell(fact::Emission{.hazard = u8(i), .hour = world.now() + pause});
        }
    }

    const Ground& m_ground;
    Course m_course;
    life::Team& m_team;
    Dice m_dice;
    xr_vector<Fact> m_facts; // for the next step
    u16 m_object = 0;
    u32 m_newcomers = 0;

    std::vector<Index> m_bases;
    size_t m_base = 0;
    Index m_vertex = none;       // the player's
    std::deque<Index> m_path;    // the points before him; empty in a base
    u32 m_walked = 0;            // metres from m_vertex to the next one
    Time m_leaves = 0;
    Fvector m_camera{};
    std::deque<std::pair<Time, u32>> m_promised;
};

// The same life once more, out of the facts that were entered: in one step up to `until`, or with a cut at each of
// `cuts`.
inline void replay(World& world, const std::span<const Fact> facts, const Time until, life::Team& team,
    const std::span<const Time> cuts = {})
{
    size_t entered = 0;
    const auto go = [&](const Time to) {
        size_t end = entered;
        while (end < facts.size() && facts[end].time <= to)
            ++end;
        world.step(facts.subspan(entered, end - entered), to, team);
        entered = end;
    };
    for (const Time cut : cuts)
        if (cut > world.now() && cut < until)
            go(cut);
    go(until);
}

// What a run has brought, by kinds; asked after every step.
struct Brought
{
    u32 entries[size_t(EntryKind::Count)]{};
    u32 dead_of_hazards = 0;
    u32 newcomers = 0, litters = 0, roles = 0; // births asked for: people, packs, and people for a role
    u32 journeys = 0, hunts = 0;               // begun by people, by packs
    u32 told = 0;                              // over the air

    void operator()(const Game& game)
    {
        const State& s = *game.state;
        for (size_t i = s.journal.size(); i-- && s.journal[i].number >= game.before->next_entry;)
        {
            const life::Entry& entry = s.journal[i];
            ++entries[size_t(entry.kind)];
            dead_of_hazards += entry.kind == EntryKind::Lost && entry.cause == Cause::Hazard;
        }
        for (const Intent& said : game.said)
        {
            told += std::holds_alternative<intent::Say>(said.what);
            if (std::holds_alternative<intent::Go>(said.what))
            {
                const State& known = s.company_keyed(said.key) != none ? s : *game.before;
                const Index company = known.company_keyed(said.key);
                (company != none && known.companies[company].family != none8 ? hunts : journeys) += 1;
            }
            const auto* const bear = std::get_if<intent::Bear>(&said.what);
            if (!bear)
                continue;
            const auto birth = std::ranges::find(s.births, said.number, &life::Birth::intent);
            const bool role = birth != s.births.end() && birth->vacancy != 0xffff;
            ++(bear->family != none8 ? litters : role ? roles : newcomers);
        }
    }

    [[nodiscard]] u32 of(const EntryKind kind) const { return entries[size_t(kind)]; }
};

// ---- the judge ------------------------------------------------------------------------------------------------------

// Whether what the core did by itself lies within the frame of LIFE.md, 7. Written after the table there and not after
// the code that keeps to it: only the rows are the same.
class Judge
{
public:
    Judge(const Ground& ground, const State& composed) : m_ground(ground)
    {
        const life::Map& m = *ground.map;
        const size_t communities = ground.rules->communities.size(), levels = m.levels.size();
        m_homes.assign(communities * levels, false);
        for (size_t community = 0; community < communities; ++community)
            for (size_t level = 0; level < levels; ++level)
            {
                u32 held = 0;
                for (u32 i = 0; i < m.levels[level].places; ++i)
                    if (const size_t place = m.levels[level].first_place + i;
                        composed.places[place].first_owner == community)
                        held += m.places[place].kinds & Kinds::Base ? 2 : 1;
                m_homes[community * levels + level] = held > 1;
            }
        m_beside.assign(levels * levels, false);
        for (const life::Vertex& vertex : m.vertices)
            for (u32 i = 0; i < vertex.edges; ++i)
                m_beside[vertex.level * levels + m.vertices[m.edges[vertex.first_edge + i].to].level] = true;
    }

    // Why a journey is none of theirs; null when it is, and of what a script asked for.
    [[nodiscard]] pcstr journey(const State& s, const Company& c, const intent::Go& go) const
    {
        constexpr u16 of_others = CompanyFlags::Held | CompanyFlags::Foreign | CompanyFlags::Player | CompanyFlags::Led;
        const Rules& r = *m_ground.rules;
        if (c.family != none8 || c.urgency == Urgency::Order || c.flags & of_others || go.outing >= r.outings.size() ||
            c.flags & CompanyFlags::Home)
            return nullptr;
        const Outing& row = r.outings[go.outing];
        const Community& faction = r.communities[c.community];
        if (faction.acts[go.outing] == May::Never)
            return "its faction never does it";
        if (!faction.known &&
            (row.kind == OutingKind::Toll || row.kind == OutingKind::Caravan || row.kind == OutingKind::Raid))
            return "nobody has described its faction";
        if (c.kind < r.squads.size() &&
            (r.squads[c.kind].only_orders || r.squads[c.kind].acts[go.outing] == May::Never))
            return "its kind of squad never does it";
        if (r.steps[c.step].acts[go.outing] == May::Never)
            return "its rank never does it";
        const life::Place& place = m_ground.map->places[go.goal];
        // (A guide goes on to the home of those he has met.)
        const Index self = s.company_keyed(c.key);
        const bool guides = row.kind == OutingKind::Guide && std::ranges::any_of(s.companies, [&](const Company& led) {
            return led.way != Way::Gone && led.with == self && led.home == go.goal;
        });
        if (row.goal && !(place.kinds & row.goal) && !guides)
            return "the place is none for it";
        if (go.goal == c.home || row.kind == OutingKind::Leaving)
            return nullptr;
        const bool lives_there = c.home != none && m_ground.map->places[c.home].level == place.level;
        const u32 hardness = lives_there ? 0 : m_ground.map->levels[place.level].hardness;
        for (Index i = c.first; i < s.people.size(); i = s.people[i].next)
            if (const life::Step& step = r.steps[s.people[i].step]; hardness > std::max(step.alone, step.led))
                return "the region is too hard for one of them";
        const u32 reach = u32(faction.reach) + (faction.beyond >> go.outing & 1);
        return reaches(c, reach, place.level) ? nullptr : "it is too far from home";
    }

    // Why nobody of `was` becomes one of `is`; null when he may.
    [[nodiscard]] pcstr change(const Person& person, const u8 was, const u8 is) const
    {
        if (was == is)
            return nullptr;
        if (!(m_ground.rules->communities[is].joins & community_bit(was)))
            return "they do not take his people";
        if (!person.step)
            return "a beginner is not taken";
        return person.freedom >= Freedom::Tethered ? "he has a place and a role" : nullptr;
    }

    // Why two do not make a truce; null when they may.
    [[nodiscard]] pcstr truce(const State& s, const life::Truce& truce) const
    {
        const Index a = s.company_keyed(truce.a), b = s.company_keyed(truce.b);
        if (a == none || b == none)
            return nullptr;
        const u8 x = s.companies[a].community, y = s.companies[b].community;
        if (x == none8 || y == none8)
            return "beasts keep no word";
        return x != y && m_ground.rules->pair(x, y).kind == PairKind::Blood ? "between them there is no word" : nullptr;
    }

private:
    [[nodiscard]] bool at_home(const u8 community, const size_t level) const
    {
        return m_homes[community * m_ground.map->levels.size() + level];
    }

    [[nodiscard]] bool reaches(const Company& c, const u32 reach, const Index level) const
    {
        const life::Map& m = *m_ground.map;
        const Index home = c.home != none ? m.places[c.home].level : none;
        const Index here = c.vertex != none ? m.vertices[c.vertex].level : none;
        if (reach >= u32(life::Reach::Anywhere) || level == home || level == here)
            return true;
        if (reach == u32(life::Reach::Level))
            return false;
        if (at_home(c.community, level))
            return true;
        if (reach == u32(life::Reach::Home))
            return false;
        for (size_t other = 0; other < m.levels.size(); ++other)
            if (m_beside[level * m.levels.size() + other] && (other == home || at_home(c.community, other)))
                return true;
        return false;
    }

    const Ground& m_ground;
    std::vector<bool> m_homes;  // [community * levels + level]
    std::vector<bool> m_beside; // [level * levels + level]
};

struct Outside
{
    u32 journeys = 0, changes = 0, truces = 0;
    xr_string first; // of them, in words

    [[nodiscard]] u32 all() const { return journeys + changes + truces; }
};

// Holds what the last step brought against the judge. A company that has lost or found somebody since it set out is not
// asked: who led it then is not known any more.
inline void judge(const Game& game, const Judge& judge, Outside& outside)
{
    const State& s = *game.state;
    const State& was = *game.before;
    const auto note = [&](u32& count, const pcstr why, const xr_string& who) {
        if (!why)
            return;
        if (!count++ && outside.first.empty())
            outside.first = who + ": " + why;
    };
    for (const Intent& said : game.said)
    {
        const auto* const go = std::get_if<intent::Go>(&said.what);
        if (!go || go->goal >= s.places.size())
            continue;
        const Index i = s.company_keyed(said.key), then = was.company_keyed(said.key);
        if (i == none || then == none || s.companies[i].generation != said.generation ||
            s.companies[i].count != was.companies[then].count || s.companies[i].goal != go->goal)
            continue;
        // Whoever lost his home in the same step had set out from it.
        Company c = s.companies[i];
        if (c.home == none)
            c.home = was.companies[then].home;
        const xr_string outing = go->outing < game.rules().outings.size() ? game.rules().outings[go->outing].name : "";
        const xr_string faction = c.community != none8 ? game.rules().communities[c.community].name : "";
        note(outside.journeys, judge.journey(s, c, *go), faction + ", " + outing);
    }
    for (size_t i = s.journal.size(); i-- && s.journal[i].number >= was.next_entry;)
    {
        const life::Entry& entry = s.journal[i];
        if (entry.kind != EntryKind::Joined || !(entry.flags & life::EntryFlags::Community))
            continue;
        const Index then = was.person(entry.who);
        if (then == none || entry.about >= game.rules().communities.size())
            continue;
        const Person& person = was.people[then];
        note(outside.changes, judge.change(person, person.community, u8(entry.about)),
            game.rules().communities[person.community].name + " to " + game.rules().communities[entry.about].name);
    }
    for (const life::Truce& truce : s.truces)
        note(outside.truces, judge.truce(s, truce), "a truce");
}
} // namespace worlds
