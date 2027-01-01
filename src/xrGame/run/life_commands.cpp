// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "run/life_commands.h"

#include "alife/life_view.h"
#include "interface/GameUI.h"
#include "interface/HUDManager.h"
#include "xrInterface/Views/Pda/UIMapWnd.h"
#include "xrInterface/Views/Pda/UIMap.h"
#include "xrInterface/Views/Pda/UIPdaWnd.h"
#include "xrInterface/Views/Pda/UITaskWnd.h"
#include "object/Level.h"
#include "run/life_decisions.h"
#include "run/life_game.h"
#include "run/life_stories.h"
#include "script/life_script.h"

#include "xrCore/Tuning.h"
#include "xrEngine/XR_IOConsole.h"
#include "xrEngine/xr_ioc_cmd.h"
#include "xrLife/Names.h"
#include "xrLife/World.h"
#include "xrScriptEngine/script_engine.hpp"
#include "xrUICore/Paint/UICanvas.h"
#include "xrUICore/UIQuads.h"
#include "xrUICore/ui_base.h"

#include <array>
#include <cmath>

namespace LifeCommands
{
namespace
{
using life::Index;
using life::none;
using life::none8;
using life::Serial;
using life::Time;
using LifeView::World;

// ---- lines of the log -----------------------------------------------------------------------------------------------

// A list of words between commas, broken where a line of the log would be too long.
class List
{
    xr_string m_line;
    const pcstr m_name;
    bool m_said = false;

public:
    explicit List(const pcstr name) : m_name(name) {}
    ~List()
    {
        if (!m_line.empty() || !m_said)
            Msg("-   %s: %s", m_name, m_line.empty() ? "none" : m_line.c_str());
    }
    List(const List&) = delete;
    List& operator=(const List&) = delete;

