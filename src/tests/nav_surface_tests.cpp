// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The surfaces of a level (xrNav/Surface*.h): where a body can cling, how it gets from one surface to another and the
// ways over them. Some of the levels are made of boxes, the others are the game's.
#include "xrGame/StdAfx.h"

#include "check.h"
#include "level_collision.h"
#include "nav_level.h"

#include "Common/math/BallSweep.h"
#include "xrGame/surface_route.h"
#include "xrNav/SurfaceSearch.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace
{
using Nav::Outcome, Nav::Surfel, Nav::SurfaceCell, Nav::SurfaceLink, Nav::SurfacePlace, Nav::SurfaceSpace, Nav::SurfaceTile,
    Nav::SurfaceTriangle;

constexpr float Crawler = .4f; // the radius of a body
constexpr size_t Roomy = 256u << 20;
constexpr Fvector UpThere{0.f, 1.f, 0.f};
// The surfaces are made with four fifths of a body: what is held to them is a hair thinner.
constexpr float OnLink = .79f;
// Over an edge the body leans before it is there.
constexpr float OnLine = .6f;

using Faces = std::vector<SurfaceTriangle>;
using Source = std::function<Faces(const Fbox&)>;

// Makes what has been asked for. False: nothing has.
bool make_wanted(SurfaceSpace& space, const Source& level)
{
    xr_vector<u32> wanted;
    space.take_wanted(wanted);
    for (const u32 tile : wanted)
        space.adopt(tile, space.make(tile, level(space.box_of(tile))));
    return !wanted.empty();
}

bool is_free(const Source& level, const Fvector& from, const Fvector& to, const float radius)
{
    Fbox around;
    around.invalidate();
    around.modify(from);
    around.modify(to);
    around.grow(radius);
    return std::ranges::none_of(level(around), [&](const SurfaceTriangle& face) { return BallSweep::touches(from, to, radius, face); });
}

// A surfel among all of a space.
struct Spot
{
    u32 tile;
    u32 index;

    bool operator==(const Spot&) const = default;
};

// The graph of some tiles of a space, made here and now.
class Surfaces
{
    const SurfaceSpace& m_space;
    std::map<u32, std::shared_ptr<const SurfaceTile>> m_tiles;

    // The tile a link leads to, and the cell in it.
    std::pair<u32, u32> cell_of(const Spot& from, const SurfaceTile::Target& target) const
    {
        const SurfaceCell first = m_space.first_of(from.tile);
        const SurfaceCell cell{first[0] + target.cell[0], first[1] + target.cell[1], first[2] + target.cell[2]};
        const u32 tile = m_space.tile_at(cell);
        return {tile, tile != SurfaceSpace::None ? SurfaceSpace::cell_in_tile(cell) : 0};
    }

public:
    Surfaces(SurfaceSpace& space, const Source& level, const std::vector<u32>& tiles) : m_space(space)
    {
        for (const u32 tile : tiles)
            space.tile(tile);
        make_wanted(space, level);
        for (const u32 tile : tiles)
            m_tiles[tile] = space.tile(tile);
    }

    size_t size() const { return m_tiles.size(); }
    const Surfel& at(const Spot& spot) const { return m_tiles.at(spot.tile)->surfels()[spot.index]; }
    Fvector middle(const Spot& spot) const { return at(spot).position + at(spot).normal * m_space.radius(); }
    std::span<const SurfaceLink> links(const Spot& spot) const { return m_tiles.at(spot.tile)->links_of(at(spot)); }

    // Where a link leads; nothing when its tile is not among these or has no such surfel.
    std::optional<Spot> follow(const Spot& from, const SurfaceLink link) const
    {
        const SurfaceTile::Target target = SurfaceTile::target_of(at(from), link);
        const auto [tile, cell] = cell_of(from, target);
        const auto there = m_tiles.find(tile);
        const u32 index = there != m_tiles.end() ? there->second->find(cell, target.facing) : SurfaceTile::None;
        return index != SurfaceTile::None ? std::optional(Spot{tile, index}) : std::nullopt;
    }

    template <typename Visit>
    void each(const Visit& visit) const
    {
        for (const auto& [tile, surfaces] : m_tiles)
            for (u32 index = 0; index < surfaces->surfels().size(); ++index)
                visit(Spot{tile, index});
    }

    // The surfel nearest to a place among those that look a way.
    std::optional<Spot> nearest(const Fvector& place, const Fvector& up) const
    {
        std::optional<Spot> result;
        float least = flt_max;
        each([&](const Spot& spot) {
            const float off = at(spot).position.distance_to_sqr(place);
            if (at(spot).normal.dotproduct(up) < .7f || off >= least)
                return;
            least = off;
            result = spot;
        });
        return result;
    }

    // All a body can get to from a surfel.
    std::vector<Spot> reached(const Spot& from) const
    {
        std::map<u32, std::vector<bool>> seen;
        const auto is_new = [&](const Spot& spot) {
            std::vector<bool>& of_tile = seen[spot.tile];
            of_tile.resize(m_tiles.at(spot.tile)->surfels().size());
            return !std::exchange(of_tile[spot.index], true);
        };
        std::vector<Spot> result;
        if (is_new(from))
            result.push_back(from);
        for (size_t next = 0; next < result.size(); ++next)
            for (const SurfaceLink link : links(result[next]))
                if (const std::optional<Spot> there = follow(result[next], link); there && is_new(*there))
                    result.push_back(*there);
        return result;
    }

    std::array<u32, Surfel::Facings> facings(const std::vector<Spot>& spots) const
    {
        std::array<u32, Surfel::Facings> result{};
        for (const Spot& spot : spots)
            ++result[at(spot).facing];
        return result;
    }

    // Every link leads somewhere, is there both ways and leaves the body room. Counts them.
    u32 hold_links(const Source& level, const u32 every, const char* what) const
    {
        u32 count = 0;
        const float radius = OnLink * m_space.radius();
        each([&](const Spot& spot) {
            const std::span<const SurfaceLink> links_here = links(spot);
            for (u32 i = 0; i < links_here.size(); ++i)
            {
                if (count++ % every)
                    continue;
                const std::optional<Spot> there = follow(spot, links_here[i]);
                if (!there)
                {
                    const auto [tile, cell] = cell_of(spot, SurfaceTile::target_of(at(spot), links_here[i]));
                    CHECK(tile == SurfaceSpace::None || !m_tiles.contains(tile), "%s: a link to nothing at %.2f %.2f %.2f", what,
                        VPUSH(at(spot).position));
                    continue;
                }
                const std::span<const SurfaceLink> links_there = links(*there);
                const auto back = std::ranges::find_if(links_there, [&](const SurfaceLink link) { return follow(*there, link) == spot; });
                if (back == links_there.end() || back->bent != links_here[i].bent)
                {
                    CHECK(false, "%s: a link without a way back at %.2f %.2f %.2f", what, VPUSH(at(spot).position));
                    continue;
                }
                const Fvector from = middle(spot), to = middle(*there);
                if (!links_here[i].bent)
                {
                    CHECK(is_free(level, from, to, radius), "%s: no room at %.2f %.2f %.2f", what, VPUSH(at(spot).position));
                    continue;
                }
                const Fvector& bend = m_tiles.at(spot.tile)->bend_of(at(spot), i);
                const Fvector& same = m_tiles.at(there->tile)->bend_of(at(*there), u32(back - links_there.begin()));
                CHECK(bend.similar(same, .01f), "%s: two bends of one link", what);
            }
        });
        return count;
    }
};

// The search as the game goes on with it, frame by frame.
Outcome find_way(SurfaceSpace& space, const Source& level, const Nav::SurfaceFloor& floor, const SurfacePlace& from,
    const SurfacePlace& to, xr_vector<Nav::PathPoint>& line, const Nav::SurfaceTaste& taste = {}, double* const spent = nullptr)
{
    Nav::SurfaceSearch search;
    search.begin(space, floor, taste, from, to);
    Outcome outcome = Outcome::More;
    for (u32 slice = 0; outcome == Outcome::More && slice < 1000; ++slice)
    {
        make_wanted(space, level);
        const tests::Stopwatch watch;
        outcome = search.go_on();
        if (spent)
            *spent += watch.ms();
    }
    line = search.line();
    return outcome;
}

// ---- A level of boxes ----

// The ground of a level of boxes: nodes on the plane y = 0 wherever nothing stands on it.
class BoxedFloor final : public Nav::SurfaceFloor
{
public:
    static constexpr float Side = .7f;
    static constexpr s32 Row = 64;

    std::vector<bool> there = std::vector<bool>(size_t(Row) * Row, true);
    std::vector<bool> open = there;
    bool open_above{true};

    // No nodes there.
    void take(const Fvector& low, const Fvector& high)
    {
        for (u32 node = 0; node < there.size(); ++node)
            if (const Fvector place = place_of(node); place.x > low.x && place.x < high.x && place.z > low.z && place.z < high.z)
                there[node] = false;
    }

    u32 node_under(const Fvector& place) const override
    {
        const s32 x = iFloor(place.x / Side) + Row / 2, z = iFloor(place.z / Side) + Row / 2;
        return node_at(x, z);
    }
    Fvector place_of(const u32 node) const override
    {
        return {(float(node % Row) - Row / 2 + .5f) * Side, 0.f, (float(node / Row) - Row / 2 + .5f) * Side};
    }
    float height(u32, const Fvector&) const override { return 0.f; }
    Neighbours neighbours(const u32 node) const override
    {
        const s32 x = s32(node % Row), z = s32(node / Row);
        return {node_at(x - 1, z), node_at(x, z + 1), node_at(x + 1, z), node_at(x, z - 1)};
    }
    float cell() const override { return Side; }
    bool is_open(const u32 node) const override { return open[node]; }
    bool is_open_above(u32) const override { return open_above; }

    bool go_straight(const u32 from_node, const Fvector& from, const u32 to_node, const Fvector& to,
        xr_vector<Nav::PathPoint>& points) const override
    {
        const s32 pieces = std::max(s32(from.distance_to(to) / .1f), 1);
        u32 at = from_node;
        for (s32 i = 1; i <= pieces; ++i)
        {
            at = node_under(Fvector().lerp(from, to, float(i) / float(pieces)));
            if (at == None || !is_open(at))
                return false;
        }
        points.push_back({to, at, 0});
        return at == to_node;
    }

private:
    u32 node_at(const s32 x, const s32 z) const
    {
        const u32 node = u32(z * Row + x);
        return x >= 0 && x < Row && z >= 0 && z < Row && there[node] ? node : None;
    }
};

struct BoxedLevel
{
    Faces faces;
    BoxedFloor floor;
    SurfaceSpace space;
    const Source level = [this](const Fbox& box) {
        Faces inside;
        for (const SurfaceTriangle& face : faces)
        {
            Fbox bounds;
            bounds.invalidate();
            for (const Fvector& place : face)
                bounds.modify(place);
            if (bounds.intersect(box))
                inside.push_back(face);
        }
        return inside;
    };

    explicit BoxedLevel(const float radius = Crawler, const size_t room = Roomy) : space(all(), radius, room) {}

    static Fbox all()
    {
        Fbox box;
        box.set(-22.f, -1.f, -22.f, 22.f, 12.f, 22.f);
        return box;
    }

    // Its faces look out of it, or into it.
    void box(const Fvector& low, const Fvector& high, const bool inside_out = false)
    {
        const auto corner = [&](const u32 i) {
            return Fvector{i & 1 ? high.x : low.x, i & 2 ? high.y : low.y, i & 4 ? high.z : low.z};
        };
        const Fvector middle = (low + high) * .5f;
        constexpr u32 sides[6][4]{{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}};
        for (const auto& [a, b, c, d] : sides)
        {
            const u32 halves[2][3]{{a, b, c}, {a, c, d}};
            for (const auto& [i, j, k] : halves)
            {
                SurfaceTriangle face{corner(i), corner(j), corner(k)};
                const bool out = Fvector().mknormal(face[0], face[1], face[2]).dotproduct(face[0] - middle) > 0.f;
                if (out == inside_out)
                    std::swap(face[1], face[2]);
                faces.push_back(face);
            }
        }
    }
    void ground()
    {
        constexpr Fvector corners[]{{-22.f, 0.f, -22.f}, {-22.f, 0.f, 22.f}, {22.f, 0.f, 22.f}, {22.f, 0.f, -22.f}};
        faces.push_back({corners[0], corners[1], corners[2]});
        faces.push_back({corners[0], corners[2], corners[3]});
    }
    // What stands on the ground: nobody walks there.
    void building(const Fvector& low, const Fvector& high)
    {
        box(low, high);
        floor.take(low - Fvector{Crawler, 0.f, Crawler}, high + Fvector{Crawler, 0.f, Crawler});
    }

    // All of them.
    Surfaces surfaces()
    {
        constexpr s32 side = SurfaceTile::Side;
        std::vector<u32> tiles;
        for (s32 y = 0; space.tile_at({0, y, 0}) != SurfaceSpace::None; y += side)
            for (s32 z = 0; space.tile_at({0, 0, z}) != SurfaceSpace::None; z += side)
                for (s32 x = 0; space.tile_at({x, 0, 0}) != SurfaceSpace::None; x += side)
                    tiles.push_back(space.tile_at({x, y, z}));
        return Surfaces(space, level, tiles);
    }

    Outcome find(const SurfacePlace& from, const SurfacePlace& to, xr_vector<Nav::PathPoint>& line, const Nav::SurfaceTaste& taste = {})
    {
        return find_way(space, level, floor, from, to, line, taste);
    }
};

// Whether a body gets along what of a line leads over surfaces; the ground is the matter of its nodes.
bool is_way(const Source& level, const xr_vector<Nav::PathPoint>& line, const float radius)
{
    constexpr u32 pieces = 8;
    for (u32 i = 0; i + 1 < line.size(); ++i)
    {
        const Nav::PathPoint &begin = line[i], &end = line[i + 1];
        if (end.mode != Locomotion::Surface)
            continue;
        const auto middle = [&](const u32 piece) {
            const Fvector place = Fvector().lerp(begin.position, end.position, float(piece) / pieces);
            return place + Nav::up_at(line, i, place) * radius;
        };
        for (u32 piece = 0; piece < pieces; ++piece)
            if (!is_free(level, middle(piece), middle(piece + 1), OnLine * radius))
                return false;
    }
    return true;
}

bool goes_by(const xr_vector<Nav::PathPoint>& line, const Locomotion mode)
{
    return std::ranges::any_of(line, [mode](const Nav::PathPoint& point) { return point.mode == mode; });
}

float highest(const xr_vector<Nav::PathPoint>& line)
{
    return line.empty() ? 0.f : std::ranges::max(line, {}, [](const Nav::PathPoint& point) { return point.position.y; }).position.y;
}
} // namespace

