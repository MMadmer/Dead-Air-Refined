// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// All that lasts of the life. Tables of values, no pointer and no string but the pool of names: a copy of the state is
// a copy of memory, and what is published is such a copy that nobody changes.
#pragma once

#include "Map.h"
#include "Rules.h"

#include <array>
#include <tuple>
#include <type_traits>

namespace life
{
// ---- people ---------------------------------------------------------------------------------------------------------

enum class Freedom : u8 // LIFE.md, 5; the stricter the higher
{
    Free,
    Household,
    Tethered,
    Fixed
};

namespace Marks // of a person
{
enum : u8
{
    Alive = 1 << 0,
    Leads = 1 << 1,
    NightOwl = 1 << 2,
    OnDuty = 1 << 3,   // for the player: he has a task, a deal or a talk open with him
    Radio = 1 << 4,
    Service = 1 << 5,
    Online = 1 << 6,   // an object of the level now
    Lame = 1 << 7,     // cannot walk
};
}

struct Person
{
    Serial serial = nobody;
    u16 object = 0xffff;
    Index company = none;
    Index home = none;         // a place
    Index next = none;         // of his company
    u32 seat = ~0u;            // of the map, where he is or goes to; ~0 the open ground
    u8 community = none8, calling = none8;
    Freedom freedom = Freedom::Free;
    u8 marks = 0;
    u16 rank = 0;              // the game's number
    u8 health = 100;           // of a hundred
    u8 activity = none8;
    Time met[Limits::needs]{}; // when each need was met last
    s8 traits[Limits::traits]{};
    u8 generation = 0;         // of what he is told to do
    static constexpr Time shift_unit = 5 * minute;
    s8 shift = 0;              // of his day, in these units
    u8 step = 0;
    Time from = 0, until = 0;  // of the activity
    Time well = 0;             // when the wound heals; 0 whole
    u32 purse = 0;             // the game's, as `rank` is: what both change, they change by the difference
    u32 draws = 0;

