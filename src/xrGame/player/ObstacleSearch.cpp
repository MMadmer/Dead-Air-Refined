// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "player/ObstacleSearch.h"

namespace
{
constexpr float half_width = 0.17f; // a little less than that of the body, which stands close to walls
constexpr float body_heights[]{1.8f, 1.5f, 1.2f};
constexpr float slab = 0.1f; // the front is looked at in slabs of this height
constexpr float half_slab = 0.045f, half_thin = 0.02f, half_long = 0.05f;
constexpr float opening = 0.9f; // the lowest a man gets through
constexpr float opens_by = 0.35f; // over an edge the way is free so much farther than under it
constexpr float upright_top = 0.75f; // of the normal: some forty degrees
constexpr float steep_front = 0.85f; // of its height a front may lie back, no more
constexpr float most_aslant = 0.87f; // radians from the look to the face
constexpr float same_top = 0.2f; // the top goes on while it is no lower
constexpr float walks_up = 0.35f; // metres the ground may rise from one place behind it to the next
constexpr float skin = 0.03f;

// Boxes by their places before the feet: to the right, up and along the way.
class View
{
public:
    View(const BodyFrame& feet, const ObstacleRoom& room) : m_frame(feet.matrix()), m_room(room) {}

    BoxSweep::Box Box(const Fvector& centre, const Fvector& half) const
    {
        BoxSweep::Box box{{}, {m_frame.i, m_frame.j, m_frame.k}, half};
        m_frame.transform_tiny(box.centre, centre);
        return box;
    }
    // How far the box gets, metres.
    float Go(const Fvector& centre, const Fvector& half, const Fvector& way, ObstacleFace* met = nullptr) const
    {
        Fvector along;
        m_frame.transform_dir(along, way);
        const ObstacleFace face = m_room.Look(Box(centre, half), along);
        if (met)
        {
            *met = face;
            met->normal = {face.normal.dotproduct(m_frame.i), face.normal.dotproduct(m_frame.j),
                face.normal.dotproduct(m_frame.k)};
        }
        return face.share * way.magnitude();
    }
    bool IsFree(const Fvector& centre, const Fvector& half) const { return m_room.IsFree(Box(centre, half)); }
    // How far from the feet something is met at that height.
    float Ahead(float height, float half_height, float range) const
    {
        const float gone = Go({0.f, height, 0.f}, {half_width, half_height, half_long}, {0.f, 0.f, range});
        return gone < range ? gone + half_long : flt_max;
    }
    // The highest a body stands there, if it stands at all.
    std::optional<Stance> Stands(float floor, float ahead) const
    {
        for (const Stance stance : {Stance::Upright, Stance::Crouched, Stance::Low})
        {
            const float half = (body_heights[u32(stance)] - 2.f * skin) * 0.5f;
            if (IsFree({0.f, floor + skin * 1.5f + half, ahead}, {half_width, half, half_width}))
                return stance;
        }
        return {};
    }

private:
    Fmatrix m_frame;
    const ObstacleRoom& m_room;
};

struct Edge
{
    float distance, top;
};

// The nearest edge with room over it.
std::optional<Edge> find_edge(const View& view, const ObstacleSearch& search, pcstr& miss)
{
    constexpr float first = 0.25f;
    constexpr u32 room_slabs = u32(opening / slab);
    constexpr u32 most_slabs = 48;
    float ahead[most_slabs];
    const float range = search.reach + opens_by;
    const u32 count = _min(u32((search.highest + opening - first) / slab) + 1, most_slabs);
    for (u32 i = 0; i < count; ++i)
        ahead[i] = view.Ahead(first + float(i) * slab, half_slab, range);

    miss = "nothing there";
    for (u32 over = 1; over < count; ++over)
    {
        const float front = ahead[over - 1];
        const float height = first + float(over) * slab;
        if (height - slab > search.highest)
            break;
        if (front > search.reach)
            continue;
        const u32 until = _min(over + room_slabs, count);
        if (std::any_of(ahead + over, ahead + until, [front](float next) { return next < front + opens_by; }))
        {
            miss = "a wall";
            continue;
        }

        // The top itself, by a thin box let down on it, then the edge right under the top.
        ObstacleFace face;
        const float down = slab * 2.5f;
        const auto let_down = [&](float ahead, ObstacleFace* met) {
            return view.Go({0.f, height, ahead}, {half_width - 0.02f, half_thin, half_long}, {0.f, -down, 0.f}, met);
        };
        const float gone = let_down(front + skin, &face);
        const Edge edge{0.f, height - gone - half_thin};
        // A pale and a ridge are held on to, what goes on rising is not.
        constexpr float over_pale = 0.2f, no_higher = 0.03f;
        if (gone >= down || (face.normal.y < upright_top && let_down(front + skin + over_pale, nullptr) < gone - no_higher))
        {
            miss = "no top to hold on to";
            continue;
        }
        if (!face.bears)
        {
            miss = "it gives way";
            return {};
        }
        if (edge.top < search.lowest || edge.top > search.highest)
        {
            miss = "too low or too high";
            continue;
        }
        const float distance = _min(view.Ahead(edge.top - 0.06f, half_thin, range), front + opens_by);
        // A slope and a flight of stairs come nearer the lower one looks.
        const float low = _max(edge.top - 0.35f, 0.12f);
        if (view.Ahead(low, half_thin, range) < distance - steep_front * (edge.top - low))
        {
            miss = "a slope";
            return {};
        }
        return Edge{distance, edge.top};
    }
    return {};
}
} // namespace