TEST(nav_surface, a_ball_touches_what_it_comes_near)
{
    tests::Random random{31};
    const auto place = [&] { return Fvector{random(-2.f, 2.f), random(-2.f, 2.f), random(-2.f, 2.f)}; };
    constexpr u32 pieces = 80;
    for (u32 i = 0; i < 400; ++i)
    {
        const SurfaceTriangle face{place(), place(), place()};
        const Fvector from = place(), to = i % 8 ? place() : from;
        const float radius = random(.05f, 1.f);

        float nearest = flt_max;
        for (u32 b = 0; b <= pieces; ++b)
            for (u32 c = 0; b + c <= pieces; ++c)
            {
                const Fvector on = face[0] + (face[1] - face[0]) * (float(b) / pieces) + (face[2] - face[0]) * (float(c) / pieces);
                nearest = std::min(nearest, on.distance_to(from));
            }
        const float exact = _sqrt(BallSweep::distance_sqr(from, face));
        CHECK(exact < nearest + 1e-3f && exact > nearest - .1f, "%f, %f", exact, nearest);

        float along = flt_max;
        for (u32 piece = 0; piece <= pieces; ++piece)
            along = std::min(along, _sqrt(BallSweep::distance_sqr(Fvector().lerp(from, to, float(piece) / pieces), face)));
        const bool touches = BallSweep::touches(from, to, radius, face);
        CHECK(touches ? along < radius + .05f : along > radius - 1e-3f, "%f of %f", along, radius);
        CHECK(!BallSweep::crossing(from, to - from, face) || along < .05f);
    }
}