    [[nodiscard]] bool alive() const { return marks & Marks::Alive; }
    [[nodiscard]] bool wounded(const Time now) const { return well > now; }
};
static_assert(sizeof(Person) == 68 && std::is_trivially_copyable_v<Person>);
constexpr s64 most_money = 0x7fffffff; // in a purse

enum class TieKind : u8
{
    Friend,
    Debtor, // he owes the other
    Saviour,
    Foe,
    Leader
};

struct Tie
{
    Serial who = nobody;
    s8 value = 0;
    TieKind kind = TieKind::Friend;
    u16 day = 0;
};

struct Memory
{
    u32 entry = 0; // of the journal, its number
    u8 part = 0;   // Part
    u8 weight = 0;
    u16 day = 0;
};

// What is seldom read of a person.
struct Past
{
    Tie ties[Limits::ties];
    Memory memories[Limits::memories];
    u32 name = 0, profile = 0; // of State::text
    u32 section_crc = 0, name_crc = 0;
    Time entered = 0;          // the Zone
    Index came_by = none;      // a source
    Index left_home = none;    // the place he knows best
    u8 origin = none8, dream = none8;
    u8 of_outings = 0;         // how many ended well since he slept
    u8 climbed = 0;            // steps of rank he rose far away
    u32 dream_object = 0;      // a serial, a region, a community, money; by the aim
    u16 people = 0, beasts = 0, artefacts = 0, outings = 0, wounds = 0, saved = 0, places = 0;
    u16 dream_day = 0;
    Time climbed_at = 0;
    u32 loads[2]{};            // valuables he brings, and dressings, meals, rounds: four counts of 16 bits
    u32 successor = 0;         // of State::text: the squad data name for his role (PersonHere::succession); 0 nobody
    u16 evidence = 0;          // fact::Evidence: what his class of freedom follows from
    u8 homeward = 0;           // his dream came true and leads him out of the Zone
    u8 spare = 0;
};
static_assert(std::is_trivially_copyable_v<Past>);

// The counts in Past::loads, his while he is no object: valuables in units of money, the others by the piece.
constexpr s32 money_of_valuable = 10;
enum class Load : u8
{
    Valuables,
    Dressings,
    Meals,
    Rounds
};

constexpr u32 carried(const Past& past, const Load load)
{
    return past.loads[u32(load) / 2] >> (u32(load) % 2 * 16) & 0xffff;
}
constexpr void carry(Past& past, const Load load, const u32 count)
{
    u32& pair = past.loads[u32(load) / 2];
    const u32 shift = u32(load) % 2 * 16;
    pair = (pair & ~(0xffffu << shift)) | (std::min(count, 0xffffu) << shift);
}

// Somebody who died or left, as long as an entry, a tie or a pursuit speaks of him.
struct Departed
{
    Serial serial = nobody;
    u32 name = 0;  // of State::text
    u32 entry = 0; // the last line about him
};

// ---- companies ------------------------------------------------------------------------------------------------------

enum class Way : u8 // what a company is at
{
    Stays,
    Walks,
    Fights,
    Gone // the row is free
};

enum class Urgency : u8 // the smaller the more urgent
{
    Order,
    Danger,
    Role,
    Rota,
    Need,
    Wish
};

enum class Reason : u8 // the factors of a choice (LIFE.md, 8)
{
    Base,
    Mark,
    Need,
    Hour,
    Character,
    Dream,
    Road,
    Risk,
    Room,
    Fresh,
    Habit
};

namespace Flags // of a company
{
enum : u16
{
    Held = 1 << 0,      // a script or a story tells it where to go: the core only keeps its record
    Online = 1 << 1,
    Asked = 1 << 2,     // a condition list asks for it: never merged, split or let go
    Protected = 1 << 3, // no cause of the simulation may kill in it
    Foreign = 1 << 4,   // a script chooses its goal: asked by Intent::Ask
    Stranger = 1 << 5,  // on its way in from a source: the first order
    Led = 1 << 6,       // goes with another company (`with`)
    Hides = 1 << 7,     // in shelter from a hazard
    Household = 1 << 8, // of a base
    Told = 1 << 9,      // its purpose is known to those it met
    Camping = 1 << 10,  // for the night on the way
    Home = 1 << 11,     // on its way home
    Player = 1 << 12,   // the player's companions
    Resident = 1 << 13, // never leaves its place
    Awaits = 1 << 14,   // somebody is on his way to it: it stays until he has come
    Captive = 1 << 15,  // held where those live who took him (`with`), or on his way there; `purpose` is until when
};
}

// People on the way together, or a pack.
struct Company
{
    u32 key = 0;               // for all time, never given again; 0 nobody
    u16 object = 0xffff;       // the squad
    u16 flags = 0;
    u8 community = none8;      // none of beasts
    u8 family = none8;         // none of people
    u8 kind = none8;           // of squad
    u8 count = 0;              // alive
    Index first = none;        // person; none of beasts
    Index home = none;
    Index place = none;        // where it stays; none on the way
    Index goal = none;
    Index vertex = none;       // left last, or stood at
    Index to = none;           // the next one; none when it stays
    Index beside = none;       // the next company at the same vertex
    Index with = none;         // a company
    Time left = 0;             // the moment it left `vertex`
    Time until = 0; // of the stay, of the stage; on the way: how long it will stay there, never without an end
    u8 outing = none8;
    u8 stage = 0;
    Urgency urgency = Urgency::Wish;
    Way way = Way::Stays;
    u8 generation = 0;         // a dated event of an older one is void
    Reason reasons[3]{};
    u8 strength = 0;           // of beasts: the grade of their sections, 0 weak to 2 strong
    u8 step = 0;               // of rank, LIFE.md, 7
    u8 hazard = none8;         // it shelters from; of a pack: what drives it upon people
    u8 filler = 0;
    u32 purpose = 0;           // what about: a company's key, a serial, a place, by the outing
    Time hungry = 0;           // of a pack: when it ate last
    Time afraid = 0;           // until when it keeps away
    u32 draws = 0;
    u32 loads = 0;             // of a caravan: the good and the thousandths of days it brings
    u16 crc = 0;               // of the section, folded: an object number that was handed out again
    u16 health = 1000;         // of a pack, thousandths
    Index came_from = none;    // the place it left last
    u16 spare = 0;
    Time missed = 0;           // of people away from home: looked for from then on; 0 nobody waits for them
};
static_assert(sizeof(Company) == 80 && std::is_trivially_copyable_v<Company>);

// The next stretches of a way; when they are used up the rest is looked for with what is known by then.
struct Route
{
    static constexpr u32 most = 47;
    u8 count = 0, at = 0;
    Index points[most]{};
};
static_assert(sizeof(Route) == 96);

// What a company knows of roads and places: entries of the journal, the newest first.
struct Known
{
    u32 entries[8]{};
};

// People who fell away from home, all of them, while nobody there knows it yet (companies::missing).
struct Absent
{
    u32 company = 0;         // its key
    Serial who = nobody;     // the last of them
    Index home = none;
    Index place = none;      // where they were going, as far as it is known at home
    Time missed = 0;
};
static_assert(sizeof(Absent) == 16 && std::is_trivially_copyable_v<Absent>);

// ---- places ---------------------------------------------------------------------------------------------------------

struct PlaceState
{
    u8 owner = none8;
    u8 first_owner = none8; // when the world was composed
    u8 stay = 0, coming = 0; // companies: there now; with this goal and not there yet
    u8 garrison = 0;        // people of the owner
    u8 flags = 0;           // PlaceFlags
    static constexpr u32 of_artefact = 10;
    u16 stock = 0;          // of a field, so many for one artefact
    s16 fear = 0;           // thousandths at `feared`
    u8 trouble = 0;         // attacks not beaten off in this campaign
    u8 beasts = 0;          // packs that rest here
    Time feared = 0;
    Time changed = 0;       // hands
    Time cleared = 0;       // of its nest; 0 it was not
    Time asked = 0;         // when its birth lines were asked
    u32 board[16]{};        // entries of the journal known here
    u32 visits = 0;
};
static_assert(std::is_trivially_copyable_v<PlaceState>);

namespace PlaceFlags
{
enum : u8
{
    Told = 1 << 0,     // a story or an active task asks for it
    Closed = 1 << 1,   // `sim_avail` says no, or it is locked
    Homes = 1 << 2,    // a Fixed or Tethered person lives here
    Claimed = 1 << 3,  // xms.life.claim
    Given = 1 << 4,    // its owner was set by a script
    Fallen = 1 << 5,   // empty since its people were killed
};
}

struct RegionState
{
    s32 mark = 0;           // thousandths of a day, at `marked` (LIFE.md, 12)
    Time marked = 0;
    u16 outposts_start = 0, bases_start = 0;
};

// Beasts of a family in a region.
struct Account
{
    s32 due = 0;            // thousandths of a pack
    u16 alive = 0, start = 0;
    u16 quota = 0;          // by the birth lines
    u16 spare = 0;
    Time settled = 0;       // when it was last looked at
    u32 quota_start = 0;    // the room that goes with `start`: both over the world give the share the family began with
    Time born = 0;          // when one was last asked for; 0 never
};

struct Population // of a community
{
    u16 start = 0, alive = 0;
    s32 due = 0;            // thousandths of a party
    Time last_party = 0;
};

// ---- factions -------------------------------------------------------------------------------------------------------

enum class WarStage : u8
{
    None,
    Muster,
    March,
    Assault,
    Rest
};

struct Campaign
{
    u8 attacker = none8, defender = none8;
    WarStage stage = WarStage::None;
    u8 tries = 0;
    Index stake = none, base = none;
    s32 morale = whole;
    Time began = 0, next = 0;
    // Of the last assault: who went, and how many the attacker had then. A raid is a campaign without a stage: a stake
    // alone.
    u16 sent = 0, alive = 0;
};

struct Relation // of an ordered pair
{
    s16 value = 0;          // the game's (relation_registry), what was decided and is still to be carried out with it
    s16 tension = 0;        // thousandths, at `at`
    Time at = 0;
    Time truce = 0;         // until
    s16 drifted = 0;        // what of `value` is the life's own work and not of the data or a script
    s16 lately = 0;         // how far it drifted, on `drifted_on`; it falls by its share a day
    s16 peak = 0;           // of the tension since the last truce
    u16 drifted_on = 0;     // the day of `lately`
    s16 untold = 0;         // what of `drifted` the game is still to be given: it lies beside `value`, not in it
    s16 spare = 0;
};

// Two companies that do not shoot at each other.
struct Truce
{
    u32 a = 0, b = 0;       // keys
    Time until = 0;
};

// ---- fights ---------------------------------------------------------------------------------------------------------

struct Fight
{
    static constexpr u32 most = 6;
    u32 key = 0;
    Index sides[2][most / 2]{{none, none, none}, {none, none, none}}; // companies
    Index place = none, vertex = none;
    u16 began_with[2]{};    // people and beasts
    u8 rounds = 0;
    u8 home = 2;            // the side that defends its place; 2 neither
    bool heard = false;     // on the level of the player
    u8 cause = 0;
    Time next = 0;
};

// ---- the journal ----------------------------------------------------------------------------------------------------

enum class EntryKind : u8
{
    None,
    Killed,      // who died, by whom
    Lost,        // died of no enemy: a hazard, a field, wounds
    Wounded,
    Saved,
    Fought,      // two companies, who held the ground
    Fled,
    Robbed,
    PaidToll,
    CameIn,      // to the Zone
    Left,        // it, alive
    Joined,      // a faction or a company
    Turned,
    PlaceTaken,
    PlaceLost,
    PlaceGiven,  // up
    PlaceSettled,
    NestCleared,
    NestSettled,
    Hunted,
    Found,       // artefacts
    Delivered,   // a caravan
    CaravanLost,
    Ordered,     // a caravan, a raid
    CampaignBegan,
    CampaignOver,
    TruceMade,
    Emission,
    Storm,
    Missing,     // did not come home
    FoundDead,
    Succeeded,   // another holds the role
    DreamReached,
    Rose,        // in rank
    Evening,     // at one fire
    Helped,      // by the player or a stranger
    Threat,      // somebody looks for somebody
    Told,        // by a module, with its own text
    Answered,    // a call over the air was met: who helped, whom
    Unanswered,  // nobody came
    Cheated,     // promised pay was not given
    Dealt,       // a thing changed hands by word over the air
    Studied,     // a field was measured; `amount`: hours to the next emission, 0 not known
    Count
};

enum class Cause : u8
{
    Unknown,
    Person,
    Beast,
    Hazard,
    Field, // an anomaly
    Wound,
    Script,
    Player
};

enum class Part : u8 // of somebody in an entry
{
    Did,
    Suffered,
    Saw,
    Heard, // from near by
    Told   // by others, over the air too
};

struct Entry
{
    u32 number = 0;          // for all time, growing
    Time time = 0;
    EntryKind kind = EntryKind::None;
    Cause cause = Cause::Unknown;
    u8 weight = 0;           // of a hundred
    u8 flags = 0;            // Seen: somebody living saw it, On the air
    Index place = none, vertex = none;
    Serial who = nobody, whom = nobody;
    u32 about = 0;           // a company's key, a community, a family, a good, a text of a module
    s32 amount = 0;
};
static_assert(sizeof(Entry) == 32 && std::is_trivially_copyable_v<Entry>);

namespace EntryFlags
{
enum : u8
{
    Seen = 1 << 0,
    Beasts = 1 << 2,  // `about` names a family
    Community = 1 << 3, // `about` names a community
    Company = 1 << 4, // `about` is a company's key
    Kept = 1 << 5,    // somebody remembers it
    Talked = 1 << 6,  // written of over the air
    Good = 1 << 7,    // of a line of the air alone: `about` is a row of Goods
};
}

// ---- goods ----------------------------------------------------------------------------------------------------------

struct Store // of a base
{
    Index place = none;
    u8 ordered = 0;          // a bit for each good a caravan is on the way with
    u8 spare = 0;
    s32 days[Limits::goods]{}; // thousandths of a day of need
    s32 index[Limits::goods]{whole, whole, whole, whole, whole, whole}; // of supply, 500 to 1200
    Time at = 0;
};

// ---- hazards --------------------------------------------------------------------------------------------------------

enum class HazardPhase : u8
{
    Quiet,
    Warned,
    Rages,
    Over
};

struct HazardState
{
    HazardPhase phase = HazardPhase::Quiet;
    u8 turned = 0;
    u16 dead = 0;
    Time hour = never;       // of the player's level
    Time last = 0;
    u16 levels_done = 0;
    u16 spare = 0;
    Time next = never;       // the hour of the one after, told while this one goes on
    Time until = 0;          // when it is over on `level`: the scripts say that
    Index level = none; // the player's when it was announced; the others have it earlier or later by their distance
    bool followed = false;   // the scripts have begun it there
    u8 spare_too = 0;
};

// ---- the clock of the Zone (LIFE.md, 12), milliseconds of the calendar ----------------------------------------------

struct Clock
{
    s64 start = 0;           // of the game, as the engine counts it
    s64 T0 = 0, D0 = 0;      // calendar since the start, age
    s32 speed = whole;
    s32 ceiling = 0;         // days; 0 none
    [[nodiscard]] s64 age(s64 calendar) const;
    void set_speed(s64 calendar, s32 speed);
    void set_ceiling(s64 calendar, s32 days);
    void add(s64 calendar, s64 milliseconds);
};

// ---- dated events ---------------------------------------------------------------------------------------------------

enum class EventKind : u8
{
    Leg,        // a company comes to the next point of its way
    Stay,       // its stay or stage ends
    Occupation, // of a person
    Round,      // of a fight
    Council,    // of a community
    Campaign,
    Region,     // a day of it: its beasts and its mark
    Arrivals,   // a day of a community
    Stock,      // a day of a base
    Hazard,     // the next phase
    HazardAt,   // it reaches a level
    Wound,      // heals, or not
    Missing,    // a company is not back
    Journal,    // the daily clearing
    Succession, // somebody comes for an empty role
    Threat,     // a pursuit ends
    Air,        // somebody may have something to say
    Talk,       // the next line of a talk, by its key
};

struct Event
{
    Time time = 0;
    u32 who = 0;       // an index, a key or a serial by the kind
    EventKind kind = EventKind::Leg;
    u8 generation = 0;
    u16 extra = 0;