    void operator()(const xr_string& word)
    {
        if (m_line.size() + word.size() > 180)
        {
            Msg("-   %s: %s", m_name, m_line.c_str());
            m_said = true;
            m_line.clear();
        }
        m_line += (m_line.empty() ? "" : ", ") + word;
    }
};

template <class... Values>
xr_string text(const pcstr format, const Values&... values)
{
    string512 line;
    xr_sprintf(line, format, values...);
    return line;
}

template <class Row>
pcstr row_name(const xr_vector<Row>& rows, const size_t at, const pcstr missing = "none")
{
    return at < rows.size() ? rows[at].name.c_str() : missing;
}

template <size_t Count>
pcstr name_in(const pcstr (&all)[Count], const size_t at)
{
    return at < Count ? all[at] : "unknown";
}

xr_string clock_of(const World& world, const Time at)
{
    if (!at || at == life::never)
        return "never";
    const Time start = Time((world.state->clock.start - world.state->origin) / 1000);
    return text("day %d, %02u:%02u", int(life::day_of(at)) - int(life::day_of(start)) + 1, life::hour_of(at),
        life::second_of_day(at) / life::minute % 60);
}

xr_string name_of(const World& world, const Serial who)
{
    if (who == life::nobody)
        return "nobody";
    if (who == life::the_player)
        return "the player";
    const life::State& s = *world.state;
    const Index i = s.person(who);
    const pcstr name = s.name(s.name_of(who));
    if (i == none)
        return text("%s (#%u, gone)", *name ? name : "somebody", who);
    return text("%s (#%u, object %u)", *name ? name : "somebody", who, u32(s.people[i].object));
}

xr_string name_of_company(const World& world, const Index i)
{
    const life::Company& company = world.state->companies[i];
    const pcstr whose = company.family == none8 ? row_name(world.rules->communities, company.community)
                                                : row_name(world.rules->families, company.family);
    return text("%u %s, squad %u", u32(company.count), whose, u32(company.object));
}

xr_string line_of(const World& world, const life::Entry& entry)
{
    const life::Rules& rules = *world.rules;
    xr_string about;
    using namespace life;
    if (entry.flags & EntryFlags::Beasts)
        about = text(", %s", row_name(rules.families, entry.about));
    else if (entry.flags & EntryFlags::Community)
        about = text(", %s", row_name(rules.communities, entry.about));
    else if (entry.flags & EntryFlags::Company)
        about = text(", company %u", entry.about);
    if (entry.who != nobody)
        about += ", " + name_of(world, entry.who);
    if (entry.whom != nobody)
        about += " - " + name_of(world, entry.whom);
    return text("%u, %s: %s%s, at %s", entry.number, clock_of(world, entry.time).c_str(),
        name_in(names::entries, size_t(entry.kind)), about.c_str(),
        row_name(world.map->places, entry.place, "no place"));
}

// ---- whom a command is about ----------------------------------------------------------------------------------------

xr_string trimmed(const pcstr args)
{
    xr_string word(args ? args : "");
    const size_t first = word.find_first_not_of(" \t"), last = word.find_last_not_of(" \t");
    return first == xr_string::npos ? xr_string() : word.substr(first, last - first + 1);
}

bool is_number(const xr_string& word)
{
    return !word.empty() && word.size() < 10 &&
        std::ranges::all_of(word, [](const char c) { return c >= '0' && c <= '9'; });
}

const World* world_or_word()
{
    const World& world = LifeView::Now();
    if (world)
        return &world;
    Msg("! The life of the world is not there: no game is loaded, or it is still being made");
    return nullptr;
}

// The object the player looks at, when nothing is named.
u16 looked_at()
{
    if (!g_pGameLevel || !g_pGameLevel->bReady)
        return 0xffff;
    const IGameObject* const object = HUD().GetCurrentRayQuery().O;
    return object ? object->ID() : u16(0xffff);
}

// A number is an object's, one after `#` is for all time, anything else is a part of a name.
Index person_named(const World& world, const xr_string& word)
{
    const life::State& s = *world.state;
    if (word.empty())
    {
        const u16 object = looked_at();
        return object == 0xffff ? none : s.person_of(object);
    }
    if (is_number(word))
        return s.person_of(u16(std::min(atoi(word.c_str()), 0xffff)));
    if (word[0] == '#' && is_number(word.substr(1)))
        return s.person(u32(atoi(word.c_str() + 1)));
    Index found = none;
    u32 count = 0;
    const xr_string part = xr_lowered(word);
    for (Index i = 0; i < s.people.size(); ++i)
    {
        if (!s.people[i].alive() || xr_lowered(s.name(s.pasts[i].name)).find(part) == xr_string::npos)
            continue;
        if (++count > 1 && count <= 12)
            Msg("-   also %s", name_of(world, s.people[i].serial).c_str());
        else if (count == 1)
            found = i;
    }
    if (count > 12)
        Msg("-   and %u more", count - 12);
    return found;
}

Index company_named(const World& world, const xr_string& word)
{
    u16 object = 0xffff;
    if (word.empty())
        object = looked_at();
    else if (is_number(word))
        object = u16(std::min(atoi(word.c_str()), 0xffff));
    return object == 0xffff ? none : world.state->company_of(object);
}

// ---- life_who -------------------------------------------------------------------------------------------------------

void who(const pcstr args)
{
    const World* const world = world_or_word();
    if (!world)
        return;
    const life::State& s = *world->state;
    const life::Rules& rules = *world->rules;
    const Index i = person_named(*world, trimmed(args));
    if (i == none)
        return Msg("! life_who: nobody of that name or number; look at somebody, or give an object, #serial or a name");
    using namespace life;
    const Person& person = s.people[i];
    const Past& past = s.pasts[i];
    const Time now = LifeView::Moment();

    Msg("* %s: %s, %s, %s", name_of(*world, person.serial).c_str(), row_name(rules.communities, person.community),
        row_name(rules.callings, person.calling), name_in(LifeScript::freedoms, size_t(person.freedom)));
    Msg("-   %s of rank %u, health %u, money %u%s%s%s%s", name_in(names::steps, person.step), u32(person.rank),
        u32(person.health), person.purse, person.wounded(now) ? ", wounded" : "",
        person.marks & Marks::Leads ? ", leads" : "", person.marks & Marks::Service ? ", serves" : "",
        person.marks & Marks::OnDuty ? ", on duty for the player" : "");
    if (const xr_string kept = LifeScript::Kept(person.serial); !kept.empty())
        Msg("-   kept: %s", kept.c_str());
    Msg("-   home %s; does %s until %s, at %s", row_name(world->map->places, person.home),
        row_name(rules.activities, person.activity, "nothing"), clock_of(*world, person.until).c_str(),
        person.seat < world->map->seats.size()
            ? text("%s of %s", name_in(LifeScript::seats, size_t(world->map->seats[person.seat].kind)),
                  row_name(world->map->places, world->map->seats[person.seat].place))
                  .c_str()
            : "no seat");
    if (person.company < s.companies.size())
        Msg("-   goes with %s, %s", name_of_company(*world, person.company).c_str(),
            name_in(LifeScript::ways, size_t(s.companies[person.company].way)));
    Msg("-   came %s by %s: %s; dreams of %s", clock_of(*world, past.entered).c_str(),
        row_name(world->map->places, past.came_by, "a way nobody knows"), row_name(rules.origins, past.origin),
        row_name(rules.dreams, past.dream, "nothing"));
    {
        List character("character");
        for (u32 trait = 0; trait < Limits::traits; ++trait)
            character(text("%s %d", names::traits[trait], int(person.traits[trait])));
    }
    {
        List needs("needs, of a hundred");
        for (u32 need = 0; need < Limits::needs; ++need)
        {
            const u64 grown = u64(since(now, person.met[need])) * 100 / u32(std::max(rules.needs_period[need], 1));
            needs(text("%s %u", names::needs[need], u32(std::min<u64>(grown, 100))));
        }
    }
    {
        const u16 counts[]{
            past.people, past.beasts, past.artefacts, past.outings, past.wounds, past.saved, past.places};
        List tally("counts");
        for (size_t row = 0; row < std::size(counts); ++row)
            tally(text("%s %u", name_in(names::tallies, row), u32(counts[row])));
    }
    {
        List ties("ties");
        for (const Tie& tie : past.ties)
            if (tie.who != nobody)
                ties(text("%s %s %d", name_in(names::ties, size_t(tie.kind)), name_of(*world, tie.who).c_str(),
                    int(tie.value)));
    }
    for (const life::Memory& memory : past.memories)
        if (const Entry* const entry = memory.entry ? s.entry(memory.entry) : nullptr)
            Msg("-   %s it: %s", name_in(names::parts, memory.part), line_of(*world, *entry).c_str());
}

// ---- life_why -------------------------------------------------------------------------------------------------------

void say_reasons(const life::Reason (&reasons)[3])
{
    List why("because of");
    for (const life::Reason reason : reasons)
        if (reason != life::Reason::Base)
            why(name_in(LifeScript::reasons, size_t(reason)));
}

void why(const pcstr args)
{
    const World* const world = world_or_word();
    if (!world)
        return;
    const life::State& s = *world->state;
    const life::Rules& rules = *world->rules;
    const xr_string word = trimmed(args);
    const Index person = person_named(*world, word);
    const Index company = person != none ? s.people[person].company : company_named(*world, word);
    if (person == none && company == none)
        return Msg("! life_why: nobody of that name or number; look at somebody, or give a person or a squad");

    if (person != none)
    {
        const life::read::Purpose purpose = life::read::purpose(s, rules, person);
        Msg("* %s: outing %s, does %s, to %s", name_of(*world, s.people[person].serial).c_str(),
            row_name(rules.outings, purpose.outing), row_name(rules.activities, purpose.activity, "nothing"),
            row_name(world->map->places, purpose.place, "nowhere"));
        if (company >= s.companies.size())
            return say_reasons(purpose.reasons);
    }
    using namespace life;
    const Company& of = s.companies[company];
    Msg("* %s: %s, outing %s, from %s to %s, urgency %s, until %s", name_of_company(*world, company).c_str(),
        name_in(LifeScript::ways, size_t(of.way)), row_name(rules.outings, of.outing),
        row_name(world->map->places, of.place != none ? of.place : of.came_from),
        row_name(world->map->places, of.goal, "nowhere"), name_in(LifeScript::urgencies, size_t(of.urgency)),
        clock_of(*world, of.until).c_str());
    if (const LifeScript::OrderOf* const order = LifeScript::Order(of.key))
        Msg("-   ordered by %s%s%s", order->owner.c_str(), order->purpose.empty() ? "" : ": ", order->purpose.c_str());
    if (of.flags & (Flags::Held | Flags::Foreign))
        Msg("-   a script leads it");
    say_reasons(of.reasons);
    if (of.family != none8)
        return;
    // What was never weighed, however much it was wanted.
    const u32 open = admitted(s, rules, *world->map, company);
    List left("its frame leaves open"), closed("its frame closes");
    for (size_t outing = 0; outing < rules.outings.size(); ++outing)
        (open >> outing & 1 ? left : closed)(rules.outings[outing].name);
}

// ---- life_place -----------------------------------------------------------------------------------------------------

void place(const pcstr args)
{
    const World* const world = world_or_word();
    if (!world)
        return;
    using namespace life;
    const State& s = *world->state;
    const Rules& rules = *world->rules;
    const Map& map = *world->map;
    const xr_string word = trimmed(args);
    const Index i = word.empty() ? s.player.place
        : is_number(word)        ? map.place_of(u16(std::min(atoi(word.c_str()), 0xffff)))
                                 : map.place_named(word.c_str());
    if (i >= s.places.size())
        return Msg("! life_place: no such place; stand at one, or give the name or the number of a terrain");
    const Place& it = map.places[i];
    const PlaceState& state = s.places[i];
    Msg("* %s (object %u), level %s, region %s", it.name.c_str(), u32(it.object), row_name(map.levels, it.level),
        row_name(map.regions, it.region));
    {
        List kinds("is");
        for (size_t bit = 0; bit < std::size(names::places); ++bit)
            if (it.kinds >> bit & 1)
                kinds(names::places[bit]);
    }
    Msg("-   held by %s, at first by %s; garrison %u, room for %u: %u there, %u on the way, %u packs",
        row_name(rules.communities, state.owner, "nobody"), row_name(rules.communities, state.first_owner, "nobody"),
        u32(state.garrison), u32(it.room), u32(state.stay), u32(state.coming), u32(state.beasts));
    Msg("-   fear %d, artefacts %u, attacks beaten off or not: %u, changed hands %s, nest cleared %s",
        read::fear(s, rules, i, LifeView::Moment()), u32(state.stock / 10), u32(state.trouble),
        clock_of(*world, state.changed).c_str(), clock_of(*world, state.cleared).c_str());
    const auto marked = [&](const u8 flag, const pcstr word_of_it) { return state.flags & flag ? word_of_it : ""; };
    Msg("-   %s%s%s%s%s%s", it.can_fall ? "may fall" : "never falls", marked(PlaceFlags::Told, ", told of"),
        marked(PlaceFlags::Closed, ", closed"), marked(PlaceFlags::Homes, ", home of the story"),
        marked(PlaceFlags::Given, ", given by a script"), marked(PlaceFlags::Fallen, ", fallen"));
    if (const xr_string claimed = LifeScript::Claimed(it.name); !claimed.empty())
        Msg("-   claimed by %s", claimed.c_str());
    {
        List seats("seats, taken of all");
        for (u32 kind = 0; kind < u32(SeatKind::Count); ++kind)
        {
            u32 taken = 0;
            for (u32 seat = it.first_seat; seat < it.first_seat + it.seats; ++seat)
                taken += u32(map.seats[seat].kind) == kind && seat < s.seats.size() && s.seats[seat] != nobody;
            if (it.seats_of[kind])
                seats(text("%s %u of %u", LifeScript::seats[kind], taken, u32(it.seats_of[kind])));
        }
    }
    {
        List admits("admits by its lines");
        for (u32 column = 0; column < rules.communities.size() + rules.families.size(); ++column)
            if (s.line(rules, i, column))
                admits(column < rules.communities.size()
                        ? rules.communities[column].name
                        : rules.families[column - rules.communities.size()].name);
    }
    if (const auto store = std::ranges::find(s.stores, i, &Store::place); store != s.stores.end())
    {
        List goods("goods, days and supply of a thousand");
        for (u32 good = 0; good < Limits::goods; ++good)
            goods(text("%s %.1f, %d%s", names::goods[good], store->days[good] / double(whole), store->index[good],
                store->ordered >> good & 1 ? ", ordered" : ""));
    }
    for (Index company = 0; company < s.companies.size(); ++company)
        if (const Company& of = s.companies[company]; of.key && of.way != Way::Gone && (of.place == i || of.goal == i))
            Msg("-   %s %s%s%s", of.place == i ? "here:" : "comes:", name_of_company(*world, company).c_str(),
                of.outing == none8 ? "" : ", ", row_name(rules.outings, of.outing, ""));
}

// ---- life_faction ---------------------------------------------------------------------------------------------------

void say_faction(const World& world, const u8 community, const bool all)
{
    using namespace life;
    const State& s = *world.state;
    const Rules& rules = *world.rules;
    const read::Faction counts = read::faction(s, *world.map, community);
    if (!all && !counts.people && !counts.places)
        return;
    Msg("* %s: %u people of %u at the start, %u squads, %u places, %u bases", rules.communities[community].name.c_str(),
        counts.people, community < s.populations.size() ? u32(s.populations[community].start) : 0u, counts.companies,
        counts.places, counts.bases);
    const Campaign war = community < s.campaigns.size() ? s.campaigns[community] : Campaign{};
    if (war.defender != none8 && (war.stage != WarStage::None || war.stake != none))
        Msg("-   %s against %s for %s, from %s: morale %d, tries %u, next %s",
            name_in(LifeScript::stages, size_t(war.stage)), row_name(rules.communities, war.defender),
            row_name(world.map->places, war.stake), row_name(world.map->places, war.base), war.morale, u32(war.tries),
            clock_of(world, war.next).c_str());
    const size_t communities = rules.communities.size();
    if (!all || s.relations.size() != communities * communities)
        return;
    List relations("relations, tension of a thousand");
    for (size_t other = 0; other < communities; ++other)
    {
        if (other == community)
            continue;
        const Relation& relation = s.relations[size_t(community) * communities + other];
        const bool truce = relation.truce > s.now;
        const s32 tension = life::read::tension(s, rules, community, u8(other), s.now);
        if (relation.value || tension || truce)
            relations(text("%s %d (%s), %d%s", rules.communities[other].name.c_str(), int(relation.value),
                name_in(LifeScript::pairs, size_t(rules.pair(community, u8(other)).kind)), tension,
                truce ? ", truce" : ""));
    }
}

void faction(const pcstr args)
{
    const World* const world = world_or_word();
    if (!world)
        return;
    const xr_string word = trimmed(args);
    if (word.empty())
    {
        for (size_t i = 0; i < world->rules->communities.size(); ++i)
            say_faction(*world, u8(i), false);
        return;
    }
    const u8 community = world->rules->community_named(word.c_str());
    if (community == none8)
        return Msg("! life_faction: there is no community [%s]", word.c_str());
    say_faction(*world, community, true);
}

// ---- life_decisions, life_check, life_days, life_facts, life_stories ------------------------------------------------

void decisions(pcstr)
{
    if (!world_or_word())
        return;
    for (size_t i = 0; i < size_t(LifeDecisions::Decision::Count); ++i)
    {
        const auto decision = LifeDecisions::Decision(i);
        if (LifeDecisions::HeldByScript(decision))
            Msg("- %s: a script, %s", LifeDecisions::NameOf(decision), LifeDecisions::Holder(decision));
        else
            Msg("- %s: the life", LifeDecisions::NameOf(decision));
    }
    const LifeGame::Costs costs = LifeGame::Cost();
    Msg("- milliseconds of a frame: facts %.3f, acts %.3f, scripts %.3f; of the last job %.2f; %u wait, %u jobs",
        costs.facts, costs.apply, costs.scripts, costs.step, costs.waiting, costs.jobs);
}

void check(pcstr)
{
    const World* const world = world_or_word();
    if (!world)
        return;
    const life::State& s = *world->state;
    const xr_vector<xr_string> faults = life::check(s, *world->rules, *world->map, LifeGame::Awaited());
    constexpr size_t most = 40;
    for (size_t i = 0; i < std::min(faults.size(), most); ++i)
        Msg("! %s", faults[i].c_str());
    if (faults.size() > most)
        Msg("! and %zu more", faults.size() - most);
    const auto people = std::ranges::count_if(s.people, &life::Person::alive);
    const auto companies =
        std::ranges::count_if(s.companies, [](const life::Company& of) { return of.key && of.way != life::Way::Gone; });
    Msg("%s life_check: %zu faults; %zu people, %zu companies, %zu places, %zu entries, %s",
        faults.empty() ? "*" : "!", faults.size(), size_t(people), size_t(companies), s.places.size(),
        s.journal.size(), clock_of(*world, s.now).c_str());
}

// The debug mode of the game: _g.script sets DEV_DEBUG from -dbg.
bool is_developers()
{
    if (!GEnv.ScriptEngine)
        return false;
    lua_State* const L = GEnv.ScriptEngine->lua();
    lua_pushstring(L, "DEV_DEBUG");
    lua_rawget(L, LUA_GLOBALSINDEX);
    const bool on = lua_toboolean(L, -1) != 0;
    lua_pop(L, 1);
    return on;
}

void days(const pcstr args)
{
    if (!world_or_word())
        return;
    const xr_string word = trimmed(args);
    if (!is_developers())
        return Msg("! life_days: only in the debug mode of the game (-dbg)");
    const u32 count = is_number(word) ? u32(atoi(word.c_str())) : 0;
    if (!count || count > 365)
        return Msg("! life_days: a number of days, 1 to 365");
    Msg("* life_days: %u days pass", count);
    LifeGame::LetPass(count);
}

void facts(const pcstr args)
{
    if (!world_or_word())
        return;
    const xr_string file = trimmed(args);
    if (file.empty() || file == "off")
    {
        LifeGame::Record(nullptr);
        return Msg("* life_facts: nothing is recorded");
    }
    if (file.find_first_of("/\\:*?\"<>|") != xr_string::npos || file.find("..") != xr_string::npos)
        return Msg("! life_facts: a name of a file and no path, it is written beside the log");
    LifeGame::Record(file.c_str());
    Msg("* life_facts: recorded to %s until `life_facts off`", file.c_str());
}

// The texts are the new ones at once; who tells what goes by the files of the last load until the next.
void stories(pcstr)
{
    const World* const world = world_or_word();
    if (!world)
        return;
    life::Rules read = *world->rules;
    xr_vector<xr_string> faults;
    LifeStories::Read(read, faults);
    for (const xr_string& fault : faults)
        Msg("! %s", fault.c_str());
    Msg("%s life_stories: %zu stories, %zu files left out", faults.empty() ? "*" : "!", read.stories.size(),
        faults.size());
}

// ---- life_map: the life over the map of the PDA ---------------------------------------------------------------------

constexpr pcstr map_name = "life_map";

struct Look
{
    using Color = std::array<u32, 3>;
    Fvector2 shade;
    Color blood, way_of_nobody, place_of_nobody, company_frame_color;
    u32 way_opacity, death_opacity, death_fades_by, place_opacity, place_of_nobody_opacity;
    u32 fear_opacity, fear_opacity_more, goal_opacity;
    Time deaths_shown;
    float death_size, base_size, place_size, fear_frame, company_frame, company_size, beasts_size;

