// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "World.h"

#include "Systems.h"

namespace life
{
namespace
{
// configs\engine\life_world.ltx; of a told text, what life_scripts.ltx lets a module say
struct Orders
{
    Ivector2 strangers_stay;
    Time ordered_stay, waits_on;
    s32 option_most;
    u32 told_text;

    void Read(const Tuning::Section& in)
    {
        in(strangers_stay, "strangers_stay", 0, 100000);
        read_time(in, ordered_stay, "ordered_stay", hour);
        read_time(in, waits_on, "waits_on", minute);
        in(option_most, "option_most", 0);
        const Tuning::Section calls = in.beside("engine_life_calls");
        calls(told_text, "told_text");
    }
};
const Tuning::Table<Orders> g_orders{"engine_life_world"};
} // namespace

struct World::Inside
{
    std::shared_ptr<const Rules> rules;
    std::shared_ptr<const Map> map;
    State state;
    xr_vector<Intent> intents;
    std::shared_ptr<State> buffers[3]; // published; one nobody else holds is written again
    Alone alone;

    Life lent(Team& team) { return {state, *rules, *map, team, intents}; }

    // ---- the tables of a world --------------------------------------------------------------------------------------

    void size()
    {
        const size_t communities = rules->communities.size(), families = rules->families.size();
        state.pasts.resize(state.people.size());
        state.routes.resize(state.companies.size());
        state.known.resize(state.companies.size());
        state.places.resize(map->places.size());
        state.lines.resize(map->places.size() * (communities + families));
        state.regions.resize(map->regions.size());
        state.accounts.resize(map->regions.size() * families);
        state.populations.resize(communities);
        state.campaigns.resize(communities);
        state.relations.resize(communities * communities);
        state.hazards.resize(rules->hazards.size());
        if (state.text.empty())
            state.text.push_back(0);
    }

    // Who has which seat and who stands at which point follows from the records.
    void lists()
    {
        state.seats.assign(map->seats.size(), nobody);
        state.first_at.assign(map->vertices.size(), none);
        for (Person& person : state.people)
        {
            if (!person.alive() || person.seat >= state.seats.size())
                person.seat = ~0u;
            else if (Serial& seat = state.seats[person.seat]; seat == nobody)
                seat = person.serial;
            else
                person.seat = ~0u;
        }
        for (size_t i = state.companies.size(); i--;)
        {
            Company& company = state.companies[i];
            company.beside = none;
            if (company.way == Way::Gone || company.vertex >= state.first_at.size())
                continue;
            company.beside = state.first_at[company.vertex];
            state.first_at[company.vertex] = Index(i);
        }
    }

    // ---- facts ------------------------------------------------------------------------------------------------------

    void enter(Life& life, const Fact& fact)
    {
        std::visit([&](const auto& what) { on(life, what); }, fact.what);
    }

    void on(Life& life, const fact::PersonHere& here)
    {
        const Index known = state.person_of(here.object);
        Index person = known;
        if (known != none && state.pasts[known].section_crc == here.section)
            people::meet(life, known, here);
        else
        {
            if (known != none)
                people::drop(life, known);
            person = people::derive(life, here, true);
        }
        const Index company = state.company_of(here.squad);
        if (person != none && company != none && state.people[person].company != company)
            goes_over(life, person, company);
    }

    void on(Life& life, const fact::SquadHere& here)
    {
        const Index known = state.company_of(here.object);
        const u16 crc = u16(here.section ^ (here.section >> 16));
        if (known != none && state.companies[known].crc == crc)
        {
            companies::meet(life, known, here);
            return;
        }
        if (known != none)
            companies::end(life, known);
        const Index company = companies::derive(life, here);
        if (company == none)
            return;
        const auto birth = std::ranges::find(state.births, here.answers, &Birth::intent);
        if (here.answers && birth != state.births.end())
        {
            const Birth answered = *birth;
            state.births.erase(birth);
            places::born(life, answered, company);
            if (answered.place < state.places.size())
                return; // he has his first order
        }
        else if (state.companies[company].family != none8)
            beasts::born(life, company);
        if (state.companies[company].way != Way::Gone && state.companies[company].goal == none)
            companies::next(life, company);
    }

