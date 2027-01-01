// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "RoadSearch.h"

#include "xrCore/Tuning.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>

namespace Nav
{
namespace
{
// configs\engine\vehicle_ways.ltx.
struct RoadWork
{
    u32 looked_in_frame, nodes;
    float clear, gets_clear_in, touches, goal_within, shy_within;

    void Read(const Tuning::Section& in)
    {
        in(looked_in_frame, "looked_in_frame", 1);
        in(nodes, "nodes");
        in(clear, "clear");
        in(gets_clear_in, "gets_clear_in");
        in(touches, "touches", 0.f);
        in(goal_within, "goal_within", 0.f);
        in(shy_within, "shy_within", .01f);
    }
};
const Tuning::Table<RoadWork> g_road_work{"engine_vehicle_way"};

struct RoadSections
{
    float length, planned_again, last_part, band, ends_within, goal_within;
    u32 heading_from;

    void Read(const Tuning::Section& in)
    {
        in(length, "length", 1.f);
        in(planned_again, "planned_again", 0.f);
        in(last_part, "last_part");
        in(band, "band", 0.f);
        in(ends_within, "ends_within");
        in(goal_within, "goal_within");
        in(heading_from, "heading_from");
    }
};
const Tuning::Table<RoadSections> g_road_sections{"engine_vehicle_way_sections"};

const Tuning::Table<TurnsTaste> g_road_taste{"engine_vehicle_way_taste"};

struct RoadArcs
{
    u32 poses, headings;
    float step, wider, tight, towards_goal, winding, shy_within, shy, turns_within, turns_by_way, clear_slack;
    xr_vector<float> arcs;

    void Read(const Tuning::Section& in)
    {
        in(poses, "poses");
        in(step, "step", .1f);
        in(headings, "headings", 1, 3600);
        in(arcs, "arcs");
        in(wider, "wider", 1.f);
        in(tight, "tight", 1.f);
        in(towards_goal, "towards_goal");
        in(winding, "winding");
        in(shy_within, "shy_within", .01f);
        in(shy, "shy");
        in(turns_within, "turns_within");
        in(turns_by_way, "turns_by_way");
        in(clear_slack, "clear_slack");
    }
};
const Tuning::Table<RoadArcs> g_road_arcs{"engine_vehicle_way_arcs"};

struct RoadShots
{
    float every;
    u32 tries;
    Fvector2 on, to_goal; // times the way left, and metres more

