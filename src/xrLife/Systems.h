// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The parts of the core and how they speak to each other. Inside xrLife alone. A function that takes `const Life&`
// reads only and may run beside others of its kind; one that takes `Life&` is the one writer.
#pragma once

#include "Amounts.h"
#include "Facts.h"
#include "Intents.h"
#include "Reading.h"
#include "State.h"
#include "Team.h"

namespace life
{
struct Life
{
    State& s;
    const Rules& r;
    const Map& m;
    Team& team;
    xr_vector<Intent>& out;

    [[nodiscard]] u32 communities() const { return u32(r.communities.size()); }
    [[nodiscard]] u32 families() const { return u32(r.families.size()); }

    // Puts a dated event into the heap (std::push_heap, the earliest on top).
    void at(Time time, EventKind kind, u32 who, u8 generation = 0, u16 extra = 0);
    // The next draw of somebody; the count of draws is kept in the record.
    Dice dice(Person& person) const { return {s.seed, person.serial, person.draws++}; }
    Dice dice(Company& company) const { return {s.seed ^ 0x636f6d70616e79ull, company.key, company.draws++}; }
    // What the next draw of somebody will be, for the pure functions; whoever carries the choice out counts it.
    [[nodiscard]] Dice peek(const Person& person) const { return {s.seed, person.serial, person.draws}; }
    [[nodiscard]] Dice peek(const Company& company) const
    {
        return {s.seed ^ 0x636f6d70616e79ull, company.key, company.draws};
    }
    // Of the world itself: `what` names the question, as the event's kind and subject do.
    Dice dice(u32 what, u32 who) const { return {s.seed ^ (u64(what) << 32), who, s.now}; }

    // Free rows of the tables, made or used again; a row keeps its generation, so that an event of its last owner is
    // void.
    Index row_for_person();
    Index row_for_company();
    // Enters a row into the finders of the state: once it has its serial or key, and again whenever its object changes.
    void entered_person(Index person);
    void entered_company(Index company);