TEST(nav_surface, a_room_is_one_surface)
{
    BoxedLevel room;
    room.box({-3.1f, 0.2f, -3.3f}, {3.4f, 4.3f, 3.2f}, true);
    const Surfaces surfaces = room.surfaces();
    const std::optional<Spot> floor = surfaces.nearest({0.f, .2f, 0.f}, UpThere);
    CHECK(floor.has_value());
    if (!floor)
        return;
    const std::vector<Spot> reached = surfaces.reached(*floor);
    const auto facings = surfaces.facings(reached);
    CHECK(std::ranges::min(facings) > 20, "%u %u %u %u %u %u", facings[0], facings[1], facings[2], facings[3], facings[4], facings[5]);
    CHECK(facings[2] > 50 && facings[3] > 50, "the floor %u and the ceiling %u", facings[2], facings[3]);
    for (const Spot& spot : reached)
    {
        const Fvector middle = surfaces.middle(spot);
        CHECK(middle.x > -2.8f && middle.x < 3.1f && middle.y > .5f && middle.y < 4.f && middle.z > -3.f && middle.z < 2.9f,
            "outside at %.2f %.2f %.2f", VPUSH(middle));
        CHECK_NEAR(surfaces.at(spot).normal.magnitude(), 1.f, 1e-3f);
    }
    CHECK(surfaces.hold_links(room.level, 1, "a room") > 1000);
}