    void Read(const Tuning::Section& in)
    {
        in(every, "every", .01f);
        in(tries, "tries");
        in(on, "on");
        in(to_goal, "to_goal");
    }
};
const Tuning::Table<RoadShots> g_road_shots{"engine_vehicle_way_straight"};

constexpr float Diagonal = 1.41421356f;

u64 key_of_pose(const RoadPose& pose, const u32 node, const bool backwards)
{
    const u32 headings = g_road_arcs->headings;
    const u32 heading = u32(s32(std::floor(pose.heading / PI_MUL_2 * float(headings) + .5f)) + s32(headings)) % headings;
    return u64(node) * headings * 2 + heading * 2 + u32(backwards);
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
    m_needed = m_balls.radius + g_road_work->clear;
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
            return m_space->is_same(Fbox2().set(place, place).grow(g_road_sections->band + m_vehicle.length), m_since);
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
    const bool sets_out = m_sets_out && std::hypot(place.x - m_from.pose.x, place.z - m_from.pose.z) < g_road_work->gets_clear_in;
    return sets_out ? std::min(needed, m_room_there) : needed;
}

float RoadSearch::needed_after(const float run) const
{
    return m_sets_out && run < g_road_work->gets_clear_in ? m_allowed : g_road_work->clear;
}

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
    const size_t most = size_t(_sqr(2.f * g_road_work->goal_within / m_floor->cell()));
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
    m_room_there = std::max(*room_here, m_vehicle.width / 2.f - g_road_work->touches);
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
    const float shy = g_road_work->shy_within;
    const Fvector goal = m_floor->place_of(m_goal);
    while (m_looked < g_road_work->looked_in_frame)
    {
        if (!m_unfinished)
        {
            if (m_open.empty() || m_visits.size() > g_road_work->nodes)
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
    const RoadSections& rules = *g_road_sections;
    const u32 last = u32(m_route.size()) - 1;
    m_section_end = m_at;
    while (m_section_end < last && m_along[m_section_end] < m_along[m_at] + rules.length)
        ++m_section_end;
    if (m_along[last] - m_along[m_section_end] < rules.last_part)
        m_section_end = last;

    // The nodes along the route.
    const float needed = m_vehicle.width / 2.f, cell = m_floor->cell();
    const u32 farthest = u32(rules.band / cell);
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
    const Fvector end = m_floor->place_of(m_route[m_section_end]);
    const Fvector before = m_floor->place_of(m_route[m_section_end - std::min(rules.heading_from, m_section_end - m_at)]);
    m_target = {end.x, end.z, m_section_end > m_at ? std::atan2(end.z - before.z, end.x - before.x) : m_from.pose.heading};
    if (is_section_last())
        m_target = {m_to.x, m_to.z, m_heading_there.value_or(m_target.heading)};

    start_poses();
    return Outcome::Open;
}

void RoadSearch::start_poses()
{
    m_stage = Stage::Poses;
    m_radius = m_vehicle.turn * (m_tries ? g_road_arcs->tight : g_road_arcs->wider);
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
    if (!is_section_last() || !m_heading_there || left->second > g_road_arcs->turns_within * m_radius)
        return left->second;
    m_looked += 100;
    return std::max(left->second * g_road_arcs->turns_by_way, cost_between(pose, m_target, m_radius, *g_road_taste));
}

Outcome RoadSearch::search_poses()
{
    if (m_steps.empty())
    {
        const std::optional<float> room = room_at(m_from.pose, m_from.node);
        if (!room)
            return Outcome::More;
        m_allowed = std::clamp(*room - g_road_arcs->clear_slack, -g_road_work->touches, g_road_work->clear);
        const float left = left_from(m_from.pose, m_from.node);
        if (left == flt_max)
            return Outcome::NoWay;
        m_steps.push_back({.pose = m_from.pose, .node = m_from.node, .from = u32(-1), .curvature = m_from.curvature,
            .backwards = m_from.backwards});
        m_step_of.emplace(key_of_pose(m_from.pose, m_from.node, m_from.backwards), 0);
        m_open.push_back({left, 0});
    }
    while (m_looked < g_road_work->looked_in_frame)
    {
        if (!m_unfinished)
        {
            if (m_open.empty() || m_gone_on > g_road_arcs->poses)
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
        const bool is_there = is_section_last() ? !m_heading_there && left < g_road_sections->goal_within :
                                                  !m_steps[index].backwards && left < g_road_sections->ends_within;
        if (is_there)
        {
            draw(index);
            end_line();
            return Outcome::Found;
        }
        // The nearer it is the more often it is tried.
        if (m_gone_on % std::max(u32(left / g_road_shots->every), 1u) == 0)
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
    const RoadArcs& rules = *g_road_arcs;
    const TurnsTaste& taste = *g_road_taste;
    const float clear = g_road_work->clear;
    const Step from = m_steps[index];
    const bool stands = m_sets_out && !index;
    bool known = true;
    for (const bool backwards : {false, true})
        for (const float share : rules.arcs)
        {
            Step step{.from = index, .run = from.run + rules.step, .curvature = share / m_radius, .backwards = backwards};
            step.pose = follow(from.pose, {step.curvature, backwards ? -rules.step : rules.step});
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
            step.cost = from.cost + rules.step * (backwards ? taste.backwards : 1.f) +
                rules.winding * std::abs(from.curvature - step.curvature) * m_radius +
                rules.shy * rules.step * std::max(1.f - (*room - clear) / rules.shy_within, 0.f);
            if (!stands && backwards != from.backwards)
                step.cost += taste.change;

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
            m_open.push_back({step.cost + rules.towards_goal * left_from(step.pose, step.node), place});
            std::ranges::push_heap(m_open, std::ranges::greater{}, &Open::total);
        }
    return known;
}

Outcome RoadSearch::shoot(const u32 index)
{
    const RoadShots& rules = *g_road_shots;
    const TurnsTaste& taste = *g_road_taste;
    const float step_length = g_road_arcs->step;
    const Step from = m_steps[index];
    const float left = m_left.find(from.node)->second;
    const bool last = is_section_last(), stands = m_sets_out && !index;
    // Farther round than so the search does better.
    const Fvector2& worth = last ? rules.to_goal : rules.on;
    const float dearest = worth.x * left + worth.y;

    AllTurns all;
    turns_between(from.pose, m_target, m_radius, all);
    m_looked += 100;
    std::array<float, 48> costs;
    for (u32 i = 0; i < all.size(); ++i)
    {
        const Turns& turns = all[i];
        costs[i] = cost_of(turns, taste);
        if (!turns.empty() && !stands && (turns.front().length < 0.f) != from.backwards)
            costs[i] += taste.change;
        // Along the way it goes ahead.
        if (!last && std::ranges::any_of(turns, [](const Turn& turn) { return turn.length < 0.f; }))
            costs[i] = flt_max;
    }

    bool known = true;
    for (u32 i = 0; i < rules.tries && !all.empty(); ++i)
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
            const u32 pieces = u32(std::ceil(std::abs(turn.length) / step_length));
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
        if (length > g_road_sections->length - g_road_sections->planned_again && !m_line[i].backwards)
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
