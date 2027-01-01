// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "FarSquads.h"

#include "Ground.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace crowd::far_life
{
namespace
{
// The data of the far squads (configs\engine\far_squads.ltx).
struct FarMarch
{
    float lag, slack, jump, fresh, due, back_from, catches_up, waits, evens_out, column;
    Fvector below, above;

    void Read(const Tuning::Section& in)
    {
        in(lag, "lag");
        in(slack, "slack", EPS);
        in(jump, "jump");
        in(fresh, "fresh");
        in(due, "due");
        in(back_from, "back_from");
        in(catches_up, "catches_up");
        in(waits, "waits");
        in(evens_out, "evens_out");
        in(column, "column");
        in(below, "below");
        in(above, "above");
    }
};
const Tuning::Table<FarMarch> g_far_march{"engine_far_squads_march"};

struct FarPlaces
{
    float gap, uneven, aside_person, aside_beast, hurry, same_place;
    float ring_turn, ring_begin, ring_first, ring_step, ring_most, ring_when_due;
    float stroll_stay, stroll_circle;

    void Read(const Tuning::Section& in)
    {
        in(gap, "gap");
        in(uneven, "uneven");
        in(aside_person, "aside_person");
        in(aside_beast, "aside_beast");
        in(hurry, "hurry");
        in(same_place, "same_place");
        in(ring_turn, "ring_turn");
        in(ring_begin, "ring_begin");
        in(ring_first, "ring_first");
        in(ring_step, "ring_step");
        in(ring_most, "ring_most");
        in(ring_when_due, "ring_when_due");
        in(stroll_stay, "stroll_stay", 1.f);
        in(stroll_circle, "stroll_circle");
    }
};
const Tuning::Table<FarPlaces> g_far_places{"engine_far_squads_places"};

struct FarWalk
{
    float quickness, turning, there, too_far, blocked_from, patience, despair;
    float slack, catches_up, arrives, arrives_least, faces_from, held_up;

    void Read(const Tuning::Section& in)
    {
        in(quickness, "quickness");
        in(turning, "turning");
        in(there, "there");
        in(too_far, "too_far");
        in(blocked_from, "blocked_from");
        in(patience, "patience");
        in(despair, "despair");
        in(slack, "slack");
        in(catches_up, "catches_up");
        in(arrives, "arrives");
        in(arrives_least, "arrives_least");
        in(faces_from, "faces_from");
        in(held_up, "held_up");
    }
};
const Tuning::Table<FarWalk> g_far_walk{"engine_far_squads_walk"};

float heading(const Fvector& way) { return std::atan2(-way.x, way.z); }

void turn_to(float& yaw, const float wanted, const float most)
{
    yaw += std::clamp(std::remainder(wanted - yaw, 2 * std::numbers::pi_v<float>), -most, most);
}

// The place round his own that one who walks about is at for a while.
Fvector stroll(const u16 id, const double now)
{
    const u32 turn = u32(now / g_far_places->stroll_stay + lot(id, 3));
    const float angle = lot(id, 16 + turn) * 2 * std::numbers::pi_v<float>, far = lot(id, 17 + turn) * g_far_places->stroll_circle;
    return {std::cos(angle) * far, 0, std::sin(angle) * far};
}
} // namespace

Squad* Squads::find(const u16 id)
{
    const auto squad = std::ranges::find(m_squads, id, [](const Squad& one) { return one.report.id; });
    return squad != m_squads.end() ? &*squad : nullptr;
}

void Squads::forget(const u16 id)
{
    if (Squad* const squad = find(id))
    {
        if (squad != &m_squads.back())
            *squad = std::move(m_squads.back());
        m_squads.pop_back();
    }
}

void Squads::clear()
{
    m_squads.clear();
    m_routes.clear();
    m_player.forget();
}

void Squads::take(const Report& report, const Source& source, u32& members_left)
{
    if (!report.is_here || !report.members)
    {
        forget(report.id);
        return;
    }
    Squad* squad = find(report.id);
    const bool is_new = !squad;
    if (is_new)
        squad = &m_squads.emplace_back();
    const Fvector stood = spot(*squad, squad->along).place;
    const Report was = std::exchange(squad->report, report);
    if (report.is_online)
        return;

    const Leg& leg = report.leg;
    const bool begins = is_new || was.is_online;
    if (!begins && leg.at_node == was.leg.at_node && leg.to_node == was.leg.to_node && leg.rests() == was.leg.rests())
    {
        if (leg.walked != was.leg.walked)
            squad->read_at = m_now;
    }
    else
    {
        squad->read_at = m_now;
        // Its members will be real where it is, until they are asked themselves.
        squad->members_at = -1e6;
        for (Walker& walker : squad->all())
        {
            walker.member.appears = leg.at;
            walker.member.node = leg.at_node;
        }
        const bool is_near = !begins && (leg.at_node == was.leg.at_node || (!was.leg.rests() && leg.at_node == was.leg.to_node));
        if (is_near)
            take_leg(*squad, was.leg);
        else
        {
            squad->route = squad->before = {};
            squad->along = leg.rests() ? 0 : leg.walked;
            squad->cruise = leg.pace;
            if (begins || stood.distance_to_xz(leg.at) > g_far_march->jump + squad->along)
            {
                ++squad->jumps;
                for (Walker& walker : squad->all())
                    walker.is_placed = false;
            }
        }
        measure(*squad);
    }

    const bool is_wanted = squad->count != std::min<u32>(report.members, most_members) || ((leg.rests() || squad->is_due) && m_now - squad->members_at > g_far_march->fresh);
    if (is_wanted && members_left)
    {
        read_members(*squad, source);
        members_left -= std::min(members_left, squad->count);
    }
}

// From the end of the leg on to the next one, or back to where it began when the squad thinks better of it.
void Squads::take_leg(Squad& squad, const Leg& was)
{
    if (squad.report.leg.at_node == was.at_node)
    {
        if (squad.along > 0)
        {
            squad.before = m_routes.find(was.to, was.to_node, was.at, was.at_node);
            squad.before_length = was.length;
            squad.along = -squad.along;
        }
        squad.route = {};
        return;
    }
    squad.before = std::exchange(squad.route, {});
    squad.before_length = was.length;
    squad.along = std::max(squad.along, 0.f) - was.length;
}

void Squads::read_members(Squad& squad, const Source& source) const
{
    const FarPlaces& rules = *g_far_places;
    std::array<Member, most_members> found;
    const u32 count = std::min(source.members(squad.report.id, found), most_members);
    auto before = std::exchange(squad.walkers, {});
    for (u32 i = 0; i < count; ++i)
    {
        Walker& walker = squad.walkers[i];
        const std::span known(before.data(), squad.count);
        if (const auto same = std::ranges::find(known, found[i].id, [](const Walker& one) { return one.member.id; }); same != known.end())
            walker = std::move(*same);
        walker.member = found[i];
        u32 others = 0; // at the same place
        for (u32 j = 0; j < i; ++j)
            others += found[j].appears.distance_to_xz(found[i].appears) < rules.same_place;
        const float angle = float(others) * rules.ring_turn + lot(squad.report.id, 4) * rules.ring_begin;
        const float far = others ? std::min(rules.ring_first + rules.ring_step * float(others), rules.ring_most) : 0;
        walker.aside.set(std::cos(angle) * far, 0, std::sin(angle) * far);
    }
    squad.count = count;
    squad.members_at = m_now;
    measure(squad);
}

bool Squads::has_way(const Squad& squad)
{
    const RoutePtr& route = squad.along < 0 ? squad.before : squad.route;
    return route && !route->is_none();
}

float Squads::stretch(const Squad& squad)
{
    if (!has_way(squad))
        return 1;
    return squad.along < 0 ? squad.before->length() / squad.before_length : squad.route->length() / squad.report.leg.length;
}

Route::Spot Squads::spot(const Squad& squad, const float along) const
{
    const Leg& leg = squad.report.leg;
    if (along < 0 && squad.before && !squad.before->is_none())
        return squad.before->at((1 + along / squad.before_length) * squad.before->length());
    if (leg.rests() || !squad.route || squad.route->is_none())
        return {leg.at, {}};
    // Behind the beginning of the first leg there is no other to stand on.
    Route::Spot begin = squad.route->at(std::max(along, 0.f) / leg.length * squad.route->length());
    begin.place.mad(begin.way, std::min(along, 0.f));
    return begin;
}

Squads::Wanted Squads::wanted(const Squad& squad, const Walker& walker) const
{
    const Member& member = walker.member;
    const Paces pace = paces(squad.report.kind);
    const FarPlaces& rules = *g_far_places;
    if (squad.is_due || squad.rests())
    {
        Fvector place = member.appears;
        place.mad(walker.aside, squad.is_due ? rules.ring_when_due : 1.f);
        if (!squad.is_due && member.pastime == Pastime::Walks)
            place.add(stroll(member.id, m_now));
        return {member.appears, member.node, place, member.yaw, 0, squad.is_due ? pace.brisk : pace.unhurried, true};
    }
    const float behind = float(&walker - squad.walkers.data()) * rules.gap + lot(member.id, 1) * rules.uneven - 0.5f * rules.uneven;
    const float aside = (lot(member.id, 2) - 0.5f) * (squad.report.kind == Kind::Person ? rules.aside_person : rules.aside_beast);
    const Route::Spot at = spot(squad, squad.along - behind / stretch(squad));
    return {at.place, Nav::Floor::None, {at.place.x + at.way.z * aside, at.place.y, at.place.z - at.way.x * aside},
        heading(at.way), squad.speed, std::max(pace.run, squad.speed * rules.hurry), false};
}

void Squads::measure(Squad& squad) const
{
    squad.box.invalidate();
    for (const Walker& walker : squad.all())
        squad.box.modify(walker.is_placed ? walker.place : wanted(squad, walker).place);
    if (!squad.count)
        squad.box.modify(spot(squad, squad.along).place);
    squad.box.vMin.sub(g_far_march->below);
    squad.box.vMax.add(g_far_march->above);
}

void Squads::begin(const float dt, const Player& player)
{
    m_now += dt;
    m_player = player;
    m_routes.go_on();
}

void Squads::go_on(Squad& squad, const float dt)
{
    const Leg& leg = squad.report.leg;
    if (dt <= 0 || squad.report.is_online)
        return;
    const Paces pace = paces(squad.report.kind);
    const FarMarch& rules = *g_far_march;
    const float slack = rules.slack;
    const bool rests = leg.rests();
    const float truth = rests ? 0 : std::min(leg.walked + leg.pace * float(m_now - squad.read_at), leg.length);
    // It becomes real where the leg begins. Whoever is away from there by then has to be on his way back in time, unless the
    // squad gets to the next point before.
    const float soon = m_player.seconds_to(leg.at);
    const float leash = rests || soon < (leg.length - truth) / leg.pace ? soon * pace.brisk / stretch(squad) : flt_max;
    squad.is_due = leash < rules.due;
    if (squad.rests())
    {
        squad.speed = 0;
        return;
    }
    if (!rests && !squad.route)
        squad.route = m_routes.find(leg.at, leg.at_node, leg.to, leg.to_node);

    squad.cruise = rests ? std::max(squad.cruise, pace.unhurried) : leg.pace;
    const float ahead = std::max(truth - rules.lag, 0.f), target = std::min(ahead, leash), error = target - squad.along;
    float speed;
    if (leash < ahead && error < 0)
        speed = error < -rules.back_from ? -pace.brisk / stretch(squad) : 0;
    else if (error > slack)
        speed = std::min(squad.cruise + (error - slack) * rules.catches_up, std::max(pace.run, squad.cruise));
    else
        speed = squad.cruise * (error < -slack ? rules.waits : 1 + rules.evens_out * error / slack);

    const bool has_route = squad.route && !squad.route->is_none();
    const float was = squad.along;
    squad.along = std::clamp(was + speed * dt, squad.before ? -squad.before_length : 0.f, rests ? 0.f : has_route ? leg.length : std::max(was, 0.f));
    squad.speed = std::abs(squad.along - was) / dt * stretch(squad);
    if (squad.along > float(most_members) * rules.column)
        squad.before = {};
    measure(squad);
}

bool Squads::place(const Squad& squad, Walker& walker)
{
    const Nav::Floor* const floor = m_routes.floor();
    walker.is_placed = false;
    if (!floor || (!squad.is_due && !squad.rests() && !has_way(squad)))
        return false;
    const Wanted goal = wanted(squad, walker);
    const u32 node = goal.from_node != Nav::Floor::None ? goal.from_node : floor->node_under(goal.from);
    if (!floor->holds(node))
        return false;
    const Stand at = stand(*floor, node, goal.place);
    put(walker, at.place, at.node, goal.yaw, goal.pace);
    return true;
}

bool Squads::place_at(Squad& squad, Walker& walker, const Fvector& stood, const float yaw) const
{
    const Nav::Floor* const floor = m_routes.floor();
    const u32 node = floor ? floor->node_under(stood) : Nav::Floor::None;
    if (!floor || !floor->holds(node))
        return false;
    put(walker, stood, node, yaw, 0);
    measure(squad);
    return true;
}

void Squads::put(Walker& walker, const Fvector& place, const u32 node, const float yaw, const float speed)
{
    walker.place = place;
    walker.node = node;
    walker.yaw = yaw;
    walker.speed = speed;
    walker.round = {};
    walker.stuck = 0;
    walker.seeks = false;
    walker.is_placed = true;
}

void Squads::walk(Squad& squad, const float dt)
{
    const FarWalk& rules = *g_far_walk;
    const Nav::Floor* const floor = m_routes.floor();
    if (dt <= 0 || !floor)
        return;
    for (Walker& walker : squad.all())
    {
        if (!walker.is_placed)
            continue;
        const Wanted goal = wanted(squad, walker);
        const float apart = walker.place.distance_to_xz(goal.place);
        float speed = goal.pace + std::max(apart - rules.slack, 0.f) * rules.catches_up;
        if (goal.is_still)
            speed = apart > rules.there ? std::max(apart * rules.arrives, goal.hurry * rules.arrives_least) : 0;
        // Round what is in the way he waits for a way to be found.
        if (!walker.round && !walker.seeks && (apart > rules.too_far || (apart > rules.blocked_from && walker.stuck > rules.patience)))
        {
            walker.there = goal.place;
            walker.there_node = floor->node_under(goal.place);
            walker.seeks = floor->holds(walker.there_node);
        }
        if (walker.seeks)
        {
            walker.round = m_routes.find(walker.place, walker.node, walker.there, walker.there_node);
            walker.seeks = !walker.round;
            walker.gone = walker.stuck = 0;
            speed = 0;
            if (walker.round && walker.round->is_none())
            {
                walker.is_placed = false; // he can be put there only
                walker.round = {};
                continue;
            }
        }
        walker.speed += (std::min(speed, goal.hurry) - walker.speed) * std::min(dt * rules.quickness, 1.f);

        const float step = walker.speed * dt;
        Fvector to = goal.place;
        if (walker.round)
        {
            walker.gone += step;
            to = walker.round->at(walker.gone).place;
            if (walker.gone >= walker.round->length())
                walker.round = {};
        }
        else if (apart > step)
            to.lerp(walker.place, goal.place, step / apart);
        const Stand next = stand(*floor, walker.node, to);
        const Fvector moved{next.place.x - walker.place.x, 0, next.place.z - walker.place.z};
        const bool goes = walker.speed > rules.faces_from && moved.square_magnitude() > 0;
        walker.stuck = speed > 0 && moved.magnitude() < std::min(step, apart) * rules.held_up ? walker.stuck + dt : 0;
        if (walker.stuck > rules.despair)
        {
            walker.is_placed = false;
            continue;
        }
        walker.place = next.place;
        walker.node = next.node;
        if (goes)
            turn_to(walker.yaw, heading(moved), rules.turning * dt);
        else if (goal.is_still)
            turn_to(walker.yaw, goal.yaw, rules.turning * dt);
    }
    measure(squad);
}

void Reading::discover(const Source& source, Squads& squads, u32& members_left)
{
    std::array<u16, most_looked_at> found{};
    const u32 count = source.discover(m_after, most_looked_at, found);
    for (u32 i = 0; i < count; ++i)
        if (Report report; !squads.find(found[i]) && source.read(found[i], report))
            squads.take(report, source, members_left);
}

void Reading::all(const Source& source, Squads& squads)
{
    u32 no_members = 0;
    do
        discover(source, squads, no_members);
    while (m_after != no_one);
}

void Reading::go_on(const Source& source, Squads& squads)
{
    u32 members_left = g_far_reading->members;
    discover(source, squads, members_left);
    for (u32 i = std::min<u32>(g_far_reading->squads, u32(squads.all().size())); i-- && !squads.all().empty();)
    {
        m_next = (m_next + 1) % u32(squads.all().size());
        const u16 id = squads.all()[m_next].report.id;
        if (Report report; source.read(id, report))
            squads.take(report, source, members_left);
        else
            squads.forget(id);
    }
}
} // namespace crowd::far_life