    // The first is the earliest; a tie is never left to chance.
    friend bool operator<(const Event& a, const Event& b)
    {
        return std::tie(a.time, a.who, a.kind, a.extra) < std::tie(b.time, b.who, b.kind, b.extra);
    }
};
static_assert(sizeof(Event) == 12);

struct Player
{
    Index vertex = none, place = none, level = none;
    u8 community = none8;
    u8 step = 0;
    bool asleep = false;
    u8 spare = 0;
};

// An empty role somebody will come for.
struct Vacancy
{
    Index place = none;
    u8 calling = none8;
    u8 community = none8;
    Serial was = nobody;
    u32 section = 0; // of State::text: whom data name
    Time comes = 0;
    Time since = 0;  // when the role became empty
    u32 company = 0; // key: born for it and on the way
};

// Somebody is to be born: said to the game and not yet answered.
struct Birth
{
    u32 intent = 0;
    Index place = none, from = none;
    u8 community = none8, family = none8;
    u16 vacancy = 0xffff;    // of State::vacancies, when he comes for a role
    Time since = 0;
};

// Somebody looks for somebody.
struct Pursuit
{
    u32 company = 0; // key
    Serial whom = nobody;
    Time until = 0;
};

// What somebody needs that the player can do (LIFE.md, 14).
enum class OfferKind : u8
{
    Goods,
    Nest,
    Missing,
    Killer,
    Escort,
    Captive
};

struct Offer
{
    u32 key = 0;
    OfferKind kind = OfferKind::Goods;
    u8 good = 0;
    bool taken = false;
    bool over = false;
    Serial giver = nobody;
    Index place = none;      // what it is about
    u16 amount = 0;
    u32 about = 0;           // a company's key, a serial, a family
    s32 pay = 0;             // promised over the air; 0: what is usual
    Time until = 0;
};

// ---- the air --------------------------------------------------------------------------------------------------------

struct Said
{
    u32 number = 0;          // for all time, growing
    Time time = 0;
    Serial who = nobody, to = nobody;
    u32 talk = 0;            // its key: the lines of one talk belong together
    u32 text = 0;            // Rules::texts
    u32 about = 0;           // a community, a family, a good, a company's key, by the row
    s32 amount = 0;
    Serial cast[Limits::roles]{};
    Index place = none;      // what it speaks of
    u8 channel = none8;      // a community; none8: everybody hears it
    u8 loud = 0;             // of a hundred
    u8 flags = 0;            // EntryFlags: what `about` is
    bool direct = false;     // to the player alone
    Index vertex = none;     // where it was, when that is no place
};

namespace TalkFlags
{
enum : u16
{
    Asks = 1 << 0,    // a call that nobody has met yet
    Taken = 1 << 1,   // by the player
    Coming = 1 << 2,  // by a company that is on its way
    Done = 1 << 3,
    Cheats = 1 << 4,  // he does not mean to pay
    Together = 1 << 5, // on the way with who came
    Mourns = 1 << 6,  // whose it was is dead, and who writes with him has yet to hear of it
    Own = 1 << 7,     // the offer was made for this call and ends with it
    Owes = 1 << 8,    // the player met it without a word and has yet to come for his pay
};
}

struct Talk
{
    u32 key = 0;
    Time began = 0, next = 0, until = 0; // the end of a call that nobody meets
    Serial cast[Limits::roles]{};
    u32 entry = 0;           // of the journal, that brought it
    u32 about = 0;
    s32 amount = 0;          // the pay promised
    s32 marks[Limits::roles]{}; // counts noted (Deed::Mark)
    u32 helper = 0;          // a company's key
    u32 need = 0;            // State::offers: what a base needs, told by its giver
    Index row = none;        // of Rules::stories
    Index place = none;
    u16 flags = 0;
    u8 step = 0;             // the one that is due; 0 none
    CallKind call = CallKind::None;
    Motive motive = Motive::None;
    u8 is = 0;               // EntryFlags: what `about` is
    Index vertex = none;     // where it was, when that is no place
};

struct Air
{
    u32 next_said = 1, next_talk = 1;
    u32 seen = 0, offers = 0; // entries of the journal and offers up to these numbers were looked at
    Time story = 0, matter = 0; // when the next that nothing caused may begin, and the next of what goes on
};

// ---- what modules wish ----------------------------------------------------------------------------------------------

// A factor of the weights of a choice (LIFE.md, 8) for a time: the frame, the marks and the room stand before it. No
// part of a save: whoever leads the world says all of them before each step (World::prefer).
struct Wish
{
    u32 company = 0;      // a key; 0: everybody of the community
    u8 community = none8; // none8: of any
    u8 outing = none8;    // none8: any
    Index place = none;   // none: any
    s32 weight = whole;
    Time until = 0;
};

// ---- all of it ------------------------------------------------------------------------------------------------------

struct State
{
    u64 seed = 0;
    Time now = 0;
    s64 origin = 0;          // milliseconds of the engine at Time 0
    u32 generation = 0;      // of the world: a result of an older one is dropped
    u32 next_serial = 2, next_company = 1, next_fight = 1, next_entry = 1, next_offer = 1, next_intent = 1;
    s32 people_option = whole, beasts_option = whole;
    Clock clock;
    Player player;