    void on(Life& life, const fact::Gone& gone)
    {
        if (const Index person = state.person_of(gone.object); person != none)
            people::drop(life, person);
        else if (const Index company = state.company_of(gone.object); company != none)
            companies::end(life, company);
    }

    void on(Life& life, const fact::Died& died) { ended(life, died, nullptr); }

    void on(Life& life, const fact::Fell& fell)
    {
        const auto persons = [&](const xr_vector<u16>& objects) {
            xr_vector<Index> all;
            for (const u16 object : objects)
                if (const Index person = state.person_of(object); person != none)
                    all.push_back(person);
            return all;
        };
        Eyes eyes{persons(fell.deed), persons(fell.fall)};
        if (const Index killer = fell.death.killer ? state.person_of(fell.death.killer) : none; killer != none)
            eyes.deed.push_back(killer);
        ended(life, fell.death, &eyes);
    }

    void ended(Life& life, const fact::Died& died, const Eyes* const eyes)
    {
        const Index person = state.person_of(died.object);
        if (person == none)
        {
            if (const Index pack = state.company_of(died.squad); pack != none && state.companies[pack].family != none8)
                beasts::died(life, pack, died, eyes);
            return;
        }
        Serial killer = nobody;
        if (died.killer == 0)
            killer = the_player;
        else if (const Index by = state.person_of(died.killer); by != none)
            killer = state.people[by].serial;
        // (A pack that killed has eaten.)
        if (const Index pack = state.company_of(died.killers); pack != none && state.companies[pack].family != none8)
            beasts::ate(life, pack);
        people::die(life, person, died.cause, killer, died.place, died.vertex, died.seen, false, eyes);
    }

    void on(Life& life, const fact::Pack& pack)
    {
        if (const Index company = state.company_of(pack.squad);
            company != none && state.companies[company].family != none8)
            companies::count(life, company, pack.count);
    }

    void on(Life& life, const fact::Held& held)
    {
        const Index company = state.company_of(held.squad);
        if (company == none)
            return;
        u16& flags = state.companies[company].flags;
        flags = held.foreign ? flags | Flags::Foreign : flags & ~Flags::Foreign;
        companies::hold(life, company, held.held, held.goal);
    }

    void on(Life& life, const fact::At& at)
    {
        if (const Index company = state.company_of(at.squad); company != none)
            companies::placed(life, company, at.vertex, at.online);
    }

    void on(Life& life, const fact::Arrived& arrived)
    {
        const Index company = state.company_of(arrived.squad);
        if (company == none || arrived.place == none)
            return;
        companies::arrived(life, company, arrived.place);
        came(life, company);
    }

    // Who set out to answer a call over the air has come to the place of it.
    void came(Life& life, const Index company)
    {
        const Company& c = state.companies[company];
        if (c.way == Way::Stays && (c.goal == none || c.goal == c.place) && c.outing < rules->outings.size() &&
            rules->outings[c.outing].kind == OutingKind::Answer)
            air::arrived(life, company);
    }

    void on(Life& life, const fact::Cannot& cannot)
    {
        if (const Index company = state.company_of(cannot.squad); company != none)
            companies::refused(life, company, cannot.place);
    }

    void on(Life& life, const fact::Chose& chose)
    {
        const Index company = state.company_of(chose.squad);
        if (company == none || chose.place == none)
            return;
        // The answer to intent::Ask is its own choice, which a script makes for it; of any other it is an order.
        Company& c = state.companies[company];
        if (c.flags & Flags::Foreign)
        {
            const Time stays = Time(roll(life.dice(c), g_orders->strangers_stay)) * hour;
            companies::set_out(life, company, chose.place, none8, Urgency::Need, stays);
        }
        else
            companies::set_out(life, company, chose.place, none8, Urgency::Order, g_orders->ordered_stay);
    }

    void on(Life& life, const fact::Body& body)
    {
        if (const Index person = state.person_of(body.object); person != none)
            people::body(life, person, body);
    }