TEST(nav_surface, a_house_is_climbed_to_its_roof)
{
    BoxedLevel town;
    town.ground();
    town.building({-3.2f, 0.f, -2.9f}, {3.1f, 5.3f, 3.3f});
    const Surfaces surfaces = town.surfaces();
    const std::optional<Spot> ground = surfaces.nearest({10.f, 0.f, 0.f}, UpThere);
    CHECK(ground.has_value());
    if (!ground)
        return;
    const std::vector<Spot> reached = surfaces.reached(*ground);
    std::array<u32, Surfel::Facings> of_house{};
    for (const Spot& spot : reached)
    {
        const Fvector& place = surfaces.at(spot).position;
        CHECK(place.x < -3.1f || place.x > 3.f || place.z < -2.8f || place.z > 3.2f || place.y > 5.2f, "inside at %.2f %.2f %.2f",
            VPUSH(place));
        if (place.x > -3.3f && place.x < 3.2f && place.z > -3.f && place.z < 3.4f && place.y > .1f)
            ++of_house[surfaces.at(spot).facing];
        const Fvector& normal = surfaces.at(spot).normal;
        CHECK(town.space.holds(place, normal), "nothing holds at %.2f %.2f %.2f", VPUSH(place));
        CHECK(!town.space.holds(place + normal * town.space.grid().cell, normal), "over %.2f %.2f %.2f", VPUSH(place));
        CHECK(!town.space.holds(place, normal * -1.f), "from below at %.2f %.2f %.2f", VPUSH(place));
    }
    for (const u32 wall : {0, 1, 4, 5})
        CHECK(of_house[wall] > 30, "%u on the wall %u", of_house[wall], wall);
    CHECK(of_house[Surfel::Up] > 40, "%u on the roof", of_house[Surfel::Up]);
    CHECK(surfaces.hold_links(town.level, 1, "a house") > 1000);
}

