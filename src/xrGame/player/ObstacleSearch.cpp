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
    const float half_opening = opening * 0.5f - skin;
    const Fvector body{0.f, top + skin + half_opening + 0.02f, _min(near_edge - half_width, 0.f)};
    const float to_edge = near_edge + half_width - body.z;
    const float free_way = view.Go(body, {half_width, half_opening, half_width}, {0.f, 0.f, to_edge + deepest + 0.8f}) - to_edge;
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
        return gone < range ? top + above - gone - half_thin : -flt_max;
    };
    const float seen = _min(deepest, free_way);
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
        const float stands = near_edge + _min(found.depth * 0.5f, 0.35f);
        const float floor = floor_at(stands, half_width);
        const float rises = _abs(floor_at(stands + half_foot) - floor_at(stands - half_foot));
        if (_abs(floor - top) < same_top && rises < 2.f * half_foot * steepest)
            found.on_top = view.Stands(floor, stands);
    }
    if (!found.ends)
        return found;

    // He comes down with his feet close behind it.
    const float far_edge = near_edge + found.depth;
    float ground = -flt_max;
    for (float behind = 0.15f; behind < 0.65f; behind += step)
        ground = _max(ground, floor_at(far_edge + behind));
    if (ground < -drop || ground > top - same_top || free_way < found.depth + 0.5f)
        return found;
    found.beyond = ground;
    found.behind = view.Stands(ground, far_edge + 0.4f);
    return found;
}