    xr_vector<Person> people;
    xr_vector<Past> pasts;            // the same index
    xr_vector<Departed> departed;     // by serial
    xr_vector<Company> companies;
    xr_vector<Route> routes;          // the same index
    xr_vector<Known> known;           // the same index
    xr_vector<Absent> absent;
    xr_vector<PlaceState> places;     // Map::places
    xr_vector<u8> lines;              // [place * (communities + families)]: what its birth lines admit now
    xr_vector<Serial> seats;          // Map::seats: who has it
    xr_vector<Index> first_at;        // Map::vertices: a company
    xr_vector<RegionState> regions;
    xr_vector<Account> accounts;      // [region * families + family]
    xr_vector<Population> populations; // communities
    xr_vector<Campaign> campaigns;    // communities: of the attacker
    xr_vector<Relation> relations;    // [a * communities + b]
    xr_vector<Truce> truces;
    xr_vector<Fight> fights;
    xr_vector<Store> stores;
    xr_vector<HazardState> hazards;   // Rules::hazards
    xr_vector<Vacancy> vacancies;
    xr_vector<Birth> births;
    xr_vector<Pursuit> pursuits;
    xr_vector<Offer> offers;
    Air air;
    xr_vector<Talk> talks;
    xr_vector<Said> said;             // by number, growing
    xr_vector<Time> stories_at;       // Rules::stories: when it was told last; 0 never
    xr_vector<u32> words_used;        // Rules::remarks: variants that were used, a bit each
    xr_vector<Entry> journal;         // by number, growing
    xr_vector<Event> events;          // a heap
    xr_vector<char> text;             // names, each ended by 0; offset 0 is the empty one
    xr_vector<Wish> wishes;           // not saved