std::optional<Obstacle::Spot> Obstacle::Behind(float way) const
{
    const u32 last = u32(_max(iCeil((way - first_spot) / next_spot - 0.01f), 0));
    if (last >= spots)
        return {};
    Spot spot = behind[last];
    for (u32 i = 0; i < last; ++i)
        spot.floor = _max(spot.floor, behind[i].floor);
    return spot;
}

bool ObstacleSearch::HasRoom(const BodyFrame& feet, Stance stance, const ObstacleRoom& room)
{
    const float low = same_top + skin, half = (body_heights[u32(stance)] - same_top - low) * 0.5f;
    return View(feet, room).IsFree({0.f, low + half, 0.f}, {half_width, half, half_width});
}

bool ObstacleSearch::IsMet(const BodyFrame& feet, const ObstacleRoom& room) const
{
    return View(feet, room).Ahead(lowest - half_slab, half_slab, reach) <= reach;
}

std::optional<Obstacle> ObstacleSearch::Find(const BodyFrame& feet, const ObstacleRoom& room)
{
    BodyFrame frame = feet;
    std::optional<Edge> edge = find_edge(View(frame, room), *this, miss);
    if (!edge)
        return {};

    // How the face stands to the look, by two narrow boxes side by side.
    {
        const View view(frame, room);
        constexpr float aside = 0.13f;
        const float range = edge->distance + 0.5f;
        ObstacleFace face;
        const auto ahead = [&](float side) {
            ObstacleFace met;
            const float gone = view.Go({side, edge->top - 0.06f, 0.f}, {skin, skin, skin}, {0.f, 0.f, range}, &met);
            if (gone < range)
                face = met;
            return gone;
        };
        const float left = ahead(-aside), right = ahead(aside);
        if (left >= range && right >= range)
        {
            miss = "a pole";
            return {};
        }
        // At a corner only one of them meets it.
        const float turn = left < range && right < range ? std::atan((left - right) / (2.f * aside)) :
                                                           std::atan2(-face.normal.x, -face.normal.z);
        if (_abs(turn) > most_aslant)
        {
            miss = "aslant";
            return {};
        }
        if (const float past = _abs(turn) - aslant; past > deg2rad(1.f))
        {
            Fmatrix about;
            about.rotation(frame.up, turn > 0.f ? past : -past);
            about.transform_dir(frame.forward);
            frame.forward.normalize();
            edge = find_edge(View(frame, room), *this, miss);
            if (!edge)
                return {};
        }
    }

    const View view(frame, room);
    Obstacle found;
    found.way = frame.forward;
    found.distance = edge->distance;
    found.top = edge->top;
    const float near_edge = edge->distance, top = edge->top;

    // He rises before it, and gets over the edge.
    constexpr float head = 1.55f, half_head = 0.1f;
    if (const float up = top + opening - head; up > 0.f &&
        view.Go({0.f, head, 0.f}, {half_width, half_head, half_width}, {0.f, up, 0.f}) < up)
    {
        miss = "no room over him";
        return {};
    }
    const float from = _min(near_edge - half_width, 0.f), to_edge = near_edge + half_width - from;
    const auto free_from = [&](float low, float farther) {
        const float half = (top + opening - low - skin) * 0.5f;
        return view.Go({0.f, low + half, from}, {half_width, half, half_width}, {0.f, 0.f, to_edge + farther}) - to_edge;
    };
    const float free_way = free_from(top + skin + 0.02f, deepest + behind + 0.2f);
    if (free_way < 0.f)
    {
        miss = "no room over it";
        return {};
    }

    constexpr float most_headroom = 2.f;
    found.headroom = 2.f * half_thin + skin +
        view.Go({0.f, top + skin + half_thin, near_edge + half_width}, {half_width, half_thin, half_width}, {0.f, most_headroom, 0.f});

    // The top, and what is behind it, by boxes let down side by side.
    constexpr float step = 0.1f, above = 0.3f;
    const float range = top + above + drop;
    const auto floor_at = [&](float ahead, float half_far = half_long) {
        ObstacleFace face;
        const float gone = view.Go(
            {0.f, top + above, ahead}, {half_width - 0.02f, half_thin, half_far}, {0.f, -range, 0.f}, &face);
        // What gives way is no floor, whatever its height.
        return gone >= range ? -flt_max : face.bears ? top + above - gone - half_thin : flt_max;
    };
    // The top may rise a little and be uneven, what is higher than that is a wall on it.
    const float seen = _min(deepest, free_from(top + same_top + skin, deepest) + 2.f * half_width);
    found.depth = seen;
    for (float over = step; over < seen; over += step)
    {
        if (floor_at(near_edge + over) >= top - same_top)
            continue;
        found.ends = true;
        found.depth = _max(over - step * 0.5f, 0.f);
        break;
    }

    if (found.depth > 0.24f)
    {
        // Logs and planks are as good as a floor, a steep roof is none.
        constexpr float half_foot = 0.12f, steepest = 0.8f;
        constexpr float next = 0.15f;
        const float foot = near_edge + _min(found.depth * 0.5f, 0.35f);
        const bool level = _abs(floor_at(foot + half_foot) - floor_at(foot - half_foot)) < 2.f * half_foot * steepest;
        for (float over = next; level && over < found.depth; over += next)
        {
            const float floor = floor_at(near_edge + over, half_width);
            const std::optional<Stance> stance = _abs(floor - top) < same_top ? view.Stands(floor, near_edge + over) : std::nullopt;
            if (!stance)
                break;
            found.on_top = stance;
            found.holds = over;
        }
    }
    if (!found.ends)
        return found;

    float highest_next = top - same_top;
    for (float way = Obstacle::first_spot; found.spots < Obstacle::most_spots && way < behind + Obstacle::next_spot - skin;
         way += Obstacle::next_spot)
    {
        const float there = near_edge + found.depth + way;
        const float floor = floor_at(there, Obstacle::next_spot);
        if (floor < -drop || floor > highest_next || free_way < found.depth + way)
            break;
        const std::optional<Stance> stance = view.Stands(floor, there);
        if (!stance)
            break;
        found.behind[found.spots++] = {floor, *stance};
        highest_next = _min(floor + walks_up, top - same_top);
    }
    return found;
}