    void on(Life& life, const fact::Gained& gained)
    {
        if (const Index person = state.person_of(gained.object); person != none)
            people::gained(life, person, gained);
    }

    void on(Life&, const fact::Carries& carries)
    {
        if (const Index person = state.person_of(carries.object); person != none)
            std::ranges::copy(carries.loads, state.pasts[person].loads);
    }

    void on(Life& life, const fact::Seated& seated)
    {
        if (const Index person = state.person_of(seated.object); person != none)
            days::seated(life, person, seated.seat, seated.activity);
    }

    void on(Life& life, const fact::Member& member)
    {
        const Index person = state.person_of(member.object), company = state.company_of(member.squad);
        if (person != none && state.people[person].company != company)
            goes_over(life, person, company);
    }

    // From one company to another, or to none. His seat and his work stay behind.
    void goes_over(Life& life, const Index person, const Index company)
    {
        days::rise(life, person);
        if (const Index left = state.people[person].company; left != none)
            companies::remove(life, left, person);
        if (company != none)
            companies::add(life, company, person);
    }

    void on(Life& life, const fact::Community& told)
    {
        const Index person = state.person_of(told.object);
        if (person == none || told.community >= rules->communities.size())
            return;
        people::enlist(life, person, told.community);
        const Index company = state.people[person].company;
        if (company == none)
            return;
        if (companies::leader(state, state.companies[company]) == person)
            state.companies[company].community = told.community;
        companies::changed(life, company);
    }

    void on(Life& life, const fact::Keep& keep)
    {
        const Index i = state.person_of(keep.object);
        if (i == none)
            return;
        Person& person = state.people[i];
        // (A task the player has taken holds him too.)
        if (keep.duty)
            person.marks = u8(keep.set || journal::bound(state, i) ? person.marks | Marks::OnDuty :
                person.marks & ~Marks::OnDuty);
        else
            people::set_freedom(life, i, keep.set ? keep.freedom : Freedom::Free);
    }

    void on(Life& life, const fact::Lines& lines)
    {
        if (lines.place < state.places.size())
            places::lines(life, lines);
    }

    void on(Life& life, const fact::Owner& owner)
    {
        if (owner.place < state.places.size())
            places::own(life, owner.place, owner.community, true);
    }

    void on(Life&, const fact::PlaceMark& mark)
    {
        if (mark.place >= state.places.size())
            return;
        u8& flags = state.places[mark.place].flags;
        flags = u8(mark.set ? flags | mark.flag : flags & ~mark.flag);
    }

    void on(Life&, const fact::Relations& told)
    {
        const size_t count = rules->communities.size();
        if (told.a < count && told.b < count)
            state.relations[told.a * count + told.b].value = told.value;
    }

    void on(Life& life, const fact::Shot& shot)
    {
        const Index a = state.company_of(shot.squad), b = state.company_of(shot.at);
        if (a != none && b != none)
            fights::seen(life, a, b);
    }

    void on(Life& life, const fact::Helped& helped)
    {
        const Index person = state.person_of(helped.object);
        if (person == none)
            return;
        const Index by = helped.by == 0xffff || !helped.by ? none : state.person_of(helped.by);
        const Serial helper = by == none ? the_player : state.people[by].serial;
        people::tie(life, person, helper, TieKind::Saviour, g_ties->saved);
        const Index company = state.people[person].company;
        journal::write(life,
            {.kind = EntryKind::Helped,
                .cause = by == none ? Cause::Player : Cause::Person,
                .weight = g_weights->helped,
                .place = company == none ? none : state.companies[company].place,
                .vertex = company == none ? none : state.companies[company].vertex,
                .who = helper,
                .whom = state.people[person].serial});
        // Whom the player freed goes where he wants.
        if (by == none && company != none && state.companies[company].flags & Flags::Captive)
            companies::part(life, company);
    }

    void on(Life& life, const fact::Found& found) { goods::found(life, found); }
    void on(Life& life, const fact::Traded& traded) { goods::traded(life, traded); }
    void on(Life& life, const fact::Paid& paid) { goods::paid(life, paid); }