// A wall of the game may be a sheet: two faces back to back.
TEST(nav_surface, a_sheet_is_gone_round)
{
    BoxedLevel yard;
    yard.ground();
    const Fvector corners[]{{0.f, 0.f, -4.1f}, {0.f, 3.2f, -4.1f}, {0.f, 3.2f, 4.2f}, {0.f, 0.f, 4.2f}};
    constexpr u32 sheet[][3]{{0, 1, 2}, {0, 2, 3}, {0, 2, 1}, {0, 3, 2}};
    for (const auto& [a, b, c] : sheet)
        yard.faces.push_back({corners[a], corners[b], corners[c]});
    const Surfaces surfaces = yard.surfaces();
    const std::optional<Spot> one = surfaces.nearest({0.f, 1.5f, 0.f}, {1.f, 0.f, 0.f}), other = surfaces.nearest({0.f, 1.5f, 0.f}, {-1.f, 0.f, 0.f});
    CHECK(one && other);
    if (!one || !other)
        return;
    CHECK(std::ranges::contains(surfaces.reached(*one), *other));
    u32 round = 0;
    surfaces.each([&](const Spot& spot) {
        for (const SurfaceLink link : surfaces.links(spot))
            if (const std::optional<Spot> there = surfaces.follow(spot, link); there && surfaces.at(spot).facing == 0 && surfaces.at(*there).facing == 1)
            {
                ++round;
                CHECK(link.bent, "through the sheet at %.2f %.2f %.2f", VPUSH(surfaces.at(spot).position));
            }
    });
    CHECK(round > 5, "%u", round);
    surfaces.hold_links(yard.level, 1, "a sheet");
}

TEST(nav_surface, a_step_is_stepped_on)
{
    BoxedLevel yard;
    yard.ground();
    yard.box({-2.1f, 0.f, -2.2f}, {2.2f, .45f, 2.3f});
    const Surfaces surfaces = yard.surfaces();
    const std::optional<Spot> top = surfaces.nearest({0.f, .45f, 0.f}, UpThere), ground = surfaces.nearest({8.f, 0.f, 0.f}, UpThere);
    CHECK(top && ground);
    if (!top || !ground)
        return;
    CHECK(surfaces.at(*top).position.y > .4f);
    CHECK(std::ranges::contains(surfaces.reached(*ground), *top));
    surfaces.hold_links(yard.level, 1, "a step");
}

TEST(nav_surface, a_gap_lets_the_thin_through)
{
    constexpr float gap = .3f; // from the middle to either side
    const auto between = [](const float radius) {
        BoxedLevel yard(radius);
        yard.ground();
        yard.box({-6.f, 0.f, -gap - 4.f}, {6.f, 6.f, -gap});
        yard.box({-6.f, 0.f, gap}, {6.f, 6.f, gap + 4.f});
        const Surfaces surfaces = yard.surfaces();
        u32 count = 0;
        surfaces.each([&](const Spot& spot) {
            const Fvector& place = surfaces.at(spot).position;
            count += _abs(place.x) < 5.f && _abs(place.z) < gap + .01f && place.y > .1f && place.y < 5.f;
        });
        return count;
    };
    CHECK(between(.25f) > 20, "%u", between(.25f));
    CHECK(between(.6f) == 0, "%u", between(.6f));
}

// What lies on a border is looked at from both its sides.
TEST(nav_surface, tiles_agree_on_their_borders)
{
    BoxedLevel town;
    town.ground();
    tests::Random random{32};
    for (u32 i = 0; i < 60; ++i)
    {
        const Fvector low{random(-20.f, 17.f), random(-.5f, 3.f), random(-20.f, 17.f)};
        town.box(low, low + Fvector{random(.4f, 6.f), random(.3f, 6.f), random(.4f, 6.f)});
    }
    const Surfaces surfaces = town.surfaces();
    CHECK(surfaces.size() > 3);
    u32 across = 0;
    surfaces.each([&](const Spot& spot) {
        for (const SurfaceLink link : surfaces.links(spot))
            if (const std::optional<Spot> there = surfaces.follow(spot, link))
                across += there->tile != spot.tile;
    });
    CHECK(across > 100, "%u", across);
    surfaces.hold_links(town.level, 3, "a town");
}

