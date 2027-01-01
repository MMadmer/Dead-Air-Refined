// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The word (docs/dead-air/LIFE.md, 14): what the script of the word reads of the life to put it
// into sentences, the news somebody who was there tells over the radio, the needs that become tasks, and what a body
// still says.
#include "pch_script.h"

#include "run/life_carry.h"
#include "run/life_decisions.h"
#include "run/life_lua.h"

#include "alife/life_facts.h"
#include "interface/GameUI.h"
#include "xrInterface/Views/Inventory/UIActorMenu.h"
#include "item/InventoryOwner.h"
#include "object/Level.h"
#include "xrLife/Names.h"

#include "xrCore/Tuning.h"

#include <charconv>

namespace LifeWord
{
namespace
{
using life::Index;
using life::none;
using life::none8;

// configs\engine\life_word.ltx
struct Word
{
    u32 turn_every, bodies;

    void Read(const Tuning::Section& in)
    {
        in(turn_every, "turn_every");
        in(bodies, "bodies", 1);
    }
};
const Tuning::Table<Word> g_word{"engine_life_word"};

struct Manners
{
    s32 friendly, cold, strong;
    u32 veteran;

    void Read(const Tuning::Section& in)
    {
        in(friendly, "friend");
        in(cold, "cold");
        in(veteran, "veteran");
        in(strong, "strong");
    }
};
const Tuning::Table<Manners> g_manners{"engine_life_manners"};

// ---- names of the mechanism, as the script and its texts have them --------------------------------------------------

constexpr pcstr cause_names[]{"unknown", "person", "beast", "hazard", "field", "wound", "script", "player"};
static_assert(std::size(cause_names) == size_t(life::Cause::Player) + 1);

constexpr pcstr reason_names[]{
    "base", "mark", "need", "hour", "character", "dream", "road", "risk", "room", "fresh", "habit"};
static_assert(std::size(reason_names) == size_t(life::Reason::Habit) + 1);

constexpr pcstr way_names[]{"stays", "walks", "fights", "gone"};
static_assert(std::size(way_names) == size_t(life::Way::Gone) + 1);

template <size_t Count>
pcstr name_in(const pcstr (&names)[Count], const size_t at)
{
    return at < Count ? names[at] : "";
}

// ---- the state as tables of the scripts -----------------------------------------------------------------------------

// A field of a table; what is not there is left out, so that the script finds nil.
void put(luabind::object& row, const pcstr key, const pcstr value)
{
    if (value && *value)
        row[key] = value;
}

void put_text(luabind::object& row, const pcstr key, const life::Rules& rules, const u32 text)
{
    if (text < rules.texts.size())
        put(row, key, rules.texts[text].c_str());
}

void put_place(luabind::object& row, const pcstr key, const life::Map& map, const Index place)
{
    if (place < map.places.size())
        row[key] = u32(map.places[place].object);
}

void put_person(luabind::object& row, const pcstr key, const life::State& state, const life::Serial serial)
{
    if (serial == life::the_player)
        row[key] = true;
    else
        put(row, key, state.name(state.name_of(serial)));
}

void put_community(luabind::object& row, const pcstr key, const life::Rules& rules, const u32 community)
{
    if (community < rules.communities.size())
        put(row, key, rules.communities[community].name.c_str());
}

void put_family(luabind::object& row, const pcstr key, const life::Rules& rules, const u32 family)
{
    if (family < rules.families.size())
        put(row, key, rules.families[family].name.c_str());
}

void put_company(luabind::object& row, const LifeView::World& world, const u32 key)
{
    const Index i = world.state->company_keyed(key);
    if (i == none)
        return;
    const life::Company& company = world.state->companies[i];
    put_community(row, "community", *world.rules, company.community);
    put_family(row, "family", *world.rules, company.family);
}

u32 seconds_since(const life::Time then) { return life::since(LifeView::Moment(), then); }

// What an entry speaks of beside the people in it.
void put_about(luabind::object& row, const LifeView::World& world, const life::Entry& entry)
{
    if (entry.flags & life::EntryFlags::Beasts)
        return put_family(row, "family", *world.rules, entry.about);
    if (entry.flags & life::EntryFlags::Community)
        return put_community(row, "community", *world.rules, entry.about);
    if (entry.flags & life::EntryFlags::Company)
        return put_company(row, world, entry.about);
    switch (entry.kind)
    {
    case life::EntryKind::Robbed:
    case life::EntryKind::Ordered:
    case life::EntryKind::Delivered:
    case life::EntryKind::CaravanLost: put(row, "good", name_in(life::names::goods, entry.about)); break;
    case life::EntryKind::Told: put(row, "told", world.state->name(entry.about)); break;
    default: break;
    }
}

luabind::object entry_table(lua_State* const L, const LifeView::World& world, const life::Entry& entry)
{
    const life::Map& map = *world.map;
    luabind::object row = luabind::newtable(L);
    row["number"] = entry.number;
    row["kind"] = name_in(life::names::entries, size_t(entry.kind));
    row["cause"] = name_in(cause_names, size_t(entry.cause));
    if (const size_t kind = size_t(entry.kind); kind < std::size(world.rules->news))
        put_text(row, "text", *world.rules, world.rules->news[kind].text);
    row["ago"] = seconds_since(entry.time);
    row["amount"] = entry.amount;
    row["who_serial"] = entry.who;
    row["whom_serial"] = entry.whom;
    put_person(row, "who", *world.state, entry.who);
    put_person(row, "whom", *world.state, entry.whom);
    put_about(row, world, entry);
    if (entry.place < map.places.size())
        put_place(row, "place", map, entry.place);
    else if (entry.vertex < map.vertices.size())
    {
        const life::Vertex& at = map.vertices[entry.vertex];
        row["vertex"] = u32(entry.vertex);
        row["x"] = at.x;
        row["y"] = at.y;
        row["z"] = at.z;
    }
    return row;
}

luabind::object word_entry(lua_State* const L, const u32 number)
{
    const LifeView::World& world = LifeView::Now();
    const life::Entry* const entry = world ? world.state->entry(number) : nullptr;
    return entry ? entry_table(L, world, *entry) : luabind::object();
}

// ---- a person -------------------------------------------------------------------------------------------------------

Index person_at(const LifeView::World& world, const u32 object)
{
    return world && object < 0xffff ? world.state->person_of(u16(object)) : none;
}

void put_dream(luabind::object& row, const LifeView::World& world, const life::Past& past)
{
    if (past.dream >= world.rules->dreams.size())
        return;
    const life::Dream& dream = world.rules->dreams[past.dream];
    put_text(row, "dream", *world.rules, dream.say);
    switch (dream.aim)
    {
    case life::Dream::Aim::Savings:
    case life::Dream::Aim::Kit:
    case life::Dream::Aim::Debt: // money
        row["dream_amount"] = past.dream_object ? past.dream_object : u32(std::max(dream.amount, 0));
        break;
    case life::Dream::Aim::Faction: put_community(row, "dream_community", *world.rules, past.dream_object); break;
    case life::Dream::Aim::Person: put_person(row, "dream_whom", *world.state, past.dream_object); break;
    case life::Dream::Aim::Region:
        if (past.dream_object < world.map->regions.size())
            put(row, "dream_region", world.map->regions[past.dream_object].name.c_str());
        break;
    default: break;
    }
}

void put_purpose(luabind::object& row, const LifeView::World& world, const Index person)
{
    const life::Rules& rules = *world.rules;
    const life::read::Purpose purpose = life::read::purpose(*world.state, rules, person);
    put_text(row, "purpose", rules, purpose.say);
    put_place(row, "goal", *world.map, purpose.place);
    if (purpose.outing < rules.outings.size())
    {
        const life::Outing& outing = rules.outings[purpose.outing];
        row["outing"] = true;
        row["secret"] = outing.secret;
        if (outing.kind == life::OutingKind::Visit)
            put_person(row, "goal_whom", *world.state, purpose.about);
        else if (outing.kind == life::OutingKind::Missing)
        {
            if (const Index lost = world.state->company_keyed(purpose.about); lost != none)
                put_community(row, "goal_community", rules, world.state->companies[lost].community);
        }
        // The first of the three that says more than that he is somebody who does such things.
        const auto reason = std::ranges::find_if(
            purpose.reasons, [](const life::Reason why) { return why != life::Reason::Base; });
        if (reason != std::end(purpose.reasons))
            put(row, "reason", name_in(reason_names, size_t(*reason)));
    }
}

// In what way he talks to the player: what he thinks of him first, then his rank and what is strong in his character.
void put_manners(luabind::object& row, const pcstr key, lua_State* const L, const LifeView::World& world, const Index i)
{
    if (!world.rules->limit.manners)
        return;
    const s32 strong = g_manners->strong;
    const life::Person& person = world.state->people[i];
    const s32 tie = life::read::tie(*world.state, i, life::the_player);
    const auto trait = [&](const life::Trait of) { return s32(person.traits[u32(of)]); };
    const std::pair<pcstr, bool> all[]{{"friend", tie >= g_manners->friendly}, {"cold", tie <= g_manners->cold},
        {"novice", !person.step}, {"veteran", person.step >= g_manners->veteran},
        {"timid", trait(life::Trait::Courage) <= -strong}, {"greedy", trait(life::Trait::Greed) >= strong},
        {"sullen", trait(life::Trait::Company) <= -strong}, {"talker", trait(life::Trait::Company) >= strong}};
    luabind::object list = luabind::newtable(L);
    int count = 0;
    for (const auto& [name, is] : all)
        if (is)
            list[++count] = name;
    row[key] = list;
}

luabind::object word_person(lua_State* const L, const u32 object)
{
    const LifeView::World& world = LifeView::Now();
    const Index i = person_at(world, object);
    if (i == none)
        return luabind::object();
    const life::State& s = *world.state;
    const life::Rules& rules = *world.rules;
    const life::Person& person = s.people[i];
    const life::Past& past = s.pasts[i];

    luabind::object row = luabind::newtable(L);
    row["serial"] = person.serial;
    put(row, "name", s.name(past.name));
    put_community(row, "community", rules, person.community);
    row["speaks"] = person.community < rules.communities.size() && rules.communities[person.community].speaks;
    row["fixed"] = person.freedom == life::Freedom::Fixed;
    row["wounded"] = person.wounded(LifeView::Moment());
    row["step"] = u32(person.step);
    row["days"] = seconds_since(past.entered) / life::day;
    row["last"] = s.next_entry - 1;
    row["tie"] = life::read::tie(s, i, life::the_player);
    put_manners(row, "manners", L, world, i);
    if (past.origin < rules.origins.size())
        put_text(row, "origin", rules, rules.origins[past.origin].say);
    put_place(row, "came_by", *world.map, past.came_by);
    put_place(row, "home", *world.map, person.home);
    put_dream(row, world, past);
    put_purpose(row, world, i);
    if (person.company < s.companies.size())
    {
        const life::Company& company = s.companies[person.company];
        row["held"] = (company.flags & (life::Flags::Held | life::Flags::Foreign)) != 0;
        const auto pursuit = std::ranges::find(s.pursuits, company.key, &life::Pursuit::company);
        if (pursuit != s.pursuits.end())
            put_person(row, "seeks", s, pursuit->whom);
    }
    return row;
}

// What he tells of, the heaviest first, each with his part in it.
luabind::object word_stories(lua_State* const L, const u32 object)
{
    luabind::object row = luabind::newtable(L);
    const LifeView::World& world = LifeView::Now();
    const Index person = person_at(world, object);
    if (person == none)
        return row;
    u32 found[life::Limits::memories]{};
    const u32 count = life::read::stories(*world.state, person, found);
    const auto& memories = world.state->pasts[person].memories;
    for (u32 i = 0; i < count; ++i)
    {
        const auto memory = std::ranges::find(memories, found[i], &life::Memory::entry);
        luabind::object story = luabind::newtable(L);
        story["number"] = found[i];
        put(story, "part", memory != std::end(memories) ? name_in(life::names::parts, memory->part) : "");
        row[int(i) + 1] = story;
    }
    return row;
}

// How many of these he has to his name, by the names of the tallies; -1 when the life does not know him.
int word_tally(const u32 object, const pcstr which)
{
    const LifeView::World& world = LifeView::Now();
    const Index person = person_at(world, object);
    const auto named = [which](const pcstr name) { return which && !xr_strcmp(name, which); };
    const auto tally = std::ranges::find_if(life::names::tallies, named);
    if (person == none || tally == std::end(life::names::tallies))
        return -1;
    return life::read::tally(world.state->pasts[person], life::Tally(tally - std::begin(life::names::tallies)));
}

// The object of somebody living by his number for all time; -1 when he is no more.
int word_living(const u32 serial)
{
    const LifeView::World& world = LifeView::Now();
    const Index i = world ? world.state->person(serial) : none;
    return i == none ? -1 : world.state->people[i].object;
}

luabind::object word_company(lua_State* const L, const u32 key)
{
    const LifeView::World& world = LifeView::Now();
    const Index i = world && key ? world.state->company_keyed(key) : none;
    if (i == none)
        return luabind::object();
    const life::Company& company = world.state->companies[i];
    if (company.way == life::Way::Gone || !company.count)
        return luabind::object();
    luabind::object row = luabind::newtable(L);
    row["way"] = name_in(way_names, size_t(company.way));
    put_place(row, "place", *world.map, company.place);
    put_place(row, "home", *world.map, company.home);
    if (const Index leader = life::read::leader(*world.state, company); leader != none)
        row["leader"] = u32(world.state->people[leader].object);
    return row;
}

// Packs that live at a place or are there now.
u32 word_packs(const u32 terrain)
{
    const LifeView::World& world = LifeView::Now();
    const Index place = world && terrain < 0xffff ? world.map->place_of(u16(terrain)) : none;
    if (place == none)
        return 0;
    return u32(std::ranges::count_if(world.state->companies, [place](const life::Company& company) {
        return company.way != life::Way::Gone && company.family != none8 && company.count &&
            (company.place == place || company.home == place);
    }));
}

// ---- needs that become tasks ----------------------------------------------------------------------------------------

// Somebody heard of it over the air and has set out to see to it.
bool seen_to(const life::State& s, const u32 key)
{
    return std::ranges::any_of(s.talks, [key](const life::Talk& talk) {
        return talk.need == key && talk.flags & life::TalkFlags::Coming;
    });
}

luabind::object offer_table(lua_State* const L, const LifeView::World& world, const life::Offer& offer)
{
    const life::State& s = *world.state;
    luabind::object row = luabind::newtable(L);
    row["key"] = offer.key;
    row["kind"] = name_in(life::names::offers, size_t(offer.kind));
    row["over"] = offer.over;
    row["taken"] = offer.taken || seen_to(s, offer.key);
    row["amount"] = u32(offer.amount);
    row["about"] = offer.about;
    row["giver"] = offer.giver;
    if (offer.pay > 0)
        row["pay"] = offer.pay;
    put_person(row, "who", s, offer.giver);
    if (const Index giver = s.person(offer.giver); giver != none)
    {
        const life::Person& person = s.people[giver];
        put_community(row, "giver_community", *world.rules, person.community);
        put_manners(row, "giver_manners", L, world, giver);
        put_place(row, "giver_home", *world.map, person.home);
    }
    put_place(row, "place", *world.map, offer.place);

    switch (offer.kind)
    {
    case life::OfferKind::Goods:
        put(row, "good", name_in(life::names::goods, offer.good));
        row["good_kind"] = u32(offer.good);
        if (offer.good < world.rules->goods.size())
            row["price"] = world.rules->goods[offer.good].price;
        break;
    case life::OfferKind::Nest: put_family(row, "family", *world.rules, offer.about); break;
    case life::OfferKind::Killer: put_person(row, "whom", s, offer.about); break;
    case life::OfferKind::Captive:
        put_person(row, "whom", s, offer.about);
        row["held"] = life::read::captive(s, offer.about);
        break;
    case life::OfferKind::Escort: put(row, "good", name_in(life::names::goods, offer.good)); [[fallthrough]];
    case life::OfferKind::Missing: put_company(row, world, offer.about); break;
    }
    return row;
}

// Which life it is: another number when it was made anew. 0 while there is none.
u32 word_life()
{
    const LifeView::World& world = LifeView::Now();
    return world ? u32(world.state->seed ^ world.state->seed >> 32) : 0;
}

luabind::object word_offer(lua_State* const L, const u32 key)
{
    const LifeView::World& world = LifeView::Now();
    if (!world)
        return luabind::object();
    const auto offer = std::ranges::find(world.state->offers, key, &life::Offer::key);
    return offer == world.state->offers.end() ? luabind::object() : offer_table(L, world, *offer);
}

// What somebody needs that nobody has taken upon himself.
luabind::object word_offers(lua_State* const L, const u32 object)
{
    luabind::object row = luabind::newtable(L);
    const LifeView::World& world = LifeView::Now();
    const Index person = person_at(world, object);
    if (person == none)
        return row;
    int count = 0;
    for (const life::Offer& offer : world.state->offers)
        if (offer.giver == world.state->people[person].serial && !offer.over && !offer.taken &&
            !seen_to(*world.state, offer.key))
            row[++count] = offer_table(L, world, offer);
    return row;
}

void word_offered(const u32 key, const bool taken, const bool over, const bool done)
{
    LifeFacts::Tell(life::fact::Offered{.key = key, .taken = taken, .over = over, .done = done});
}

// Somebody is a matter of the player's: nobody else ends it. False when he was already, for another's sake.
bool word_keep(const u32 object, const bool set)
{
    const LifeView::World& world = LifeView::Now();
    const Index person = person_at(world, object);
    if (person == none || (set && world.state->people[person].marks & life::Marks::OnDuty))
        return false;
    LifeFacts::Tell(life::fact::Keep{.object = u16(object), .set = set, .duty = true});
    return true;
}

// The same of a place.
bool word_mark(const u32 terrain, const bool set)
{
    const LifeView::World& world = LifeView::Now();
    const Index place = world && terrain < 0xffff ? world.map->place_of(u16(terrain)) : none;
    if (place == none || (set && world.state->places[place].flags & life::PlaceFlags::Told))
        return false;
    LifeFacts::Tell(life::fact::PlaceMark{.place = place, .flag = life::PlaceFlags::Told, .set = set});
    return true;
}

// ---- targets of the tasks the game had before -----------------------------------------------------------------------

// How far it is from the player: metres of the way, or straight over the level when he is at no place; ~0: unknown.
u32 metres_to(const LifeView::World& world, const Index place)
{
    const life::Player& player = world.state->player;
    const life::Map& map = *world.map;
    if (player.place < map.places.size())
        return map.metres(player.place, place);
    if (player.vertex >= map.vertices.size() || map.vertices[player.vertex].level != map.places[place].level)
        return ~0u;
    const life::Vertex& from = map.vertices[player.vertex];
    const life::Place& to = map.places[place];
    return u32(Fvector{from.x, from.y, from.z}.distance_to(Fvector{to.x, to.y, to.z}));
}

// Whom nothing holds: no script, no story, no other task.
bool may_be_hunted(const life::Company& company)
{
    using namespace life;
    return company.way != Way::Gone && company.count && company.object != 0xffff &&
        !(company.flags & (Flags::Held | Flags::Asked | Flags::Protected | Flags::Foreign | Flags::Player));
}

// Those whom an emission turns belong to one of these.
life::Communities turned_ones(const life::Rules& rules)
{
    life::Communities turned = 0;
    for (const life::Community& community : rules.communities)
        turned |= life::community_bit(community.turns_into);
    return turned;
}

// Companies that stay somewhere, the nearest first.
luabind::object word_camps(lua_State* const L)
{
    luabind::object found = luabind::newtable(L);
    const LifeView::World& world = LifeView::Now();
    if (!world)
        return found;
    const life::State& s = *world.state;
    const life::Rules& rules = *world.rules;

    struct Camp
    {
        u32 metres = 0;
        Index company = none;
    };
    xr_vector<Camp> camps;
    for (size_t i = 0; i < s.companies.size(); ++i)
    {
        const life::Company& company = s.companies[i];
        if (!may_be_hunted(company) || company.way != life::Way::Stays || company.place >= s.places.size() ||
            s.places[company.place].flags &
                (life::PlaceFlags::Told | life::PlaceFlags::Closed | life::PlaceFlags::Claimed))
            continue;
        camps.push_back({metres_to(world, company.place), Index(i)});
    }
    std::ranges::sort(camps, {}, [](const Camp& camp) { return std::pair(camp.metres, camp.company); });

    const life::Communities turned = turned_ones(rules);
    int count = 0;
    for (const Camp& camp : camps)
    {
        const life::Company& company = s.companies[camp.company];
        luabind::object row = luabind::newtable(L);
        put_place(row, "place", *world.map, company.place);
        row["squad"] = u32(company.object);
        put_community(row, "community", rules, company.community);
        put_family(row, "family", rules, company.family);
        if (company.family < rules.families.size())
            row["worth"] = rules.families[company.family].weight;
        row["turned"] = (turned & life::community_bit(company.community)) != 0;
        found[++count] = row;
    }
    return found;
}

// People a price may be put on: who has killed people comes first, of those alike the nearest.
luabind::object word_wanted(lua_State* const L)
{
    luabind::object found = luabind::newtable(L);
    const LifeView::World& world = LifeView::Now();
    if (!world)
        return found;
    const life::State& s = *world.state;

    const life::Communities turned = turned_ones(*world.rules);

    xr_map<life::Serial, u32> deeds;
    for (const life::Entry& entry : s.journal)
        if (entry.kind == life::EntryKind::Killed && entry.cause == life::Cause::Person &&
            entry.whom > life::the_player)
            ++deeds[entry.whom];

    struct Wanted
    {
        u32 killed = 0, metres = 0;
        Index person = none;
    };
    xr_vector<Wanted> wanted;
    for (size_t i = 0; i < s.people.size(); ++i)
    {
        const life::Person& person = s.people[i];
        if (!person.alive() || person.object == 0xffff || person.freedom != life::Freedom::Free ||
            person.marks & (life::Marks::OnDuty | life::Marks::Service) || person.company >= s.companies.size() ||
            !may_be_hunted(s.companies[person.company]) || turned & life::community_bit(person.community))
            continue;
        const auto deed = deeds.find(person.serial);
        const Index place = s.companies[person.company].place;
        wanted.push_back({deed == deeds.end() ? 0 : deed->second,
            place < world.map->places.size() ? metres_to(world, place) : ~0u, Index(i)});
    }
    std::ranges::sort(wanted, [](const Wanted& a, const Wanted& b) {
        return std::tie(b.killed, a.metres, a.person) < std::tie(a.killed, b.metres, b.person);
    });

    int count = 0;
    for (const Wanted& one : wanted)
    {
        const life::Person& person = s.people[one.person];
        luabind::object row = luabind::newtable(L);
        row["object"] = u32(person.object);
        put_community(row, "community", *world.rules, person.community);
        found[++count] = row;
    }
    return found;
}

// ---- what a body still says -----------------------------------------------------------------------------------------

// The state forgets a person the moment he dies. Whoever goes through his things later finds in his PDA what he
// remembered and where he was going, so that much of him is kept here.
struct Body
{
    u16 object = 0xffff;
    life::Serial serial = life::nobody;
    xr_string name, purpose, place; // the text of the purpose; the terrain it led to, by its name
    u32 entries[life::Limits::memories]{};
};

xr_vector<Body> s_bodies; // the newest last
bool s_bodies_loaded = false;
std::shared_ptr<const life::State> s_followed;
u16 s_searched = 0xffff;

Body body_of(const LifeView::World& world, const life::State& s, const Index i)
{
    Body body;
    const life::Person& person = s.people[i];
    if (person.community >= world.rules->communities.size() || !world.rules->communities[person.community].speaks)
        return body;
    body.object = person.object;
    body.serial = person.serial;
    body.name = s.name(s.pasts[i].name);
    const life::read::Purpose purpose = life::read::purpose(s, *world.rules, i);
    if (purpose.outing != none8 && purpose.say < world.rules->texts.size())
        body.purpose = world.rules->texts[purpose.say];
    if (purpose.outing != none8 && purpose.place < world.map->places.size())
        body.place = world.map->places[purpose.place].name;
    life::read::stories(s, i, body.entries);
    return body;
}

void keep_body(const LifeView::World& world, const life::State& before, const life::Serial serial)
{
    if (serial <= life::the_player || world.state->person(serial) != none)
        return;
    const Index i = before.person(serial);
    if (i == none || before.people[i].object == 0xffff)
        return;
    Body body = body_of(world, before, i);
    if (body.object == 0xffff)
        return;
    std::erase_if(s_bodies, [object = body.object](const Body& other) { return other.object == object; });
    if (s_bodies.size() >= g_word->bodies)
        s_bodies.erase(s_bodies.begin());
    s_bodies.push_back(std::move(body));
}

// Looks at the entries that are new in the published state.
void follow(const LifeView::World& world)
{
    if (world.state == s_followed)
        return;
    const std::shared_ptr<const life::State> before = std::exchange(s_followed, world.state);
    const life::State& s = *world.state;
    if (!before || before->generation != s.generation || before->seed != s.seed)
    {
        if (!std::exchange(s_bodies_loaded, false))
            s_bodies.clear();
        return;
    }
    for (auto entry = std::ranges::lower_bound(s.journal, before->next_entry, {}, &life::Entry::number);
         entry != s.journal.end(); ++entry)
    {
        if (entry->kind == life::EntryKind::Left)
            continue;
        keep_body(world, *before, entry->who);
        keep_body(world, *before, entry->whom);
    }
}

luabind::object body_table(lua_State* const L, const Body& body)
{
    luabind::object row = luabind::newtable(L);
    row["serial"] = body.serial;
    put(row, "name", body.name.c_str());
    put(row, "purpose", body.purpose.c_str());
    if (const Index place = LifeView::Now().map->place_named(body.place.c_str()); place != none)
        put_place(row, "place", *LifeView::Now().map, place);
    luabind::object entries = luabind::newtable(L);
    int count = 0;
    for (const u32 number : body.entries)
        if (number)
            entries[++count] = number;
    row["entries"] = entries;
    return row;
}

luabind::object word_body(lua_State* const L, const u32 object)
{
    const LifeView::World& world = LifeView::Now();
    if (!world || object >= 0xffff)
        return luabind::object();
    // He died a moment ago, and the state does not know it yet.
    if (const Index i = person_at(world, object); i != none)
    {
        const Body body = body_of(world, *world.state, i);
        return body.object == 0xffff ? luabind::object() : body_table(L, body);
    }
    const auto body = std::ranges::find(s_bodies, u16(object), &Body::object);
    return body == s_bodies.end() ? luabind::object() : body_table(L, *body);
}

// One line for each: numbers of the object and of the person, entries, terrain, text of the purpose, name.
pcstr word_bodies_save()
{
    static xr_string saved;
    saved.clear();
    for (const Body& body : s_bodies)
    {
        string64 number;
        xr_sprintf(number, "%u\t%u\t", u32(body.object), body.serial);
        saved += number;
        for (const u32 entry : body.entries)
        {
            xr_sprintf(number, "%u ", entry);
            saved += number;
        }
        for (const xr_string& field : {body.place, body.purpose, body.name})
        {
            saved += '\t';
            saved += field;
        }
        saved += '\n';
    }
    return saved.c_str();
}

std::string_view cut(std::string_view& rest, const char by)
{
    const size_t end = std::min(rest.find(by), rest.size());
    const std::string_view taken = rest.substr(0, end);
    rest.remove_prefix(std::min(end + 1, rest.size()));
    return taken;
}

u32 number_of(const std::string_view text)
{
    u32 value = 0;
    std::from_chars(text.data(), text.data() + text.size(), value);
    return value;
}

void word_bodies_load(const pcstr text)
{
    s_bodies.clear();
    s_bodies_loaded = true;
    std::string_view rest = text ? text : "";
    while (!rest.empty() && s_bodies.size() < g_word->bodies)
    {
        std::string_view line = cut(rest, '\n');
        Body body;
        body.object = u16(std::min(number_of(cut(line, '\t')), 0xffffu));
        body.serial = number_of(cut(line, '\t'));
        std::string_view entries = cut(line, '\t');
        for (u32& entry : body.entries)
            entry = number_of(cut(entries, ' '));
        body.place = cut(line, '\t');
        body.purpose = cut(line, '\t');
        body.name = cut(line, '\t');
        if (body.object != 0xffff)
            s_bodies.push_back(std::move(body));
    }
}

// The player opened the window of a body: his PDA is read once.
void look_at_search()
{
    u16 searched = 0xffff;
    if (const CGameUI* const ui = CurrentGameUI())
    {
        CUIActorMenu& menu = ui->GetActorMenu();
        if (menu.IsShown() && menu.GetMenuMode() == mmDeadBodySearch)
        {
            auto* const owner = smart_cast<CInventoryOwner*>(Level().Objects.net_Find(menu.GetPartner()));
            if (owner && !owner->is_alive())
                searched = owner->object_id();
        }
    }
    if (searched == std::exchange(s_searched, searched) || searched == 0xffff)
        return;
    LifeLua::Do("dead_air_x64_life_word.searched", searched);
}

u32 s_next_turn = 0;

// The player leaves this world or this level: nothing of its state is held any longer.
void word_leave()
{
    s_followed.reset();
    s_searched = 0xffff;
    s_next_turn = 0;
}
} // namespace
} // namespace LifeWord

