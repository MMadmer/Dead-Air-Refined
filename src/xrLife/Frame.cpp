// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The frame of faction, squad and rank (LIFE.md, 7). What somebody would never do is not made unlikely here, it is not
// offered. Where a row says `asked`, the condition follows from the kind of the act and from what the faction is by its
// data, so a faction of a module has it as well.

#include "stdafx.h"
#include "Systems.h"

namespace life::frame
{
namespace
{
// configs\engine\life_world.ltx
struct Frame
{
    u8 game_step, game_step_few, toll_step, respect_steps, join_step;
    u32 game_people, with_scholars, respect_people;
    s32 friend_from;
    Time safe_after;

    void Read(const Tuning::Section& in)
    {
        in(game_step, "game_step");
        in(game_people, "game_people");
        in(game_step_few, "game_step_few");
        in(toll_step, "toll_step");
        in(with_scholars, "with_scholars");
        in(respect_steps, "respect_steps");
        in(respect_people, "respect_people", 0, 1000000);
        in(join_step, "join_step");
        in(friend_from, "friend_from");
        read_time(in, safe_after, "safe_after", day);
    }
};
const Tuning::Table<Frame> g_frame{"engine_life_frame"};

// Who goes, as the masks see them.
struct Party
{
    u32 people = 0, fit = 0;
    u32 scholars = 0;       // who need a guard each
    u8 leads = 0;           // the step of the leader
    u8 weakest = u8(Limits::steps - 1);
    bool bound = false;     // somebody of them never leaves his place
    bool homeward = false;  // somebody of them is done with the Zone
    [[nodiscard]] u8 step() const { return std::min<u8>(leads, u8(weakest + 1)); }
};

template <typename Function>
void each_member(const State& s, const Company& company, const Function& run)
{
    for (Index i = company.first; i < s.people.size(); i = s.people[i].next)
        run(i);
}

[[nodiscard]] Party party_of(const Life& life, const Company& company)
{
    const State& s = life.s;
    Party party;
    each_member(s, company, [&](const Index i) {
        const Person& person = s.people[i];
        ++party.people;
        party.fit += !person.wounded(s.now) && !(person.marks & Marks::Lame);
        party.scholars += (s.pasts[i].evidence & fact::Evidence::Science) != 0;
        party.weakest = std::min(party.weakest, person.step);
        party.bound |= person.freedom >= Freedom::Tethered;
        party.homeward |= !(person.marks & Marks::OnDuty) && people::homeward(life, i);
    });
    if (!party.people)
        party.weakest = 0;
    const Index leader = companies::leader(s, company);
    party.leads = leader < s.people.size() ? s.people[leader].step : party.weakest;
    return party;
}

// Other companies of people that stand where it does.
template <typename Function>
void each_beside(const Life& life, const Index company, const Function& run)
{
    const State& s = life.s;
    const Index vertex = s.companies[company].vertex;
    if (vertex >= s.first_at.size())
        return;
    for (Index i = s.first_at[vertex]; i < s.companies.size(); i = s.companies[i].beside)
        if (i != company && s.companies[i].family == none8)
            run(i, s.companies[i]);
}

[[nodiscard]] bool together(const Life& life, const Index a, const Index b)
{
    const Index leads_a = life.s.companies[a].with, leads_b = life.s.companies[b].with;
    return leads_b == a || (leads_a != none && (leads_a == b || leads_a == leads_b));
}

[[nodiscard]] Index level_of(const Life& life, const Company& company)
{
    if (company.place < life.m.places.size())
        return life.m.places[company.place].level;
    return company.vertex < life.m.vertices.size() ? life.m.vertices[company.vertex].level : none;
}

[[nodiscard]] Index home_level(const Life& life, const Company& company)
{
    return company.home < life.m.places.size() ? life.m.places[company.home].level : none;
}

// Whether a level one passage away answers.
template <typename Function>
[[nodiscard]] bool one_passage_from(const Life& life, const Index level, const Function& answers)
{
    const Map& m = life.m;
    Index start = none;
    if (const Level& here = m.levels[level]; here.places && here.first_place < m.places.size())
        start = m.places[here.first_place].vertex;
    for (size_t i = 0; start == none && i < m.vertices.size(); ++i)
        if (m.vertices[i].level == level)
            start = Index(i);
    if (start == none)
        return false;

    // Over the level's own ground to its edges.
    xr_vector<u64> seen((m.vertices.size() + 63) / 64);
    xr_vector<Index> open;
    seen[start / 64] |= u64(1) << (start % 64);
    open.push_back(start);
    while (!open.empty())
    {
        const Index at = open.back();
        open.pop_back();
        for (const Edge& edge : m.ways(at))
        {
            if (edge.to >= m.vertices.size() || seen[edge.to / 64] >> (edge.to % 64) & 1)
                continue;
            seen[edge.to / 64] |= u64(1) << (edge.to % 64);
            const Index there = m.vertices[edge.to].level;
            if (there == level)
                open.push_back(edge.to);
            else if (there != none && answers(there))
                return true;
        }
    }
    return false;
}

// How far from home a company goes; the level it lives on is its home whoever held it at the beginning.
[[nodiscard]] bool within(const Life& life, const Company& company, const Reach reach, const Index level)
{
    const Index home = home_level(life, company);
    if (reach == Reach::Anywhere || level == home)
        return true;
    if (reach == Reach::Level)
        return level == level_of(life, company);
    if (at_home(life, company.community, level))
        return true;
    return reach == Reach::Near && level < life.m.levels.size() &&
        one_passage_from(life, level, [&](const Index there) {
            return there == home || at_home(life, company.community, there);
        });
}

// Whether each of them may go where it is that hard: with equals, or led by one above him.
[[nodiscard]] bool bears(const Life& life, const Company& company, const u8 leads, const u8 hardness)
{
    bool all = true;
    each_member(life.s, company, [&](const Index i) {
        const u8 own = life.s.people[i].step;
        const Step& step = life.r.steps[own];
        all &= hardness <= (leads > own ? std::max(step.alone, step.led) : step.alone);
    });
    return all;
}

// Somebody who is no enemy of the hired wants it done and has the means.
[[nodiscard]] bool hired(const Life& life, const u8 community, const OutingKind kind, const Index place)
{
    const State& s = life.s;
    if (kind == OutingKind::Raid)
        return std::ranges::any_of(s.campaigns, [&](const Campaign& campaign) {
            return campaign.stage != WarStage::None && campaign.attacker != community &&
                campaign.attacker < life.communities() && !hostile(life, community, campaign.attacker) &&
                (place == none || s.places[place].owner == campaign.defender);
        });
    if (place == none)
        return true;
    const u8 owner = s.places[place].owner;
    return owner < life.communities() && owner != community && life.r.communities[owner].speaks &&
        life.r.communities[owner].council != Council::None && !hostile(life, community, owner);
}

// No base is left that would keep its people.
[[nodiscard]] bool falls_apart(const Life& life, const u8 community)
{
    if (life.s.populations[community].alive < life.r.limit.least_faction)
        return true;
    for (size_t i = 0; i < life.s.places.size(); ++i)
        if (life.s.places[i].owner == community && life.m.places[i].kinds & Kinds::Base)
            return false;
    return true;
}

// The condition of an act a row of the faction marks as asked; without a place the part that needs none.
[[nodiscard]] bool condition(const Life& life, const Index index, const Party& party, const OutingKind kind,
    const Index place)
{
    const State& s = life.s;
    const Company& company = s.companies[index];
    const Community& faction = life.r.communities[company.community];
    const Index level = place == none ? none : life.m.places[place].level;
    const u8 owner = place == none ? none8 : s.places[place].owner;
    const bool own = owner == company.community;
    switch (kind)
    {
    case OutingKind::Trade: // over to a neighbour, by day
    case OutingKind::Missing: // and not far
        return !g_dark->hours(s.now) && (place == none || within(life, company, Reach::Near, level));
    case OutingKind::Study: // by day, as far as the row of the faction lets it
        return !g_dark->hours(s.now);
    case OutingKind::Answer: // who asks is one of their own or a neutral (fits_owner), and not far
        return place == none || within(life, company, Reach::Near, level);
    case OutingKind::Visit: // their own
        return place == none || own;
    case OutingKind::Search: // on its way
        return place == none || level == level_of(life, company) || level == home_level(life, company);
    case OutingKind::Relief: // of a camp that is theirs
        return place == none || (own && level == home_level(life, company));
    case OutingKind::Hunt: // what comes to where they live
        return place == none || within(life, company, Reach::Home, level);
    case OutingKind::Toll: // no officer stands by
        return party.leads < g_frame->toll_step;
    case OutingKind::Leaving:
        // Whom the faction pays it lets go when his household can spare him; the others stay as long as there is one.
        if (falls_apart(life, company.community))
            return true;
        return faction.wages && (company.home >= s.places.size() ||
            s.places[company.home].garrison > places::least_garrison(life, company.home));
    case OutingKind::Raid:
        if (faction.council == Council::Contract)
            return hired(life, company.community, kind, place);
        if (place == none)
            return true;
        if (faction.council == Council::Faction) // to win back
            return s.places[place].first_owner == company.community;
        return !(life.m.places[place].kinds & Kinds::Base) && s.places[place].garrison < party.fit;
    case OutingKind::Go:
    case OutingKind::Guide:
    case OutingKind::Patrol:
    case OutingKind::Caravan:
        return faction.council != Council::Contract || hired(life, company.community, kind, place);
    }
    return false;
}

// Whose place an act leads to.
[[nodiscard]] bool fits_owner(const Life& life, const Company& company, const OutingKind kind, const Index place)
{
    const PlaceState& state = life.s.places[place];
    const bool own = state.owner == company.community, nobodys = state.owner >= life.communities();
    const bool enemy = !own && !nobodys && hostile(life, company.community, state.owner);
    // Neutral ground is for those with whom words are possible.
    if (life.m.places[place].kinds & Kinds::Neutral && kind != OutingKind::Leaving &&
        !places::friendly(life, company.community, place))
        return false;
    switch (kind)
    {
    case OutingKind::Raid: return enemy && may_stake(life, place);
    case OutingKind::Relief: return own;
    case OutingKind::Patrol: // (Who is hired walks the posts of the one who pays.)
        return own || (!nobodys && !enemy && life.r.communities[company.community].council == Council::Contract);
    case OutingKind::Toll: return own || nobodys;
    case OutingKind::Trade:
    case OutingKind::Visit:
    case OutingKind::Answer:
    case OutingKind::Go: return !enemy || life.m.places[place].kinds & Kinds::Neutral;
    case OutingKind::Leaving: return true;
    case OutingKind::Search:
    case OutingKind::Study:
    case OutingKind::Guide:
    case OutingKind::Hunt:
    case OutingKind::Missing:
    case OutingKind::Caravan: return !enemy;
    }
    return false;
}

// A beginner hunts small beasts, others a large one from three men on, a master alone.
[[nodiscard]] bool fits_game(const Life& life, const Party& party, const Index place)
{
    const State& s = life.s;
    const Index vertex = life.m.places[place].vertex;
    if (vertex >= s.first_at.size())
        return true;
    for (Index i = s.first_at[vertex]; i < s.companies.size(); i = s.companies[i].beside)
    {
        const Company& pack = s.companies[i];
        if (pack.family >= life.families() || life.r.families[pack.family].weight < life.r.measures.beasts.large)
            continue;
        if (party.step() < g_frame->game_step ||
            (party.fit < g_frame->game_people && party.step() < g_frame->game_step_few))
            return false;
    }
    return true;
}

// The masks that need no place: faction, squad, rank, the hour and the sky.
[[nodiscard]] bool admits(const Life& life, const Index index, const u8 outing, Party& party)
{
    const State& s = life.s;
    if (index >= s.companies.size() || outing >= life.r.outings.size())
        return false;
    const Company& company = s.companies[index];
    if (company.way == Way::Gone || company.family != none8 || company.community >= life.communities() ||
        company.flags & Flags::Resident)
        return false;
    const Outing& act = life.r.outings[outing];
    const Community& faction = life.r.communities[company.community];

    // Of whom nobody has described: everything but what needs somebody to rob or somebody to command.
    if (faction.acts[outing] == May::Never || (!faction.known &&
        (act.kind == OutingKind::Toll || act.kind == OutingKind::Caravan || act.kind == OutingKind::Raid)))
        return false;

    party = party_of(life, company);
    if (party.bound || !party.fit)
        return false;
    u32 people = party.fit, scholars = party.scholars;
    bool with_others = false, led = party.leads > party.step();
    each_beside(life, index, [&](const Index i, const Company& other) {
        const bool goes_along = together(life, index, i);
        if (!goes_along && other.community != company.community)
            return;
        const Party others = party_of(life, other);
        led |= others.leads > party.leads;
        if (!goes_along)
            return;
        with_others = true;
        people += others.fit;
        scholars += others.scholars;
    });

    const bool leaves = act.kind == OutingKind::Leaving;
    if (leaves && (!party.homeward || company.flags & (Flags::Asked | Flags::Protected | Flags::Held | Flags::Player)))
        return false;
    if (!leaves && (people < act.least || party.fit > act.most))
        return false;
    if (company.kind < life.r.squads.size())
    {
        const SquadKind& squad = life.r.squads[company.kind];
        if (squad.only_orders || squad.acts[outing] == May::Never ||
            (squad.acts[outing] == May::Asked && !with_others) || (!leaves && party.fit < squad.least) ||
            (squad.guards_needed && scholars * g_frame->with_scholars > people))
            return false;
    }

    const Step& step = life.r.steps[party.step()];
    if (step.acts[outing] == May::Never || (step.acts[outing] == May::Asked && !led) ||
        (!step.night_road && g_dark->hours(s.now)))
        return false;
    if (const Index level = level_of(life, company); !faction.spared && level != none && hazards::raging(life, level))
        return false;
    return faction.acts[outing] == May::Always || condition(life, index, party, act.kind, none);
}
} // namespace

u8 step_of(const Life& life, const Company& company)
{
    return company.family != none8 ? company.strength : party_of(life, company).step();
}

void restep(Life& life, const Index company)
{
    life.s.companies[company].step = step_of(life, life.s.companies[company]);
}

bool at_home(const Life& life, const u8 community, const Index level)
{
    if (community >= life.communities() || level >= life.m.levels.size())
        return false;
    // A household, or two garrisons, as the world was composed: a camp taken since makes no home.
    const Level& here = life.m.levels[level];
    const size_t end = std::min<size_t>(size_t(here.first_place) + here.places, life.s.places.size());
    u32 held = 0;
    for (size_t i = here.first_place; i < end; ++i)
        if (life.s.places[i].first_owner == community && (life.m.places[i].kinds & Kinds::Base || ++held > 1))
            return true;
    return false;
}

bool near_home(const Life& life, const u8 community, const Index level)
{
    return community < life.communities() && level < life.m.levels.size() && (at_home(life, community, level) ||
        one_passage_from(life, level, [&](const Index there) { return at_home(life, community, there); }));
}

bool may(const Life& life, const Index company, const u8 outing)
{
    Party party;
    return admits(life, company, outing, party);
}

bool may(const Life& life, const Index company, const u8 outing, const Index place)
{
    Party party;
    if (place >= life.m.places.size() || !admits(life, company, outing, party))
        return false;
    const Company& who = life.s.companies[company];
    const Outing& act = life.r.outings[outing];
    const Community& faction = life.r.communities[who.community];
    const Place& where = life.m.places[place];
    const PlaceState& state = life.s.places[place];
    if (state.flags & (PlaceFlags::Closed | PlaceFlags::Claimed) || (act.goal && !(where.kinds & act.goal)))
        return false;
    // What the player has a task about is left to him.
    if (state.flags & PlaceFlags::Told && (act.kind == OutingKind::Hunt || act.kind == OutingKind::Raid))
        return false;
    if (!fits_owner(life, who, act.kind, place) || (act.kind == OutingKind::Hunt && !fits_game(life, party, place)))
        return false;
    if (!faction.spared && where.level != none && hazards::raging(life, where.level))
        return false;
    if (faction.acts[outing] == May::Asked && !condition(life, company, party, act.kind, place))
        return false;
    // Home is open to everybody, and nobody is kept from the way out.
    return place == who.home || act.kind == OutingKind::Leaving || may_lead(life, company, outing, place);
}

bool may_lead(const Life& life, const Index company, const u8 outing, const Index place)
{
    if (company >= life.s.companies.size() || place >= life.m.places.size())
        return false;
    const Company& who = life.s.companies[company];
    if (who.community >= life.communities())
        return false;
    const Community& faction = life.r.communities[who.community];
    const Index level = life.m.places[place].level;
    // Whoever lives on a hard level goes about there as he always did: rank keeps him from others.
    if (level < life.m.levels.size() && level != home_level(life, who) &&
        !bears(life, who, party_of(life, who).leads, life.m.levels[level].hardness))
        return false;
    const u32 reach = u32(faction.reach) + (faction.beyond >> outing & 1);
    return within(life, who, Reach(std::min(reach, u32(Reach::Anywhere))), level);
}

bool hostile(const Life& life, const u8 a, const u8 b)
{
    if (a == b || a >= life.communities() || b >= life.communities())
        return false;
    const s32 border = life.r.limit.hostile_below;
    return factions::relation(life, a, b) < border || factions::relation(life, b, a) < border;
}

bool hostile(const Life& life, const Company& a, const Company& b)
{
    if (a.family == none8 && b.family == none8)
        return hostile(life, a.community, b.community);
    return pair(life, a, b) == PairKind::Blood;
}

PairKind pair(const Life& life, const Company& a, const Company& b)
{
    if ((a.family == none8) != (b.family == none8))
        return PairKind::Blood;
    if (a.family != none8)
    {
        if (a.family == b.family)
            return PairKind::Own;
        const auto eats = [&](const u8 who, const u8 whom) {
            return who < life.families() && whom < 64 && life.r.families[who].eats >> whom & 1;
        };
        return eats(a.family, b.family) || eats(b.family, a.family) ? PairKind::Blood : PairKind::Neutral;
    }
    if (a.community == b.community)
        return PairKind::Own;
    if (!hostile(life, a.community, b.community))
        return PairKind::Neutral;
    const PairKind kind = life.r.pair(a.community, b.community).kind;
    return kind == PairKind::Own || kind == PairKind::Neutral ? PairKind::War : kind;
}

bool respects(const Life& life, const Company& a, const Company& b)
{
    if (a.family != none8 || b.family != none8)
        return false;
    const Party ours = party_of(life, a);
    Party theirs = party_of(life, b);
    if (b.flags & Flags::Player) // he is one of them
    {
        theirs.leads = std::max(theirs.leads, life.s.player.step);
        ++theirs.people;
    }
    return theirs.leads >= ours.leads + g_frame->respect_steps &&
        ours.people < g_frame->respect_people * theirs.people;
}

bool may_join(const Life& life, const Index person, const u8 community)
{
    const State& s = life.s;
    if (person >= s.people.size() || community >= life.communities())
        return false;
    const Person& who = s.people[person];
    if (!who.alive() || who.freedom >= Freedom::Tethered || who.marks & Marks::OnDuty)
        return false;
    const Company* company = who.company < s.companies.size() ? &s.companies[who.company] : nullptr;
    if (company && company->flags & (Flags::Held | Flags::Asked | Flags::Protected | Flags::Player | Flags::Foreign))
        return false;
    if (who.community == community)
        return true;
    const Community& faction = life.r.communities[community];
    if (!(faction.joins & community_bit(who.community)) || who.step < g_frame->join_step || !company)
        return false;

    // A reason in his record: a dream, a friend among them, or nobody and nothing left of his own.
    const Past& past = s.pasts[person];
    bool reason = past.dream < life.r.dreams.size() && life.r.dreams[past.dream].aim == Dream::Aim::Faction &&
        past.dream_object == community;
    reason |= company->count < 2 && (company->home >= s.places.size() ||
        hostile(life, who.community, s.places[company->home].owner));
    for (const Tie& tie : past.ties)
    {
        const Index friend_of_his = tie.value >= g_frame->friend_from ? s.person(tie.who) : none;
        reason |= friend_of_his != none && s.people[friend_of_his].community == community;
    }
    if (!reason || company->way != Way::Stays || company->place >= s.places.size())
        return false;

    // Who has no command asks nobody; else a leader of theirs takes him, where they are at home.
    if (faction.council == Council::None)
        return !hostile(life, community, s.places[company->place].owner);
    if (s.places[company->place].owner != community)
        return false;
    bool taken = false;
    each_beside(life, who.company, [&](Index, const Company& other) {
        if (other.community != community || other.place != company->place)
            return;
        const Index leader = companies::leader(s, other);
        taken |= leader != none && read::tie(s, leader, who.serial) >= 0;
    });
    return taken;
}

bool may_activity(const Life& life, const Index person, const u8 activity)
{
    if (person >= life.s.people.size() || activity >= life.r.activities.size())
        return false;
    const Person& who = life.s.people[person];
    const Activity& row = life.r.activities[activity];
    if (who.step < row.least_step || who.step > row.most_step)
        return false;
    if (who.calling < Limits::callings && !row.callings[who.calling])
        return false;
    // The wounded stand no watch, and nobody else lies among them; who serves keeps to his service.
    const bool wounded = who.wounded(life.s.now);
    if ((row.ill && !wounded) || (row.duty && (wounded || who.marks & Marks::Service || who.freedom == Freedom::Fixed)))
        return false;
    if (row.emission || who.company >= life.s.companies.size())
        return true;
    const bool spared = who.community < life.communities() && life.r.communities[who.community].spared;
    const Index level = level_of(life, life.s.companies[who.company]);
    return spared || level == none || !hazards::raging(life, level);
}

bool may_stake(const Life& life, const Index place)
{
    const State& s = life.s;
    if (place >= life.m.places.size())
        return false;
    const Place& where = life.m.places[place];
    const PlaceState& state = s.places[place];
    if (!where.can_fall || where.told || where.kinds & Kinds::Neutral || state.owner >= life.communities() ||
        state.flags & (PlaceFlags::Told | PlaceFlags::Closed | PlaceFlags::Homes | PlaceFlags::Claimed))
        return false;
    if (state.changed && since(s.now, state.changed) < g_frame->safe_after)
        return false;
    if (s.populations[state.owner].alive < life.r.limit.least_faction)
        return false;
    // The last holding of a faction is left to it.
    return std::ranges::count(s.places, state.owner, &PlaceState::owner) > 1;
}
} // namespace life::frame