    void Read(const Tuning::Section& in)
    {
        in(shade, "shade", 0.f, 1.f);
        in(blood, "blood", 0, 255);
        in(way_opacity, "way_opacity", 0, 255);
        in(way_of_nobody, "way_of_nobody", 0, 255);
        in(deaths_shown, "deaths_shown", 1, 100);
        deaths_shown *= life::day;
        in(death_opacity, "death_opacity", 0, 255);
        in(death_fades_by, "death_fades_by", 0, death_opacity);
        in(death_size, "death_size");
        in(base_size, "base_size");
        in(place_size, "place_size");
        in(place_opacity, "place_opacity", 0, 255);
        in(place_of_nobody, "place_of_nobody", 0, 255);
        in(place_of_nobody_opacity, "place_of_nobody_opacity", 0, 255);
        in(fear_frame, "fear_frame");
        in(fear_opacity, "fear_opacity", 0, 255);
        in(fear_opacity_more, "fear_opacity_more", 0, 255 - fear_opacity);
        in(company_frame, "company_frame");
        in(company_frame_color, "company_frame_color", 0, 255);
        in(company_size, "company_size");
        in(beasts_size, "beasts_size");
        in(goal_opacity, "goal_opacity", 0, 255);
    }
};
const Tuning::Table<Look> g_look{"engine_life_map"};

u32 colour_of(const Look::Color& color, const u32 alpha) { return color_rgba(color[0], color[1], color[2], alpha); }

// The same one is always the same colour, whatever a module names it.
u32 colour_of(const xr_string& name, const u32 alpha)
{
    const u32 mark = crc32(name.c_str(), u32(name.size()));
    const float hue = float(mark % 360) / 60.f, darkest = g_look->shade.x, lightest = g_look->shade.y;
    const float shade = darkest + float(mark >> 16 & 0xff) / (255.f / (lightest - darkest));
    const auto channel = [&](const float shift) {
        const float at = std::fmod(hue + shift, 6.f);
        return u32(255.f * shade * clampr(std::fabs(at - 3.f) - 1.f, 0.f, 1.f));
    };
    return color_rgba(channel(0.f), channel(4.f), channel(2.f), alpha);
}

class Overlay final : public CUIWindow
{
    ui_shader m_shader;
    CUIMapWnd& m_window;
    xr_vector<UIVertex> m_lines;
    xr_vector<CUILevelMap*> m_maps; // of Map::levels; null for one the map has not