// ---- the bridge -----------------------------------------------------------------------------------------------------

namespace LifeCarry
{
// A need is said by the one who has it when he is asked: nothing is announced.
Carried Carry(const Order&, const life::intent::OfferMade&) { return Carried::Done; }

Carried Carry(const Order&, const life::intent::OfferOver& what)
{
    LifeLua::Do("dead_air_x64_life_word.offer_over", what.key);
    return Carried::Done;
}
} // namespace LifeCarry

namespace LifeTurns
{
void Word(const LifeView::World& world, const Spent spent)
{
    LifeWord::follow(world);
    LifeWord::look_at_search();
    if (Device.dwTimeGlobal < LifeWord::s_next_turn || spent())
        return;
    LifeWord::s_next_turn = Device.dwTimeGlobal + LifeWord::g_word->turn_every;
    LifeLua::Do("dead_air_x64_life_word.turn");
}
} // namespace LifeTurns

struct LifeWordScriptExport
{
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

void LifeWordScriptExport::script_register(lua_State* luaState)
{
    using namespace luabind;
    using namespace LifeWord;

    module(luaState, "life_engine")
    [
        def("word_ready", +[]() { return bool(LifeView::Now()); }),
        def("word_now", +[]() { return LifeView::Moment(); }),
        def("word_life", &word_life),
        def("word_entry", &word_entry),
        def("word_person", &word_person),
        def("word_stories", &word_stories),
        def("word_tally", &word_tally),
        def("word_living", &word_living),
        def("word_company", &word_company),
        def("word_packs", &word_packs),
        def("word_offer", &word_offer),
        def("word_offers", &word_offers),
        def("word_offered", &word_offered),
        def("word_keep", &word_keep),
        def("word_mark", &word_mark),
        def("word_camps", &word_camps),
        def("word_wanted", &word_wanted),
        def("word_body", &word_body),
        def("word_bodies_save", &word_bodies_save),
        def("word_bodies_load", &word_bodies_load),
        def("word_leave", &word_leave)
    ];
}
