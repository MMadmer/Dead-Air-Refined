// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "Systems.h"

namespace life::journal
{
namespace
{
// configs\engine\life_world.ltx
struct Offers
{
    u32 full, lair_half, lair_near, lair_heard, escort_way;
    s32 goods_met;
    Ivector2 goods_loads;
    Time goods_waits, lair_waits, missing_known, missing_waits, murderer_known, murderer_waits, escort_waits;

    void Read(const Tuning::Section& in)
    {
        in(full, "full", 0, 1000);
        in(goods_met, "goods_met", 0);
        in(goods_loads, "goods_loads", 1, 65535);
        read_time(in, goods_waits, "goods_waits", day);
        in(lair_half, "lair_half", 1);
        in(lair_near, "lair_near");
        in(lair_heard, "lair_heard");
        read_time(in, lair_waits, "lair_waits", day);
        read_time(in, missing_known, "missing_known", day);
        read_time(in, missing_waits, "missing_waits", day);
        read_time(in, murderer_known, "murderer_known", day);
        read_time(in, murderer_waits, "murderer_waits", day);
        in(escort_way, "escort_way");
        read_time(in, escort_waits, "escort_waits", day);
    }
};
const Tuning::Table<Offers> g_offers{"engine_life_offers"};

[[nodiscard]] size_t kept_when_full() { return size_t(part(Limits::entries, g_offers->full)); }

[[nodiscard]] const JournalMeasures& measures(const Life& life) { return life.r.measures.journal; }

// ---- who was there --------------------------------------------------------------------------------------------------

struct Witnesses
{
    xr_vector<Index> companies, persons;
    xr_vector<Index> mates; // of those who saw it, told by them
};

Witnesses witnesses(const Life& life, const Entry& entry, const Eyes* const eyes)
{
    const State& s = life.s;
    Witnesses there;
    if (eyes)
    {
        const auto hears = [&](const Index i) {
            return s.people[i].alive() && !(of_death(entry.kind) && s.people[i].serial == entry.who) &&
                !std::ranges::contains(there.persons, i);
        };
        for (const xr_vector<Index>* const all : {&eyes->deed, &eyes->fall})
            for (const Index i : *all)
                if (hears(i))
                    there.persons.push_back(i);
        for (const Index i : there.persons)
            if (const Index with = s.people[i].company;
                with < s.companies.size() && !std::ranges::contains(there.companies, with))
                there.companies.push_back(with);
        for (const Index company : there.companies)
            for (Index i = s.companies[company].first; i != none; i = s.people[i].next)
                if (hears(i))
                    there.mates.push_back(i);
        return there;
    }
    // What the player did where nobody saw it stays his own.
    if (of_death(entry.kind) && entry.cause == Cause::Player && !(entry.flags & EntryFlags::Seen))
        return there;

    const auto person = [&](const Index i) {
        const Person& who = s.people[i];
        if (!who.alive() || (of_death(entry.kind) && who.serial == entry.who) ||
            std::ranges::find(there.persons, i) != there.persons.end())
            return;
        there.persons.push_back(i);
    };
    const auto company = [&](const Index i) {
        if (i >= s.companies.size() || s.companies[i].way == Way::Gone || s.companies[i].family != none8 ||
            std::ranges::find(there.companies, i) != there.companies.end())
            return;
        there.companies.push_back(i);
        for (Index member = s.companies[i].first; member != none; member = s.people[member].next)
            person(member);
    };

    // That somebody has not come back is seen where he lives and not where he went: by whoever is at home, and by a
    // friend of one who has no company any more.
    if (entry.kind == EntryKind::Missing)
    {
        const Index lost = s.company_keyed(entry.about), home = lost == none ? none : s.companies[lost].home;
        for (size_t i = 0; i < s.companies.size(); ++i)
            if (home != none && i != lost && s.companies[i].way == Way::Stays && s.companies[i].place == home)
                company(Index(i));
        for (size_t i = 0; i < s.people.size() && lost == none; ++i)
            if (const Index with = s.people[i].company; with < s.companies.size() && s.people[i].home != none &&
                s.companies[with].place == s.people[i].home &&
                read::tie(s, Index(i), entry.who) >= measures(life).friendship)
                person(Index(i));
        return there;
    }

    for (const Serial serial : {entry.who, entry.whom})
    {
        const Index i = s.person(serial);
        // (Who is looked for does not know it.)
        if (i == none || (entry.kind == EntryKind::Threat && serial == entry.whom))
            continue;
        person(i);
        company(s.people[i].company);
    }
    if (entry.flags & EntryFlags::Company)
        company(s.company_keyed(entry.about));
    if (entry.vertex < s.first_at.size())
        for (Index i = s.first_at[entry.vertex]; i < s.companies.size(); i = s.companies[i].beside)
            if (s.companies[i].place == entry.place)
                company(i);
    return there;
}

// What is said at a fire and is of no use on a road.
bool small_talk(const EntryKind kind) { return kind == EntryKind::Evening || kind == EntryKind::Rose; }

void learn(State& s, const Index company, const u32 number)
{
    auto& entries = s.known[company].entries;
    if (std::ranges::find(entries, number) != std::end(entries))
        return;
    std::copy_backward(std::begin(entries), std::end(entries) - 1, std::end(entries));
    entries[0] = number;
}

// ---- the reserve ----------------------------------------------------------------------------------------------------

Entry* entry_of(State& s, const u32 number)
{
    const auto it = std::ranges::lower_bound(s.journal, number, {}, &Entry::number);
    return it != s.journal.end() && it->number == number ? &*it : nullptr;
}

size_t old_ones(const Life& life)
{
    const size_t all = life.s.journal.size();
    return all - std::min<size_t>(all, life.r.limit.entries_kept);
}

// No room is left although all that nobody remembers has gone: the lightest memories go first.
void forget_the_lightest(Life& life)
{
    xr_vector<Entry>& all = life.s.journal;
    const size_t old = old_ones(life);
    const size_t too_many = std::min(old, all.size() - std::min<size_t>(all.size(), kept_when_full()));
    if (!too_many)
        return;
    xr_vector<std::pair<u8, u32>> order;
    for (size_t i = 0; i < old; ++i)
        order.emplace_back(all[i].weight, all[i].number);
    std::ranges::nth_element(order, order.begin() + (too_many - 1));
    const std::pair<u8, u32> last = order[too_many - 1];
    const auto end = all.begin() + old;
    all.erase(std::remove_if(all.begin(), end, [&](const Entry& entry) {
        return std::pair(entry.weight, entry.number) <= last;
    }), end);
}

// Names of the dead and of those who left stay as long as anybody speaks of them.
void forget_the_departed(Life& life)
{
    State& s = life.s;
    if (s.departed.empty())
        return;
    xr_vector<Serial> spoken;
    for (const Entry& entry : s.journal)
        spoken.push_back(entry.who), spoken.push_back(entry.whom);
    for (size_t i = 0; i < s.people.size(); ++i)
    {
        if (!s.people[i].alive())
            continue;
        const Past& past = s.pasts[i];
        for (const Tie& tie : past.ties)
            spoken.push_back(tie.who);
        if (past.dream < life.r.dreams.size() && life.r.dreams[past.dream].aim == Dream::Aim::Person)
            spoken.push_back(past.dream_object);
    }
    for (const Absent& absent : s.absent)
        spoken.push_back(absent.who);
    for (const Pursuit& pursuit : s.pursuits)
        spoken.push_back(pursuit.whom);
    for (const Vacancy& vacancy : s.vacancies)
        spoken.push_back(vacancy.was);
    for (const Offer& offer : s.offers)
        spoken.push_back(offer.giver), spoken.push_back(offer.about);
    for (const Talk& talk : s.talks)
        spoken.insert(spoken.end(), std::begin(talk.cast), std::end(talk.cast));
    for (const Said& said : s.said)
    {
        spoken.push_back(said.who), spoken.push_back(said.to);
        spoken.insert(spoken.end(), std::begin(said.cast), std::end(said.cast));
    }
    std::ranges::sort(spoken);
    std::erase_if(s.departed, [&](const Departed& one) { return !std::ranges::binary_search(spoken, one.serial); });
}

// ---- what somebody needs that the player can do ---------------------------------------------------------------------

Index home_of(const State& s, const Serial serial)
{
    const Index i = s.person(serial);
    return i == none ? none : s.people[i].home;
}

template <typename Function>
void each_member(const State& s, const Index company, const Function& run)
{
    if (company >= s.companies.size())
        return;
    for (Index i = s.companies[company].first; i != none; i = s.people[i].next)
        run(i);
}

// Whom a taken offer binds: the giver, and whom it is about.
xr_vector<Index> bound_by(const State& s, const Offer& offer)
{
    xr_vector<Index> all;
    if (const Index giver = s.person(offer.giver); giver != none)
        all.push_back(giver);
    if (offer.kind == OfferKind::Killer || offer.kind == OfferKind::Captive)
    {
        if (const Index person = s.person(offer.about); person != none)
            all.push_back(person);
    }
    else if (offer.kind == OfferKind::Missing || offer.kind == OfferKind::Escort)
        each_member(s, s.company_keyed(offer.about), [&](const Index i) { all.push_back(i); });
    return all;
}

// A task the player has taken is his: whom it is about stays within his reach, and a lair is left to him.
void hold(Life& life, const Offer& offer)
{
    for (const Index i : bound_by(life.s, offer))
        life.s.people[i].marks |= Marks::OnDuty;
    if (offer.kind == OfferKind::Nest && offer.place < life.s.places.size())
        life.s.places[offer.place].flags |= PlaceFlags::Told;
}

} // namespace

void let_go(Life& life, const Offer& offer)
{
    State& s = life.s;
    xr_vector<Index> held;
    bool place_held = false;
    for (const Offer& other : s.offers)
    {
        if (other.key == offer.key || !other.taken || other.over)
            continue;
        const xr_vector<Index> theirs = bound_by(s, other);
        held.insert(held.end(), theirs.begin(), theirs.end());
        place_held |= other.kind == OfferKind::Nest && other.place == offer.place;
    }
    for (const Index i : bound_by(s, offer))
        if (std::ranges::find(held, i) == held.end())
            s.people[i].marks = u8(s.people[i].marks & ~Marks::OnDuty);
    if (offer.kind == OfferKind::Nest && offer.place < s.places.size() && !place_held)
        s.places[offer.place].flags = u8(s.places[offer.place].flags & ~PlaceFlags::Told);
}

bool bound(const State& s, const Index person)
{
    return std::ranges::any_of(s.offers, [&](const Offer& offer) {
        return offer.taken && !offer.over && std::ranges::contains(bound_by(s, offer), person);
    });
}

namespace
{
s32 intended(const Life& life, const u32 good)
{
    return part(life.r.goods[good].meant_days, zone::curve(life, Curves::Supply));
}

// Whether what it was made for is still so.
bool holds(const Life& life, const Offer& offer, const u32 store)
{
    const State& s = life.s;
    const Store& base = s.stores[store];
    switch (offer.kind)
    {
    case OfferKind::Goods:
        return offer.place == base.place && offer.good < life.r.goods.size() &&
            base.days[offer.good] < part(intended(life, offer.good), g_offers->goods_met);
    case OfferKind::Nest:
        // (They may be out hunting: it is theirs all the same.)
        return std::ranges::any_of(s.companies, [&](const Company& pack) {
            return pack.way != Way::Gone && pack.family == offer.about && pack.home == offer.place;
        });
    case OfferKind::Missing:
    {
        const Index company = s.company_keyed(offer.about);
        if (company != none)
            return s.companies[company].way != Way::Stays || s.companies[company].place != s.companies[company].home;
        return std::ranges::none_of(s.journal, [&](const Entry& entry) {
            return entry.kind == EntryKind::FoundDead && entry.flags & EntryFlags::Company &&
                entry.about == offer.about;
        });
    }
    case OfferKind::Killer: return s.person(offer.about) != none;
    case OfferKind::Captive: return read::captive(s, offer.about);
    case OfferKind::Escort:
    {
        const Index company = s.company_keyed(offer.about);
        return company != none && s.companies[company].loads && s.companies[company].place != base.place;
    }
    default: return true;
    }
}

void add(Life& life, Offer offer)
{
    offer.key = life.s.next_offer++;
    life.s.offers.push_back(offer);
    life.intend(intent::OfferMade{offer.key});
}

struct Asked
{
    u32 store = 0;
    Index base = none;
    Index keeper = none; // speaks for the base: who serves in it, who leads it, who is of the highest rank
    bool lives = false;
};

Asked who_asks(const Life& life, const u32 store)
{
    const State& s = life.s;
    Asked asked;
    asked.store = store;
    asked.base = s.stores[store].place;
    u32 best = 0;
    for (size_t i = 0; i < s.people.size(); ++i)
    {
        const Person& person = s.people[i];
        if (!person.alive() || person.home != asked.base || person.community >= life.communities() ||
            !life.r.communities[person.community].speaks)
            continue;
        if (person.company < s.companies.size() && s.companies[person.company].place != asked.base)
            continue;
        asked.lives = true;
        const u32 role = (person.marks & Marks::Service ? 2u : 0u) + (person.marks & Marks::Leads ? 1u : 0u);
        const u32 standing = (role << 17) + person.rank + 1;
        if (standing > best)
            best = standing, asked.keeper = Index(i);
    }
    return asked;
}

bool lacks_goods(Life& life, const Asked& asked)
{
    const State& s = life.s;
    s32 least = life.r.limit.order_below;
    u32 scarcest = u32(life.r.goods.size());
    for (u32 good = 0; good < life.r.goods.size(); ++good)
    {
        const s32 meant = intended(life, good);
        if (life.r.goods[good].artefact || meant <= 0)
            continue;
        if (const s32 left = ratio(s.stores[asked.store].days[good], meant); left < least)
            least = left, scarcest = good;
    }
    if (scarcest == life.r.goods.size())
        return false;
    const u32 residents = u32(std::ranges::count_if(s.people, [&](const Person& person) {
        return person.alive() && person.home == asked.base;
    }));
    // One man brings as many loads as a man can carry; the rest comes with a caravan.
    const s64 a_day = std::max<s64>(s64(residents) * life.r.goods[scarcest].a_day, whole);
    const s64 lacking = s64(life.r.goods[scarcest].meant_days) * (whole - least) / whole * a_day / whole / whole;
    const Ivector2& loads = g_offers->goods_loads;
    add(life, {.kind = OfferKind::Goods, .good = u8(scarcest), .giver = s.people[asked.keeper].serial,
        .place = asked.base, .amount = u16(std::clamp<s64>(lacking, loads.x, loads.y)),
        .until = s.now + g_offers->goods_waits});
    return true;
}

// A lair near the base, or one the base has heard of, and never the last of its family.
bool fears_a_nest(Life& life, const Asked& asked)
{
    const State& s = life.s;
    constexpr u16 closed = PlaceFlags::Told | PlaceFlags::Closed | PlaceFlags::Claimed;
    Index worst = none;
    u8 family = none8;
    u64 most = 0;
    for (size_t i = 0; i < life.m.places.size(); ++i)
    {
        const Place& place = life.m.places[i];
        if (!(place.kinds & Kinds::Lair) || !s.places[i].beasts || s.places[i].flags & closed || place.told)
            continue;
        const u32 way = life.m.metres(asked.base, Index(i));
        const bool heard = std::ranges::any_of(s.places[asked.base].board, [&](const u32 number) {
            const Entry* const entry = number ? s.entry(number) : nullptr;
            return entry && entry->place == i;
        });
        const u64 danger = u64(s.places[i].beasts) * 1000000 / (g_offers->lair_half + way);
        if (way > (heard ? g_offers->lair_heard : g_offers->lair_near) || danger <= most ||
            place.vertex >= s.first_at.size())
            continue;
        u8 there = none8;
        for (Index c = s.first_at[place.vertex]; c < s.companies.size() && there == none8; c = s.companies[c].beside)
            if (s.companies[c].place == i && s.companies[c].home == i)
                there = s.companies[c].family;
        if (there != none8 && !beasts::last_nest(life, Index(i)))
            most = danger, worst = Index(i), family = there;
    }
    if (worst == none)
        return false;
    add(life, {.kind = OfferKind::Nest, .giver = s.people[asked.keeper].serial, .place = worst,
        .amount = s.places[worst].beasts, .about = family, .until = s.now + g_offers->lair_waits});
    return true;
}

// Who lives at the base and cares for one of these: a friend, a debtor, whoever follows him.
Index who_cares(const Life& life, const Index base, const std::span<const Serial> whom)
{
    const State& s = life.s;
    Index best = none;
    s32 most = measures(life).friendship - 1;
    for (size_t i = 0; i < s.people.size(); ++i)
    {
        const Person& person = s.people[i];
        if (!person.alive() || person.home != base || std::ranges::find(whom, person.serial) != whom.end())
            continue;
        for (const Tie& tie : s.pasts[i].ties)
            if (tie.kind != TieKind::Foe && tie.value > most && std::ranges::find(whom, tie.who) != whom.end())
                most = tie.value, best = Index(i);
    }
    return best;
}

bool misses_people(Life& life, const Asked& asked)
{
    const State& s = life.s;
    for (const u32 number : s.places[asked.base].board)
    {
        const Entry* const entry = number ? s.entry(number) : nullptr;
        if (!entry || entry->kind != EntryKind::Missing || !(entry->flags & EntryFlags::Company) ||
            since(s.now, entry->time) > g_offers->missing_known)
            continue;
        Offer offer{.kind = OfferKind::Missing, .place = entry->place, .about = entry->about};
        offer.until = entry->time + g_offers->missing_waits;
        if (!holds(life, offer, asked.store))
            continue;
        xr_vector<Serial> members;
        const Index company = s.company_keyed(entry->about);
        if (company != none && s.companies[company].flags & Flags::Captive)
            continue; // it is known where he is
        each_member(s, company, [&](const Index i) { members.push_back(s.people[i].serial); });
        for (const Serial serial : {entry->who, entry->whom})
            if (serial > the_player)
                members.push_back(serial);
        Index giver = who_cares(life, asked.base, members);
        if (giver == none && company != none && s.companies[company].home == asked.base)
            giver = asked.keeper;
        if (giver == none || std::ranges::find(members, s.people[giver].serial) != members.end())
            continue;
        offer.giver = s.people[giver].serial;
        offer.amount = u16(members.size());
        add(life, offer);
        return true;
    }
    return false;
}

// Whoever holds one of theirs lets them know it.
bool wants_one_back(Life& life, const Asked& asked)
{
    const State& s = life.s;
    for (const Company& company : s.companies)
    {
        if (!(company.flags & Flags::Captive) || company.way != Way::Stays || company.home != asked.base ||
            company.place == none || company.first == none)
            continue;
        const Serial whom = s.people[company.first].serial;
        if (std::ranges::any_of(s.offers, [&](const Offer& offer) {
                return offer.kind == OfferKind::Captive && offer.about == whom;
            }))
            continue;
        const Index friendly = who_cares(life, asked.base, std::span(&whom, 1));
        const Index giver = friendly != none ? friendly : asked.keeper;
        if (giver == none)
            continue;
        add(life, {.kind = OfferKind::Captive, .giver = s.people[giver].serial, .place = company.place,
            .amount = company.count, .about = whom, .until = Time(company.purpose)});
        return true;
    }
    return false;
}

bool knows_a_killer(Life& life, const Asked& asked)
{
    const State& s = life.s;
    for (const u32 number : s.places[asked.base].board)
    {
        const Entry* const entry = number ? s.entry(number) : nullptr;
        if (!entry || entry->kind != EntryKind::Killed || entry->cause != Cause::Person ||
            since(s.now, entry->time) > g_offers->murderer_known)
            continue;
        const Index killer = s.person(entry->whom);
        if (killer == none || s.people[killer].freedom > Freedom::Household || s.people[killer].marks & Marks::OnDuty ||
            s.people[killer].home == asked.base)
            continue;
        const Index giver = who_cares(life, asked.base, std::span(&entry->who, 1));
        if (giver == none || giver == killer)
            continue;
        add(life, {.kind = OfferKind::Killer, .giver = s.people[giver].serial, .place = entry->place,
            .about = entry->whom, .until = entry->time + g_offers->murderer_waits});
        return true;
    }
    return false;
}

bool awaits_a_caravan(Life& life, const Asked& asked)
{
    const State& s = life.s;
    if (!s.stores[asked.store].ordered)
        return false;
    for (size_t i = 0; i < s.companies.size(); ++i)
    {
        const Company& company = s.companies[i];
        if (company.way != Way::Walks || company.flags & Flags::Led || !company.loads || company.goal != asked.base ||
            company.came_from >= life.m.places.size())
            continue;
        const u32 way = life.m.metres(company.came_from, asked.base);
        if (way == ~0u || way < g_offers->escort_way)
            continue;
        add(life, {.kind = OfferKind::Escort, .good = u8(company.loads >> 24), .giver = s.people[asked.keeper].serial,
            .place = company.came_from, .amount = company.count, .about = company.key,
            .until = s.now + g_offers->escort_waits});
        return true;
    }
    return false;
}
} // namespace

// ---- entries --------------------------------------------------------------------------------------------------------

u32 write(Life& life, const Line& line)
{
    State& s = life.s;
    if (line.kind == EntryKind::None || line.kind >= EntryKind::Count)
        return 0;
    if (s.journal.size() >= Limits::entries)
    {
        clear(life);
        if (s.journal.size() >= kept_when_full())
            forget_the_lightest(life);
    }

    const News& news = life.r.news[size_t(line.kind)];
    Entry entry;
    entry.number = s.next_entry++;
    entry.time = s.now;
    entry.kind = line.kind;
    entry.cause = line.cause;
    entry.weight = u8(std::clamp(std::max<s32>(line.weight, news.weight), 0, 100));
    entry.flags = line.flags;
    entry.place = line.place;
    entry.vertex = line.vertex;
    if (line.vertex == none && line.place < life.m.places.size())
        entry.vertex = life.m.places[line.place].vertex;
    entry.who = line.who;
    entry.whom = line.whom;
    entry.about = line.about;
    entry.amount = line.amount;

    const Witnesses there = witnesses(life, entry, line.eyes);
    if (!there.persons.empty())
        entry.flags |= EntryFlags::Seen;
    s.journal.push_back(entry);
    if (!(entry.flags & EntryFlags::Seen))
        return entry.number;

    if (!small_talk(entry.kind))
        for (const Index company : there.companies)
            learn(s, company, entry.number);
    // (What they do about it may be written too: from here on nothing of the tables is held.)
    for (const Index person : there.persons)
        if (s.people[person].alive())
            people::hear(life, person, entry, line.eyes ? Part::Saw : Part::Heard);
    for (const Index person : there.mates)
        people::hear(life, person, entry, Part::Told);
    const bool known_there = !line.eyes || std::ranges::any_of(there.companies, [&](const Index company) {
        return s.companies[company].place == entry.place;
    });
    if (known_there && entry.place < s.places.size() && !small_talk(entry.kind) && entry.kind != EntryKind::Missing)
        places::know(life, entry.place, entry.number);
    return entry.number;
}

void clear(Life& life)
{
    State& s = life.s;
    for (Entry& entry : s.journal)
        entry.flags = u8(entry.flags & ~EntryFlags::Kept);
    for (size_t i = 0; i < s.people.size(); ++i)
        if (s.people[i].alive())
            for (const Memory& memory : s.pasts[i].memories)
                if (Entry* const entry = memory.entry ? entry_of(s, memory.entry) : nullptr)
                    entry->flags |= EntryFlags::Kept;
    const auto end = s.journal.begin() + old_ones(life);
    s.journal.erase(std::remove_if(s.journal.begin(), end, [](const Entry& entry) {
        return !(entry.flags & EntryFlags::Kept);
    }), end);
    forget_the_departed(life);
}

// ---- offers ---------------------------------------------------------------------------------------------------------

void offers(Life& life, const u32 store)
{
    State& s = life.s;
    if (store >= s.stores.size())
        return;
    const Index base = s.stores[store].place;
    for (Offer& offer : s.offers)
    {
        const Index home = home_of(s, offer.giver);
        // (A script may have let go of whom it binds for a reason of its own.)
        if (offer.taken && !offer.over && home == base)
            hold(life, offer);
        // One the player has taken nobody else ends, and what somebody asks for himself ends with his talk.
        if (offer.over || offer.taken || air::own(s, offer.key))
            continue;
        if (home != base && goods::store_at(s, home) != ~0u)
            continue;
        if (home == base && offer.until > s.now && holds(life, offer, store))
            continue;
        offer.over = true;
        offer.until = s.now + measures(life).remembered_offer;
        life.intend(intent::OfferOver{offer.key});
    }
    std::erase_if(s.offers, [&](const Offer& offer) { return offer.over && offer.until <= s.now; });

    const Asked asked = who_asks(life, store);
    if (!asked.lives)
        return;
    struct Kind
    {
        OfferKind kind;
        bool (*make)(Life&, const Asked&);
    };
    constexpr Kind kinds[]{
        {OfferKind::Captive, wants_one_back},
        {OfferKind::Missing, misses_people},
        {OfferKind::Killer, knows_a_killer},
        {OfferKind::Goods, lacks_goods},
        {OfferKind::Nest, fears_a_nest},
        {OfferKind::Escort, awaits_a_caravan},
    };
    u32 made = 0;
    for (const Kind& row : kinds)
    {
        const bool there_is = std::ranges::any_of(s.offers, [&](const Offer& offer) {
            return !offer.over && offer.kind == row.kind && home_of(s, offer.giver) == base && !air::own(s, offer.key);
        });
        if (made < measures(life).offers_a_day && !there_is && row.make(life, asked))
            ++made;
    }
}

void offered(Life& life, const fact::Offered& fact)
{
    State& s = life.s;
    const auto it = std::ranges::find(s.offers, fact.key, &Offer::key);
    if (it == s.offers.end() || it->over)
        return;
    if (fact.taken && !it->taken)
    {
        it->taken = true;
        hold(life, *it);
    }
    else if (!fact.taken && !fact.done && !fact.over && it->taken)
    {
        // Given back: somebody else may take it.
        let_go(life, *it);
        it->taken = false;
    }
    if (!fact.done && !fact.over)
        return;
    const Offer offer = *it;
    if (offer.taken)
        let_go(life, offer);
    it->over = true;
    it->until = s.now + measures(life).remembered_offer;
    // (A need of his own: air::taken.)
    if (!fact.done || air::own(s, offer.key))
        return;

    if (offer.kind == OfferKind::Goods)
        goods::traded(life, {.place = offer.place, .good = offer.good, .loads = s32(offer.amount) * whole});
    const Index giver = s.person(offer.giver);
    if (giver == none)
        return;
    const bool dear = offer.kind == OfferKind::Missing || offer.kind == OfferKind::Killer ||
        offer.kind == OfferKind::Captive;
    people::tie(life, giver, the_player, TieKind::Friend, dear ? g_ties->task_done_dear : g_ties->task_done);
    const Index company = s.people[giver].company;
    write(life, {.kind = EntryKind::Helped, .cause = Cause::Player,
        .weight = dear ? g_weights->task_done_dear : g_weights->task_done,
        .place = company == none ? s.people[giver].home : s.companies[company].place,
        .vertex = company == none ? none : s.companies[company].vertex, .who = the_player, .whom = offer.giver});
}

// ---- pursuit --------------------------------------------------------------------------------------------------------

void pursue(Life& life, const Index company, const Serial whom)
{
    State& s = life.s;
    if (company >= s.companies.size() || s.companies[company].way == Way::Gone || whom == nobody)
        return;
    // Whom the player was asked to find is his.
    const bool of_player = std::ranges::any_of(s.offers, [&](const Offer& offer) {
        return offer.kind == OfferKind::Killer && offer.taken && !offer.over && offer.about == whom;
    });
    if (of_player)
        return;
    // One company at a time, and one matter for each.
    const u32 key = s.companies[company].key;
    const bool going_on = std::ranges::any_of(s.pursuits, [&](const Pursuit& pursuit) {
        if (pursuit.until <= s.now)
            return false;
        return pursuit.company == key || (pursuit.whom == whom && s.company_keyed(pursuit.company) != none);
    });
    if (going_on)
        return;
    s.pursuits.push_back({key, whom, s.now + measures(life).pursued});
    life.at(s.now + measures(life).pursued, EventKind::Threat, key);
    const Index leader = companies::leader(s, s.companies[company]);
    write(life, {.kind = EntryKind::Threat, .cause = whom == the_player ? Cause::Player : Cause::Person,
        .weight = g_weights->threat, .place = s.companies[company].place, .vertex = s.companies[company].vertex,
        .who = leader == none ? nobody : s.people[leader].serial, .whom = whom, .about = key,
        .flags = EntryFlags::Company});
}
} // namespace life::journal