    [[nodiscard]] bool to_screen(const Index level, const float x, const float z, Fvector2& at) const
    {
        CUILevelMap* const map = level < m_maps.size() ? m_maps[level] : nullptr;
        if (!map)
            return false;
        Fvector2 corner;
        map->GetAbsolutePos(corner);
        at = map->ConvertRealToLocal(Fvector2().set(x, z), true);
        at.add(corner);
        UI().ClientToScreenScaled(at);
        return true;
    }

    void line(const Fvector2& from, const Fvector2& to, const u32 color)
    {
        m_lines.push_back({from.x, from.y, 0.f, color, 0.f, 0.f});
        m_lines.push_back({to.x, to.y, 0.f, color, 0.f, 0.f});
    }

    static void square(UIQuads& quads, const Fvector2& at, const float half, const u32 color)
    {
        quads.Rect(Fvector2().set(at.x - half, at.y - half), Fvector2().set(at.x + half, at.y + half),
            Fvector2().set(0.f, 0.f), Fvector2().set(0.f, 0.f), color);
    }

    [[nodiscard]] bool to_screen(const World& world, const Index vertex, Fvector2& at) const
    {
        if (vertex >= world.map->vertices.size())
            return false;
        const life::Vertex& point = world.map->vertices[vertex];
        return to_screen(point.level, point.x, point.z, at);
    }