TEST(nav_surface, a_surfel_knows_what_is_under_it)
{
    BoxedLevel yard;
    yard.ground();
    yard.box({-3.f, 4.f, -3.f}, {3.f, 5.f, 3.f}); // a slab in the air
    yard.box({8.f, 9.f, -3.f}, {14.f, 10.f, 3.f}); // and one too high
    const Surfaces surfaces = yard.surfaces();
    const Fvector down{0.f, -1.f, 0.f};
    const std::optional<Spot> low = surfaces.nearest({0.f, 4.f, 0.f}, down), high = surfaces.nearest({11.f, 9.f, 0.f}, down);
    CHECK(low && high);
    if (!low || !high)
        return;
    CHECK_NEAR(surfaces.at(*low).fall, 4.f - Crawler, .01f);
    CHECK(surfaces.at(*high).fall < 0.f, "%f", surfaces.at(*high).fall);
    const std::optional<Spot> ground = surfaces.nearest({15.f, 0.f, 15.f}, UpThere);
    CHECK(ground && surfaces.at(*ground).fall < 0.f, "what stands does not fall");
}

TEST(nav_surface, the_ground_is_gone_over_first)
{
    BoxedLevel town;
    town.ground();
    town.building({-3.2f, 0.f, -2.9f}, {3.1f, 5.3f, 3.3f});
    xr_vector<Nav::PathPoint> line;
    CHECK(town.find({{-9.f, 0.f, 0.f}}, {{9.f, 0.f, 0.f}}, line) == Outcome::Found);
    CHECK(line.size() > 2 && !goes_by(line, Locomotion::Surface) && highest(line) < .1f, "%zu points", line.size());
    CHECK(town.space.known() == 0, "nobody has looked at a wall: %u", town.space.known());

    // Who would rather climb does.
    CHECK(town.find({{-9.f, 0.f, 0.f}}, {{9.f, 0.f, 0.f}}, line, {.wall = .3f, .ceiling = .3f, .edge = 0.f, .by_choice = true}) == Outcome::Found);
    CHECK(goes_by(line, Locomotion::Surface) && is_way(town.level, line, Crawler));
}

TEST(nav_surface, a_way_leads_onto_a_roof_and_back)
{
    BoxedLevel town;
    town.ground();
    town.building({-3.2f, 0.f, -2.9f}, {3.1f, 5.3f, 3.3f});
    const SurfacePlace street{{-9.f, 0.f, 1.f}}, roof{{.2f, 5.3f, .3f}};
    for (const bool up : {true, false})
    {
        const SurfacePlace &from = up ? street : roof, &to = up ? roof : street;
        xr_vector<Nav::PathPoint> line;
        CHECK(town.find(from, to, line, {.drop = 0.f}) == Outcome::Found);
        if (line.size() < 4)
        {
            CHECK(false, "%zu points", line.size());
            continue;
        }
        CHECK(line.front().position.similar(from.position) && line.back().position.similar(to.position));
        CHECK(goes_by(line, Locomotion::Surface) && !goes_by(line, Locomotion::Forced));
        CHECK(std::ranges::any_of(line, [](const Nav::PathPoint& point) { return _abs(point.up.y) < .1f; }), "nobody was on the wall");
        CHECK(is_way(town.level, line, Crawler));
        for (const Nav::PathPoint& point : line)
            CHECK_NEAR(point.up.magnitude(), 1.f, 1e-3f);
        CHECK(line.size() < 40, "as few points as the surfaces allow: %zu", line.size());
    }
}

TEST(nav_surface, a_wall_across_the_ground_is_climbed)
{
    BoxedLevel town;
    town.ground();
    town.building({-.25f, 0.f, -22.4f}, {.25f, 3.f, 22.4f});
    xr_vector<Nav::PathPoint> line;
    CHECK(town.find({{-6.f, 0.f, 0.f}}, {{6.f, 0.f, 0.f}}, line) == Outcome::Found);
    CHECK(highest(line) > 2.9f && is_way(town.level, line, Crawler), "%f", highest(line));

    // Nobody goes where the creature may not be.
    town.floor.open_above = false;
    CHECK(town.find({{-6.f, 0.f, 0.f}}, {{6.f, 0.f, 0.f}}, line) == Outcome::NoWay);
    town.floor.open_above = true;
    std::ranges::fill(town.floor.open, false);
    CHECK(town.find({{-6.f, 0.f, 0.f}}, {{6.f, 0.f, 0.f}}, line) == Outcome::NoWay);
}

