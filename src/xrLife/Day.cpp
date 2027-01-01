// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "Systems.h"

namespace life::days
{
namespace
{
constexpr u32 seat_kinds = u32(SeatKind::Count);
constexpr u32 kind_bit(const SeatKind kind) { return 1u << u32(kind); }
constexpr u32 guard_seats = kind_bit(SeatKind::Post) | kind_bit(SeatKind::Walk) | kind_bit(SeatKind::Lookout);
constexpr u32 dozing_seats = kind_bit(SeatKind::Bed) | kind_bit(SeatKind::Bench);
constexpr u32 camping_seats = kind_bit(SeatKind::Bed) | kind_bit(SeatKind::Fire) | kind_bit(SeatKind::Ground);

// configs\engine\life_choice.ltx
struct Days
{
    Ivector2 room, people_within;
    s64 no_seats;
    s32 on_a_field, seat, own_people, others_part, same_seat, edge, asleep, rested_over, asleep_part;
    u32 by_chance, garrison_least, posts_part, watch_outpost, watch_night, watch_day, alarm_part;
    Time least, end_spread, out_spread, idle, told, buys_after;

    void Read(const Tuning::Section& in)
    {
        in(room, "room", 0, 1000000);
        in(no_seats, "no_seats", 0);
        in(on_a_field, "on_a_field", 0);
        in(seat, "seat", 1);
        in(by_chance, "by_chance");
        in(own_people, "own_people");
        in(others_part, "others_part", 1);
        in(people_within, "people_within", -100000, 100000);
        in(same_seat, "same_seat");
        in(edge, "edge");
        in(asleep, "asleep", 0);
        in(rested_over, "rested_over", 0);
        in(asleep_part, "asleep_part", 1);
        in(garrison_least, "garrison_least");
        in(posts_part, "posts_part", 1);
        in(watch_outpost, "watch_outpost", 0, 1000);
        in(watch_night, "watch_night", 0, 1000);
        in(watch_day, "watch_day", 0, 1000);
        in(alarm_part, "alarm_part", 1);
        read_time(in, least, "least", minute);
        read_time(in, end_spread, "end_spread", minute);
        read_time(in, out_spread, "out_spread", minute);
        read_time(in, idle, "idle", hour);
        read_time(in, told, "told", hour);
        read_time(in, buys_after, "buys_after", hour);
    }
};
const Tuning::Table<Days> g_days{"engine_life_days"};

[[nodiscard]] const ShiftMeasures& measures(const Life& life) { return life.r.measures.shifts; }

// Only people whose company stays have a day; the player's companions live his.
bool settled(const State& s, const Index person)
{
    if (person >= s.people.size() || !s.people[person].alive() || s.people[person].company >= s.companies.size())
        return false;
    const Company& c = s.companies[s.people[person].company];
    return c.way == Way::Stays && c.family == none8 && !(c.flags & (Flags::Player | Flags::Captive));
}

const Activity* doing_now(const Life& life, const Person& p)
{
    return p.activity < life.r.activities.size() ? &life.r.activities[p.activity] : nullptr;
}

bool on_post(const Life& life, const Person& p)
{
    const Activity* a = doing_now(life, p);
    return a && a->duty && p.seat < life.m.seats.size();
}

bool serves(const Life& life, const Person& p)
{
    return (p.marks & Marks::Service) || (p.calling < life.r.callings.size() && life.r.callings[p.calling].service);
}

bool snipes(const Life& life, const Company& c)
{
    return c.kind < life.r.squads.size() && life.r.squads[c.kind].snipers;
}

bool spared(const Life& life, const Person& p)
{
    return p.community < life.r.communities.size() && life.r.communities[p.community].spared;
}

Index level_of(const Life& life, const Company& c)
{
    if (c.place < life.m.places.size())
        return life.m.places[c.place].level;
    return c.vertex < life.m.vertices.size() ? life.m.vertices[c.vertex].level : none;
}

bool raging_at(const Life& life, const Company& c)
{
    const Index level = level_of(life, c);
    return level != none && hazards::raging(life, level);
}

// ---- his own hours --------------------------------------------------------------------------------------------------

struct Hours
{
    const DayTable::Band* band = nullptr;
    Time ends = 0;
    u32 clock = 0; // the hour of his own day
};

const DayTable& table_of(const Life& life, const Person& p)
{
    const Rules& r = life.r;
    u8 table = p.calling < r.callings.size() ? r.callings[p.calling].day : none8;
    // A service nobody has named a calling for lives like the others who serve.
    if (table == none8 && serves(life, p))
        for (const Calling& calling : r.callings)
            if (table == none8 && calling.service)
                table = calling.day;
    if (table == none8 && p.community < r.communities.size())
        table = r.communities[p.community].day;
    return r.days[table < r.days.size() ? table : 0];
}

Hours hours_of(const Life& life, const Person& p)
{
    s64 late = s64(p.shift) * Person::shift_unit;
    if ((p.marks & Marks::NightOwl) && !serves(life, p))
        late += measures(life).owl;
    const s64 second = (s64(second_of_day(life.s.now + measures(life).soon)) - late) % s64(day);
    const u32 own = u32(second < 0 ? second + s64(day) : second);

    Hours hours;
    hours.clock = own / hour;
    hours.band = &table_of(life, p).at(hours.clock);
    const u32 border = u32(hours.band->to) * hour % day;
    const u32 left = (border + day - own) % day;
    hours.ends = life.s.now + measures(life).soon + (left ? left : day);
    return hours;
}

// ---- seats ----------------------------------------------------------------------------------------------------------

// Beginners stand no outer post, and some factions withdraw theirs at dusk.
bool suits(const Life& life, const Person& p, const Seat& seat)
{
    if (!seat.outer || !(guard_seats & kind_bit(seat.kind)))
        return true;
    if (p.step < life.r.steps.size() && !life.r.steps[p.step].outer_post)
        return false;
    if (!measures(life).night(life.s.now) || p.community >= life.r.communities.size())
        return true;
    return life.r.communities[p.community].outer_posts_at_night;
}

struct Room
{
    std::array<u32, seat_kinds> all{}, left{};
};

Room room_for(const Life& life, const Person& p, const Index place)
{
    Room room;
    if (place >= life.m.places.size())
        return room;
    const u32 first = life.m.places[place].first_seat;
    const std::span<const Seat> seats = life.m.seats_at(place);
    for (u32 i = 0; i < seats.size(); ++i)
    {
        const u32 kind = u32(seats[i].kind);
        const Serial has = life.s.seats[first + i];
        ++room.all[kind];
        if ((has == nobody || has == p.serial) && suits(life, p, seats[i]))
            ++room.left[kind];
    }
    return room;
}

void give_back(State& s, Person& p)
{
    if (p.seat < s.seats.size() && s.seats[p.seat] == p.serial)
        s.seats[p.seat] = nobody;
    p.seat = ~0u;
}

// ---- the rota -------------------------------------------------------------------------------------------------------

u32 manned(const Life& life, const Index place, const Serial except)
{
    const State& s = life.s;
    const u32 first = life.m.places[place].first_seat;
    const std::span<const Seat> seats = life.m.seats_at(place);
    u32 count = 0;
    for (u32 i = 0; i < seats.size(); ++i)
    {
        const Serial has = s.seats[first + i];
        if (has == nobody || has == except || !(guard_seats & kind_bit(seats[i].kind)))
            continue;
        const Index who = s.person(has);
        count += who != none && on_post(life, s.people[who]);
    }
    return count;
}

// He belongs to those who guard this place: the household of its owner, or whom it has sent.
bool bound(const Life& life, const Person& p, const Company& c)
{
    const State& s = life.s;
    const Rules& r = life.r;
    if (c.place >= s.places.size() || c.community == none8 || c.community != s.places[c.place].owner)
        return false;
    if ((c.flags & (Flags::Held | Flags::Player)) || (p.marks & (Marks::Service | Marks::Lame)))
        return false;
    if (!p.alive() || p.wounded(s.now) || p.freedom > Freedom::Household)
        return false;
    if (p.calling < r.callings.size() && (r.callings[p.calling].service || r.callings[p.calling].leads))
        return false;
    // (Who has no leader has nobody to give him a watch.)
    if (c.kind < r.squads.size() && !r.squads[c.kind].leader)
        return false;
    const bool sent = c.outing < r.outings.size() && r.outings[c.outing].kind == OutingKind::Relief;
    return sent || c.home == c.place || p.home == c.place;
}

bool called(const Life& life, const Person& p, const Company& c)
{
    return bound(life, p, c) && people::need(life, p, Need::Rest, life.s.now) <= measures(life).tired &&
        manned(life, c.place, p.serial) < posts_wanted(life, c.place, life.s.now);
}

// ---- weights --------------------------------------------------------------------------------------------------------

// What a person finds round him.
struct Here
{
    const Person& p;
    const Company& c;
    Room room;
    u32 clock;
    bool serving, sniping, road;
};

// The kinds of seat he may do it at here.
u32 kinds_for(const Here& here, const Activity& a)
{
    if (here.road)
        return (a.seats & camping_seats) ? kind_bit(SeatKind::Ground) : 0;
    u32 kinds = a.seats;
    if (!here.serving)
        kinds &= ~kind_bit(SeatKind::Counter);
    else if (a.show == Show::Sleeps)
        kinds &= dozing_seats;
    if (a.duty && here.sniping && here.room.all[u32(SeatKind::Lookout)])
        kinds &= kind_bit(SeatKind::Lookout);
    return kinds;
}

// The first of them that is to be had; Count when there is none. There is always open ground.
SeatKind kind_to_be_had(const Here& here, const u32 kinds)
{
    for (u32 kind = 0; kind < seat_kinds; ++kind)
        if ((kinds >> kind & 1) && (here.room.left[kind] || SeatKind(kind) == SeatKind::Ground))
            return SeatKind(kind);
    return SeatKind::Count;
}

// The needs it meets, each as far as the longest stay would meet it.
s64 pull_of_needs(const Life& life, const Person& p, const Activity& a)
{
    if (p.community >= life.r.communities.size() || !life.r.communities[p.community].needs)
        return whole;
    s64 factor = whole;
    for (u32 i = 0; i < Limits::needs; ++i)
    {
        if (a.meets[i] <= 0)
            continue;
        const s64 share = std::min<s64>(s64(a.meets[i]) * a.most / hour, whole);
        const s64 pull = pull_of(people::need(life, p, Need(i), life.s.now));
        factor += (pull - whole) * share / whole;
    }
    return factor;
}

s64 pull_of_character(const Person& p, const Activity& a)
{
    s64 factor = whole;
    for (u32 i = 0; i < Limits::traits; ++i)
        if (a.traits[i])
            factor += s64(a.traits[i]) * people::trait(p, Trait(i)) / 100;
    return factor;
}

s32 weigh(const Life& life, const Index person, const Here& here, const u32 index, const s32 base)
{
    const Activity& a = life.r.activities[index];
    if (base <= 0 || !(a.hours >> here.clock & 1))
        return 0;
    const SeatKind kind = kind_to_be_had(here, kinds_for(here, a));
    const s64 calling = here.p.calling < Limits::callings ? a.callings[here.p.calling] : whole;
    if (kind == SeatKind::Count || calling <= 0 || !frame::may_activity(life, person, u8(index)))
        return 0;
    // Nobody buys where nobody sells.
    if (a.meets[u32(Need::Supplies)] > 0 && !here.serving && goods::store_at(life.s, here.c.place) == ~0u)
        return 0;

    const u32 seats = here.room.all[u32(kind)];
    const Ivector2& free = g_days->room;
    const s64 room = seats ? free.x + s64(free.y - free.x) * here.room.left[u32(kind)] / seats : g_days->no_seats;
    const ChoiceMeasures& bounds = life.r.measures.choice; // LIFE.md, 8
    s64 weight = base;
    for (const s64 factor : {pull_of_needs(life, here.p, a), pull_of_character(here.p, a), calling, room})
        weight = weight * std::clamp<s64>(factor, bounds.factor_least, bounds.factor_most) / whole;
    return s32(std::clamp<s64>(weight, 1, 1 << 24));
}

// What a company came for is what its people do there.
s32 errand(const Life& life, const Company& c, const Activity& a)
{
    if (c.outing >= life.r.outings.size() || c.place == c.home)
        return 0;
    switch (life.r.outings[c.outing].kind)
    {
    case OutingKind::Search: return (a.seats & kind_bit(SeatKind::Field)) ? g_days->on_a_field : 0;
    case OutingKind::Patrol:
    case OutingKind::Relief:
    case OutingKind::Toll: return a.duty ? whole : 0;
    default: return 0;
    }
}

// A guard's work of his own accord: at home, where nobody is the master, or where he was sent for it.
bool may_watch(const Life& life, const Here& here, const Activity& a)
{
    if (here.p.wounded(life.s.now) || here.road)
        return false;
    const u8 owner = here.c.place < life.s.places.size() ? life.s.places[here.c.place].owner : none8;
    return owner == none8 || owner == here.c.community || errand(life, here.c, a) > 0;
}

// One seat of a kind. His own company draws him to a fire, others do if he likes them; who may stand at the edge does.
u32 seat_of(const Life& life, const Here& here, const SeatKind kind, const Activity& a, Dice& dice)
{
    if (here.road || kind == SeatKind::Count || !here.room.left[u32(kind)])
        return ~0u;
    const State& s = life.s;
    const u32 first = life.m.places[here.c.place].first_seat;
    const std::span<const Seat> seats = life.m.seats_at(here.c.place);

    std::array<s32, 256> drawn{}; // to a group
    if (kind == SeatKind::Fire || kind == SeatKind::Bed || kind == SeatKind::Shelter)
    {
        const s32 of_others = people::trait(here.p, Trait::Company) / g_days->others_part;
        for (u32 i = 0; i < seats.size(); ++i)
        {
            const Serial has = s.seats[first + i];
            if (seats[i].kind != kind || has == nobody || has == here.p.serial)
                continue;
            if (const Index who = s.person(has); who != none)
                drawn[seats[i].group] += s.people[who].company == here.p.company ? g_days->own_people : of_others;
        }
    }

    u32 best = ~0u;
    s32 most = 0;
    for (u32 i = 0; i < seats.size(); ++i)
    {
        const Serial has = s.seats[first + i];
        if (seats[i].kind != kind || (has != nobody && has != here.p.serial) || !suits(life, here.p, seats[i]))
            continue;
        s32 liking = g_days->seat + s32(dice.below(g_days->by_chance)) +
            std::clamp(drawn[seats[i].group], g_days->people_within.x, g_days->people_within.y);
        if (has == here.p.serial)
            liking += g_days->same_seat;
        if (a.duty && seats[i].outer)
            liking += g_days->edge;
        if (liking <= most)
            continue;
        most = liking;
        best = first + i;
    }
    return best;
}

// ---- carrying it out ------------------------------------------------------------------------------------------------

// What the occupation that ends has given him.
void finish(Life& life, const Index person)
{
    State& s = life.s;
    Person& p = s.people[person];
    const Time lasted = since(s.now, p.from);
    const Activity* a = doing_now(life, p);
    p.from = s.now;
    if (!a || !lasted || !p.alive())
        return;
    if (p.community < life.r.communities.size() && life.r.communities[p.community].needs)
        for (u32 i = 0; i < Limits::needs; ++i)
            if (a->meets[i] > 0)
                people::satisfy(life, p, Need(i), s32(std::min<s64>(s64(a->meets[i]) * lasted / hour, whole)));
    if (a->show == Show::Sleeps && lasted >= measures(life).good_sleep)
        s.pasts[person].of_outings = 0;

    // At home, too, people go to the counter. (An outing trades at its end.)
    if (a->meets[u32(Need::Supplies)] <= 0 || serves(life, p) || p.company >= s.companies.size())
        return;
    const Company& c = s.companies[p.company];
    const bool out_to_trade = c.outing < life.r.outings.size() && life.r.outings[c.outing].kind == OutingKind::Trade;
    if (!out_to_trade && c.place != none && lasted >= std::min(a->least, g_days->buys_after) &&
        goods::store_at(s, c.place) != ~0u)
        goods::trade(life, person, c.place);
}

void book(Life& life, const Index person, const Doing& doing)
{
    State& s = life.s;
    Person& p = s.people[person];
    give_back(s, p);
    if (doing.seat < s.seats.size() && s.seats[doing.seat] == nobody)
    {
        p.seat = doing.seat;
        s.seats[p.seat] = p.serial;
    }
    p.activity = doing.activity;
    p.from = s.now;
    p.until = std::max(doing.until, s.now + minute);
    ++p.generation;
    life.at(p.until, EventKind::Occupation, person, p.generation);

    // Who lies where people are treated is well sooner.
    const Activity* a = doing_now(life, p);
    const Index place = s.companies[p.company].place;
    const Time treated = s.now + life.r.limit.wound_treated;
    if (a && a->ill && p.well > treated && place != none && (life.m.places[place].kinds & Kinds::Base))
    {
        p.well = treated;
        life.at(p.well, EventKind::Wound, p.serial);
    }
}

void take(Life& life, const Index person, const Doing& doing)
{
    book(life, person, doing);
    const Person& p = life.s.people[person];
    // (Whoever a script leads is seated by it; the record goes on without a word.)
    if (!(life.s.companies[p.company].flags & Flags::Held))
        life.intend_person(person, intent::Do{p.seat, p.activity, p.from, p.until});
}

struct Next
{
    Index who = none;
    u8 activity = none8;
    Serial serial = nobody;
    s32 weight = 0;
};

// A watch he may stand at a post; none8 when there is none.
u8 watch_at(const Life& life, const Index person, const Company& c, const Seat& post)
{
    const Person& p = life.s.people[person];
    if (!suits(life, p, post))
        return none8;
    const u32 clock = hours_of(life, p).clock;
    const bool lookouts = life.m.places[c.place].seats_of[u32(SeatKind::Lookout)] != 0;
    if (snipes(life, c) && lookouts && post.kind != SeatKind::Lookout)
        return none8;
    for (size_t i = 0; i < life.r.activities.size(); ++i)
    {
        const Activity& a = life.r.activities[i];
        if (a.duty && !a.ill && !a.emission && (a.seats & kind_bit(post.kind)) && (a.hours >> clock & 1) &&
            frame::may_activity(life, person, u8(i)))
            return u8(i);
    }
    return none8;
}

// The next man for a post: the rested before the tired, and a sleeper only when he has slept enough.
Next next_for(const Life& life, const Index place, const u32 seat, const Serial was, const Index without, Dice& dice)
{
    const State& s = life.s;
    const Seat& post = life.m.seats[seat];
    xr_vector<Next> can;
    places::each_at(s, life.m, place, [&](const Index company, const Company& c) {
        if (company == without || c.way != Way::Stays || c.family != none8)
            return;
        for (Index i = c.first; i < s.people.size(); i = s.people[i].next)
        {
            const Person& p = s.people[i];
            if (p.serial == was || on_post(life, p) || !bound(life, p, c))
                continue;
            const Activity* a = doing_now(life, p);
            const bool sleeps = a && a->show == Show::Sleeps;
            if (sleeps && since(s.now, p.from) < measures(life).woken_after)
                continue;
            const s32 rest = sleeps ? g_days->asleep : people::need(life, p, Need::Rest, s.now);
            const u8 activity = rest <= measures(life).tired ? watch_at(life, i, c, post) : none8;
            if (activity != none8)
                can.push_back({i, activity, p.serial,
                    std::max((whole + g_days->rested_over - rest) / (sleeps ? g_days->asleep_part : 1), 1)});
        }
    });
    // Whoever has moved to another company meanwhile is drawn as before.
    std::ranges::sort(can, {}, &Next::serial);
    xr_vector<s32> weights;
    for (const Next& next : can)
        weights.push_back(next.weight);
    const u32 drawn = dice.among(weights);
    return drawn < can.size() ? can[drawn] : Next{};
}

void send_to(Life& life, const Next& next, const u32 seat, Dice& dice)
{
    const Activity& a = life.r.activities[next.activity];
    finish(life, next.who);
    take(life, next.who, {next.activity, seat, life.s.now + Time(dice.between(s32(a.least), s32(a.most)))});
}

// A post is kept until the next man is there (LIFE.md, 10): true when he is not free yet.
bool keeps_post(Life& life, const Index person)
{
    State& s = life.s;
    Person& p = s.people[person];
    const Company& c = s.companies[p.company];
    if (!on_post(life, p) || p.until > s.now || !bound(life, p, c) || raging_at(life, c))
        return false;
    const u32 seat = p.seat;
    if (life.m.seats[seat].place != c.place || !suits(life, p, life.m.seats[seat]) ||
        manned(life, c.place, p.serial) >= posts_wanted(life, c.place, s.now))
        return false;

    Dice dice = life.dice(p);
    const Next next = next_for(life, c.place, seat, p.serial, none, dice);
    if (next.who == none)
    {
        const Doing goes_on{p.activity, seat, s.now + measures(life).longer};
        finish(life, person);
        take(life, person, goes_on);
        return true;
    }
    give_back(s, p);
    send_to(life, next, seat, dice);
    p.until = s.now + measures(life).handover;
    ++p.generation;
    life.at(p.until, EventKind::Occupation, person, p.generation);
    return true;
}
} // namespace

u32 posts_wanted(const Life& life, const Index place, const Time at)
{
    const State& s = life.s;
    if (place >= s.places.size())
        return 0;
    const PlaceState& state = s.places[place];
    if (state.owner >= life.r.communities.size() || state.garrison < g_days->garrison_least)
        return 0;
    u32 inner = 0, outer = 0;
    for (const Seat& seat : life.m.seats_at(place))
        if (seat.kind == SeatKind::Post || seat.kind == SeatKind::Lookout)
            ++(seat.outer ? outer : inner);

    // By night the outer posts are doubled, or withdrawn where that is the custom.
    const bool night = measures(life).night(at);
    const auto quiet = [one_in = g_days->posts_part](const u32 all) { return (all + one_in - 1) / one_in; };
    const u32 edge = night ? (life.r.communities[state.owner].outer_posts_at_night ? outer : 0) : quiet(outer);
    u32 posts = quiet(inner) + edge;
    s32 alarm = read::fear(s, life.r, place, at);
    for (u32 other = 0; other < life.communities(); ++other)
        if (other != state.owner)
            alarm = std::max(alarm, factions::tension(life, state.owner, u8(other)) -
                life.r.pair(state.owner, u8(other)).enmity);
    alarm = std::clamp(alarm, 0, whole);
    posts = std::min(posts + u32(part(posts, alarm)), night && !edge ? inner : inner + outer);

    // Everybody has to sleep and to eat as well.
    const u16 kinds = life.m.places[place].kinds;
    const bool outpost = (kinds & Kinds::Outpost) && !(kinds & Kinds::Base);
    const u32 share = (outpost ? g_days->watch_outpost : night ? g_days->watch_night : g_days->watch_day) +
        u32(alarm) / g_days->alarm_part;
    return std::min(posts, (state.garrison * share + u32(whole) - 1) / u32(whole));
}

Doing occupation(const Life& life, const Index person)
{
    const State& s = life.s;
    const Rules& r = life.r;
    Doing doing;
    doing.until = s.now + g_days->idle;
    if (!settled(s, person))
        return doing;
    const Person& p = s.people[person];
    const Company& c = s.companies[p.company];
    const Hours hours = hours_of(life, p);
    const Here here{p, c, room_for(life, p, c.place), hours.clock, serves(life, p), snipes(life, c), c.place == none};
    Dice dice = life.peek(p);

    const u32 count = std::min(u32(r.activities.size()), Limits::activities);
    std::array<s32, Limits::activities> weights{};
    const auto draw = [&](const auto& base) {
        for (u32 i = 0; i < count; ++i)
            weights[i] = weigh(life, person, here, i, base(r.activities[i], i));
        return dice.among({weights.data(), count});
    };
    const auto plain = [&](const Activity& a) {
        return !a.ill && !a.emission && (!a.duty || may_watch(life, here, a));
    };

    const bool shelters = raging_at(life, c) && !spared(life, p);
    u32 chosen = count;
    if (shelters)
        chosen = draw([](const Activity& a, u32) { return a.emission ? whole : 0; });
    else
    {
        if (p.wounded(s.now))
            chosen = draw([](const Activity& a, u32) { return a.ill ? whole : 0; });
        if (chosen == count && called(life, p, c))
            chosen = draw([&](const Activity& a, u32) { return a.duty && plain(a) ? whole : 0; });
        // Whoever stood watch at night or came late lies down whatever the hour is.
        if (chosen == count && !here.serving && people::need(life, p, Need::Rest, s.now) >= whole)
            chosen = draw([&](const Activity& a, u32) { return a.show == Show::Sleeps && plain(a) ? whole : 0; });
        if (chosen == count)
            chosen = draw([&](const Activity& a, const u32 i) {
                return plain(a) ? std::max(hours.band->weights[i], errand(life, c, a)) : 0;
            });
        // Nothing of this hour is to be had here: a service goes back to its counter, others do what there is.
        if (chosen == count && here.serving)
            chosen = draw([&](const Activity& a, u32) {
                return plain(a) && (a.seats & kind_bit(SeatKind::Counter)) ? whole : 0;
            });
        if (chosen == count)
            chosen = draw([&](const Activity& a, u32) { return plain(a) && !a.duty ? whole : 0; });
    }

    if (chosen != count)
    {
        const Activity& a = r.activities[chosen];
        doing.activity = u8(chosen);
        doing.seat = seat_of(life, here, kind_to_be_had(here, kinds_for(here, a)), a, dice);
        doing.until = s.now + Time(dice.between(s32(a.least), s32(a.most)));
        if (!a.duty)
            doing.until = std::min(doing.until, hours.ends + dice.below(g_days->end_spread));
        if (a.ill && p.well > s.now)
            doing.until = std::min(doing.until, p.well);
    }
    if (shelters)
    {
        // They come out one after another.
        const Time over = hazards::over(life, level_of(life, c));
        doing.until = std::clamp(over, s.now + measures(life).soon, s.now + measures(life).shelter_most) +
            dice.below(g_days->out_spread);
    }
    doing.until = std::max(doing.until, s.now + g_days->least);
    return doing;
}

void settle(Life& life, const Index person)
{
    if (!settled(life.s, person) || keeps_post(life, person))
        return;
    finish(life, person);
    const Doing doing = occupation(life, person);
    ++life.s.people[person].draws;
    take(life, person, doing);
}

void rise(Life& life, const Index person)
{
    State& s = life.s;
    if (person >= s.people.size())
        return;
    finish(life, person);
    Person& p = s.people[person];
    give_back(s, p);
    p.activity = none8;
    p.until = 0;
    ++p.generation;
}

void vacate(State& s, Person& person) { give_back(s, person); }

void all(Life& life, const Index company)
{
    const State& s = life.s;
    if (company >= s.companies.size() || s.companies[company].family != none8)
        return;
    for (Index i = s.companies[company].first; i < s.people.size(); i = s.people[i].next)
        settle(life, i);
}

void all(Life& life, const std::span<const Index> who)
{
    State& s = life.s;
    xr_vector<Index> order;
    for (const Index person : who)
        if (settled(s, person))
            order.push_back(person);
    std::ranges::sort(order, {}, [&](const Index person) { return s.people[person].serial; });
    for (const Index person : order)
        finish(life, person);

    xr_vector<Doing> doings;
    if (order.size() >= side_by_side)
    {
        doings.resize(order.size());
        life.team.each(order.size(), [&](const size_t i) { doings[i] = occupation(life, order[i]); });
    }
    for (size_t i = 0; i < order.size(); ++i)
    {
        const Index person = order[i];
        const Person& p = s.people[person];
        // Who comes second to a seat, or to a post that is manned by now, chooses again out of what is left.
        const auto spoilt = [&](const Doing& doing) {
            if (doing.seat < s.seats.size() && s.seats[doing.seat] != nobody && s.seats[doing.seat] != p.serial)
                return true;
            const Index place = s.companies[p.company].place;
            const bool watch = doing.activity < life.r.activities.size() && life.r.activities[doing.activity].duty;
            return watch && place != none && manned(life, place, p.serial) >= posts_wanted(life, place, s.now);
        };
        const Doing doing = doings.empty() || spoilt(doings[i]) ? occupation(life, person) : doings[i];
        ++s.people[person].draws;
        take(life, person, doing);
    }
}

void wake(Life& life, const Index place, const bool emission)
{
    const State& s = life.s;
    xr_vector<Index> woken;
    places::each_at(s, life.m, place, [&](Index, const Company& c) {
        if (c.way != Way::Stays || c.family != none8)
            return;
        for (Index i = c.first; i < s.people.size(); i = s.people[i].next)
        {
            const Activity* a = doing_now(life, s.people[i]);
            // Whoever is in shelter already stays there, and no guard leaves his post for less than an emission.
            if ((a && (emission ? a->emission : a->duty)) || (emission && spared(life, s.people[i])))
                continue;
            woken.push_back(i);
        }
    });
    all(life, woken);
}

void seated(Life& life, const Index person, u32 seat, u8 activity)
{
    State& s = life.s;
    if (!settled(s, person))
        return;
    if (activity >= life.r.activities.size())
        activity = none8;
    if (seat >= s.seats.size() || life.m.seats[seat].place != s.companies[s.people[person].company].place)
        seat = ~0u;
    if (s.people[person].seat == seat && s.people[person].activity == activity)
        return;

    // The scripts have the last word: whoever had the seat in the record looks for another.
    Index loser = none;
    if (seat != ~0u && s.seats[seat] != nobody && s.seats[seat] != s.people[person].serial)
    {
        loser = s.person(s.seats[seat]);
        s.seats[seat] = nobody;
        if (loser != none)
            s.people[loser].seat = ~0u;
    }
    finish(life, person);
    Dice dice = life.dice(s.people[person]);
    Time length = g_days->told;
    if (activity != none8)
        length = Time(dice.between(s32(life.r.activities[activity].least), s32(life.r.activities[activity].most)));
    book(life, person, {activity, seat, s.now + length});
    if (loser != none)
        settle(life, loser);
}

void man(Life& life, const Index place, const Index without)
{
    const State& s = life.s;
    const Index level = place < life.m.places.size() ? life.m.places[place].level : none;
    if (place >= s.places.size() || (level != none && hazards::raging(life, level)))
        return;
    const u32 wanted = posts_wanted(life, place, s.now);
    const u32 first = life.m.places[place].first_seat;
    const std::span<const Seat> seats = life.m.seats_at(place);
    u32 stand = manned(life, place, nobody);
    for (u32 i = 0; i < seats.size() && stand < wanted; ++i)
    {
        if ((seats[i].kind != SeatKind::Post && seats[i].kind != SeatKind::Lookout) || s.seats[first + i] != nobody)
            continue;
        Dice dice = life.dice(u32(EventKind::Occupation) | 0x200, first + i);
        const Next next = next_for(life, place, first + i, nobody, without, dice);
        if (next.who == none)
            continue;
        send_to(life, next, first + i, dice);
        ++stand;
    }
}
} // namespace life::days