    // The ways, in the colour of their region; the red ones are those somebody was killed on of late.
    void draw_ways(const World& world)
    {
        const life::Map& map = *world.map;
        for (Index from = 0; from < map.vertices.size(); ++from)
        {
            Fvector2 a, b;
            if (!to_screen(world, from, a))
                continue;
            const Index level = map.vertices[from].level;
            const Index region = level < map.levels.size() ? map.levels[level].region : none;
            const u32 color = region < map.regions.size() ? colour_of(map.regions[region].name, g_look->way_opacity)
                                                          : colour_of(g_look->way_of_nobody, g_look->way_opacity);
            for (const life::Edge& edge : map.ways(from))
                if (edge.to > from && to_screen(world, edge.to, b))
                    line(a, b, color);
        }
        const life::State& s = *world.state;
        const Time shown = g_look->deaths_shown;
        const float size = g_look->death_size;
        for (auto entry = s.journal.rbegin(); entry != s.journal.rend() && life::since(s.now, entry->time) < shown;
            ++entry)
        {
            Fvector2 at;
            if ((entry->kind != life::EntryKind::Killed && entry->kind != life::EntryKind::Lost &&
                    entry->kind != life::EntryKind::Robbed) ||
                !to_screen(world, entry->vertex, at))
                continue;
            const u32 color = colour_of(g_look->blood,
                g_look->death_opacity - g_look->death_fades_by * life::since(s.now, entry->time) / shown);
            line(Fvector2().set(at.x - size, at.y - size), Fvector2().set(at.x + size, at.y + size), color);
            line(Fvector2().set(at.x - size, at.y + size), Fvector2().set(at.x + size, at.y - size), color);
        }
    }