    void on(Life&, const fact::PlayerAt& at)
    {
        state.player.vertex = at.vertex;
        state.player.place = at.place;
        state.player.level = at.level;
        state.player.community = at.community;
        state.player.step = at.step;
        state.player.asleep = at.asleep;
    }

    void on(Life& life, const fact::Emission& emission)
    {
        if (emission.hazard < state.hazards.size())
            hazards::told(life, emission);
    }

    void on(Life& life, const fact::Speed& speed)
    {
        state.clock.set_speed(read::calendar(state, state.now), speed.speed);
        life.intend(intent::AgeShown{});
    }

    void on(Life& life, const fact::Ceiling& ceiling)
    {
        state.clock.set_ceiling(read::calendar(state, state.now), ceiling.days);
        life.intend(intent::AgeShown{});
    }

    void on(Life& life, const fact::AddAge& add)
    {
        state.clock.add(read::calendar(state, state.now), s64(add.thousandths) * day);
        life.intend(intent::AgeShown{});
    }

    void on(Life&, const fact::Options& options)
    {
        state.people_option = std::clamp(options.people, 0, g_orders->option_most);
        state.beasts_option = std::clamp(options.beasts, 0, g_orders->option_most);
    }

    void on(Life& life, const fact::Answer& answer) { air::answered(life, answer); }
    void on(Life& life, const fact::Happened& what) { air::happened(life, what); }
    void on(Life& life, const fact::Offered& offered)
    {
        air::taken(life, offered);
        journal::offered(life, offered);
    }

    // An offset of State::text.
    u32 entered(const xr_string& words)
    {
        const u32 at = u32(state.text.size());
        state.text.insert(state.text.end(), words.c_str(), words.c_str() + words.size() + 1);
        return at;
    }

    void on(Life& life, const fact::Told& told)
    {
        if (told.text.size() > g_orders->told_text)
            return;
        journal::write(life, {.kind = EntryKind::Told, .weight = told.weight, .place = told.place, .who = told.who,
            .about = entered(told.text), .amount = told.amount});
    }

    void on(Life& life, const fact::Order& order) { companies::order(life, order); }
    void on(Life& life, fact::Bring bring)
    {
        if (!bring.squad.empty())
            bring.section = entered(bring.squad);
        factions::bring(life, bring);
    }

    void on(Life& life, const fact::Void& refused)
    {
        const auto birth = std::ranges::find(state.births, refused.intent, &Birth::intent);
        if (birth != state.births.end())
        {
            const Birth answered = *birth;
            state.births.erase(birth);
            places::born(life, answered, none);
        }
        else if (const Index person = state.person(refused.serial); person != none)
        {
            const Index company = state.people[person].company;
            if (company != none && state.companies[company].way == Way::Stays)
                days::settle(life, person);
        }
        else if (const Index company = state.company_keyed(refused.key); company != none)
            companies::next(life, company);
    }

    void on(Life& life, const fact::Done& done)
    {
        const Index person = state.person(done.serial);
        if (person == none || done.object == 0xffff)
            return;
        state.people[person].object = done.object;
        if (done.section)
            state.pasts[person].section_crc = done.section;
        life.entered_person(person);
    }

    // ---- dated events -----------------------------------------------------------------------------------------------

