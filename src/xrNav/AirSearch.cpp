// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "AirSearch.h"

#include "xrCore/Tuning.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace Nav
{
namespace
{
// configs\engine\air_ways.ltx.
struct AirWork
{
    u32 looked_in_frame, cubes;
    float towards_goal, slope;

    void Read(const Tuning::Section& in)
    {
        in(looked_in_frame, "looked_in_frame", 1);
        in(cubes, "cubes");
        in(towards_goal, "towards_goal");
        in(slope, "slope");
    }
};
const Tuning::Table<AirWork> g_air_work{"engine_air_way"};

u32 cube_at(const s32 (&corner)[3]) { return u32(corner[0]) | u32(corner[2]) << 11 | u32(corner[1]) << 22; }

struct Corner
{
    s32 at[3];
};
Corner corner_of(const u32 cube) { return {{s32(cube & 2047), s32(cube >> 22), s32(cube >> 11 & 2047)}}; }
} // namespace

void AirSearch::begin(const AirSpace& space, const Fvector& from, const Fvector& to, const float turn)
{
    m_space = &space;
    m_stage = Stage::Ends;
    m_turn = turn / space.voxel();
    m_from = {space.to_grid(from)};
    m_to = {space.to_grid(to)};
    m_line.clear();
}

Outcome AirSearch::go_on()
{
    m_asked = 0;
    if (m_stage == Stage::Cubes && !still_holds(m_space->changes(), m_since, [this] { return is_same(); }))
        m_stage = Stage::Ends;
    Outcome outcome = m_stage == Stage::Ends ? look_straight() : Outcome::Open;
    if (outcome == Outcome::Open)
        outcome = search();
    if (outcome != Outcome::More)
    {
        // Few ways need cubes, and those take many.
        decltype(m_steps)().swap(m_steps);
        decltype(m_places)().swap(m_places);
        decltype(m_open)().swap(m_open);
    }
    return outcome;
}

bool AirSearch::is_same() const
{
    // Between two of them the line runs in the same box.
    Fbox box;
    box.set(m_to.room, m_to.room);
    for (const Step& step : m_steps)
        box.modify(step.place);
    Fbox level;
    level.set(m_space->from_grid(box.vMin), m_space->from_grid(box.vMax));
    return m_space->is_same(level, m_since);
}

AirSpace::Sight AirSearch::settle(End& end) const
{
    const AirSpace::Room room = m_space->room_at(end.place);
    end.room = room.place;
    // Beyond the level the air is free as far as its edge.
    const bool has_room = room.sight == AirSpace::Sight::Clear && m_space->look_in_grid(end.place, end.room) != AirSpace::Sight::Blocked;
    end.slack = has_room ? 0.f : g_air_work->slope * end.place.distance_to(end.room);
    return room.sight;
}

// Open: something stands between the ends, and the search has been begun.
Outcome AirSearch::look_straight()
{
    using enum AirSpace::Sight;
    const AirSpace::Sight from = settle(m_from), to = settle(m_to);
    if (from == Unknown || to == Unknown)
        return Outcome::More;
    if (from == Blocked || to == Blocked)
        return Outcome::NoWay;

    Fvector begin = m_from.place, end = m_to.place;
    const float length = begin.distance_to(end);
    if (m_from.slack + m_to.slack >= length)
        return Outcome::Found;
    const Fvector way = Fvector().sub(end, begin).div(length);
    begin.mad(way, m_from.slack);
    end.mad(way, -m_to.slack);
    switch (m_space->look_in_grid(begin, end))
    {
    case Clear: return Outcome::Found;
    case Unknown: return Outcome::More;
    case Blocked: break;
    }
    start();
    return Outcome::Open;
}

void AirSearch::start()
{
    m_stage = Stage::Cubes;
    m_since = m_space->changes();
    m_steps.clear();
    m_places.clear();
    m_open.clear();
    m_unfinished.reset();

    s32 voxel[3];
    for (u32 axis = 0; axis < 3; ++axis)
        voxel[axis] = m_space->voxel_of(m_from.room, axis);
    const u32 size = m_space->cell(voxel)->size;
    for (s32& place : voxel)
        place &= -s32(size);
    m_steps.push_back({.place = m_from.room, .cube = cube_at(voxel), .size = size, .total = m_from.room.distance_to(m_to.room)});
    m_places.emplace(m_steps[0].cube, 0);
    offer(0);
}

void AirSearch::offer(const u32 step)
{
    m_open.push_back({m_steps[step].total, step});
    std::ranges::push_heap(m_open, std::ranges::greater{}, &Open::total);
}

Outcome AirSearch::search()
{
    while (m_asked < g_air_work->looked_in_frame)
    {
        if (m_unfinished)
        {
            if (!enter_neighbours(*m_unfinished))
                return Outcome::More;
            m_unfinished.reset();
        }
        if (m_open.empty() || m_steps.size() > g_air_work->cubes)
            return Outcome::NoWay;
        const Open best = m_open.front();
        std::ranges::pop_heap(m_open, std::ranges::greater{}, &Open::total);
        m_open.pop_back();
        // A step a better way was found to is there twice.
        if (m_steps[best.step].done || m_steps[best.step].total != best.total)
            continue;

        if (straighten(m_steps[best.step]) == AirSpace::Sight::Unknown)
        {
            offer(best.step);
            return Outcome::More;
        }
        if (reaches_goal(m_steps[best.step]))
        {
            draw(way_to(best.step));
            return Outcome::Found;
        }
        // From here on it stays as it is: others lead back to it.
        m_steps[best.step].done = true;
        m_unfinished = best.step;
    }
    return Outcome::More;
}

// The line to a step was taken for a clear one when it was entered; it is looked at when the search comes to it.
AirSpace::Sight AirSearch::straighten(Step& step)
{
    if (step.bent || &step == &m_steps.front())
        return AirSpace::Sight::Clear;
    m_asked += 16;
    const AirSpace::Sight sight = m_space->look_in_grid(m_steps[step.line].place, step.place);
    if (sight != AirSpace::Sight::Blocked)
        return sight;

    // Through the side the cubes share: both are free, so nothing stands there.
    const Step& from = m_steps[step.from];
    Fvector before = step.place;
    before[u32(std::abs(step.side)) - 1] -= step.side < 0 ? -1.f : 1.f;
    const float rest = step.total - step.cost;
    step.line = step.from;
    step.bent = true;
    step.cost = from.cost + from.place.distance_to(before) + 1.f;
    step.total = step.cost + rest;
    return AirSpace::Sight::Clear;
}

bool AirSearch::reaches_goal(const Step& step) const
{
    const Corner corner = corner_of(step.cube);
    for (u32 axis = 0; axis < 3; ++axis)
        if (const s32 goal = m_space->voxel_of(m_to.room, axis); goal < corner.at[axis] || goal >= corner.at[axis] + s32(step.size))
            return false;
    return true;
}

// False when some of the air around is unknown.
bool AirSearch::enter_neighbours(const u32 step)
{
    const Corner corner = corner_of(m_steps[step].cube);
    const s32 size = s32(m_steps[step].size);
    bool known = true;
    for (u32 axis = 0; axis < 3; ++axis)
        for (const s32 way : {-1, 1})
        {
            Corner beyond = corner;
            beyond.at[axis] += way > 0 ? size : -1;
            if (beyond.at[axis] >= 0 && beyond.at[axis] < m_space->size(axis))
                known &= enter_side(step, axis, way, beyond.at, size);
        }
    return known;
}

// The cubes behind a square of a side.
bool AirSearch::enter_side(const u32 step, const u32 axis, const s32 way, const s32 (&corner)[3], const s32 size)
{
    ++m_asked;
    const std::optional<AirColumn::Cell> cell = m_space->cell(corner);
    if (!cell)
        return false;
    if (s32(cell->size) >= size)
    {
        if (!cell->solid)
            enter(step, axis, way, corner, size, cell->size);
        return true;
    }
    const s32 half = size / 2;
    bool known = true;
    for (const s32 u : {0, half})
        for (const s32 v : {0, half})
        {
            Corner quarter{{corner[0], corner[1], corner[2]}};
            quarter.at[(axis + 1) % 3] += u;
            quarter.at[(axis + 2) % 3] += v;
            known &= enter_side(step, axis, way, quarter.at, half);
        }
    return known;
}

// Into a cube of `size` through a square of `side` it shares with the cube before.
void AirSearch::enter(const u32 from, const u32 axis, const s32 way, const s32 (&corner)[3], const s32 side, const u32 size)
{
    Corner cube{{corner[0], corner[1], corner[2]}};
    for (s32& place : cube.at)
        place &= -s32(size);

    // The place of the square nearest to where the line on to the goal goes through it.
    const u32 line = m_steps[from].line;
    const Fvector& start = m_steps[line].place;
    const float depth = float(corner[axis]) + .5f, ahead = m_to.room[axis] - start[axis];
    const float part = _abs(ahead) > .5f ? std::clamp((depth - start[axis]) / ahead, 0.f, 1.f) : 0.f;
    Fvector place = Fvector().lerp(start, m_to.room, part);
    place[axis] = depth;
    for (const u32 across : {(axis + 1) % 3, (axis + 2) % 3})
        place[across] = std::clamp(place[across], float(corner[across]) + .5f, float(corner[across] + side) - .5f);

    const float cost = m_steps[line].cost + start.distance_to(place);
    const Step step{.place = place, .cube = cube_at(cube.at), .size = size, .from = from, .line = line,
        .side = s32(axis + 1) * way, .cost = cost,
        .total = cost + g_air_work->towards_goal * place.distance_to(m_to.room)};
    const auto [found, is_new] = m_places.try_emplace(step.cube, u32(m_steps.size()));
    if (is_new)
        m_steps.push_back(step);
    else if (Step& known = m_steps[found->second]; !known.done && cost < known.cost)
        known = step;
    else
        return;
    offer(found->second);
}

AirSearch::Places AirSearch::way_to(u32 step) const
{
    Places places{m_to.room};
    for (;; step = m_steps[step].line)
    {
        places.push_back(m_steps[step].place);
        if (!step)
            break;
        if (m_steps[step].bent)
        {
            Fvector before = m_steps[step].place;
            const s32 side = m_steps[step].side;
            before[u32(std::abs(side)) - 1] -= side < 0 ? -1.f : 1.f;
            places.push_back(before);
        }
    }
    std::ranges::reverse(places);
    return places;
}

// ---- The line ----

bool AirSearch::is_open(Fvector from, Fvector to, const float slack_from, const float slack_to) const
{
    if (slack_from > 0.f || slack_to > 0.f)
    {
        const float length = from.distance_to(to);
        if (slack_from + slack_to >= length)
            return true;
        const Fvector way = Fvector().sub(to, from).div(length);
        from.mad(way, slack_from);
        to.mad(way, -slack_to);
    }
    return m_space->look_in_grid(from, to) == AirSpace::Sight::Clear;
}

bool AirSearch::is_leg_open(const Places& places, const size_t from, const size_t to) const
{
    return is_open(places[from], places[to], from ? 0.f : m_from.slack, to + 1 < places.size() ? 0.f : m_to.slack);
}

void AirSearch::draw(Places places)
{
    // The ends as they were asked for.
    if (!m_from.place.similar(m_from.room))
        places.insert(places.begin(), m_from.place);
    if (!m_to.place.similar(m_to.room))
        places.push_back(m_to.place);
    pull(places);
    tighten(places);
    pull(places);
    round(places);
}

// Leaves out what the line can do without.
void AirSearch::pull(Places& places) const
{
    size_t kept = 0;
    Places result{places.front()};
    while (kept + 1 < places.size())
    {
        size_t next = kept + 1;
        while (next + 1 < places.size() && is_leg_open(places, kept, next + 1))
            ++next;
        result.push_back(places[next]);
        kept = next;
    }
    places.swap(result);
}

// Brings every corner as near to the straight line between its neighbours as the air allows.
void AirSearch::tighten(Places& places) const
{
    constexpr u32 halvings = 5;
    for (size_t i = 1; i + 1 < places.size(); ++i)
    {
        const Fvector corner = places[i], &before = places[i - 1];
        const Fvector across = Fvector().sub(places[i + 1], before);
        const float length = across.square_magnitude();
        const float part = length > EPS ? std::clamp(Fvector().sub(corner, before).dotproduct(across) / length, 0.f, 1.f) : 0.f;
        const Fvector straight = Fvector().mad(before, across, part);
        float open = 0.f, closed = 1.f;
        for (u32 halving = 0; halving < halvings; ++halving)
        {
            const float middle = (open + closed) / 2.f;
            places[i].lerp(corner, straight, middle);
            (is_leg_open(places, i - 1, i) && is_leg_open(places, i, i + 1) ? open : closed) = middle;
        }
        places[i].lerp(corner, straight, open);
    }
}

// A corner the body cannot turn on the spot becomes an arc. The arc goes past the corner on its outer side, for on the
// inner one stands what the way goes round.
void AirSearch::round(const Places& places)
{
    constexpr u32 pieces = 4; // of an arc
    constexpr u32 tries = 4;
    const size_t last = places.size() - 1;
    Places corners = places;
    const auto arm = [&](const Fvector& corner, const Fvector& to, const float cut) {
        return Fvector().mad(corner, Fvector().sub(to, corner).normalize_safe(), cut);
    };
    const auto cut_at = [&](const size_t i) {
        return std::min({m_turn, corners[i].distance_to(corners[i - 1]) / 2.f, corners[i].distance_to(corners[i + 1]) / 2.f});
    };

    for (size_t i = 1; i < last; ++i)
    {
        const Fvector corner = corners[i];
        const float cut = cut_at(i);
        // An arc over arms of this length passes the corner at half the distance from it to the middle between their ends.
        const Fvector inside = Fvector().lerp(arm(corner, corners[i - 1], cut), arm(corner, corners[i + 1], cut), .5f);
        const Fvector out = Fvector().sub(corner, inside).mul(.5f);
        for (const float part : {1.f, .5f, 0.f})
        {
            corners[i].mad(corner, out, part);
            if (part == 0.f || (is_leg_open(corners, i - 1, i) && is_leg_open(corners, i, i + 1)))
                break;
        }
    }

    m_line.clear();
    put(corners.front());
    for (size_t i = 1; i < last; ++i)
    {
        const Fvector& corner = corners[i];
        Fvector arc[pieces + 1];
        bool open = false;
        float cut = cut_at(i);
        for (u32 attempt = 0; attempt < tries && !open && cut > .5f; ++attempt, cut /= 2.f)
        {
            const Fvector begin = arm(corner, corners[i - 1], cut), end = arm(corner, corners[i + 1], cut);
            open = true;
            for (u32 piece = 0; piece <= pieces; ++piece)
            {
                const float part = float(piece) / float(pieces);
                arc[piece].lerp(Fvector().lerp(begin, corner, part), Fvector().lerp(corner, end, part), part);
                open = open && (!piece || is_open(arc[piece - 1], arc[piece]));
            }
        }
        if (open)
            std::ranges::for_each(arc, [this](const Fvector& place) { put(place); });
        else
            put(corner);
    }
    put(corners.back());
}

void AirSearch::put(const Fvector& grid_place)
{
    m_line.push_back({.position = m_space->from_grid(grid_place), .vertex_id = u32(-1), .velocity = 0});
}
} // namespace Nav
