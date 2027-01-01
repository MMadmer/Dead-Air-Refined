// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "SurfaceSearch.h"

#include "xrCore/_vector3d_ext.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

namespace Nav
{
namespace
{
// configs\engine\climbing.ltx. The number of a tile that is held has fifteen bits in a node.
struct SurfaceWork
{
    u32 looked_in_frame, nodes, tiles;
    float towards_goal, about_height, steepest, in_the_air, lets_go, fall;

    void Read(const Tuning::Section& in)
    {
        in(looked_in_frame, "looked_in_frame", 1);
        in(nodes, "nodes");
        in(tiles, "tiles", 1, 32767);
        in(towards_goal, "towards_goal");
        in(about_height, "about_height");
        in(steepest, "steepest");
        in(in_the_air, "in_the_air");
        in(lets_go, "lets_go");
        in(fall, "fall");
    }
};
const Tuning::Table<SurfaceWork> g_surface_work{"engine_climb_way"};

struct SurfaceLine
{
    u32 longest_piece;
    float at_edge, even, aside, deep;

    void Read(const Tuning::Section& in)
    {
        in(longest_piece, "longest_piece", 1);
        in(at_edge, "at_edge");
        in(even, "even");
        in(aside, "aside");
        in(deep, "deep");
    }
};
const Tuning::Table<SurfaceLine> g_surface_line{"engine_climb_line"};

const Fvector Upright{0.f, 1.f, 0.f};
} // namespace

void SurfaceSearch::begin(const SurfaceSpace& space, const SurfaceFloor& floor, const SurfaceTaste& taste,
    const SurfacePlace& from, const SurfacePlace& to)
{
    let_go();
    m_space = &space;
    m_floor = &floor;
    m_taste = taste;
    m_from = from;
    m_to = to;
    m_stage = Stage::Ends;
    m_since = space.changes();
    m_wide = taste.by_choice;
    m_greed = g_surface_work->towards_goal * std::min({1.f, taste.wall, taste.ceiling});
    m_line.clear();
}

void SurfaceSearch::let_go()
{
    decltype(m_held)().swap(m_held);
    decltype(m_steps)().swap(m_steps);
    decltype(m_places)().swap(m_places);
    decltype(m_open)().swap(m_open);
    m_unfinished.reset();
}

Outcome SurfaceSearch::go_on()
{
    m_looked = 0;
    const auto are_same = [this] {
        return std::ranges::all_of(m_held, [this](const Held& held) { return m_space->is_same(held.tile, m_since); });
    };
    if (!still_holds(m_space->changes(), m_since, are_same))
    {
        let_go();
        m_since = m_space->changes();
        m_stage = Stage::Ends;
    }
    Outcome outcome = m_stage == Stage::Ends ? find_ends() : Outcome::Open;
    if (outcome == Outcome::Open)
        outcome = search();
    if (outcome != Outcome::More)
        let_go();
    return outcome;
}

// ---- The nodes ----

SurfaceSearch::Found SurfaceSearch::hold(const SurfaceCell& cell, const bool ask, u32& held)
{
    const u32 tile = m_space->tile_at(cell);
    if (tile == SurfaceSpace::None)
        return Found::No;
    for (held = 0; held < m_held.size(); ++held)
        if (m_held[held].tile == tile)
            return Found::Yes;
    if (!ask || m_held.size() >= g_surface_work->tiles)
        return Found::No;
    std::shared_ptr<const SurfaceTile> surfaces = m_space->tile(tile);
    if (!surfaces)
        return Found::Unknown;
    const size_t count = surfaces->surfels().size();
    m_held.push_back({tile, std::move(surfaces), xr_vector<Below>(count)});
    return Found::Yes;
}

SurfaceSearch::Found SurfaceSearch::surfel_at(const SurfaceCell& cell, const u32 facing, const bool ask, Node& surfel)
{
    u32 held;
    if (const Found found = hold(cell, ask, held); found != Found::Yes)
        return found;
    const u32 index = m_held[held].surfaces->find(SurfaceSpace::cell_in_tile(cell), facing);
    if (index == SurfaceTile::None)
        return Found::No;
    surfel = node_of(held, index);
    return Found::Yes;
}

SurfaceSearch::Found SurfaceSearch::follow(const Node from, const SurfaceLink link, const bool ask, Node& to)
{
    const auto [cell, facing] = SurfaceTile::target_of(surfel_of(from), link);
    const SurfaceCell first = m_space->first_of(m_held[from >> 16].tile);
    return surfel_at({first[0] + cell[0], first[1] + cell[1], first[2] + cell[2]}, facing, ask, to);
}

const SurfaceSearch::Below& SurfaceSearch::below(const Node node)
{
    Below& result = m_held[node >> 16].below[node & 0xffff];
    if (result.known)
        return result;
    const Surfel& surfel = surfel_of(node);
    result.known = true;
    result.node = m_floor->node_under(surfel.position + surfel.normal * m_space->radius());
    // The nodes end before a wall: it is where the ground before it is.
    if (result.node == SurfaceFloor::None)
        result.node = m_floor->node_under(surfel.position + surfel.normal * (m_space->radius() + m_floor->cell()));
    if (result.node == SurfaceFloor::None)
    {
        result.open = true;
        return result;
    }
    result.stands = surfel.normal.y > g_surface_work->steepest &&
        std::abs(m_floor->height(result.node, surfel.position) - surfel.position.y) < g_surface_work->about_height;
    result.open = result.stands ? m_floor->is_open(result.node) : m_floor->is_open_above(result.node);
    return result;
}

// The node of the ground a place is on, or no higher over it than so much.
u32 SurfaceSearch::ground_at(const Fvector& place, const float up_to) const
{
    const float about = g_surface_work->about_height;
    const u32 node = m_floor->node_under({place.x, place.y + about, place.z});
    if (node == SurfaceFloor::None)
        return node;
    const float over = place.y - m_floor->height(node, place);
    return over > -about && over < up_to ? node : SurfaceFloor::None;
}

// ---- The search ----

SurfaceSearch::Found SurfaceSearch::settle(const SurfacePlace& place, Node& node)
{
    constexpr s32 around = SurfaceTile::Side / 2;
    const bool upright = place.up.y > g_surface_work->steepest;
    if (upright)
        if (const u32 ground = ground_at(place.position, g_surface_work->about_height); ground != SurfaceFloor::None)
        {
            node = Ground | ground;
            return Found::Yes;
        }

    // The way begins or ends off the ground, so the surfaces around are needed whatever leads there.
    const SurfaceCell cell = m_space->grid().cell_of(place.position);
    bool known = true;
    u32 held;
    for (const s32 y : {-around, around})
        for (const s32 z : {-around, around})
            for (const s32 x : {-around, around})
                known &= hold({cell[0] + x, cell[1] + y, cell[2] + z}, true, held) != Found::Unknown;
    if (!known)
        return Found::Unknown;

    float nearest = FLT_MAX;
    for (s32 y = -1; y <= 1; ++y)
        for (s32 z = -1; z <= 1; ++z)
            for (s32 x = -1; x <= 1; ++x)
                for (u32 facing = 0; facing < Surfel::Facings; ++facing)
                {
                    Node there;
                    if (surfel_at({cell[0] + x, cell[1] + y, cell[2] + z}, facing, false, there) != Found::Yes)
                        continue;
                    const Surfel& surfel = surfel_of(there);
                    const float turned = 1.f - surfel.normal.dotproduct(place.up);
                    const float off = surfel.position.distance_to_sqr(place.position) + turned * _sqr(m_space->grid().cell);
                    if (off < nearest)
                    {
                        nearest = off;
                        node = there;
                    }
                }
    if (nearest != FLT_MAX)
        return Found::Yes;
    const u32 ground = upright ? ground_at(place.position, g_surface_work->in_the_air) : SurfaceFloor::None;
    node = Ground | ground;
    return ground != SurfaceFloor::None ? Found::Yes : Found::No;
}

Outcome SurfaceSearch::find_ends()
{
    const Found from = settle(m_from, m_start), to = settle(m_to, m_goal);
    if (from == Found::Unknown || to == Found::Unknown)
        return Outcome::More;
    if (from == Found::No || to == Found::No || !(m_goal & Ground ? m_floor->is_open(m_goal & ~Ground) : below(m_goal).open))
        return Outcome::NoWay;
    start();
    return Outcome::Open;
}

void SurfaceSearch::start()
{
    m_stage = Stage::Nodes;
    m_steps.clear();
    m_places.clear();
    m_open.clear();
    m_unfinished.reset();
    m_steps.push_back({.position = m_from.position, .node = m_start});
    m_places.emplace(m_start, 0);
    m_open.push_back({0.f, 0});
}

Outcome SurfaceSearch::search()
{
    while (m_looked < g_surface_work->looked_in_frame)
    {
        if (m_unfinished)
        {
            if (!enter_next(*m_unfinished))
                return Outcome::More;
            m_unfinished.reset();
        }
        if (m_open.empty() || m_steps.size() > g_surface_work->nodes)
        {
            // The ground does not lead there: now over anything that stands on it.
            if (m_wide)
                return Outcome::NoWay;
            m_wide = true;
            start();
            continue;
        }
        const Open best = m_open.front();
        std::ranges::pop_heap(m_open, std::ranges::greater{}, &Open::total);
        m_open.pop_back();
        Step& step = m_steps[best.step];
        // A step a better way was found to is there twice.
        if (step.done || step.total != best.total)
            continue;
        if (step.node == m_goal)
        {
            step.position = m_to.position;
            draw(best.step);
            return Outcome::Found;
        }
        step.done = true;
        m_unfinished = best.step;
    }
    return Outcome::More;
}

bool SurfaceSearch::enter_next(const u32 step)
{
    if (m_steps[step].node & Ground)
        return enter_from_ground(step);
    const bool around = enter_from_surface(step), under = enter_below(step);
    return around && under;
}

bool SurfaceSearch::enter_from_ground(const u32 step)
{
    const u32 ground = m_steps[step].node & ~Ground;
    const Fvector place = m_steps[step].position;
    for (const u32 next : m_floor->neighbours(ground))
    {
        ++m_looked;
        if (next == SurfaceFloor::None || !m_floor->is_open(next))
            continue;
        const Fvector there = m_floor->place_of(next);
        enter(step, Ground | next, there, place.distance_to(there), By::Ground);
    }
    if (!m_wide && m_held.empty())
        return true;

    // The surfels on the node.
    const Fvector middle = m_floor->place_of(ground);
    const Fvector half{m_floor->cell() / 2.f, g_surface_work->about_height, m_floor->cell() / 2.f};
    const SurfaceCell low = m_space->grid().cell_of(middle - half), high = m_space->grid().cell_of(middle + half);
    bool known = true;
    for (s32 y = low[1]; y <= high[1]; ++y)
        for (s32 z = low[2]; z <= high[2]; ++z)
            for (s32 x = low[0]; x <= high[0]; ++x)
            {
                ++m_looked;
                Node surfel;
                const Found found = surfel_at({x, y, z}, Surfel::Up, m_wide, surfel);
                known &= found != Found::Unknown;
                if (found != Found::Yes)
                    continue;
                const Below there = below(surfel);
                if (!there.stands || !there.open || there.node != ground || !is_rim(surfel))
                    continue;
                const Fvector& position = surfel_of(surfel).position;
                enter(step, surfel, position, place.distance_to(position), By::Ground);
            }
    return known;
}

bool SurfaceSearch::is_rim(const Node node)
{
    const Surfel& surfel = surfel_of(node);
    for (const SurfaceLink link : m_held[node >> 16].surfaces->links_of(surfel))
    {
        ++m_looked;
        if (link.bent || SurfaceTile::target_of(surfel, link).facing != Surfel::Up)
            return true;
        if (Node next; follow(node, link, false, next) == Found::Yes && !below(next).stands)
            return true;
    }
    return false;
}

bool SurfaceSearch::enter_from_surface(const u32 step)
{
    const Node node = m_steps[step].node;
    const Fvector place = m_steps[step].position;
    const Surfel& surfel = surfel_of(node);
    const Below here = below(node);
    if (here.stands && here.open)
    {
        const Fvector there = m_floor->place_of(here.node);
        enter(step, Ground | here.node, there, place.distance_to(there), By::Ground);
    }

    bool known = true;
    const SurfaceTile& surfaces = *m_held[node >> 16].surfaces;
    for (const SurfaceLink link : surfaces.links_of(surfel))
    {
        ++m_looked;
        Node next;
        const Found found = follow(node, link, true, next);
        known &= found != Found::Unknown;
        if (found != Found::Yes)
            continue;
        // The ground is gone over by its own graph.
        const Below there = below(next);
        if (!there.open || (!link.bent && here.stands && there.stands))
            continue;
        const Surfel& to = surfel_of(next);
        const float turned = 1.f - surfel.normal.dotproduct(to.normal);
        const float way = place.distance_to(to.position) * (worth(surfel) + worth(to)) / 2.f;
        enter(step, next, to.position, way + m_taste.edge * turned, By::Link);
    }
    return known;
}

// It lets go and falls.
bool SurfaceSearch::enter_below(const u32 step)
{
    const Surfel& surfel = surfel_of(m_steps[step].node);
    const float radius = m_space->radius();
    if (surfel.fall < 0.f || surfel.fall > m_taste.drop + radius)
        return true;
    Fvector landing = surfel.position + surfel.normal * radius;
    landing.y -= surfel.fall;
    const float cost = g_surface_work->lets_go + surfel.fall * g_surface_work->fall;
    if (const u32 ground = ground_at(landing, g_surface_work->about_height); ground != SurfaceFloor::None)
    {
        if (m_floor->is_open(ground))
            enter(step, Ground | ground, landing, cost, By::Fall);
        return true;
    }

    bool known = true;
    const SurfaceCell cell = m_space->grid().cell_of(landing);
    for (const s32 aside : {0, -1, 1})
    {
        Node next;
        const Found found = surfel_at({cell[0], cell[1] + aside, cell[2]}, Surfel::Up, true, next);
        known &= found != Found::Unknown;
        if (found != Found::Yes || surfel_of(next).position.distance_to(landing) > m_space->grid().cell)
            continue;
        if (below(next).open)
            enter(step, next, landing, cost, By::Fall);
        break;
    }
    return known;
}

void SurfaceSearch::enter(const u32 from, const Node node, const Fvector& position, const float way, const By by)
{
    const float cost = m_steps[from].cost + way;
    const Step step{position, node, from, cost, cost + m_greed * position.distance_to(m_to.position), by, false};
    const auto [found, is_new] = m_places.try_emplace(node, u32(m_steps.size()));
    if (is_new)
        m_steps.push_back(step);
    else if (Step& known = m_steps[found->second]; !known.done && cost < known.cost)
        known = step;
    else
        return;
    m_open.push_back({step.total, found->second});
    std::ranges::push_heap(m_open, std::ranges::greater{}, &Open::total);
}

float SurfaceSearch::worth(const Surfel& surfel) const
{
    const float steepest = g_surface_work->steepest;
    return surfel.normal.y > steepest ? 1.f : surfel.normal.y < -steepest ? m_taste.ceiling : m_taste.wall;
}

// ---- The line ----

// Of two points at one place there is one, unless the body turns there.
void SurfaceSearch::put(const PathPoint& point)
{
    if (!m_line.empty() && m_line.back().position.similar(point.position) && m_line.back().up.similar(point.up))
        m_line.back() = point;
    else
        m_line.push_back(point);
}

void SurfaceSearch::draw(const u32 goal)
{
    xr_vector<u32> way;
    for (u32 step = goal; step; step = m_steps[step].from)
        way.push_back(step);
    way.push_back(0);
    std::ranges::reverse(way);

    m_line.clear();
    put(m_from.position, m_from.up, m_start, Locomotion::Walk);
    for (size_t at = 0; at + 1 < way.size();)
    {
        const Step& next = m_steps[way[at + 1]];
        switch (next.by)
        {
        case By::Ground: at = draw_ground(way, at); break;
        case By::Link: at = draw_surface(way, at); break;
        case By::Fall:
            put(next.position, Upright, next.node, Locomotion::Forced);
            ++at;
            break;
        }
    }
    if (way.size() == 1)
        put(m_to.position, m_to.up, m_goal, m_goal & Ground ? Locomotion::Walk : Locomotion::Surface);
}

size_t SurfaceSearch::draw_ground(const std::span<const u32> way, size_t at)
{
    size_t last = at + 1;
    while (last + 1 < way.size() && m_steps[way[last + 1]].by == By::Ground)
        ++last;

    xr_vector<PathPoint> piece, longer;
    while (at < last)
    {
        const Step& from = m_steps[way[at]];
        size_t next = at;
        for (size_t to = at + 1; to <= std::min(last, at + g_surface_line->longest_piece); ++to)
        {
            const Step& there = m_steps[way[to]];
            longer.clear();
            if (!m_floor->go_straight(floor_of(from.node), from.position, floor_of(there.node), there.position, longer))
                break;
            piece.swap(longer);
            next = to;
        }
        if (next != at)
            std::ranges::for_each(piece, [this](const PathPoint& point) { put(point); });
        else
        {
            // The two lie next to each other.
            const Step& there = m_steps[way[++next]];
            put(there.position, Upright, there.node, Locomotion::Walk);
        }
        at = next;
    }
    return last;
}

size_t SurfaceSearch::draw_surface(const std::span<const u32> way, size_t at)
{
    size_t last = at + 1;
    while (last + 1 < way.size() && m_steps[way[last + 1]].by == By::Link)
        ++last;

    while (at < last)
    {
        const Node from = m_steps[way[at]].node;
        size_t next = at + 1;
        const Node beside = m_steps[way[next]].node;
        if (const Fvector* bend = bend_between(from, beside))
        {
            // Over the edge the body leans out between the ways to it and on from it, and between the two surfaces where one
            // of them begins at the edge.
            const Surfel &before = surfel_of(from), &after = surfel_of(beside);
            const Fvector there = *bend - before.position, back = *bend - after.position;
            Fvector out = before.normal + after.normal;
            if (std::min(there.magnitude(), back.magnitude()) > g_surface_line->at_edge * m_space->radius() ||
                out.magnitude() < EPS_L)
                out = Fvector(there).normalize_safe() + Fvector(back).normalize_safe();
            put(*bend, out.normalize_safe(), from, Locomotion::Surface);
        }
        else
            while (next < std::min(last, at + g_surface_line->longest_piece) && leads_straight(from, m_steps[way[next + 1]].node))
                ++next;

        const Step& there = m_steps[way[next]];
        put(there.position, surfel_of(there.node).normal, there.node,
            below(there.node).stands ? Locomotion::Walk : Locomotion::Surface);
        at = next;
    }
    return last;
}

const Fvector* SurfaceSearch::bend_between(const Node from, const Node to)
{
    const Surfel& surfel = surfel_of(from);
    const SurfaceTile& surfaces = *m_held[from >> 16].surfaces;
    const std::span<const SurfaceLink> links = surfaces.links_of(surfel);
    for (u32 i = 0; i < links.size(); ++i)
        if (Node next; links[i].bent && follow(from, links[i], false, next) == Found::Yes && next == to)
            return &surfaces.bend_of(surfel, i);
    return nullptr;
}

// Whether the straight line between two surfels keeps to one even surface: from cell to cell next to it there are surfels
// that link straight to each other and to all around them, so nothing thin stands between them on the line.
bool SurfaceSearch::leads_straight(const Node from, const Node to)
{
    constexpr u32 all_around = 8;
    const float cell = m_space->grid().cell;
    const float even = g_surface_line->even, aside_most = g_surface_line->aside * cell, deepest = g_surface_line->deep * cell;
    const Surfel &begin = surfel_of(from), &end = surfel_of(to);
    const Fvector way = end.position - begin.position;
    const float length = way.magnitude();
    if (length < EPS_L)
        return false;
    const Fvector along = way / length;

    float passed = 0.f;
    for (Node at = from; at != to;)
    {
        Node best = NoNode;
        float least = aside_most, further = passed;
        u32 around = 0;
        const std::span<const SurfaceLink> links = m_held[at >> 16].surfaces->links_of(surfel_of(at));
        for (const SurfaceLink link : links)
        {
            Node next;
            if (link.bent || follow(at, link, false, next) != Found::Yes)
                continue;
            const Surfel& there = surfel_of(next);
            if (there.normal.dotproduct(begin.normal) < even)
                continue;
            ++around;
            const Fvector off = there.position - begin.position;
            const float ahead = off.dotproduct(along);
            if (ahead <= passed || ahead > length + EPS_L)
                continue;
            const Fvector aside = off - along * ahead;
            const float distance = next == to ? 0.f : aside.magnitude();
            if (distance >= least || std::abs(aside.dotproduct(begin.normal)) > deepest)
                continue;
            best = next;
            least = distance;
            further = ahead;
        }
        if (best == NoNode || (at != from && around < all_around))
            return false;
        at = best;
        passed = further;
    }
    return true;
}
} // namespace Nav