    void happen(Life& life, const Event& event)
    {
        const auto company = [&] {
            return event.who < state.companies.size() && state.companies[event.who].way != Way::Gone &&
                state.companies[event.who].generation == event.generation;
        };
        const auto person = [&] {
            return event.who < state.people.size() && state.people[event.who].alive() &&
                state.people[event.who].generation == event.generation;
        };
        switch (event.kind)
        {
        case EventKind::Leg:
            if (company())
            {
                companies::leg(life, Index(event.who));
                came(life, Index(event.who));
            }
            break;
        case EventKind::Stay:
            if (!company())
                break;
            // Who promised to wait for help waits a while longer.
            if (air::awaited(life, Index(event.who)))
            {
                state.companies[event.who].until = state.now + g_orders->waits_on;
                life.at(state.now + g_orders->waits_on, EventKind::Stay, event.who, event.generation);
                break;
            }
            // (Whoever had to fight for the place first is there only now.)
            came(life, Index(event.who));
            if (company())
                companies::stage(life, Index(event.who));
            break;
        case EventKind::Occupation:
            if (person())
                days::settle(life, Index(event.who));
            break;
        case EventKind::Round: fights::round(life, event.who); break;
        case EventKind::Council: factions::council(life, u8(event.who)); break;
        case EventKind::Campaign: factions::campaign(life, u8(event.who)); break;
        case EventKind::Region: beasts::day(life, Index(event.who)); break;
        case EventKind::Arrivals: factions::arrivals(life, u8(event.who)); break;
        case EventKind::Stock: goods::day(life, event.who); break;
        case EventKind::Hazard:
        case EventKind::HazardAt:
            hazards::phase(life, u8(event.who), event.kind == EventKind::Hazard ? none : event.extra);
            break;
        case EventKind::Wound:
            if (const Index i = state.person(event.who);
                i != none && state.people[i].well && state.people[i].well <= state.now)
            {
                state.people[i].well = 0;
                state.people[i].health = 100;
                if (!(state.people[i].marks & Marks::Online))
                    life.intend_person(i, intent::Hurt{100});
            }
            break;
        case EventKind::Missing:
            if (const Index i = state.company_keyed(event.who); i != none)
                companies::missing(life, i);
            break;
        case EventKind::Journal:
            journal::clear(life);
            state.index();
            life.at(state.now + day, EventKind::Journal, 0);
            break;
        case EventKind::Succession:
            if (event.who < state.vacancies.size())
                places::succeed(life, event.who);
            break;
        case EventKind::Threat:
            std::erase_if(state.pursuits, [&](const Pursuit& pursuit) { return pursuit.until <= state.now; });
            break;
        case EventKind::Air: air::tick(life); break;
        case EventKind::Talk: air::line(life, event.who); break;
        }
        air::follow(life);
    }

    void live(Life& life, const Time until)
    {
        while (!state.events.empty() && state.events.front().time <= until)
        {
            const Event event = state.events.front();
            std::ranges::pop_heap(state.events, [](const Event& a, const Event& b) { return b < a; });
            state.events.pop_back();
            state.now = std::max(state.now, event.time);
            happen(life, event);
        }
        state.now = std::max(state.now, until);
    }