    [[nodiscard]] pcstr name(const u32 at) const { return at < text.size() ? text.data() + at : ""; }
    [[nodiscard]] Index person(Serial serial) const;        // none when nobody living has it
    [[nodiscard]] const Departed* gone(const Serial serial) const // null when he lives or nobody speaks of him
    {
        const auto it = std::ranges::lower_bound(departed, serial, {}, &Departed::serial);
        return it != departed.end() && it->serial == serial ? &*it : nullptr;
    }
    // Of the living and of the dead, an offset of `text`; 0 when it is not known. The player has none here.
    [[nodiscard]] u32 name_of(const Serial serial) const
    {
        if (const Index i = person(serial); i != none)
            return pasts[i].name;
        const Departed* was = gone(serial);
        return was ? was->name : 0;
    }
    [[nodiscard]] Index person_of(u16 object) const;
    [[nodiscard]] Index company_keyed(u32 key) const;
    [[nodiscard]] Index company_of(u16 object) const;       // by the squad
    [[nodiscard]] const Entry* entry(u32 number) const;     // null when it was dropped
    [[nodiscard]] u8 line(const Rules& rules, Index place, u32 column) const; // a community, or communities + a family

    // The finders of the four calls above: serial, key and object to index. Not saved; State::index() makes them anew.
    xr_vector<Index> person_by_object, company_by_object;   // 65,536 each
    xr_vector<std::pair<u32, Index>> person_by_serial, company_by_key; // sorted
    void index();
};
} // namespace life