    Intent& intend(intent::Any what);                // about nobody
    Intent& intend(Index company, intent::Any what);
    Intent& intend_person(Index person, intent::Any what);
};

// So many decide on several threads, out of the frozen state.
constexpr size_t side_by_side = 64;

// ---- Frame.cpp: what is never offered (LIFE.md, 7) ------------------------------------------------------------------
namespace frame
{
[[nodiscard]] u8 step_of(const Life& life, const Company& company); // min(leader's, weakest + 1)
void restep(Life& life, Index company);                             // after a change of its members
[[nodiscard]] bool at_home(const Life& life, u8 community, Index level); // Reach::Home; Near one passage from it
[[nodiscard]] bool near_home(const Life& life, u8 community, Index level);
// The company may do this at that place: community, squad kind, step of rank, hardness, reach, owner and kind of the
// place, closed places, the emission. Orders of scripts do not ask.
[[nodiscard]] bool may(const Life& life, Index company, u8 outing, Index place);
// It may lead others to where they live: rank and reach alone.
[[nodiscard]] bool may_lead(const Life& life, Index company, u8 outing, Index place);
// The same without a place.
[[nodiscard]] bool may(const Life& life, Index company, u8 outing);
[[nodiscard]] PairKind pair(const Life& life, const Company& a, const Company& b); // beasts with people: Blood
// By the present relation, truces apart
[[nodiscard]] bool hostile(const Life& life, const Company& a, const Company& b);
[[nodiscard]] bool hostile(const Life& life, u8 a, u8 b);                          // of communities
[[nodiscard]] bool may_join(const Life& life, Index person, u8 community);
// A leaves b alone: two steps, three to one
[[nodiscard]] bool respects(const Life& life, const Company& a, const Company& b);
[[nodiscard]] bool may_activity(const Life& life, Index person, u8 activity);
[[nodiscard]] bool may_stake(const Life& life, Index place);                       // of a campaign or a raid
} // namespace frame

// What `check` of the parts below has to say goes here, one line each.
using Faults = xr_vector<xr_string>;

// ---- People.cpp -----------------------------------------------------------------------------------------------------
// Who saw what happened, where the game itself has looked: whose hand it was, or no more than that somebody fell.
struct Eyes
{
    xr_vector<Index> deed, fall;
};

namespace people
{
// The record of somebody the core has not met: serial, class of freedom by the evidence, traits, calling, past, dream,
// needs partly met, a shift of his day. Everything out of the seed and the serial. Returns his index.
Index derive(Life& life, const fact::PersonHere& here, bool newcomer);
void meet(Life& life, Index person, const fact::PersonHere& here); // the object of a known record
// As the game has it: badly hurt, he is a wounded man
void body(Life& life, Index person, const fact::Body& now);
void gained(Life& life, Index person, const fact::Gained& more);
void enlist(Life& life, Index person, u8 community);               // the record alone: he is of another one from now on
[[nodiscard]] bool passive(EntryKind kind); // the `who` of such an entry suffered what is told; of the others he did it
[[nodiscard]] Freedom freedom(u16 evidence, bool household);
[[nodiscard]] s32 need(const Life& life, const Person& person, Need need, Time at); // thousandths, 1000 pressing
void satisfy(Life& life, Person& person, Need need, s32 thousandths);
[[nodiscard]] s32 trait(const Person& person, Trait trait);                 // -100 to 100
void tie(Life& life, Index person, Serial other, TieKind kind, s32 change);
void remember(Life& life, Index person, u32 entry, Part part, u8 weight);
void wound(Life& life, Index person, Cause cause, Serial by, Index place, Index vertex);
// The one way out of life. Protected people (Fixed, Tethered, Flags::Protected) die of a script or the player alone:
// false then. `told` is false when the game has already done it (fact::Died, fact::Fell): no intent goes out. With `eyes`
// nobody else knows of it, and a hand of the player's that nobody saw has no name.
bool die(Life& life, Index person, Cause cause, Serial killer, Index place, Index vertex, bool seen, bool told = true,
    const Eyes* eyes = nullptr);
void leave(Life& life, Index person);   // the Zone, alive
void drop(Life& life, Index person);    // the record alone: the object has gone without a word
bool turn(Life& life, Index person);    // into one of those his community turns into; false when he cannot
void join(Life& life, Index person, u8 community, Index company); // none: a company of his own
void rise(Life& life, Index person, s32 rank);                  // by so much, what the game gives for a deed
void earn(Life& life, Index person, s32 money);
void set_freedom(Life& life, Index person, Freedom freedom);
// Begins, bends or ends one; asked once a day of somebody whose company stays. He may leave his company by it for
// another faction: whoever goes through a company takes the next one first.
void dream(Life& life, Index person);
[[nodiscard]] bool homeward(const Life& life, Index person); // done with the Zone: the dream, or age and wounds
// Follows from entries: ties hear of it, the heaviest are remembered.
// `by`: how whoever has no part in it came to know; who heard it from near by has seen it when he stands there.
void hear(Life& life, Index person, const Entry& entry, Part by);
void dream(Life& life, Index person, u8 row); // of something else from now on, when there is such a thing for him
} // namespace people

// ---- Companies.cpp --------------------------------------------------------------------------------------------------
namespace companies
{
Index derive(Life& life, const fact::SquadHere& here);
void meet(Life& life, Index company, const fact::SquadHere& here);
void add(Life& life, Index company, Index person);
void remove(Life& life, Index company, Index person); // chooses another leader; an empty company ends
void changed(Life& life, Index company);              // who leads it, its step and its household follow from its people
void end(Life& life, Index company);                  // its row is free
void merge(Life& life, Index from, Index into);       // at home, unseen: Intent::Merge
[[nodiscard]] Index leader(const State& s, const Company& company);
[[nodiscard]] u32 fit(const Life& life, const Company& company); // people that can go: not wounded, not lame
[[nodiscard]] s32 strength(const Life& life, const Company& company); // thousandths of a beginner

// Decides what to do next and does it: Choice for people, beasts::next for packs, nothing for the held.
void next(Life& life, Index company);
// Many at one moment: they choose side by side out of the frozen state and set out one after another. Who finds his
// goal taken chooses again, twice at most.
void next(Life& life, std::span<const Index> companies);
void set_out(Life& life, Index company, Index goal, u8 outing, Urgency urgency, Time stay);
void go_home(Life& life, Index company);
void stay(Life& life, Index company, Index place, Time until);
void rest(Life& life, Index company, Time until); // where it is, a place or not
void turn_back(Life& life, Index company, Index place); // on the way: another goal at once
void follow(Life& life, Index company, Index leader);   // goes with it until `part`
void part(Life& life, Index company); // of whoever is led or held: its own master from now on
void capture(Life& life, Index company, Index captors); // the one who laid down his arms goes where they live
void lost_home(Life& life, Index company);
void hold(Life& life, Index company, bool held, Index goal);
void order(Life& life, const fact::Order& order);
void refused(Life& life, Index company, Index place); // it cannot go there: it chooses again without it
void count(Life& life, Index pack, u32 alive);        // the beasts of a pack as the game counts them

// Events.
void leg(Life& life, Index company);    // at the next point: meetings, the night, the goal
void stage(Life& life, Index company);  // the stay ended
void missing(Life& life, Index company);
// Of an object or of one led by a script.
void placed(Life& life, Index company, Index vertex, bool online);
void arrived(Life& life, Index company, Index place);
} // namespace companies

// ---- Roads.cpp ------------------------------------------------------------------------------------------------------
namespace roads
{
void enter(Life& life, Index company, Index vertex); // the list of who is at a vertex
void leave(Life& life, Index company);
// The first stretches of the best way, a stretch costing its length times 1 + 4 danger as the company knows it. False
// when there is none.
bool route(const Life& life, Index company, Index goal_vertex, Route& route);
[[nodiscard]] Time travel(const Life& life, const Company& company, u32 metres);
[[nodiscard]] s32 pace(const Life& life, const Company& company); // thousandths of a metre in a second
// Thousandths, of what is known
[[nodiscard]] s32 danger(const Life& life, const Known& known, Index level, Index place);
// The way between any two points as the company knows the roads: what it costs, metres made longer by danger; ~0 no
// way.
[[nodiscard]] u32 search(const Life& life, Index company, Index from, Index goal, Route& route);
// The metres from a point to every vertex no farther than `most`, ~0 the others. Valid until this thread asks again.
[[nodiscard]] std::span<const u32> around(const Map& m, Index from, u32 most);
} // namespace roads

// ---- Choice.cpp -----------------------------------------------------------------------------------------------------
namespace choice
{
struct Plan
{
    u8 outing = none8;    // none: stays
    Index goal = none;
    Urgency urgency = Urgency::Wish;
    Time stay = 0;
    u32 purpose = 0;
    Reason reasons[3]{};
};
// The weighted draw of LIFE.md, 8 over what the frame admits. Pure: the count of draws is taken from the record. No
// outing and no goal: it stays; `purpose` is 1 then when it wanted to go and found nothing. `without` is a place it
// could not get to.
[[nodiscard]] Plan outing(const Life& life, Index company, Index without = none);
// For one more, whoever is on the way there counted
[[nodiscard]] bool room(const Life& life, Index company, Index place);
// Whoever does it takes up room at the place: a full one is not chosen for it
[[nodiscard]] bool crowds(OutingKind kind);
[[nodiscard]] Index home(const Life& life, Index company);     // a new one: the nearest friendly place with room
[[nodiscard]] Index shelter(const Life& life, Index company, Time within);
[[nodiscard]] Index camp(const Life& life, Index company);     // for the night, from where it is
} // namespace choice

// ---- Day.cpp --------------------------------------------------------------------------------------------------------
namespace days
{
struct Doing
{
    u8 activity = none8;
    u32 seat = ~0u;
    Time until = 0;
};
// The occupation of somebody whose company stays, out of the table of his day, his needs, traits, step of rank, the
// rota and the seats that are free. Pure.
[[nodiscard]] Doing occupation(const Life& life, Index person);
void settle(Life& life, Index person);              // chooses, books and says it (Intent::Do); dates the end
void rise(Life& life, Index person);                // gives the seat back
void vacate(State& s, Person& person);              // the seat of whoever is no more: nothing comes of what he was at
void all(Life& life, Index company);                // settles everybody of it
void all(Life& life, std::span<const Index> people); // many at one moment, as companies::next
void wake(Life& life, Index place, bool emission);  // everybody there chooses again
[[nodiscard]] u32 posts_wanted(const Life& life, Index place, Time at); // of the rota
void seated(Life& life, Index person, u32 seat, u8 activity); // the scripts chose
void man(Life& life, Index place, Index without = none); // calls people of the household to posts that stand empty
} // namespace days

// ---- Places.cpp -----------------------------------------------------------------------------------------------------
namespace places
{
// Calls `run` for every company at a place, whether it stays or fights there. `run` must not move any of them.
template <typename Function>
void each_at(const State& s, const Map& m, const Index place, const Function& run)
{
    const Index vertex = place < m.places.size() ? m.places[place].vertex : none;
    const Index first = vertex < s.first_at.size() ? s.first_at[vertex] : none;
    for (Index i = first; i < s.companies.size(); i = s.companies[i].beside)
    {
        const Company& company = s.companies[i];
        if (company.place == place && company.way != Way::Walks && company.way != Way::Gone)
            run(i, company);
    }
}

void compose(Life& life);
void enter(Life& life, Index company, Index place);  // counts, garrison, the board, evenings at one fire
void leave(Life& life, Index company);
void own(Life& life, Index place, u8 community, bool told); // told: a script did it
void review(Life& life, Index place);                // who holds it by who keeps a garrison there
void frighten(Life& life, Index place, s32 fear);
void exchange(Life& life, Index company, Index place); // what it knows for what is known there
void know(Life& life, Index place, u32 entry);       // and every base of a faction with a radio
void lines(Life& life, const fact::Lines& lines);
[[nodiscard]] bool friendly(const Life& life, u8 community, Index place);
// People hold a base so near a point that they would shoot what stays there.
[[nodiscard]] bool in_sight_of_a_base(const Life& life, const Place& place);
[[nodiscard]] bool in_sight_of_a_base(const Life& life, const Vertex& vertex);
[[nodiscard]] u32 least_garrison(const Life& life, Index place);
[[nodiscard]] u32 to_hold(const Life& life, Index place); // people who make it theirs
void vacate(Life& life, Index place, const Person& was, const Past& past); // a role is empty
void succeed(Life& life, u32 vacancy);
// The squad a birth was answered with; `birth` is taken out of the list. None came: the birth goes back to its account.
void born(Life& life, const Birth& birth, Index company);
[[nodiscard]] u32 garrison(const Life& life, Index place, Index without = none); // people of its owner there now
// The places of a region somebody holds, as RegionState has them of the start: whoever compares counts them by this.
struct Held
{
    u16 outposts = 0, bases = 0;
};
[[nodiscard]] Held held(const Life& life, Index region);
} // namespace places

// ---- Meetings.cpp ---------------------------------------------------------------------------------------------------
namespace meetings
{
void on_road(Life& life, Index company);  // it enters a stretch: who is on it or at its ends
void head_on(Life& life, Index company);  // it has just set out: who comes towards it on its first stretch
void at_place(Life& life, Index company, Index place);
void between(Life& life, Index a, Index b, Index place, Index vertex);
void make_truce(Life& life, Index a, Index b, Time until); // told to the game when both are objects
void break_truce(Life& life, u32 a, u32 b);
bool take(Life& life, Index robbers, Index robbed); // a man alone who gave up, for what his people would pay
} // namespace meetings

// ---- Fights.cpp -----------------------------------------------------------------------------------------------------
namespace fights
{
void begin(Life& life, Index attacker, Index defender, Index place, Index vertex, Cause cause);
void join(Life& life, u32 fight, Index company, u32 side);
void leave(Life& life, Index company); // a script leads it away: the others go on without it
void round(Life& life, u32 fight);
void end(Life& life, u32 fight, u32 winner);  // 2: nobody
void seen(Life& life, Index a, Index b);      // near the player: the game fights, the core only knows
void loss(Life& life, Index company, u32 hit, Cause cause, Serial by, Index place, Index vertex);
void call(Life& life, Index place, Index attacker); // for help
void flee(Life& life, Index company); // by the way it came, home, or to the next fire; whoever cannot leave stays
// Who can fall in it and stands on his feet: people a cause of the simulation may kill, or the beasts of a pack.
[[nodiscard]] u32 standing(const Life& life, const Company& company);
} // namespace fights

// ---- Hazards.cpp ----------------------------------------------------------------------------------------------------
namespace hazards
{
void told(Life& life, const fact::Emission& fact);
void phase(Life& life, u8 hazard, u16 level); // events Hazard and HazardAt
[[nodiscard]] bool raging(const Life& life, Index level); // or warned of
[[nodiscard]] Time over(const Life& life, Index level);
} // namespace hazards

// ---- Beasts.cpp -----------------------------------------------------------------------------------------------------
namespace beasts
{
void compose(Life& life);
void day(Life& life, Index region);                   // growth, births, nests, the mark of deeds
void next(Life& life, Index pack);                    // lair, hunt, carrion, flight
void ate(Life& life, Index pack);
// One of a pack died: the account, the nest, the entry.
void died(Life& life, Index pack, const fact::Died& died, const Eyes* eyes = nullptr);
void wave(Life& life, Index level, u8 number);       // after a hazard
void nest_destroyed(Life& life, Index place, u8 family, Serial by);
void born(Life& life, Index pack);
[[nodiscard]] bool out(const Life& life, const Company& pack, Time at);
[[nodiscard]] bool starves(const Life& life, const Company& pack, Time at);
[[nodiscard]] s32 fed(const Life& life, Index region, u8 family); // K: what the region feeds, thousandths of a pack
[[nodiscard]] bool last_nest(const Life& life, Index place); // of a family in the world: it is neither hunted nor eaten
} // namespace beasts

// ---- Factions.cpp ---------------------------------------------------------------------------------------------------
namespace factions
{
void compose(Life& life);
void council(Life& life, u8 community);
void campaign(Life& life, u8 attacker);              // its next step
void arrivals(Life& life, u8 community);
void bring(Life& life, const fact::Bring& bring);
void tension(Life& life, u8 a, u8 b, s32 change);
[[nodiscard]] s32 tension(const Life& life, u8 a, u8 b);
void drift(Life& life, u8 a, u8 b, s32 change);
[[nodiscard]] s32 relation(const Life& life, u8 a, u8 b);
[[nodiscard]] bool truce(const Life& life, u8 a, u8 b);
void place_changed(Life& life, Index place, u8 was, u8 is);
} // namespace factions

// ---- Goods.cpp ------------------------------------------------------------------------------------------------------
namespace goods
{
void compose(Life& life);
void open(Life& life); // a store for every base that has none: in a new world, and of a module that came later
void day(Life& life, u32 store);
void trade(Life& life, Index person, Index place);   // sells what he brings, is paid, buys what he lacks
void deliver(Life& life, Index company, Index place);
void rob(Life& life, Index robbers, Index robbed);
void search(Life& life, Index company, Index field); // what each found
void fill(Life& life, Index field);                  // by an emission
void traded(Life& life, const fact::Traded& fact);
void found(Life& life, const fact::Found& fact);
void paid(Life& life, const fact::Paid& fact);
[[nodiscard]] u32 store_at(const State& s, Index place); // ~0 none
} // namespace goods

// ---- Journal.cpp ----------------------------------------------------------------------------------------------------
namespace journal
{
struct Line
{
    EntryKind kind = EntryKind::None;
    Cause cause = Cause::Unknown;
    u8 weight = 0;
    Index place = none, vertex = none;
    Serial who = nobody, whom = nobody;
    u32 about = 0;
    u8 flags = 0;
    s32 amount = 0;
    const Eyes* eyes = nullptr; // without it whoever stands there has seen it
};
// Of these kinds `who` is no more, whatever his record still says.
[[nodiscard]] constexpr bool of_death(const EntryKind kind)
{
    return kind == EntryKind::Killed || kind == EntryKind::Lost || kind == EntryKind::FoundDead;
}
// Writes it, tells those who were there and the ties of the people in it, and the radio when it is worth it. Its
// number.
u32 write(Life& life, const Line& line);
void clear(Life& life);                              // daily: what nobody remembers beyond the last 4,096
void offers(Life& life, u32 store);                  // tasks out of the needs of a base; ends those that are over
void offered(Life& life, const fact::Offered& fact);
void let_go(Life& life, const Offer& offer);         // whom a taken one bound is free again
[[nodiscard]] bool bound(const State& s, Index person); // by one that is taken and not over
void pursue(Life& life, Index company, Serial whom);
} // namespace journal

// ---- Air.cpp --------------------------------------------------------------------------------------------------------
namespace air
{
void compose(Life& life);
// Looks at the entries of the journal that are new, after every event
void follow(Life& life);
void tick(Life& life);                               // somebody may have something to say; dates the next
void cry(Life& life, Index company, CallKind call);  // in despair: nothing else that is written holds it back
void line(Life& life, u32 talk);                     // the next line of a talk is due
void arrived(Life& life, Index company);             // who answered a call is there: what was asked for is done
void studied(Life& life, Index company);             // the end of OutingKind::Study
[[nodiscard]] bool own(const State& s, u32 offer);   // somebody wrote of it for himself: it is no need of his base
[[nodiscard]] bool awaited(const Life& life, Index company); // Flags::Awaits, and who comes is still on his way
// The player took the need of a base upon himself, met it or gave it up
void taken(Life& life, const fact::Offered& fact);
void answered(Life& life, const fact::Answer& fact); // he came because of a call
void happened(Life& life, const fact::Happened& fact);
// The tables by the rows; what belongs to rows that are gone is dropped
void size(Life& life);
} // namespace air

// ---- Check.cpp ------------------------------------------------------------------------------------------------------
// What must hold of a state at any moment: seats, counts, lists, purses, indices, events (the command life_check).
void check(const Life& life, Faults& faults, std::span<const u32> awaited = {});

// ---- Zone.cpp -------------------------------------------------------------------------------------------------------
namespace zone
{
[[nodiscard]] s32 age(const Life& life);               // thousandths of a day
[[nodiscard]] s32 age(const Life& life, Index region); // LIFE.md, 12
[[nodiscard]] s32 curve(const Life& life, u32 which);
void mark(Life& life, Index region, s32 thousandths);  // a deed
void compose(Life& life);                              // the marks of a new world are nothing
} // namespace zone
} // namespace life
