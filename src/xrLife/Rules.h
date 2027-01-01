// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Everything data says about the life, in typed tables. Read once when a world comes up (src/xrGame/run/life_rules.cpp)
// out of dead_air_x64_life.ltx and what modules laid over it. The core knows rows and numbers; a name is kept only to
// be written to a save and to the log. A row nobody wrote has the values that stand here.
#pragma once

#include "Ids.h"
#include "Map.h"
#include "Measures.h"

#include "xrCommon/xr_string.h"
#include "xrCommon/xr_vector.h"

namespace life
{
// ---- the frame: what is never offered to whom (LIFE.md, 7) ----------------------------------------------------------

// Of an act in a row of the frame.
enum class May : u8
{
    Never,
    Asked, // under the condition its rule names
    Always
};

enum class Reach : u8 // how far from home
{
    Level,     // does not leave the level it is on
    Home,      // the levels of its faction
    Near,      // and those one passage from them
    Anywhere
};

enum class PairKind : u8
{
    Own,
    Neutral,
    Prey,  // the first robs the second before it shoots
    War,   // words are few; a truce is possible
    Blood, // no word, no truce, no surrender
};

enum class Council : u8
{
    None,
    Contract, // it does what others pay for
    Base,     // every base decides for itself
    Faction
};

// ---- acts -----------------------------------------------------------------------------------------------------------

enum class OutingKind : u8
{
    Go, // to a place, stay, and home: whatever a module adds
    Trade,
    Visit,
    Search, // a field
    Patrol, // a ring of places
    Guide,  // leads newcomers from a source
    Leaving,
    Relief,  // of an outpost
    Hunt,    // a lair
    Toll,    // on a road
    Missing, // looks for people who did not come home
    Caravan,
    Raid,
    Answer, // to somebody who asked over the air (Air.cpp): helps, buys, brings, joins; `purpose` is the key of the
            // talk
    Study   // measures a field: what was learnt is told (air::studied)
};

struct Outing
{
    xr_string name;
    OutingKind kind = OutingKind::Go;
    u16 goal = 0;         // Kinds of the place it leads to
    s32 weight = 0;       // thousandths; 0: only by order or by the rota
    u8 least = 1, most = 8; // people
    u32 hours = 0xffffff; // a bit for each hour at which it is begun
    Time stay_least = hour, stay_most = 2 * hour;
    s32 meets[Limits::needs]{}; // thousandths of a need it satisfies
    s32 pay = 0;          // earned by each, before the share of what was found
    bool secret = false;  // not told by whoever goes
    u32 say = 0;          // text of the purpose, an index of Rules::texts
};

enum class Need : u8
{
    Rest,
    Food,
    Supplies,
    Pay
};

enum class Trait : u8
{
    Courage,
    Greed,
    Loyalty,
    Company,
    Diligence
};

enum class Show : u8 // how somebody far away looks; crowd::far_life::Pastime has the same order
{
    Stands,
    Guards,
    Walks,
    Sits,
    Sleeps
};

// An occupation inside a place.
struct Activity
{
    xr_string name;
    u32 seats = 0;        // a bit for each SeatKind it can be done at, the liked first by their order
    u32 hours = 0xffffff;
    Time least = 30 * minute, most = 2 * hour;
    s32 meets[Limits::needs]{}; // thousandths of a need met by an hour of it
    s32 callings[Limits::callings]; // thousandths, 1000 for everybody unless the row says otherwise
    s32 traits[Limits::traits]{};   // thousandths more at the trait's hundred
    u8 least_step = 0, most_step = Limits::steps - 1; // the rota (LIFE.md, 7)
    bool duty = false;    // of a guard, by the rota; not left before the next man has come
    bool lit = true;      // a torch may be on
    bool ill = false;     // for the wounded alone
    bool emission = false; // done while one goes on
    Show show = Show::Stands;
    u32 schemes =
        0; // a bit for each class of a job of the scripts that shows it (JobClass in src/xrGame/alife/life_seats.h)
    u32 say = 0;