    // The days of everything that has one begin at hours of their own, so that no moment has them all.
    void begin_days(Life& life)
    {
        const auto first = [&](const EventKind kind, const u32 who) {
            Dice dice = life.dice(u32(kind) | 0x100, who);
            life.at(state.now + dice.below(day), kind, who);
        };
        for (u32 i = 0; i < rules->communities.size(); ++i)
        {
            first(EventKind::Arrivals, i);
            if (rules->communities[i].council != Council::None)
                first(EventKind::Council, i);
        }
        for (u32 i = 0; i < map->regions.size(); ++i)
            first(EventKind::Region, i);
        for (u32 i = 0; i < state.stores.size(); ++i)
            first(EventKind::Stock, i);
        first(EventKind::Journal, 0);
    }
};

World::World(std::shared_ptr<const Rules> rules, std::shared_ptr<const Map> map) : m_inside(std::make_unique<Inside>())
{
    m_inside->rules = std::move(rules);
    m_inside->map = std::move(map);
    m_inside->size();
    m_inside->lists();
    m_inside->state.index();
}

World::~World() = default;

void World::compose(const Beginning& beginning, const std::span<const Fact> census, Team& team)
{
    Inside& in = *m_inside;
    State& s = in.state;
    s = {};
    in.intents.clear();
    s.seed = beginning.seed;
    s.origin = beginning.origin;
    s.now = beginning.now;
    s.clock.start = beginning.start;
    s.clock.speed = beginning.speed;
    s.people_option = beginning.people;
    s.beasts_option = beginning.beasts;
    in.size();
    in.lists();
    s.index();

    Life life = in.lent(team);
    // The world first, then the squads, then their people: nobody chooses anything before all are there.
    for (const Fact& fact : census)
    {
        if (const auto* squad = std::get_if<fact::SquadHere>(&fact.what))
            companies::derive(life, *squad);
        else if (!std::holds_alternative<fact::PersonHere>(fact.what))
            in.enter(life, fact);
    }
    for (const Fact& fact : census)
    {
        const auto* here = std::get_if<fact::PersonHere>(&fact.what);
        if (!here)
            continue;
        const Index person = people::derive(life, *here, false);
        if (const Index company = s.company_of(here->squad); person != none && company != none)
            companies::add(life, company, person);
    }
    zone::compose(life);
    places::compose(life);
    factions::compose(life);
    beasts::compose(life);
    goods::compose(life);
    air::compose(life);
    in.begin_days(life);

    xr_vector<Index> all;
    for (size_t i = 0; i < s.companies.size(); ++i)
        if (s.companies[i].way != Way::Gone)
            all.push_back(Index(i));
    companies::next(life, all);
    ++s.generation;
}

void World::resume(State&& saved, const std::span<const Fact> census, Team& team)
{
    Inside& in = *m_inside;
    State& s = in.state;
    s = std::move(saved);
    in.intents.clear();
    in.size();
    in.lists();
    s.index();

    Life life = in.lent(team);
    const bool dated = !s.events.empty();
    xr_vector<bool> people_here(0x10000), squads_here(0x10000);
    for (const Fact& fact : census)
    {
        if (const auto* person = std::get_if<fact::PersonHere>(&fact.what))
            people_here[person->object] = true;
        else if (const auto* squad = std::get_if<fact::SquadHere>(&fact.what))
            squads_here[squad->object] = true;
    }
    for (size_t i = 0; i < s.people.size(); ++i)
        if (s.people[i].alive() && (s.people[i].object == 0xffff || !people_here[s.people[i].object]))
            people::drop(life, Index(i));
    for (size_t i = 0; i < s.companies.size(); ++i)
        if (s.companies[i].way != Way::Gone && (s.companies[i].object == 0xffff || !squads_here[s.companies[i].object]))
            companies::end(life, Index(i));
    for (const Fact& fact : census)
        if (!std::holds_alternative<fact::PersonHere>(fact.what))
            in.enter(life, fact);
    for (const Fact& fact : census)
        if (std::holds_alternative<fact::PersonHere>(fact.what))
            in.enter(life, fact);
    if (!dated)
        in.begin_days(life);
    goods::open(life);
    air::size(life);
    ++s.generation;
}

void World::step(const std::span<const Fact> facts, const Time until, Team& team)
{
    Inside& in = *m_inside;
    Life life = in.lent(team);
    for (const Fact& fact : facts)
    {
        in.live(life, std::min(std::max(fact.time, in.state.now), std::max(until, in.state.now)));
        in.enter(life, fact);
        air::follow(life);
    }
    in.live(life, until);
}

void World::prefer(const std::span<const Wish> wishes) { m_inside->state.wishes.assign(wishes.begin(), wishes.end()); }

void World::take(xr_vector<Intent>& intents)
{
    intents.insert(intents.end(), std::make_move_iterator(m_inside->intents.begin()),
        std::make_move_iterator(m_inside->intents.end()));
    m_inside->intents.clear();
}

std::shared_ptr<const State> World::publish()
{
    for (std::shared_ptr<State>& buffer : m_inside->buffers)
    {
        if (!buffer)
            buffer = std::make_shared<State>();
        else if (buffer.use_count() != 1)
            continue;
        *buffer = m_inside->state;
        return buffer;
    }
    return std::make_shared<State>(m_inside->state);
}

Time World::now() const { return m_inside->state.now; }
Time World::next() const { return m_inside->state.events.empty() ? never : m_inside->state.events.front().time; }
const Rules& World::rules() const { return *m_inside->rules; }
const Map& World::map() const { return *m_inside->map; }

xr_vector<xr_string> World::check() const
{
    xr_vector<xr_string> faults;
    xr_vector<Intent> nothing;
    Alone alone;
    const Life life{m_inside->state, *m_inside->rules, *m_inside->map, alone, nothing};
    life::check(life, faults);
    return faults;
}

namespace
{
// A const Life is read alone, whatever its fields are.
template <class Ask>
auto asked_alone(const State& state, const Rules& rules, const Map& map, const Ask& question)
{
    xr_vector<Intent> nothing;
    Alone alone;
    const Life life{const_cast<State&>(state), rules, map, alone, nothing};
    return question(life);
}
} // namespace

xr_vector<xr_string> check(const State& state, const Rules& rules, const Map& map,
    const std::span<const u32> awaited)
{
    return asked_alone(state, rules, map, [awaited](const Life& life) {
        xr_vector<xr_string> faults;
        check(life, faults, awaited);
        return faults;
    });
}

u32 admitted(const State& state, const Rules& rules, const Map& map, const Index company)
{
    if (company >= state.companies.size())
        return 0;
    return asked_alone(state, rules, map, [company](const Life& life) {
        u32 open = 0;
        for (u8 outing = 0; outing < life.r.outings.size(); ++outing)
            open |= u32(frame::may(life, company, outing)) << outing;
        return open;
    });
}

u64 hash(const State& s)
{
    u64 sum = 0xcbf29ce484222325ull;
    const auto word = [&](const u64 value) { sum = (sum ^ value) * 0x100000001b3ull, sum ^= sum >> 29; };
    // Tables without padding between their fields go in as bytes; the few that have it are written out.
    const auto bytes = [&](const auto& table) {
        using Row = typename std::remove_cvref_t<decltype(table)>::value_type;
        static_assert(std::has_unique_object_representations_v<Row>);
        const u8* at = reinterpret_cast<const u8*>(table.data());
        const size_t size = table.size() * sizeof(Row);
        word(size);
        for (size_t i = 0; i < size; i += 8)
        {
            u64 value = 0;
            std::memcpy(&value, at + i, std::min<size_t>(8, size - i));
            word(value);
        }
    };
    word(s.seed), word(s.now), word(u64(s.origin));
    word(s.next_serial), word(s.next_company), word(s.next_fight), word(s.next_entry), word(s.next_offer);
    word(u64(u32(s.people_option)) << 32 | u32(s.beasts_option));
    word(u64(s.clock.start)), word(u64(s.clock.T0)), word(u64(s.clock.D0)),
        word(u64(u32(s.clock.speed)) << 32 | u32(s.clock.ceiling));
    word(u64(s.player.vertex) << 32 | u64(s.player.place) << 16 | s.player.level);
    word(u64(s.player.community) << 16 | u64(s.player.step) << 8 | u64(s.player.asleep));
    bytes(s.people), bytes(s.pasts), bytes(s.departed), bytes(s.companies), bytes(s.routes), bytes(s.known),
        bytes(s.absent), bytes(s.places), bytes(s.lines);
    bytes(s.seats), bytes(s.first_at), bytes(s.regions), bytes(s.accounts), bytes(s.populations), bytes(s.campaigns);
    bytes(s.relations), bytes(s.truces), bytes(s.fights), bytes(s.stores), bytes(s.hazards), bytes(s.vacancies),
        bytes(s.births);
    bytes(s.pursuits), bytes(s.offers), bytes(s.talks), bytes(s.said), bytes(s.stories_at), bytes(s.words_used);
    word(s.air.next_said), word(s.air.next_talk), word(s.air.seen), word(s.air.offers), word(s.air.story);
    word(s.air.matter);
    bytes(s.journal);
    // The heap may lie in another order after a load: what counts is what will happen, and when.
    xr_vector<Event> events = s.events;
    std::ranges::sort(events, [](const Event& a, const Event& b) {
        return a < b || (!(b < a) && a.generation < b.generation);
    });
    bytes(events);
    bytes(s.text);
    return sum;
}
} // namespace life
