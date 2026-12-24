// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "RoadSearch.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>

namespace Nav
{
namespace
{
// What a slice looks at, in nodes, and what the ways are worth.
constexpr u32 RoadLookedInSlice = 15000;
constexpr size_t RoadNodesOfWay = 150000;
constexpr u32 PosesOfSection = 20000;

constexpr float RoadMargin = .1f; // metres between the body and what stands
constexpr float SetsOut = 4.f; // metres in which it gets clear of what it stands at
constexpr float Touches = .4f; // metres it may be into what it stands at, as room is measured
constexpr float RoundGoal = 8.f; // metres a goal without room is moved at most

// A section, metres. What is near its end is planned again with the next one, which knows what comes after it.
constexpr float SectionLength = 50.f;
constexpr float PlannedAgain = 20.f;
constexpr float LastPart = 15.f; // so little is no section of its own
constexpr float Band = 12.f; // it leaves the route by so much
constexpr float AtEnd = 2.5f; // near enough to the end of a section
constexpr float AtGoal = 1.5f; // and to a goal without a heading

constexpr float StepLength = .85f; // metres
constexpr u32 Headings = 72;
constexpr float Curvatures[]{0.f, .5f, -.5f, 1.f, -1.f}; // of the tightest one
constexpr TurnsTaste Taste{};
constexpr float Winding = .3f; // for a change from a straight line to the tightest arc, in metres
constexpr float RoadGreed = 1.1f;
// An arc wider than the tightest one leaves the driver something to correct with.
constexpr float Wider = 1.25f, Tight = 1.02f;

constexpr float Diagonal = 1.41421356f;

u64 key_of_pose(const RoadPose& pose, const u32 node, const bool backwards)
{
    const u32 heading = u32(s32(std::floor(pose.heading / PI_MUL_2 * float(Headings) + .5f)) + s32(Headings)) % Headings;
    return u64(node) * Headings * 2 + heading * 2 + u32(backwards);
}
} // namespace

void RoadSearch::begin(const RoadSpace& space, const Floor& floor, const Vehicle& vehicle, const Fvector& from,
    const float heading, const Fvector& to, const std::optional<float> heading_there,
    const std::span<const RoadObstacle> obstacles)
{
    m_space = &space;
    m_floor = &floor;
    m_vehicle = vehicle;
    m_obstacles.assign(obstacles.begin(), obstacles.end());
    m_from = {.pose = {from.x, from.z, heading}, .y = from.y, .node = floor.node_under(from)};
    m_to = to;
    m_heading_there = heading_there;
    m_balls = balls_of(vehicle);
    m_needed = m_balls.radius + RoadMargin;
    m_sets_out = true;
    start();
}

void RoadSearch::start()
{
    m_stage = Stage::Ends;
    m_since = m_space->changes();
    m_line.clear();
    m_whole = false;
    m_tries = 0;
    m_at = 0;
}

void RoadSearch::go_further()
{
    m_sets_out = false;
    m_line.clear();
    m_tries = 0;
    m_stage = Stage::Section;
}

Outcome RoadSearch::go_on()
{
    m_looked = 0;
    // The ground is another one: from the beginning.
    if (!still_holds(m_space->changes(), m_since, [this] { return is_same(); }))
        start();
    Outcome outcome = Outcome::Open;
    while (outcome == Outcome::Open)
        switch (m_stage)
        {
        case Stage::Ends: outcome = settle_ends(); break;
        case Stage::Nodes: outcome = search_nodes(); break;
        case Stage::Section: outcome = measure_section(); break;
        case Stage::Poses: outcome = search_poses(); break;
        }
    return outcome;
}

bool RoadSearch::is_same() const
{
    const auto place_of = [this](const u32 node) {
        const Fvector place = m_floor->place_of(node);
        return Fvector2{place.x, place.z};
    };
    switch (m_stage)
    {
    case Stage::Ends: return false;
    case Stage::Nodes:
    {
        const Fvector2 goal = place_of(m_goal);
        Fbox2 box;
        box.set(goal, goal);
        for (const Visit& visit : m_visits)
            box.modify(place_of(visit.node));
        return m_space->is_same(box.grow(m_floor->cell()), m_since);
    }
    default:
        // What the route has passed is behind the vehicle.
        return std::all_of(m_route.begin() + m_at, m_route.end(), [&](const u32 node) {
            const Fvector2 place = place_of(node);
            return m_space->is_same(Fbox2().set(place, place).grow(Band + m_vehicle.length), m_since);
        });
    }
}

// ---- Room ----

float RoadSearch::room_beside_obstacles(const Fvector& place, float room) const
{
    for (const RoadObstacle& obstacle : m_obstacles)
    {
        const float reach = room + obstacle.radius;
        const float away = _sqr(obstacle.place.x - place.x) + _sqr(obstacle.place.z - place.z);
        if (reach > 0.f && away < reach * reach && std::abs(obstacle.place.y - place.y) < m_vehicle.body.height)
            room = std::sqrt(away) - obstacle.radius;
    }
    return room;
}

std::optional<float> RoadSearch::room_of(const u32 node)
{
    ++m_looked;
    const Fvector place = m_floor->place_of(node);
    std::optional<float> room = m_space->room(node, place);
    if (room)
        room = std::max(room_beside_obstacles(place, *room), 0.f);
    return room;
}

std::optional<float> RoadSearch::room_at(const u32 node, const float x, const float z)
{
    m_looked += 4;
    if (!m_floor->is_open(node))
        return 0.f;
    // Between the four nodes around the place; there is no room where one is missing.
    const float cell = m_floor->cell();
    const Fvector here = m_floor->place_of(node);
    const float part_x = std::abs(x - here.x) / cell, part_z = std::abs(z - here.z) / cell;
    const u32 side_x = x < here.x ? 0 : 2, side_z = z < here.z ? 3 : 1;
    const float to_x = x < here.x ? -cell : cell, to_z = z < here.z ? -cell : cell;
    const Floor::Neighbours next = m_floor->neighbours(node);
    const u32 beside = next[side_x], ahead = next[side_z];
    u32 corner = beside != Floor::None ? m_floor->neighbours(beside)[side_z] : Floor::None;
    if (corner == Floor::None && ahead != Floor::None)
        corner = m_floor->neighbours(ahead)[side_x];

    bool known = true;
    const auto room = [&](const u32 there, const float away_x, const float away_z) {
        if (there == Floor::None)
            return 0.f;
        const std::optional<float> found = m_space->room(there, {here.x + away_x, here.y, here.z + away_z});
        known &= found.has_value();
        return found.value_or(0.f);
    };
    const float near_z = room(node, 0.f, 0.f) * (1.f - part_x) + room(beside, to_x, 0.f) * part_x;
    const float far_z = room(ahead, 0.f, to_z) * (1.f - part_x) + room(corner, to_x, to_z) * part_x;
    if (!known)
        return std::nullopt;

    return room_beside_obstacles({x, here.y, z}, near_z * (1.f - part_z) + far_z * part_z);
}

std::optional<float> RoadSearch::room_at(const RoadPose& pose, const u32 node)
{
    float least = flt_max;
    bool known = true;
    for (const float ball : m_balls.ahead)
    {
        const float x = pose.x + ball * pose.ahead_x(), z = pose.z + ball * pose.ahead_z();
        const u32 there = walk(node, x, z);
        if (there == Floor::None)
            return -m_balls.radius;
        const std::optional<float> room = room_at(there, x, z);
        known &= room.has_value();
        least = std::min(least, room.value_or(flt_max) - m_balls.radius);
    }
    return known ? std::optional(least) : std::nullopt;
}

float RoadSearch::needed_at(const Fvector& place, const float needed) const
{
    const bool sets_out = m_sets_out && std::hypot(place.x - m_from.pose.x, place.z - m_from.pose.z) < SetsOut;
    return sets_out ? std::min(needed, m_room_there) : needed;
}

float RoadSearch::needed_after(const float run) const { return m_sets_out && run < SetsOut ? m_allowed : RoadMargin; }

u32 RoadSearch::walk(u32 node, const float x, const float z)
{
    const float cell = m_floor->cell();
    const Fvector here = m_floor->place_of(node);
    const s32 right = s32(std::floor((x - here.x) / cell + .5f)), ahead = s32(std::floor((z - here.z) / cell + .5f));
    const s32 count_x = std::abs(right), count_z = std::abs(ahead);
    s32 gone_x = 0, gone_z = 0;
    while (gone_x < count_x || gone_z < count_z)
    {
        const bool along_x = (2 * gone_x + 1) * count_z < (2 * gone_z + 1) * count_x;
        node = m_floor->neighbours(node)[along_x ? (right < 0 ? 0 : 2) : (ahead < 0 ? 3 : 1)];
        ++m_looked;
        if (node == Floor::None)
            break;
        ++(along_x ? gone_x : gone_z);
    }
    return node;
}

template <typename Next>
bool RoadSearch::around(const u32 node, const float needed, const Next& next)
{
    const float cell = m_floor->cell();
    bool known = true;
    const auto look = [&](const u32 there, const float length) {
        if (there == Floor::None || !m_floor->is_open(there))
            return false;
        const std::optional<float> room = room_of(there);
        known &= room.has_value();
        if (!room || *room < needed)
            return false;
        next(there, length, *room);
        return true;
    };
    const Floor::Neighbours sides = m_floor->neighbours(node);
    std::array<bool, 4> open;
    for (u32 side = 0; side < 4; ++side)
        open[side] = look(sides[side], cell);
    // To a corner both ways round it have to lead.
    for (u32 side = 0; side < 4; ++side)
    {
        const u32 other = (side + 1) % 4;
        if (!open[side] || !open[other])
            continue;
        const u32 corner = m_floor->neighbours(sides[side])[other];
        if (corner == m_floor->neighbours(sides[other])[side])
            look(corner, cell * Diagonal);
    }
    return known;
}

// ---- Over the nodes ----

Outcome RoadSearch::settle_ends()
{
    const u32 there = m_floor->node_under(m_to);
    if (m_from.node == Floor::None || there == Floor::None)
        return Outcome::NoWay;
    const std::optional<float> room_here = room_of(m_from.node);

    // The nearest node to the goal that has room.
    const size_t most = size_t(_sqr(2.f * RoundGoal / m_floor->cell()));
    xr_vector<u32> nodes{there};
    xr_flat_hash_set<u32> met;
    met.insert(there);
    std::optional<u32> goal;
    bool may_stand = false; // where it was told to
    for (size_t i = 0; i < nodes.size() && !goal; ++i)
    {
        const u32 node = nodes[i];
        const std::optional<float> room = room_of(node);
        if (!room)
            return Outcome::More;
        if (node == there)
            may_stand = *room >= m_vehicle.width / 2.f && m_floor->is_open(node);
        if (*room >= m_needed && m_floor->is_open(node))
            goal = node;
        for (const u32 next : m_floor->neighbours(node))
            if (next != Floor::None && nodes.size() < most && met.insert(next).second)
                nodes.push_back(next);
    }
    if (!room_here)
        return Outcome::More;
    if (!goal)
        return Outcome::NoWay;
    m_room_there = std::max(*room_here, m_vehicle.width / 2.f - Touches);
    m_goal = *goal;
    if (!may_stand)
    {
        m_to = m_floor->place_of(m_goal);
        m_heading_there.reset();
    }

    m_stage = Stage::Nodes;
    m_visits.assign(1, {.node = m_from.node, .from = u32(-1)});
    m_visit_of.clear();
    m_visit_of.emplace(m_from.node, 0);
    m_open.assign(1, {0.f, 0});
    m_unfinished.reset();
    return Outcome::Open;
}

Outcome RoadSearch::search_nodes()
{
    constexpr float shy = 1.5f; // within so many metres of a wall a metre is worth more, up to so much more
    const Fvector goal = m_floor->place_of(m_goal);
    while (m_looked < RoadLookedInSlice)
    {
        if (!m_unfinished)
        {
            if (m_open.empty() || m_visits.size() > RoadNodesOfWay)
                return Outcome::NoWay;
            const u32 index = m_open.front().step;
            std::ranges::pop_heap(m_open, std::ranges::greater{}, &Open::total);
            m_open.pop_back();
            Visit& visit = m_visits[index];
            // One a better way was found to is there twice.
            if (visit.done)
                continue;
            if (visit.node == m_goal)
            {
                m_route.clear();
                for (u32 at = index; at != u32(-1); at = m_visits[at].from)
                    m_route.push_back(m_visits[at].node);
                std::ranges::reverse(m_route);
                m_along.assign(1, 0.f);
                for (size_t i = 1; i < m_route.size(); ++i)
                {
                    const Fvector a = m_floor->place_of(m_route[i - 1]), b = m_floor->place_of(m_route[i]);
                    m_along.push_back(m_along.back() + std::hypot(b.x - a.x, b.z - a.z));
                }
                m_at = 0;
                m_stage = Stage::Section;
                return Outcome::Open;
            }
            visit.done = true;
            m_unfinished = index;
        }
        const u32 index = *m_unfinished;
        const u32 node = m_visits[index].node;
        const float cost = m_visits[index].cost;
        const bool known = around(node, needed_at(m_floor->place_of(node), m_needed),
            [&](const u32 next, const float length, const float room) {
                const float there = cost + length * (1.f + shy * std::max(1.f - (room - m_needed) / shy, 0.f));
                const auto [it, fresh] = m_visit_of.try_emplace(next, u32(m_visits.size()));
                if (fresh)
                    m_visits.push_back({next, index, there, false});
                else if (Visit& visit = m_visits[it->second]; visit.done || visit.cost <= there)
                    return;
                else
                    visit = {next, index, there, false};
                const Fvector place = m_floor->place_of(next);
                m_open.push_back({there + std::hypot(goal.x - place.x, goal.z - place.z), it->second});
                std::ranges::push_heap(m_open, std::ranges::greater{}, &Open::total);
            });
        if (!known)
            return Outcome::More;
        m_unfinished.reset();
    }
    return Outcome::More;
}

// ---- A section ----

Outcome RoadSearch::measure_section()
{
    const u32 last = u32(m_route.size()) - 1;
    m_section_end = m_at;
    while (m_section_end < last && m_along[m_section_end] < m_along[m_at] + SectionLength)
        ++m_section_end;
    if (m_along[last] - m_along[m_section_end] < LastPart)
        m_section_end = last;

    // The nodes along the route.
    const float needed = m_vehicle.width / 2.f, cell = m_floor->cell();
    const u32 farthest = u32(Band / cell);
    xr_vector<u32> nodes(m_route.begin() + m_at, m_route.begin() + m_section_end + 1);
    xr_flat_hash_map<u32, u32> away;
    for (const u32 node : nodes)
        away.emplace(node, 0);
    bool known = true;
    for (size_t i = 0; i < nodes.size(); ++i)
    {
        const u32 node = nodes[i], next_away = away.find(node)->second + 1;
        if (next_away > farthest)
            continue;
        known &= around(node, needed_at(m_floor->place_of(node), needed), [&](const u32 next, float, float) {
            if (away.try_emplace(next, next_away).second)
                nodes.push_back(next);
        });
    }
    if (!known)
        return Outcome::More;

    // From each of them to the end.
    m_left.clear();
    m_left.emplace(m_route[m_section_end], 0.f);
    m_open.assign(1, {0.f, m_route[m_section_end]});
    while (!m_open.empty())
    {
        const float left = m_open.front().total;
        const u32 node = m_open.front().step;
        std::ranges::pop_heap(m_open, std::ranges::greater{}, &Open::total);
        m_open.pop_back();
        if (left > m_left.find(node)->second)
            continue;
        around(node, needed_at(m_floor->place_of(node), needed), [&](const u32 next, const float length, float) {
            if (!away.contains(next))
                return;
            const auto [it, fresh] = m_left.try_emplace(next, left + length);
            if (!fresh && it->second <= left + length)
                return;
            it->second = left + length;
            m_open.push_back({it->second, next});
            std::ranges::push_heap(m_open, std::ranges::greater{}, &Open::total);
        });
    }

    // Where the route leads there.
    constexpr u32 behind = 10;
    const Fvector end = m_floor->place_of(m_route[m_section_end]);
    const Fvector before = m_floor->place_of(m_route[m_section_end - std::min(behind, m_section_end - m_at)]);
    m_target = {end.x, end.z, m_section_end > m_at ? std::atan2(end.z - before.z, end.x - before.x) : m_from.pose.heading};
    if (is_section_last())
        m_target = {m_to.x, m_to.z, m_heading_there.value_or(m_target.heading)};

    start_poses();
    return Outcome::Open;
}

void RoadSearch::start_poses()
{
    m_stage = Stage::Poses;
    m_radius = m_vehicle.turn * (m_tries ? Tight : Wider);
    m_steps.clear();
    m_step_of.clear();
    m_open.clear();
    m_unfinished.reset();
    m_gone_on = 0;
}

bool RoadSearch::ask_less()
{
    ++m_tries;
    if (m_tries == 2 && is_section_last() && m_heading_there)
        m_heading_there.reset();
    else if (m_tries > 1)
        return false;
    start_poses();
    return true;
}

float RoadSearch::left_from(const RoadPose& pose, const u32 node)
{
    const auto left = m_left.find(node);
    if (left == m_left.end())
        return flt_max;
    if (!is_section_last() || !m_heading_there || left->second > 4.f * m_radius)
        return left->second;
    m_looked += 100;
    return std::max(left->second * .95f, cost_between(pose, m_target, m_radius, Taste));
}

Outcome RoadSearch::search_poses()
{
    if (m_steps.empty())
    {
        const std::optional<float> room = room_at(m_from.pose, m_from.node);
        if (!room)
            return Outcome::More;
        m_allowed = std::clamp(*room - .02f, -Touches, RoadMargin);
        const float left = left_from(m_from.pose, m_from.node);
        if (left == flt_max)
            return Outcome::NoWay;
        m_steps.push_back({.pose = m_from.pose, .node = m_from.node, .from = u32(-1), .curvature = m_from.curvature,
            .backwards = m_from.backwards});
        m_step_of.emplace(key_of_pose(m_from.pose, m_from.node, m_from.backwards), 0);
        m_open.push_back({left, 0});
    }
    while (m_looked < RoadLookedInSlice)
    {
        if (!m_unfinished)
        {
            if (m_open.empty() || m_gone_on > PosesOfSection)
            {
                if (!ask_less())
                    return Outcome::Unfit;
                return Outcome::Open;
            }
            const u32 index = m_open.front().step;
            std::ranges::pop_heap(m_open, std::ranges::greater{}, &Open::total);
            m_open.pop_back();
            if (m_steps[index].done)
                continue;
            m_steps[index].done = true;
            ++m_gone_on;
            m_unfinished = index;
        }
        const u32 index = *m_unfinished;
        const float left = m_left.find(m_steps[index].node)->second;
        const bool is_there = is_section_last() ? !m_heading_there && left < AtGoal : !m_steps[index].backwards && left < AtEnd;
        if (is_there)
        {
            draw(index);
            end_line();
            return Outcome::Found;
        }
        // The nearer it is the more often it is tried.
        if (m_gone_on % std::max(u32(left / 2.f), 1u) == 0)
            if (const Outcome shot = shoot(index); shot != Outcome::NoWay)
                return shot;
        if (!enter_next(index))
            return Outcome::More;
        m_unfinished.reset();
    }
    return Outcome::More;
}

bool RoadSearch::enter_next(const u32 index)
{
    constexpr float shy = .6f; // metres
    const Step from = m_steps[index];
    const bool stands = m_sets_out && !index;
    bool known = true;
    for (const bool backwards : {false, true})
        for (const float share : Curvatures)
        {
            Step step{.from = index, .run = from.run + StepLength, .curvature = share / m_radius, .backwards = backwards};
            step.pose = follow(from.pose, {step.curvature, backwards ? -StepLength : StepLength});
            step.node = walk(from.node, step.pose.x, step.pose.z);
            if (step.node == Floor::None || !m_left.contains(step.node))
                continue;
            const auto there = m_step_of.find(key_of_pose(step.pose, step.node, backwards));
            if (there != m_step_of.end() && m_steps[there->second].done)
                continue;
            const std::optional<float> room = room_at(step.pose, step.node);
            known &= room.has_value();
            if (!room || *room < needed_after(step.run))
                continue;
            step.cost = from.cost + StepLength * (backwards ? Taste.backwards : 1.f) +
                Winding * std::abs(from.curvature - step.curvature) * m_radius +
                .4f * StepLength * std::max(1.f - (*room - RoadMargin) / shy, 0.f);
            if (!stands && backwards != from.backwards)
                step.cost += Taste.change;

            u32 place = u32(m_steps.size());
            if (there == m_step_of.end())
            {
                m_step_of.emplace(key_of_pose(step.pose, step.node, backwards), place);
                m_steps.push_back(step);
            }
            else
            {
                place = there->second;
                if (m_steps[place].cost <= step.cost)
                    continue;
                m_steps[place] = step;
            }
            m_open.push_back({step.cost + RoadGreed * left_from(step.pose, step.node), place});
            std::ranges::push_heap(m_open, std::ranges::greater{}, &Open::total);
        }
    return known;
}

Outcome RoadSearch::shoot(const u32 index)
{
    constexpr u32 tried = 4;
    const Step from = m_steps[index];
    const float left = m_left.find(from.node)->second;
    const bool last = is_section_last(), stands = m_sets_out && !index;
    // Farther round than so the search does better.
    const float dearest = last ? 1.6f * left + 15.f : 1.15f * left + 1.f;

    AllTurns all;
    turns_between(from.pose, m_target, m_radius, all);
    m_looked += 100;
    std::array<float, 48> costs;
    for (u32 i = 0; i < all.size(); ++i)
    {
        const Turns& turns = all[i];
        costs[i] = cost_of(turns, Taste);
        if (!turns.empty() && !stands && (turns.front().length < 0.f) != from.backwards)
            costs[i] += Taste.change;
        // Along the way it goes ahead.
        if (!last && std::ranges::any_of(turns, [](const Turn& turn) { return turn.length < 0.f; }))
            costs[i] = flt_max;
    }

    bool known = true;
    for (u32 i = 0; i < tried && !all.empty(); ++i)
    {
        const u32 best = u32(std::min_element(costs.begin(), costs.begin() + all.size()) - costs.begin());
        if (costs[best] > dearest)
            break;
        costs[best] = flt_max;

        m_shot.clear();
        RoadPose pose = from.pose;
        u32 node = from.node;
        float run = from.run;
        bool fits = true;
        for (const Turn& turn : all[best])
        {
            const u32 pieces = u32(std::ceil(std::abs(turn.length) / StepLength));
            const Turn piece{turn.curvature, turn.length / float(pieces)};
            for (u32 k = 0; k < pieces && fits; ++k)
            {
                pose = follow(pose, piece);
                node = walk(node, pose.x, pose.z);
                run += std::abs(piece.length);
                if (node == Floor::None)
                {
                    fits = false;
                    break;
                }
                const std::optional<float> room = room_at(pose, node);
                known &= room.has_value();
                fits = room && *room >= needed_after(run);
                if (fits)
                    m_shot.push_back(point_at(pose, node, turn.curvature, turn.length < 0.f));
            }
        }
        if (!fits)
            continue;
        draw(index);
        m_line.insert(m_line.end(), m_shot.begin(), m_shot.end());
        end_line();
        return Outcome::Found;
    }
    return known ? Outcome::NoWay : Outcome::More;
}

// ---- The line ----

RoadPoint RoadSearch::point_at(const RoadPose& pose, const u32 node, const float curvature, const bool backwards) const
{
    return {.pose = pose, .y = m_floor->height(node, {pose.x, 0.f, pose.z}), .node = node, .curvature = curvature,
        .backwards = backwards};
}

void RoadSearch::draw(const u32 last)
{
    m_line.clear();
    for (u32 at = last; at != u32(-1); at = m_steps[at].from)
        m_line.push_back(point_at(m_steps[at].pose, m_steps[at].node, m_steps[at].curvature, m_steps[at].backwards));
    std::ranges::reverse(m_line);
}

void RoadSearch::end_line()
{
    m_whole = is_section_last();
    if (m_whole)
        return;
    float length = 0.f;
    for (size_t i = 1; i < m_line.size(); ++i)
    {
        length += m_line[i].pose.distance_to(m_line[i - 1].pose);
        if (length > SectionLength - PlannedAgain && !m_line[i].backwards)
        {
            m_line.resize(i + 1);
            break;
        }
    }
    // The next one begins here.
    m_from = m_line.back();
    float nearest = flt_max;
    for (u32 i = m_at, end = m_section_end; i <= end; ++i)
    {
        const Fvector place = m_floor->place_of(m_route[i]);
        const float away = std::hypot(place.x - m_from.pose.x, place.z - m_from.pose.z);
        if (away >= nearest)
            continue;
        nearest = away;
        m_at = i;
    }
}
} // namespace Nav