    // A square in the colour of the owner; the frame round it is the fear of the place.
    void draw_places(const World& world, UIQuads& quads)
    {
        const life::Map& map = *world.map;
        for (Index i = 0; i < map.places.size() && i < world.state->places.size(); ++i)
        {
            const life::Place& at_place = map.places[i];
            Fvector2 at;
            if (!to_screen(at_place.level, at_place.x, at_place.z, at))
                continue;
            const u8 owner = world.state->places[i].owner;
            const s32 fear = life::read::fear(*world.state, *world.rules, i, world.state->now);
            const float half = at_place.kinds & life::Kinds::Base ? g_look->base_size : g_look->place_size;
            if (fear > 0)
                square(quads, at, half + g_look->fear_frame,
                    colour_of(g_look->blood,
                        u32(std::min(fear, 1000)) * g_look->fear_opacity_more / 1000 + g_look->fear_opacity));
            square(quads, at, half,
                owner < world.rules->communities.size()
                    ? colour_of(world.rules->communities[owner].name, g_look->place_opacity)
                    : colour_of(g_look->place_of_nobody, g_look->place_of_nobody_opacity));
        }
    }

    // Each where it is now, and a line to where it goes.
    void draw_companies(const World& world, UIQuads& quads)
    {
        const life::State& s = *world.state;
        const life::Map& map = *world.map;
        const Time now = LifeView::Moment();
        for (Index i = 0; i < s.companies.size(); ++i)
        {
            const life::Company& company = s.companies[i];
            if (!company.key || company.way == life::Way::Gone)
                continue;
            const life::read::Whereabouts where = life::read::where(s, map, *world.rules, i, now);
            if (where.from >= map.vertices.size())
                continue;
            const Fvector position = life::read::position(map, where);
            const bool beasts = company.family != none8;
            const u32 color = colour_of(beasts ? row_name(world.rules->families, company.family)
                                               : row_name(world.rules->communities, company.community), 255);
            Fvector2 at, to;
            if (!to_screen(map.vertices[where.from].level, position.x, position.z, at))
                continue;
            square(quads, at, g_look->company_frame, colour_of(g_look->company_frame_color, 255));
            square(quads, at, beasts ? g_look->beasts_size : g_look->company_size, color);
            if (company.way == life::Way::Walks && company.goal < map.places.size())
                if (const life::Place& goal = map.places[company.goal]; to_screen(goal.level, goal.x, goal.z, to))
                    line(at, to, subst_alpha(color, g_look->goal_opacity));
        }
    }

public:
    explicit Overlay(CUIMapWnd& window) : CUIWindow(map_name), m_window(window)
    {
        m_shader->create("hud" DELIMITER "crosshair");
        SetAutoDelete(true);
    }

