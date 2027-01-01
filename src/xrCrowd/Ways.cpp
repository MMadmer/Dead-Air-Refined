// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Ways.h"

#include "Ground.h"

#include "xrCore/Threading/ParallelFor.hpp"
#include "xrCore/Threading/TaskManager.hpp"
#include "xrCore/Tuning.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace crowd
{
namespace
{
// The sides of a node as the floor counts them (-x, +z, +x, -z), then the corners between each and the next.
constexpr u32 sides = 4, directions = 8;
constexpr u32 opposite(const u32 direction) { return direction < sides ? (direction + 2) % sides : sides + (direction - sides + 2) % sides; }

constexpr u32 straight = 10, aslant = 14; // tenths of a node's side
constexpr u32 look_ahead = 6;             // nodes
constexpr u32 nobody = u32(-1);

// configs\engine\crowds.ltx
struct WayRules
{
    u32 near_wall; // tenths of a node's side, more where there is no room on some side
    float same_goal;
    u32 most_nodes, patience, most_memory;

    void Read(const Tuning::Section& in)
    {
        in(near_wall, "near_wall", 0, 17); // below the rings of a field with the dearest step
        in(same_goal, "same_goal");
        in(most_nodes, "most_nodes", 1);
        in(patience, "patience");
        in(most_memory, "most_memory", 1);
    }
};
const Tuning::Table<WayRules> g_ways{"engine_crowds_ways"};

u32 mixed(const u32 number) { return (number * 0x9e3779b1u) ^ (number * 0x9e3779b1u >> 15); }
} // namespace

const Ways::Block* Ways::Field::find(const u32 node) const
{
    if (places.empty())
        return nullptr;
    const u32 number = node / Block::nodes, mask = u32(places.size()) - 1;
    for (u32 i = mixed(number) & mask;; i = (i + 1) & mask)
    {
        if (places[i].first == number)
            return &blocks[places[i].second];
        if (places[i].first == nobody)
            return nullptr;
    }
}

Ways::Block& Ways::Field::at(const u32 node)
{
    if (const Block* const known = find(node))
        return const_cast<Block&>(*known);
    if ((blocks.size() + 1) * 2 > places.size())
    {
        const auto before = std::exchange(places, std::vector<std::pair<u32, u32>>(std::max<size_t>(places.size() * 2, 64), {nobody, 0}));
        const u32 mask = u32(places.size()) - 1;
        for (const auto& kept : before)
        {
            if (kept.first == nobody)
                continue;
            u32 i = mixed(kept.first) & mask;
            while (places[i].first != nobody)
                i = (i + 1) & mask;
            places[i] = kept;
        }
    }
    const u32 number = node / Block::nodes, mask = u32(places.size()) - 1;
    u32 i = mixed(number) & mask;
    while (places[i].first != nobody)
        i = (i + 1) & mask;
    places[i] = {number, u32(blocks.size())};
    Block& made = blocks.emplace_back();
    made.far.fill(unknown);
    return made;
}

u16 Ways::Field::far(const u32 node) const
{
    const Block* const block = find(node);
    return block ? block->far[node % Block::nodes] : unknown;
}

size_t Ways::Field::bytes() const
{
    size_t sum = blocks.capacity() * sizeof(Block) + places.capacity() * sizeof(places[0]);
    for (const auto& ring : frontier)
        sum += ring.capacity() * sizeof(u32);
    return sum;
}

size_t Ways::bytes() const
{
    size_t sum = 0;
    for (const auto& [goal, field] : m_fields)
        sum += field->bytes();
    return sum;
}

void Ways::stand_on(const Nav::Floor* const floor)
{
    finish_growing();
    m_floor = floor;
    m_fields.clear();
    m_wishes.clear();
}

u32 Ways::step(const u32 node, const u32 side) const
{
    if (side < sides)
        return m_floor->neighbours(node)[side];
    const u32 half = m_floor->neighbours(node)[side - sides];
    return half == Nav::Floor::None ? half : m_floor->neighbours(half)[(side - sides + 1) % sides];
}

Ways::Next Ways::ahead(const Field& field, const Fvector& goal, const u32 goal_node, const Fvector& place, const u32 node) const
{
    std::array<u32, look_ahead> on;
    u32 count = 0;
    for (u32 at = node; count < look_ahead && at != field.goal; ++count)
    {
        const Block* const block = field.find(at);
        at = step(at, block->to[at % Block::nodes]);
        on[count] = at;
    }
    Next next{node, place};
    for (u32 i = count; i--;)
    {
        next = {on[i], on[i] == goal_node ? goal : m_floor->place_of(on[i])};
        if (!i || is_straight(*m_floor, node, place, on[i], next.place))
            break;
    }
    return next;
}

Ways::Traced Ways::trace(const Fvector& goal, const u32 goal_node, const Fvector& from, u32 node, std::vector<Fvector>& way) const
{
    way.clear();
    if (!m_floor || node == Nav::Floor::None || goal_node == Nav::Floor::None)
        return Traced::NoWay;
    const auto known = m_fields.find(goal_node);
    const Field* const field = known != m_fields.end() ? known->second.get() : nullptr;
    if (field)
        field->asked.store(m_turn, std::memory_order_relaxed);
    if (!field || field->far(node) == unknown)
    {
        if (field && field->is_whole())
            return Traced::NoWay;
        const Wish wanted{goal_node, node};
        wish({&wanted, 1});
        return Traced::Growing;
    }
    Fvector at = from;
    way.push_back(at);
    while (node != goal_node)
    {
        const Next next = ahead(*field, goal, goal_node, at, node);
        node = next.node;
        way.push_back(at = next.place);
    }
    if (way.size() == 1)
        way.push_back(goal);
    return Traced::Found;
}

Lead Ways::lead(const Fvector& goal, const u32 goal_node, const Fvector& place, const u32 node, std::vector<Wish>& wishes) const
{
    if (!m_floor || node == Nav::Floor::None || goal_node == Nav::Floor::None)
        return {};
    const auto level_way = [&](const Fvector& to) {
        Fvector way{to.x - place.x, 0, to.z - place.z};
        const float length = way.magnitude();
        return length > 0.001f ? way.div(length) : Fvector{0, 0, 0};
    };
    const float straight_on = std::hypot(goal.x - place.x, goal.z - place.z);
    if (node == goal_node)
        return {level_way(goal), straight_on};

    const auto known = m_fields.find(goal_node);
    const Field* field = known != m_fields.end() ? known->second.get() : nullptr;
    if (field)
        field->asked.store(m_turn, std::memory_order_relaxed);
    u32 far = field ? field->far(node) : unknown;
    if (far == unknown)
    {
        if (field && field->is_whole())
            return {};
        wishes.push_back({goal_node, node});
        // Until then as to where the goal was a moment ago.
        float nearest = g_ways->same_goal * g_ways->same_goal;
        for (const auto& [of, other] : m_fields)
            if (const float distance = other->place.distance_to_sqr(goal); other.get() != field && distance < nearest && other->far(node) != unknown)
            {
                nearest = distance;
                field = other.get();
                far = field->far(node);
            }
        if (far == unknown)
            return {};
    }

    return {level_way(ahead(*field, goal, goal_node, place, node).place), std::max(float(far) * m_floor->cell() * 0.1f, straight_on)};
}

void Ways::wish(const std::span<const Wish> wishes) const
{
    if (wishes.empty())
        return;
    const std::scoped_lock lock(m_wishing);
    m_wishes.insert(m_wishes.end(), wishes.begin(), wishes.end());
}

void Ways::finish_growing()
{
    if (m_growing)
        TaskScheduler->Wait(std::exchange(m_growing, {}));
}

void Ways::begin_to_grow()
{
    finish_growing();
    if (!m_floor)
        return;
    ++m_turn;
    for (const Wish& wish : m_wishes)
    {
        auto& field = m_fields[wish.goal];
        if (!field)
        {
            field = std::make_unique<Field>();
            field->goal = wish.goal;
            field->place = m_floor->place_of(wish.goal);
            field->at(wish.goal).far[wish.goal % Block::nodes] = 0;
            field->frontier[0].push_back(wish.goal);
            field->waiting = 1;
        }
        field->asked.store(m_turn, std::memory_order_relaxed);
        field->wishes.push_back(wish.node);
    }
    m_wishes.clear();

    std::erase_if(m_fields, [&](const auto& field) { return m_turn - field.second->asked > g_ways->patience; });
    const size_t most_bytes = size_t(g_ways->most_memory) << 20;
    if (bytes() > most_bytes)
    {
        std::vector<std::pair<u32, u32>> by_age;
        for (const auto& [goal, field] : m_fields)
            by_age.emplace_back(m_turn - field->asked, goal);
        std::ranges::sort(by_age, std::greater());
        for (size_t i = 0; i < by_age.size() && by_age[i].first && bytes() > most_bytes; ++i)
            m_fields.erase(by_age[i].second);
    }

    std::vector<Field*> asked;
    for (const auto& [goal, field] : m_fields)
        if (!field->wishes.empty())
            asked.push_back(field.get());
    if (asked.empty())
        return;
    const auto work = [this, asked = std::move(asked)] {
        xr_parallel_for("Crowds: ways", TaskRange<size_t>(0, asked.size(), 1), [&](const TaskRange<size_t>& range) {
            for (size_t i = range.begin(); i < range.end(); ++i)
                grow(*asked[i], g_ways->most_nodes);
        });
    };
    if (TaskScheduler)
        m_growing = TaskScheduler->AddTask("Crowds: ways", work);
    else
        work();
}

// Every step costs a small whole number: those equally far lie in one ring, and nothing has to be sorted.
void Ways::grow(Field& field, const u32 most) const
{
    const Nav::Floor& floor = *m_floor;
    constexpr u32 none = Nav::Floor::None;
    const u32 near_wall = g_ways->near_wall;
    const auto is_answered = [&] {
        while (!field.wishes.empty() && field.far(field.wishes.back()) <= field.reached)
            field.wishes.pop_back();
        return field.wishes.empty();
    };
    for (u32 taken = 0; taken < most && field.waiting && !is_answered(); ++field.reached)
    {
        std::vector<u32>& ring = field.frontier[field.reached % rings];
        field.waiting -= u32(ring.size());
        for (size_t i = 0; i < ring.size(); ++i)
        {
            const u32 node = ring[i];
            if (field.far(node) != field.reached)
                continue; // it was reached on a shorter way
            ++taken;
            const Nav::Floor::Neighbours beside = floor.neighbours(node);
            // One comes from a neighbour if it leads back here.
            std::array<Nav::Floor::Neighbours, sides> of_side;
            std::array<bool, sides> leads{};
            bool is_near_wall = false;
            for (u32 side = 0; side < sides; ++side)
            {
                if (beside[side] != none)
                {
                    of_side[side] = floor.neighbours(beside[side]);
                    leads[side] = floor.is_open(beside[side]) && of_side[side][opposite(side)] == node;
                }
                is_near_wall |= !leads[side];
            }
            const u32 more = is_near_wall ? near_wall : 0;
            const auto reach = [&](const u32 there, const u32 direction, const u32 cost) {
                const u32 far = field.reached + cost;
                Block& block = field.at(there);
                if (far >= unknown || far >= block.far[there % Block::nodes])
                    return;
                block.far[there % Block::nodes] = u16(far);
                block.to[there % Block::nodes] = u8(opposite(direction));
                field.frontier[far % rings].push_back(there);
                ++field.waiting;
            };
            for (u32 side = 0; side < sides; ++side)
            {
                if (!leads[side])
                    continue;
                reach(beside[side], side, straight + more);
                // Over a corner only where one may go round it on either side.
                const u32 next = (side + 1) % sides;
                if (!leads[next])
                    continue;
                const u32 there = of_side[side][next];
                if (there == none || there != of_side[next][side] || !floor.is_open(there))
                    continue;
                const Nav::Floor::Neighbours back = floor.neighbours(there);
                if (back[opposite(next)] == beside[side] && back[opposite(side)] == beside[next])
                    reach(there, sides + side, aslant + more);
            }
        }
        ring.clear();
    }
    if (!field.waiting)
        field.wishes.clear(); // there is no way for those who are left
}
} // namespace crowd