    Activity() { std::ranges::fill(callings, whole); }
};

// What a day is made of: the weights of occupations by the hour.
struct DayTable
{
    xr_string name;
    struct Band
    {
        u8 from = 0, to = 24;             // hours; from > to goes over midnight
        s32 weights[Limits::activities]{}; // thousandths
        s32 outing = 0;                   // of leaving with the company, drawn by its leader
    };
    xr_vector<Band> bands;
    [[nodiscard]] const Band& at(u32 hour) const;
};

struct Calling
{
    xr_string name;
    s32 outings[Limits::outings]; // thousandths
    u8 day = none8;               // its own table; none: the community's
    u8 least_step = 0;
    u8 most_step = Limits::steps - 1; // who rises above it takes another calling
    bool service = false;         // it serves others and does not go out
    bool leads = false;
    Calling() { std::ranges::fill(outings, whole); }
};

// ---- people ---------------------------------------------------------------------------------------------------------

// Steps of rank: 0 beginner, 1 seasoned, 2 veteran, 3 master.
struct Step
{
    u16 from = 0;              // the game's number of rank
    u8 alone = 100, led = 100; // the hardest region with equals, and led by one of a higher step
    May acts[Limits::outings];
    bool leads = true;
    bool night_road = true;
    bool outer_post = true;
    Step() { std::ranges::fill(acts, May::Always); }
};

struct Community
{
    xr_string name;
    bool known = false;          // a row was written for it
    May acts[Limits::outings];
    Reach reach = Reach::Near;
    u32 beyond = 0;              // a bit for each outing that may lead one degree farther than `reach`
    bool titled = false;         // the rank is a part of the name: far away it grows within its step
    Council council = Council::None;
    Communities joins = 0;       // whose people it takes
    u8 least = 1, most = 3;      // of a company, as the sections draw it
    s32 callings[Limits::callings]{}; // shares of a hundred thousand... of their sum
    u8 day = none8;              // DayTable
    Curve population;            // days of the age: what the Zone feeds of the start
    Curve outposts;              // the share of outposts it keeps
    s32 breaks_at = 350;         // losses at which it leaves a fight; above whole never
    s32 newcomers = whole;       // a factor of how fast losses are made good
    bool spared = false;         // an emission does it no harm
    bool lamps = true;
    bool radio = true;           // its bases know the same at once
    bool speaks = true;          // has words, needs, a character
    bool cries = true;           // writes when it calls for help, though it has no word for anybody else
    bool open = true;            // writes where everybody reads; the others keep to the net of their own
    bool needs = true;
    bool warns = false;          // once at the gate
    bool pays_toll = true;
    bool outer_posts_at_night = true;
    bool wages = false;          // what it earns comes from its faction
    u8 turns_into = none8;       // the community of those an emission turns
    s32 dream_savings = whole;
    Community() { std::ranges::fill(acts, May::Always); }
};

struct Pair
{
    PairKind kind = PairKind::Neutral;
    s16 relation = 0;        // of the data, -1000 to 1000 and beyond
    s16 least = -5000, most = 5000; // bounds of the drift
    bool may_cross = false;  // the border between hostile and not
    s16 enmity = 0;          // the tension that is left of an old war, however quiet it is
};

// A kind of squad, by its section.
struct SquadKind
{
    xr_string name;
    May acts[Limits::outings];
    u8 least = 1;            // below it the squad goes home and is made good
    bool snipers = false;    // posts for them, never the first line
    bool guards_needed = false; // scientists: one guard for each
    bool only_orders = false;
    bool leader = true;
    SquadKind() { std::ranges::fill(acts, May::Always); }
};

struct Dream
{
    xr_string name;
    enum class Aim : u8
    {
        Savings, // goes home with them
        Kit,
        Faction, // joins one
        Person,  // finds him or his grave
        Debt,
        Centre,
        Region   // knows it
    } aim = Aim::Savings;
    s32 weight = whole;
    u8 least_step = 0, most_step = Limits::steps - 1;
    s32 amount = 0;     // places; money at `least_step`, twice as much with each step above it
    bool leaves = false; // the Zone, when it is reached
    s32 outings[Limits::outings]; // thousandths of the weight while it is dreamt
    u32 say = 0;
    Dream() { std::ranges::fill(outings, whole); }
};

struct Origin // why and how somebody came
{
    xr_string name;
    s32 weight = whole;
    Communities communities = ~Communities(0);
    u8 least_step = 0, most_step = Limits::steps - 1;
    s8 traits[Limits::traits]{}; // it bends
    u32 say = 0;
};

// ---- beasts ---------------------------------------------------------------------------------------------------------

struct Family
{
    xr_string name;
    u32 hours = 0xffffff;  // at which it is out
    u64 eats = 0;          // a bit for each family
    bool carrion = false;
    bool people = false;   // hunts a man alone
    s32 weight = whole;    // what one is worth in a fight, a man of the first step being 1000
    s32 growth = 100;      // thousandths a day
    u16 range = 300;       // metres from the lair
    s32 courage = 0;       // -1000 to 1000
    Time hungry_after = 12 * hour;
    bool migrates = true;  // may leave its level
    bool prey = false;
    bool rare = false;     // one in three days in the whole Zone at most
    bool holds_ground = false; // never leaves it
    u8 least_hardness = 0; // regions it settles in by itself
};

// ---- the Zone -------------------------------------------------------------------------------------------------------

struct Hazard
{
    xr_string name;
    bool emission = false;       // the one the manager of the scripts announces
    Time warning = 30 * minute;
    Time length = 20 * minute;
    Time spread = 20 * minute;   // the centre has it earlier by it, the outer levels later
    s32 harm = 0;                // thousandths of those caught outside who die
    s32 hurts = 0;               // who are wounded
    s32 turns = 0;               // of the dead, who become the turned
    u8 most_turned = 0;
    u8 turned_above_start = 20;
    s32 driven = 0;              // of the packs, driven from their lairs
    s32 migrating = 0;           // single packs that change their level
    bool fills_fields = false;
};

namespace Curves
{
enum : u32
{
    Beasts,    // the share of its quotas a region feeds, whatever the family
    Interval,  // of emissions
    Anomalies, // their strength
    Wave,      // packs more in the wave
    Boldness,
    Supply,
    Yield,
    Count
};
}

struct Zone
{
    Curve curves[Curves::Count];
    Time mark_half = 10 * day; // the mark of deeds falls by half
    s32 mark_most = 14;        // days
    s32 nest_destroyed = -500, outpost_day = 200, base = 3000; // thousandths of a day
    s32 ceiling_days = 150;
};

// The rows of Rules::goods, in this order whatever they are named: what people live by comes first.
namespace Goods
{
enum : u8
{
    Meals,
    Dressings,
    Rounds,
    Arms,
    Kit,
    Artefacts
};
}

struct Good
{
    xr_string name;
    s32 a_day = 0;         // thousandths of a load a person uses in a day
    s32 least_days = 0;    // a base of a living faction never holds less, thousandths of a day
    s32 meant_days = 6000;
    s32 price = 0;         // of a load
    bool artefact = false; // leaves the Zone, does not come in
};

// ---- the air: what people write to each other over their PDAs (LIFE.md, 14)
// ---------------------------------------------- One file for each story, read by src/xrGame/run/life_stories.cpp
// (docs/dead-air/STORIES.md).

struct Words // variants that lie one after another in Rules::texts
{
    u32 first = 0;
    u8 count = 0;
};

enum class CallKind : u8 // what is really asked for or offered; the answer is a company that sets out, or the player
{
    None,
    Wounded,  // a dressing, a medic
    Goods,    // rounds, meals, dressings he lacks
    Sale,     // valuables he brings
    Nest,     // a lair beside the road or the camp
    Missing,  // people who did not come home
    Escort,   // he goes somewhere and fears the road
    Comrades, // a partner for an outing
    Attacked, // now, at this place
    Visit,    // an evening at his fire
    Count
};

enum class Motive : u8 // why somebody answers a call
{
    None,
    Pay,
    Friend,
    Kindness,
    Duty // of his faction or his calling
};

enum class Ask : u8 // a term of a story, about one role or two
{
    Dead,       // role a; whoever is asked anything else is alive
    Together,   // a and b at one place
    AtHome,
    Travels,
    Tie,        // of a to b, least..most
    TieKind,    // `mask`: a bit for each life::TieKind
    Trait,      // `row`: Trait
    Purse,
    Need,       // `row`: Need, thousandths
    Step,       // of rank
    Calling,    // `mask`
    Community,  // `mask`
    SameCommunity, // a and b
    Dream,      // `mask`
    Leads,
    Wounded,
    DaysInZone,
    People,     // in the company of a
    Counted,    // `row`: Tally, in all
    More,       // the count `row` of a grew more than that of b since it was marked
    Carries,    // `row`: life::Load
    Kind,       // of the place of a: `mask` of Kinds
    Distance,   // seconds of the way between a and b
    After,      // an entry of the kind `row` a remembers, seconds ago: of a death, that of somebody he liked
    Part,       // of a in the entry the story is about: `mask` of life::Part
    War,        // of the community of a: a campaign
    KnowsPlayer, // his tie to him, least..most; `mask`: of these life::TieKind, 0 any
    PlayerNear, // on the level of a
    Player,     // a is he
    Hunted,     // somebody looks for a
    Motive,     // why the call is answered: `mask`
    Hour,       // from here on nobody is asked: of the day, least..most, over midnight too
    AfterEmission, // seconds since
    Age,        // of the Zone, days
    Amount,     // of the entry it is about
    Ago,        // seconds since it happened
    By,         // its cause: `mask` of life::Cause; of a fight for which help is called, who attacks
    Foes,       // how many they are, of such a call
    Chance      // thousandths, drawn once
};

enum class Tally : u8 // the counts of a life
{
    People,
    Beasts,
    Artefacts,
    Outings,
    Wounds,
    Saved,
    Places
};

struct Term
{
    Ask what = Ask::Dead;
    u8 a = 0, b = 1; // roles
    u8 row = 0;
    bool no = false; // the opposite is asked for
    s32 least = -0x7fffffff, most = 0x7fffffff;
    u64 mask = 0;
};

enum class Deed : u8 // what a line does to the world
{
    Tie,     // a to b by `amount`, and back by half of it
    Kind,    // the tie of a to b becomes `row`
    Pay,     // a gives b `amount` of money, as far as he has it
    Visit,   // the company of a goes to b, when its frame admits it
    Mark,    // the count `row` of all roles is noted, for Ask::More
    Pursue,  // a looks for b
    Dream,   // a takes the dream `row`
    Loads,   // a gives b `amount` of the load `row`, as far as he has it
    Quit,    // a goes his own way, from his company
    Join,    // a goes over to the company of b
    Remember // an entry of the kind `row` with a and b
};

struct Effect
{
    Deed what = Deed::Tie;
    u8 a = 0, b = 1, row = 0;
    s32 amount = 0;
};

enum class Move : u8 // what those who read a line may set out to do because of it
{
    Trade,   // with the base he praises
    Search,  // the field he spoke of
    Hunt,    // the lair he spoke of
    Waylay,  // lies in wait on his road
    Avoid,   // knows the danger he spoke of, turns back from it
    Join,    // goes over to his company, from the same place
    Pursue,  // the one he spoke of
    Guard,   // a base strengthens its posts
    Home,    // breaks off what it does outside
    Count
};

// How a line stirs its readers. Each company that hears the channel, whose people are awake and which is free to go
// weighs it by who it is: `terms` are asked of its leader as role 1 and of the one who wrote as role 0; character,
// faction, step of rank, what it carries, its needs, the way and the danger on it bend the chance (Air.cpp).
struct Stir
{
    Move what = Move::Avoid;
    s32 chance = 100;       // thousandths, of one to whom nothing speaks for or against it
    u8 most = 1;            // companies
    Time reach = 6 * hour;  // of the way
    u16 first_term = 0;
    u8 terms = 0;
};

// The lines of a story by what has become of it; those that merely follow each other are numbered from 1.
namespace Turns
{
enum : u8
{
    Coming = 200, // who answers a call: role 1
    Met,          // the call was met: role 0
    Cheated,      // role 0 did not pay: role 1
    Nobody,       // came: role 0
    Late,         // who was on his way does not come: role 0
    Stranger,     // the player met it: role 0
    Dead,         // somebody of the cast has died and the speaker has heard of it
    Silence       // somebody of the cast is no more, and the speaker has heard nothing of him for long
};
}

// One line somebody writes. Of several with one number the first is taken whose terms hold. Of a story in which no line
// has an effect, a stir, a call or knowledge to hand on nothing would come: that is a fault of its file, which is said
// and left out.
struct Voice // other words of a line, for whoever is of such a kind
{
    u16 first_term = 0;
    u8 terms = 0;
    Words words;
};

struct Remark
{
    u8 step = 0;             // 1 and on, or of Turns
    u8 next = 0;             // the step that comes when it was said: the one after it or a branch of its own; 0 none
    u8 passed = 0;           // and when nobody said anything
    u8 role = 0, to = none8; // who writes, and to whom
    Time least = minute, most = 10 * minute; // after the last one
    Time patience = 0;       // how long its terms are waited for; then the story is over. 0: it is passed over
    Words words;
    u16 first_term = 0, first_effect = 0, first_stir = 0, first_voice = 0;
    u8 terms = 0, effects = 0, stirs = 0;
    u8 voices = 0;           // the first whose terms hold speaks; when none does, `words`
    bool tells = false;      // hands on the entry it is about: whoever reads it knows it from now on
    bool ends = false;       // the talk is over with it, a call too
};

// What people write about: a matter of a few lines that an entry of the journal, a need or a state of somebody brings,
// or a long story of days. Role 0 writes first, but for a need of somebody, which another may tell. Of a story about an
// entry 2 and 3 are whom it names: who did it and to whom.
struct Story
{
    xr_string name;
    u8 on = 0;               // EntryKind (State.h); 0 none: out of the terms alone
    u8 offer = 0;            // OfferKind, a bit each: the need of a base; role 0 is its giver, of a killer 3 is he
    u16 event = 0;           // of Rules::events, and 1: the scripts of the game say when; 3 is whom it was about
    CallKind call = CallKind::None;
    u8 good = none8;         // a row of Goods, of a call for goods or a sale; none8: what he lacks most, artefacts
    bool slow = false;       // goes on for days, one of a few at once
    bool urgent = false;     // said at once; a call, only in despair (air::cry)
    bool faction = false;    // over the net of his own people alone
    bool direct = false;     // to the player and to nobody else
    u8 cast = 1;             // the roles cast before it begins, a bit each; the others when their line is due
    u8 loud = 30;            // of a hundred: how much it is worth the player's attention
    s32 weight = whole;
    Time rest = 6 * hour;    // until it may be told again; never: once in a world
    Time reach = 6 * hour;   // of the way: who may answer a call
    s32 pay = 0;             // offered, of what he owns thousandths
    u16 first_term = 0, first_remark = 0;
    u8 terms = 0, remarks = 0;
};

// ---- the word -------------------------------------------------------------------------------------------------------

struct News
{
    s32 weight = 0; // how much an entry of this kind is worth telling
    u32 text = 0;   // an index of Rules::texts: whoever knows of it says so when he is asked
};

struct Limit
{
    u32 bodies_at_place = 3, bodies_on_level = 24;
    Time body_lies = 2 * day;
    u32 campaigns = 3;
    s32 raid_tension = 400, campaign_tension = 600, truce_tension = 200; // of a thousand
    s32 tension_killed = 40, tension_robbed = 80, tension_place = 150, tension_day = -30;
    Time truce = 10 * day;
    s32 largest_share = 400;       // of the places
    u32 least_faction = 8;         // people; below it nobody attacks it
    s32 hostile_below = -999;      // of a relation: the border the game draws between enemies and the rest
    s32 pace = 300;                // thousandths of a metre in a second of the game
    s32 habit = 1250;              // the present choice counts that much
    s32 near_best = 600;           // of the best weight: who is drawn among
    Time wound = 2 * day, wound_treated = day;
    Time fear_half = 36 * hour, road_half = 2 * day;
    Time round = 2 * minute;       // of a fight
    s32 losses = 100;              // of a round, thousandths of the strengths' ratio
    s32 wounded = 400;             // of those hit
    Time cleared_least = 6 * hour, cleared_mean = day;
    s32 dead_band = 50, two_parties_below = 850;
    Time rank_class = 10 * day;    // one step at most in it, far away
    u32 party_least = 2, party_most = 5;
    // Of the air: between two matters of what goes on, between two stories nothing caused, how many long ones run at
    // once.
    Time air_pause = 3 * hour, air_story = 16 * hour;
    bool air_enemies = false;      // the player reads what his enemies write to everybody
    bool manners = false;          // everybody talks to the player in his own way, where a text has one
    u32 air_stories = 3, air_talks = 24;
    Time air_person = 10 * hour;  // of one who has written, unless he is asked or in need
    Time air_least = 10 * minute; // after an entry nobody has a hand free for his PDA yet, but to call for help
    Time air_news = 14 * hour;    // how long an entry is worth a line
    s32 answer_chance = 600;      // of a call by who is willing with all his heart
    s32 order_below = 500;         // of its intended store: a base sends for goods
    s32 caravan_days = 3000, caravan_people = 25; // what one company brings of one good: days of need of so many people
    s32 robbed_share = 333;        // of what a caravan carried, for whoever robbed it; the rest is spoilt
    u32 entries_kept = 4096;       // of the journal, whether anybody remembers them or not
    s32 attack_war = 40, attack_blood = 250, demand = 250; // of a meeting that could end so, before all that bends it
    s32 captive = 300;             // of those who gave up alone: taken to where the robbers live
    s32 clearly = 1400;            // stronger, thousandths: below it hostile companies avoid each other
    s32 toll = 200;                // of a purse, when the row of the outing names no pay
    Time paid = day;               // whoever has paid goes in peace
    Time call_reach = 2 * hour;    // from how far friends come to a place that is attacked
};

struct Rules
{
    xr_vector<Community> communities; // in the order of the game's index of them
    xr_vector<Pair> pairs;            // [a * communities + b]
    xr_vector<Step> steps;            // exactly Limits::steps
    xr_vector<SquadKind> squads;
    xr_vector<Calling> callings;
    xr_vector<Activity> activities;
    xr_vector<DayTable> days;
    xr_vector<Outing> outings;
    xr_vector<Dream> dreams;
    xr_vector<Origin> origins;
    xr_vector<Family> families;
    xr_vector<Hazard> hazards;
    xr_vector<Good> goods;
    xr_vector<News> news;             // by EntryKind (State.h)
    xr_vector<Story> stories;
    xr_vector<xr_string> events;      // names by which the scripts of the game tell stories that something happened
    xr_vector<Remark> remarks;        // those of one story together, by their steps
    xr_vector<Voice> voices;          // those of one remark together
    xr_vector<Term> terms;
    xr_vector<Effect> effects;
    xr_vector<Stir> stirs;
    xr_vector<xr_string> texts;       // identifiers of the string table
    Zone zone;
    Limit limit;
    Measures measures;
    s32 needs_period[Limits::needs]{16 * hour, 10 * hour, 6 * day, 5 * day};

    [[nodiscard]] const Pair& pair(const u8 a, const u8 b) const { return pairs[size_t(a) * communities.size() + b]; }
    [[nodiscard]] u8 step_of(u32 rank) const;
    // The first row of a kind; none8 when data have none.
    [[nodiscard]] u8 outing(OutingKind kind) const;
    [[nodiscard]] u8 community_named(pcstr name) const;
    [[nodiscard]] u8 family_named(pcstr name) const;
    // Fills what is missing with the defaults above and mends what cannot be: sizes of the tables, bounds, empty days.
    // Says in `faults` what it mended.
    void settle(xr_vector<xr_string>& faults);
};
} // namespace life