    pcstr GetDebugType() override { return "LifeCommands::Overlay"; }

    void Draw() override
    {
        UICanvas::Unsure();
        const World& world = LifeView::Now();
        if (!world)
            return;
        m_maps.assign(world.map->levels.size(), nullptr);
        for (size_t level = 0; level < m_maps.size(); ++level)
            if (const auto it = m_window.GameMaps().find(world.map->levels[level].name.c_str());
                it != m_window.GameMaps().end())
                m_maps[level] = it->second;
        m_lines.clear();
        draw_ways(world);
        UIQuads quads;
        draw_places(world, quads);
        draw_companies(world, quads);
        if (!m_lines.empty())
            GEnv.UIRender->DrawLines(*m_shader, m_lines, UI().m_currentPointType);
        quads.Draw(m_shader, UI().m_currentPointType);
    }
};

CUIMapWnd* map_window(CUIWindow* const in)
{
    if (!in)
        return nullptr;
    if (const auto window = smart_cast<CUIMapWnd*>(in))
        return window;
    for (CUIWindow* const child : in->GetChildWndList())
        if (CUIMapWnd* const window = map_window(child))
            return window;
    return nullptr;
}

void map(pcstr)
{
    if (!world_or_word())
        return;
    CGameUI* const ui = CurrentGameUI();
    CUIPdaWnd* const pda = ui ? ui->GetPdaMenuPtr() : nullptr;
    CUIMapWnd* window = nullptr;
    if (pda)
        window = pda->pUIMapWnd ? pda->pUIMapWnd : map_window(pda->pUITaskWnd);
    if (!window || !window->GlobalMap())
        return Msg("! life_map: the map of the PDA is not there");
    CUIGlobalMap* const global = window->GlobalMap();
    for (CUIWindow* const child : global->GetChildWndList())
        if (child->WindowName() == map_name)
        {
            global->DetachChild(child);
            return Msg("* life_map: off");
        }
    global->AttachChild(xr_new<Overlay>(*window));
    Msg("* life_map: on. Ways in the colours of their regions, places in those of their owners, red round the feared");
    Msg("  ones, companies with a line to their goal, red crosses where people died or were robbed within %u days",
        g_look->deaths_shown / life::day);
}

// ---- the commands ---------------------------------------------------------------------------------------------------

class Command final : public IConsole_Command
{
    const pcstr m_help;
    void (*const m_run)(pcstr);

public:
    Command(const pcstr name, const pcstr help, void (*const run)(pcstr))
        : IConsole_Command(name), m_help(help), m_run(run)
    {
        bEmptyArgsHandled = true;
    }

    void Execute(const pcstr args) override { m_run(args); }
    void Info(TInfo& info) override { xr_strcpy(info, m_help); }
    void Save(IWriter*) override {}
};
} // namespace

void Register()
{
    static Command commands[]{
        {"life_who", "[object | #serial | name]: who somebody is; without it whoever is looked at", &who},
        {"life_why", "[object | #serial | name | squad]: why he goes there and what his frame closed", &why},
        {"life_place", "[terrain]: what a place holds; without it the one the player is at", &place},
        {"life_faction", "[community]: its people, places, war and relations; without it all of them", &faction},
        {"life_decisions", "who holds which decision about the life, and what a frame costs", &decisions},
        {"life_map", "the life over the map of the PDA, on and off", &map},
        {"life_days", "<1..365>: lets so many days pass (debug mode only)", &days},
        {"life_check", "holds the state of the life against its invariants", &check},
        {"life_stories", "reads the files of the stories again and says what is wrong with them", &stories},
        {"life_facts", "<file> | off: records the world and what the game tells it, beside the log", &facts},
    };
    for (Command& command : commands)
        Console->AddCommand(&command);
}
} // namespace LifeCommands