TEST(nav_surface, no_way_leads_into_a_closed_room)
{
    BoxedLevel town;
    town.ground();
    town.building({-4.f, 0.f, -4.f}, {4.f, 5.f, 4.f});
    town.box({-3.f, 1.f, -3.f}, {3.f, 4.f, 3.f}, true);
    xr_vector<Nav::PathPoint> line;
    CHECK(town.find({{-9.f, 0.f, 0.f}}, {{0.f, 1.f, 0.f}}, line) == Outcome::NoWay);
    CHECK(town.find({{0.f, 1.f, 0.f}}, {{0.f, 4.f, 0.f}, {0.f, -1.f, 0.f}}, line) == Outcome::Found, "but one leads round it");
    CHECK(is_way(town.level, line, Crawler));
}

TEST(nav_surface, from_a_ceiling_it_falls)
{
    BoxedLevel town;
    town.ground();
    town.box({-5.f, 3.5f, -5.f}, {5.f, 4.f, 5.f}); // a roof on nothing
    const SurfacePlace ceiling{{0.f, 3.5f, 0.f}, {0.f, -1.f, 0.f}}, ground{{0.f, 0.f, 0.f}};
    xr_vector<Nav::PathPoint> line;
    CHECK(town.find(ceiling, ground, line) == Outcome::Found);
    CHECK(goes_by(line, Locomotion::Forced) && line.back().position.similar(ground.position));
    CHECK(town.find(ceiling, ground, line, {.drop = 2.f}) == Outcome::NoWay, "that is too deep");
    CHECK(town.find(ground, ceiling, line) == Outcome::NoWay, "nobody falls upwards");
}

TEST(nav_surface, changed_ground_is_looked_at_again)
{
    BoxedLevel town;
    town.ground();
    const size_t before = town.faces.size();
    town.building({-.25f, 0.f, -22.4f}, {.25f, 3.f, 22.4f});
    const SurfacePlace from{{-6.f, 0.f, 0.f}}, to{{0.f, 3.f, 0.f}};
    xr_vector<Nav::PathPoint> line;
    CHECK(town.find(from, to, line) == Outcome::Found);
    const u32 changes = town.space.changes();

    town.faces.resize(before);
    town.box({-.25f, 0.f, -22.4f}, {.25f, 1.5f, 22.4f});
    Fbox changed;
    changed.set(-.25f, 0.f, -22.4f, .25f, 3.f, 22.4f);
    town.space.changed(changed);
    CHECK(town.space.changes() == changes, "nothing is another until it is made");
    CHECK(make_wanted(town.space, town.level) && town.space.changes() > changes);
    CHECK(town.find(from, to, line) == Outcome::NoWay, "the top is no more");
    CHECK(town.find(from, {{0.f, 1.5f, 0.f}}, line) == Outcome::Found);
}

TEST(nav_surface, what_nobody_looks_at_goes)
{
    BoxedLevel town(Crawler, 1);
    town.ground();
    town.building({-3.2f, 0.f, -2.9f}, {3.1f, 5.3f, 3.3f});
    const u32 first = town.space.tile_at({0, 0, 0}), second = town.space.tile_at({SurfaceTile::Side, 0, 0});
    town.space.tile(first);
    make_wanted(town.space, town.level);
    const std::shared_ptr<const SurfaceTile> held = town.space.tile(first);
    CHECK(held && town.space.known() == 1);
    town.space.tile(second);
    make_wanted(town.space, town.level);
    CHECK(town.space.known() == 1 && town.space.tile(second) && town.space.memory() == town.space.tile(second)->memory());
    CHECK(held && !held->surfels().empty(), "who holds it keeps it");
    // A way needs more than there is room for: it is found all the same.
    xr_vector<Nav::PathPoint> line;
    CHECK(town.find({{-9.f, 0.f, 1.f}}, {{.2f, 5.3f, .3f}}, line) == Outcome::Found);
}

// ---- The levels of the game ----

namespace
{
constexpr const char* CrawledLevels[]{"l01_escape", "l05_bar", "l03u_agr_underground", "zaton"};

struct GameLevel
{
    tests::LevelCollision collision;
    std::unique_ptr<SurfaceSpace> space;
    const Source level = [this](const Fbox& box) {
        Fvector centre, half;
        box.getcenter(centre);
        box.getradius(half);
        CDB::COLLIDER around;
        around.box_query(0, &collision.model, centre, half);
        Faces faces;
        for (const CDB::RESULT& face : *around.r_get())
        {
            // As LevelFaces reads them for who goes through water.
            const u32 material = collision.flags_of(face.material);
            if (!(material & (SGameMtl::flPassable | SGameMtl::flLiquid | SGameMtl::flActorObstacle)))
                faces.push_back({face.verts[0], face.verts[1], face.verts[2]});
        }
        return faces;
    };

    bool load(const char* name, const tests::LevelMaterials& materials)
    {
        if (!collision.load(name, materials))
            return false;
        space = std::make_unique<SurfaceSpace>(collision.bounds, Crawler, Roomy);
        return true;
    }
};
} // namespace

// On the levels of the game a body gets from the ground onto the walls and what is over them, and has room wherever the
// graph and a way say so.
TEST(nav_surface, the_levels_of_the_game_are_climbed)
{
    if (!tests::mount_game())
        return;
    tests::LevelMaterials materials;
    if (!materials.load())
        return tests::skip("the game has no materials");
    for (const char* name : CrawledLevels)
    {
        GameLevel game;
        nav::Level* level = nav::open_level(name);
        if (!level || !game.load(name, materials))
            continue;
        const CLevelGraph& graph = level->graph();
        const CCrawlerFloor floor(nullptr);
        tests::Random random{33};

        // Some places people walk, with all that is round them.
        constexpr u32 places = 6;
        std::vector<u32> nodes, tiles;
        while (nodes.size() < places)
        {
            nodes.push_back(random.below(graph.header().vertex_count()));
            const u32 tile = game.space->tile_at(game.space->grid().cell_of(graph.vertex_position(nodes.back())));
            CHECK(tile != SurfaceSpace::None, "%s: a node of the AI map off the level", name);
            if (tile != SurfaceSpace::None)
                tiles.push_back(tile);
        }
        const tests::Stopwatch making;
        const Surfaces surfaces(*game.space, game.level, tiles);
        const double tile_ms = making.ms() / std::max(game.space->known(), 1u);
        const size_t tile_memory = game.space->memory() / std::max(game.space->known(), 1u);
        const u32 links = surfaces.hold_links(game.level, 11, name);

        // The surfels that stand on the ground of the AI map, and all it leads to from there.
        u32 standing = 0, off_ground = 0, asked = 0, found = 0;
        std::array<u32, Surfel::Facings> climbed{};
        std::vector<Spot> above;
        std::map<u32, std::vector<bool>> seen;
        surfaces.each([&](const Spot& spot) {
            const Surfel& surfel = surfaces.at(spot);
            const u32 node = floor.node_under(surfaces.middle(spot));
            if (surfel.normal.y < .7f || node == CCrawlerFloor::None || _abs(floor.height(node, surfel.position) - surfel.position.y) > .3f)
                return;
            ++standing;
            if (std::vector<bool>& of_tile = seen[spot.tile]; spot.index < of_tile.size() && of_tile[spot.index])
                return;
            for (const Spot& there : surfaces.reached(spot))
            {
                std::vector<bool>& of_tile = seen[there.tile];
                of_tile.resize(std::max(of_tile.size(), size_t(there.index) + 1));
                if (std::exchange(of_tile[there.index], true))
                    continue;
                ++climbed[surfaces.at(there).facing];
                if (surfaces.at(there).normal.y < .7f && ++off_ground % 97 == 0)
                    above.push_back(there);
            }
        });
        CHECK(standing > 500, "%s: %u surfels on the ground", name, standing);
        CHECK(off_ground > 500, "%s: %u surfels off it", name, off_ground);

        // The ways from the ground up there.
        double searching = 0.;
        size_t points = 0;
        xr_vector<Nav::PathPoint> line;
        for (const Spot& spot : above)
        {
            if (asked == 40)
                break;
            const Surfel surfel = surfaces.at(spot);
            const u32 node = nodes[asked % places];
            if (graph.vertex_position(node).distance_to(surfel.position) > 60.f)
                continue;
            ++asked;
            if (find_way(*game.space, game.level, floor, {graph.vertex_position(node)}, {surfel.position, surfel.normal}, line, {}, &searching) !=
                Outcome::Found)
                continue;
            ++found;
            points += line.size();
            CHECK(is_way(game.level, line, Crawler), "%s: no room on the way to %.2f %.2f %.2f", name, VPUSH(surfel.position));
        }
        CHECK(!asked || found, "%s: none of %u ways up was found", name, asked);
        printf("        %s: a tile in %.1f ms, %zu KB; %u links; %u surfels on the ground; reached from there %u up, %u down, %u on walls;"
               " %u of %u ways up found, %.2f ms and %zu points each\n",
            name, tile_ms, tile_memory >> 10, links, standing, climbed[Surfel::Up], climbed[Surfel::Up + 1],
            climbed[0] + climbed[1] + climbed[4] + climbed[5], found, asked, asked ? searching / asked : 0., found ? points / found : 0);
    }
}
