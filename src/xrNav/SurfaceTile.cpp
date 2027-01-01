// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "SurfaceTile.h"

#include "Common/math/BallSweep.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <utility>

namespace Nav
{
namespace
{
// In cells: how far around a tile surfels are looked for, that their links may lead there.
constexpr s32 Apron = 2;
constexpr s32 Wide = SurfaceTile::Side + 2 * Apron;
// By the cosine between two normals: the planes meet nowhere.
constexpr float AboutParallel = .9995f;
// Metres off a surface at which a ray away from it begins, and two surfaces that near are one.
constexpr float Skin = 2e-3f;
constexpr u32 Halvings = 5;

// configs\engine\climb_surfaces.ltx.
struct SurfaceJoining
{
    float flat, sheet, longest, edge_farthest, slack, edge_over, bears_within, gap_within, step_least;

    void Read(const Tuning::Section& in)
    {
        in(flat, "flat", -1.f, 1.f);
        in(sheet, "sheet", -1.f, 1.f);
        in(longest, "longest");
        in(edge_farthest, "edge_farthest");
        in(slack, "slack");
        in(edge_over, "edge_over");
        in(bears_within, "bears_within");
        in(gap_within, "gap_within");
        in(step_least, "step_least");
    }
};
const Tuning::Table<SurfaceJoining> g_surface_joining{"engine_climb_surfaces_links"};

u32 main_axis(const Fvector& normal)
{
    const float x = std::abs(normal.x), y = std::abs(normal.y), z = std::abs(normal.z);
    return y >= x && y >= z ? 1 : x >= z ? 0 : 2;
}

// The triangles around a tile in the cubes they go through.
class FaceCubes
{
public:
    struct Face
    {
        SurfaceTriangle corners;
        Fvector normal;
    };

    struct Meeting
    {
        float distance;
        bool front; // the ray comes from the side the face looks to
    };

    FaceCubes(const Fbox& box, float side, std::span<const SurfaceTriangle> level);

    std::span<const Face> faces() const { return m_faces; }
    // Whether a ball touches something on its way.
    bool touches(const Fvector& from, const Fvector& to, float radius);
    // The first face a ray meets. Of two that lie on each other it is the one that looks to the ray.
    std::optional<Meeting> first_on(const Fvector& from, const Fvector& way);

private:
    const Fvector m_corner;
    const float m_side;
    s32 m_size[3];
    xr_vector<Face> m_faces;
    xr_vector<u32> m_first; // of the faces of a cube, and their count
    xr_vector<u32> m_in;
    xr_vector<u32> m_seen; // the last look a face was met in
    u32 m_look{};

    template <typename Visit>
    void each_cube(const Fvector& low, const Fvector& high, const Visit& visit) const;
    template <typename Visit>
    void each_cube_of(const Face& face, const Visit& visit) const;
    // Until it answers true.
    template <typename Look>
    bool any_near(const Fvector& low, const Fvector& high, const Look& look);
};

FaceCubes::FaceCubes(const Fbox& box, const float side, const std::span<const SurfaceTriangle> level)
    : m_corner(box.vMin), m_side(side)
{
    for (u32 axis = 0; axis < 3; ++axis)
        m_size[axis] = std::max(s32(std::ceil((box.vMax[axis] - box.vMin[axis]) / side)), 1);

    m_faces.reserve(level.size());
    for (const SurfaceTriangle& corners : level)
    {
        Fvector normal = Fvector().mknormal_non_normalized(corners[0], corners[1], corners[2]);
        const float size = normal.magnitude();
        if (size > 1e-7f)
            m_faces.push_back({corners, normal.div(size)});
    }
    m_seen.resize(m_faces.size());

    m_first.resize(size_t(m_size[0]) * m_size[1] * m_size[2] + 1);
    for (const Face& face : m_faces)
        each_cube_of(face, [this](const u32 cube) { ++m_first[cube + 1]; });
    for (size_t cube = 1; cube < m_first.size(); ++cube)
        m_first[cube] += m_first[cube - 1];
    m_in.resize(m_first.back());
    xr_vector<u32> next(m_first.begin(), m_first.end() - 1);
    for (u32 i = 0; i < m_faces.size(); ++i)
        each_cube_of(m_faces[i], [&](const u32 cube) { m_in[next[cube]++] = i; });
}

template <typename Visit>
void FaceCubes::each_cube(const Fvector& low, const Fvector& high, const Visit& visit) const
{
    s32 from[3], to[3];
    for (u32 axis = 0; axis < 3; ++axis)
    {
        const auto place_of = [&](const float place) {
            return s32(std::clamp(std::floor((place - m_corner[axis]) / m_side), 0.f, float(m_size[axis] - 1)));
        };
        from[axis] = place_of(low[axis]);
        to[axis] = place_of(high[axis]);
    }
    for (s32 y = from[1]; y <= to[1]; ++y)
        for (s32 z = from[2]; z <= to[2]; ++z)
            for (s32 x = from[0]; x <= to[0]; ++x)
                visit(u32((y * m_size[2] + z) * m_size[0] + x), x, y, z);
}

template <typename Visit>
void FaceCubes::each_cube_of(const Face& face, const Visit& visit) const
{
    const Fvector& normal = face.normal;
    Fvector low = face.corners[0], high = low;
    for (const Fvector& corner : face.corners)
    {
        low.min(corner);
        high.max(corner);
    }
    // Of the cubes around it those its plane goes through.
    const float reach = m_side * (.5f + 1e-3f) * (std::abs(normal.x) + std::abs(normal.y) + std::abs(normal.z));
    each_cube(low, high, [&](const u32 cube, const s32 x, const s32 y, const s32 z) {
        const Fvector middle = m_corner + Fvector{float(x) + .5f, float(y) + .5f, float(z) + .5f} * m_side;
        if (std::abs(normal.dotproduct(middle - face.corners[0])) <= reach)
            visit(cube);
    });
}

template <typename Look>
bool FaceCubes::any_near(const Fvector& low, const Fvector& high, const Look& look)
{
    ++m_look;
    bool found = false;
    each_cube(low, high, [&](const u32 cube, s32, s32, s32) {
        for (u32 i = m_first[cube]; i < m_first[cube + 1] && !found; ++i)
            if (const u32 face = m_in[i]; std::exchange(m_seen[face], m_look) != m_look)
                found = look(m_faces[face]);
    });
    return found;
}

bool FaceCubes::touches(const Fvector& from, const Fvector& to, const float radius)
{
    Fvector low = Fvector().min(from, to), high = Fvector().max(from, to);
    return any_near(low.sub(radius), high.add(radius), [&](const Face& face) {
        const float begin = face.normal.dotproduct(from - face.corners[0]), end = face.normal.dotproduct(to - face.corners[0]);
        return std::min(begin, end) < radius && std::max(begin, end) > -radius && BallSweep::touches(from, to, radius, face.corners);
    });
}

std::optional<FaceCubes::Meeting> FaceCubes::first_on(const Fvector& from, const Fvector& way)
{
    const Fvector to = from + way;
    float front = FLT_MAX, back = FLT_MAX;
    any_near(Fvector().min(from, to), Fvector().max(from, to), [&](const Face& face) {
        if (const std::optional<float> share = BallSweep::crossing(from, way, face.corners))
        {
            float& nearest = way.dotproduct(face.normal) < 0.f ? front : back;
            nearest = std::min(nearest, *share);
        }
        return false;
    });
    if (front == FLT_MAX && back == FLT_MAX)
        return std::nullopt;
    const float length = way.magnitude();
    if (front == FLT_MAX || (back != FLT_MAX && back * length + Skin < front * length))
        return Meeting{back * length, false};
    return Meeting{front * length, true};
}

class TileMaker
{
public:
    TileMaker(const SurfaceGrid& grid, const SurfaceCell& first, std::span<const SurfaceTriangle> level);

    std::unique_ptr<const SurfaceTile> make();

private:
    // A surfel, its cell counted from the corner of the apron.
    struct Place
    {
        Fvector position;
        Fvector normal;
        SurfaceCell cell;
        u32 facing;
    };

    // Along one of the axes, a cell wide. The faces that look along it are sampled in it.
    struct Column
    {
        u32 facing;
        s32 across[2]; // its cells on the two other axes
    };

    struct Sample
    {
        Fvector position;
        u32 face;
        float off; // the middle, squared
        float depth; // under the outermost
    };

    struct Way
    {
        bool bent;
        Fvector bend;
    };

    struct Joint
    {
        u32 from; // place
        u8 target;
        Way way;
    };

    const SurfaceGrid m_grid;
    const SurfaceCell m_first;
    FaceCubes m_level;
    xr_vector<Place> m_places;
    xr_vector<u32> m_at; // by key: the place there and one
    xr_vector<Joint> m_joints;

    static u32 key_of(const SurfaceCell& cell, u32 facing);
    static bool is_own(const SurfaceCell& cell);
    Fvector middle_of(const Place& place) const { return place.position + place.normal * m_grid.radius; }

    void find_places();
    void sample(const Column& column, std::span<const std::pair<u32, u32>> faces, xr_vector<Sample>& samples);
    std::optional<Fvector> place_near(
        const FaceCubes::Face& face, u32 axis, const float (&middle)[2], const float (&target)[2]) const;
    void put(const Fvector& position, const Fvector& normal, const Column& column);
    bool has_room(const Fvector& position, const Fvector& normal);
    float fall_from(const Place& place);

    void join();
    std::optional<Way> way_between(const Place& one, const Place& other);
    std::optional<Way> way_round_sheet(const Place& one, const Place& other);
    std::optional<Way> way_over_step(const Place& one, const Place& other);
    std::optional<Fvector> edge_between(const Place& one, const Place& other, float alike) const;
    bool goes_over(const Place& one, const Place& other, const Fvector& edge);
    bool is_free(const Fvector& from, const Fvector& to)
    {
        return !m_level.touches(from, to, g_surface_making->firm * m_grid.radius);
    }
    bool bears(const Fvector& place, const Fvector& normal, float above, float below);
    bool bears_to(const Place& place, const Fvector& edge);
    bool bears_between(const Place& one, const Place& other);

    std::unique_ptr<const SurfaceTile> finish();
};

TileMaker::TileMaker(const SurfaceGrid& grid, const SurfaceCell& first, const std::span<const SurfaceTriangle> level)
    : m_grid(grid), m_first{first[0] - Apron, first[1] - Apron, first[2] - Apron},
      m_level(surface_tile_box(grid, first), 2.f * grid.cell, level)
{
}

u32 TileMaker::key_of(const SurfaceCell& cell, const u32 facing)
{
    return u32((cell[1] * Wide + cell[2]) * Wide + cell[0]) * Surfel::Facings + facing;
}

bool TileMaker::is_own(const SurfaceCell& cell)
{
    return std::ranges::all_of(cell, [](const s32 place) { return place >= Apron && place < Wide - Apron; });
}

std::unique_ptr<const SurfaceTile> TileMaker::make()
{
    if (!m_level.faces().empty())
    {
        m_at.resize(size_t(Wide) * Wide * Wide * Surfel::Facings);
        find_places();
        join();
    }
    return finish();
}

// ---- The surfels ----

void TileMaker::find_places()
{
    const float cell = m_grid.cell;
    // The faces of every column.
    xr_vector<std::pair<u32, u32>> looks;
    const std::span<const FaceCubes::Face> faces = m_level.faces();
    for (u32 index = 0; index < faces.size(); ++index)
    {
        const FaceCubes::Face& face = faces[index];
        const u32 axis = main_axis(face.normal);
        const u32 facing = 2 * axis + (face.normal[axis] < 0.f ? 1 : 0);
        s32 from[2], to[2];
        for (u32 i = 0; i < 2; ++i)
        {
            const u32 across = (axis + 1 + i) % 3;
            const auto [low, high] =
                std::minmax({face.corners[0][across], face.corners[1][across], face.corners[2][across]});
            const auto place_of = [&](const float place) {
                return std::floor((place - m_grid.corner[across]) / cell) - float(m_first[across]);
            };
            from[i] = s32(std::clamp(place_of(low), 0.f, float(Wide)));
            to[i] = s32(std::clamp(place_of(high), -1.f, float(Wide - 1)));
        }
        for (s32 u = from[0]; u <= to[0]; ++u)
            for (s32 v = from[1]; v <= to[1]; ++v)
                looks.emplace_back((facing * Wide + u32(u)) * Wide + u32(v), index);
    }
    std::ranges::sort(looks);

    xr_vector<Sample> samples;
    for (size_t begin = 0, end = 0; begin < looks.size(); begin = end)
    {
        const u32 column = looks[begin].first;
        while (end < looks.size() && looks[end].first == column)
            ++end;
        sample({column / (Wide * Wide), {s32(column / Wide % Wide), s32(column % Wide)}}, {looks.data() + begin, end - begin}, samples);
    }
}

// In the middle of the column, and beside it where the middle has no room.
void TileMaker::sample(const Column& column, const std::span<const std::pair<u32, u32>> faces, xr_vector<Sample>& samples)
{
    constexpr float aside = .25f;
    constexpr float targets[][2]{{0.f, 0.f}, {aside, 0.f}, {-aside, 0.f}, {0.f, aside}, {0.f, -aside}, {aside, aside},
        {-aside, aside}, {aside, -aside}, {-aside, -aside}};
    const u32 axis = column.facing / 2;
    const float outwards = column.facing % 2 ? -1.f : 1.f;
    float middle[2];
    for (u32 i = 0; i < 2; ++i)
    {
        const u32 across = (axis + 1 + i) % 3;
        middle[i] = m_grid.corner[across] + (float(column.across[i] + m_first[across]) + .5f) * m_grid.cell;
    }
    for (const auto& shift : targets)
    {
        const float target[2]{middle[0] + shift[0] * m_grid.cell, middle[1] + shift[1] * m_grid.cell};
        samples.clear();
        for (const auto& [ignored, face] : faces)
            if (const std::optional<Fvector> place = place_near(m_level.faces()[face], axis, middle, target))
                samples.push_back({*place, face, _sqr((*place)[(axis + 1) % 3] - target[0]) + _sqr((*place)[(axis + 2) % 3] - target[1]),
                    -outwards * (*place)[axis]});
        std::ranges::sort(samples, {}, [](const Sample& found) { return std::pair(found.off, found.depth); });
        for (const Sample& found : samples)
            put(found.position, m_level.faces()[found.face].normal, column);
    }
}

// The place of a face nearest to a line along the axis, as long as it lies in the column.
std::optional<Fvector> TileMaker::place_near(
    const FaceCubes::Face& face, const u32 axis, const float (&middle)[2], const float (&target)[2]) const
{
    const u32 u = (axis + 1) % 3, v = (axis + 2) % 3;
    const auto& [corners, normal] = face;
    float nearest[2]{target[0], target[1]};
    float best = FLT_MAX;
    u32 left = 0, right = 0;
    for (u32 i = 0; i < 3; ++i)
    {
        const Fvector &from = corners[i], &to = corners[(i + 1) % 3];
        const float way[2]{to[u] - from[u], to[v] - from[v]}, ahead[2]{target[0] - from[u], target[1] - from[v]};
        const float side = way[0] * ahead[1] - way[1] * ahead[0];
        left += side >= 0.f;
        right += side <= 0.f;
        const float length = _sqr(way[0]) + _sqr(way[1]);
        const float part = length > 0.f ? std::clamp((way[0] * ahead[0] + way[1] * ahead[1]) / length, 0.f, 1.f) : 0.f;
        const float off = _sqr(ahead[0] - way[0] * part) + _sqr(ahead[1] - way[1] * part);
        if (off < best)
        {
            best = off;
            nearest[0] = from[u] + way[0] * part;
            nearest[1] = from[v] + way[1] * part;
        }
    }
    if (left == 3 || right == 3)
    {
        nearest[0] = target[0];
        nearest[1] = target[1];
    }
    const float half = m_grid.cell / 2.f;
    if (std::abs(nearest[0] - middle[0]) > half || std::abs(nearest[1] - middle[1]) > half)
        return std::nullopt;

    Fvector place;
    place[u] = nearest[0];
    place[v] = nearest[1];
    place[axis] = corners[0][axis] -
        (normal[u] * (nearest[0] - corners[0][u]) + normal[v] * (nearest[1] - corners[0][v])) / normal[axis];
    return place;
}

void TileMaker::put(const Fvector& position, const Fvector& normal, const Column& column)
{
    const u32 axis = column.facing / 2;
    SurfaceCell cell;
    cell[(axis + 1) % 3] = column.across[0];
    cell[(axis + 2) % 3] = column.across[1];
    const float height = std::floor((position[axis] - m_grid.corner[axis]) / m_grid.cell) - float(m_first[axis]);
    if (height < 0.f || height >= float(Wide))
        return;
    cell[axis] = s32(height);
    u32& at = m_at[key_of(cell, column.facing)];
    if (at)
        return;
    // Half a cell over another it would add nothing.
    for (const s32 aside : {-1, 1})
    {
        SurfaceCell next = cell;
        next[axis] += aside;
        if (next[axis] < 0 || next[axis] >= Wide)
            continue;
        if (const u32 other = m_at[key_of(next, column.facing)];
            other && std::abs(m_places[other - 1].position[axis] - position[axis]) < m_grid.cell / 2.f)
            return;
    }
    if (!has_room(position, normal))
        return;
    m_places.push_back({position, normal, cell, column.facing});
    at = u32(m_places.size());
}

bool TileMaker::has_room(const Fvector& position, const Fvector& normal)
{
    const Fvector middle = position + normal * m_grid.radius;
    if (!is_free(middle, middle))
        return false;
    // The first face over a place inside of something shows its back.
    const std::optional<FaceCubes::Meeting> over =
        m_level.first_on(position + normal * Skin, normal * (float(g_surface_making->inside_within) * m_grid.cell));
    return !over || (over->front && over->distance > (1.f - g_surface_making->firm) * m_grid.radius);
}

float TileMaker::fall_from(const Place& place)
{
    constexpr float none = -1.f;
    // What stands does not fall.
    if (place.facing == Surfel::Up)
        return none;
    const Fvector middle = middle_of(place);
    const std::optional<FaceCubes::Meeting> below = m_level.first_on(middle, {0.f, -g_surface_making->falls_deepest, 0.f});
    // As near to the ground as this it climbs down.
    if (!below || !below->front || below->distance < g_surface_making->falls_least * m_grid.radius)
        return none;
    const float free = below->distance - m_grid.radius;
    return is_free(middle, {middle.x, middle.y - free, middle.z}) ? below->distance : none;
}

// ---- The links ----

u8 target_code(const SurfaceCell& from, const SurfaceCell& to, const u32 facing)
{
    const u32 way = u32((to[1] - from[1] + 1) * 9 + (to[2] - from[2] + 1) * 3 + (to[0] - from[0] + 1));
    return u8(way * Surfel::Facings + facing);
}

void TileMaker::join()
{
    for (u32 index = 0; index < m_places.size(); ++index)
    {
        const Place& place = m_places[index];
        if (!is_own(place.cell))
            continue;
        const u32 key = key_of(place.cell, place.facing);
        for (s32 y = -1; y <= 1; ++y)
            for (s32 z = -1; z <= 1; ++z)
                for (s32 x = -1; x <= 1; ++x)
                    for (u32 facing = 0; facing < Surfel::Facings; ++facing)
                    {
                        const SurfaceCell cell{place.cell[0] + x, place.cell[1] + y, place.cell[2] + z};
                        const u32 next_key = key_of(cell, facing);
                        const u32 at = m_at[next_key];
                        // Two of the tile are looked at once, and always from the same one of them: so the tile on the
                        // other side of a border comes to the same.
                        const bool own = is_own(cell);
                        if (!at || next_key == key || (own && next_key < key))
                            continue;
                        const Place& next = m_places[at - 1];
                        const std::optional<Way> way = key < next_key ? way_between(place, next) : way_between(next, place);
                        if (!way)
                            continue;
                        m_joints.push_back({index, target_code(place.cell, cell, facing), *way});
                        if (own)
                            m_joints.push_back({at - 1, target_code(cell, place.cell, place.facing), *way});
                    }
    }
}

std::optional<TileMaker::Way> TileMaker::way_between(const Place& one, const Place& other)
{
    const SurfaceJoining& rules = *g_surface_joining;
    const Fvector across = other.position - one.position;
    if (across.square_magnitude() > _sqr(rules.longest * m_grid.cell))
        return std::nullopt;
    const float alike = one.normal.dotproduct(other.normal);
    if (alike < rules.sheet)
        return way_round_sheet(one, other);

    // How far each lies in front of the surface of the other: in a corner of a room both do, over an edge none.
    const float before_one = across.dotproduct(one.normal), before_other = -across.dotproduct(other.normal);
    const float slack = rules.slack * m_grid.radius;
    const std::optional<Fvector> edge = alike < AboutParallel ? edge_between(one, other, alike) : std::nullopt;
    const bool borne = edge && bears_to(one, *edge) && bears_to(other, *edge);
    const bool straight = alike > rules.flat ? bears_between(one, other) : borne && before_one > -slack && before_other > -slack;
    if (straight && is_free(middle_of(one), middle_of(other)))
        return Way{};
    if (alike > rules.flat)
        if (const std::optional<Way> way = way_over_step(one, other))
            return way;
    if (borne && before_one < slack && before_other < slack && goes_over(one, other, *edge))
        return Way{true, *edge};
    return std::nullopt;
}

// Where the planes of the two meet, nearest to both.
std::optional<Fvector> TileMaker::edge_between(const Place& one, const Place& other, const float alike) const
{
    const Fvector middle = (one.position + other.position) * .5f;
    const float to_one = one.normal.dotproduct(one.position - middle), to_other = other.normal.dotproduct(other.position - middle);
    const float square = 1.f - alike * alike;
    const Fvector edge = middle + one.normal * ((to_one - alike * to_other) / square) + other.normal * ((to_other - alike * to_one) / square);
    const float farthest = std::max(edge.distance_to_sqr(one.position), edge.distance_to_sqr(other.position));
    return farthest < _sqr(g_surface_joining->edge_farthest * m_grid.cell) ? std::optional(edge) : std::nullopt;
}

bool TileMaker::bears(const Fvector& place, const Fvector& normal, const float above, const float below)
{
    const std::optional<FaceCubes::Meeting> ground = m_level.first_on(place + normal * above, normal * -(above + below));
    return ground && ground->front;
}

bool TileMaker::bears_to(const Place& place, const Fvector& edge)
{
    return bears((place.position + edge) * .5f, place.normal, g_surface_joining->edge_over * m_grid.radius,
        g_surface_joining->bears_within * m_grid.radius);
}

// A gap the body goes over is no wider than its half.
bool TileMaker::bears_between(const Place& one, const Place& other)
{
    const float radius = m_grid.radius;
    const Fvector from = middle_of(one), to = middle_of(other);
    const s32 pieces = s32(std::ceil(from.distance_to(to) / radius));
    for (s32 i = 1; i < pieces; ++i)
    {
        const float part = float(i) / float(pieces);
        const Fvector normal = Fvector().lerp(one.normal, other.normal, part).normalize();
        if (!bears(Fvector().lerp(from, to, part) - normal * radius, normal, radius, g_surface_joining->gap_within * radius))
            return false;
    }
    return true;
}

// The body rolls over the edge.
bool TileMaker::goes_over(const Place& one, const Place& other, const Fvector& edge)
{
    const float angle = std::acos(std::clamp(one.normal.dotproduct(other.normal), -1.f, 1.f));
    const s32 pieces = std::max(s32(std::ceil(angle / PI_DIV_4)), 1);
    Fvector from = middle_of(one);
    for (s32 i = 0; i <= pieces; ++i)
    {
        const float turned = angle * float(i) / float(pieces);
        const Fvector out = (one.normal * std::sin(angle - turned) + other.normal * std::sin(turned)) / std::sin(angle);
        const Fvector to = edge + out * m_grid.radius;
        if (!is_free(from, to))
            return false;
        from = to;
    }
    return is_free(from, middle_of(other));
}

// The two sides of a sheet, round the nearest of its edges.
std::optional<TileMaker::Way> TileMaker::way_round_sheet(const Place& one, const Place& other)
{
    const Fvector& normal = one.normal;
    const Fvector across = other.position - one.position;
    const float thickness = std::max(-across.dotproduct(normal), 0.f);
    if (across.dotproduct(normal) > Skin || thickness > m_grid.radius || (across + normal * thickness).magnitude() > m_grid.cell)
        return std::nullopt;

    const float reach = m_grid.radius + thickness / 2.f, near = g_surface_joining->bears_within * m_grid.radius;
    for (const u32 turn : {1, 2})
        for (const float side : {1.f, -1.f})
        {
            Fvector out{0.f, 0.f, 0.f};
            out[(one.facing / 2 + turn) % 3] = side;
            out.mad(normal, -out.dotproduct(normal)).normalize();
            const auto is_sheet = [&](const float far) { return bears(one.position + out * far, normal, near, near); };
            float sheet = 0.f, air = m_grid.cell;
            if (is_sheet(air))
                continue;
            for (u32 halving = 0; halving < Halvings; ++halving)
            {
                const float middle = (sheet + air) / 2.f;
                (is_sheet(middle) ? sheet : air) = middle;
            }

            const Fvector edge = one.position + out * sheet - normal * (thickness / 2.f);
            Fvector from = middle_of(one);
            bool free = true;
            for (const Fvector& way : {normal, (normal + out).normalize(), out, (out - normal).normalize(), -normal})
            {
                const Fvector to = edge + way * reach;
                free = free && is_free(from, to);
                from = to;
            }
            if (free && is_free(from, middle_of(other)))
                return Way{true, edge};
        }
    return std::nullopt;
}

// From a surface onto one that lies before it like a step, a ledge or a box on the ground.
std::optional<TileMaker::Way> TileMaker::way_over_step(const Place& one, const Place& other)
{
    const float radius = m_grid.radius, near = g_surface_joining->bears_within * radius;
    const Fvector up = (one.normal + other.normal).normalize();
    const float before = up.dotproduct(other.position - one.position), rise = std::abs(before);
    if (rise < g_surface_joining->step_least * radius || rise > m_grid.cell)
        return std::nullopt;
    const Place &low = before > 0.f ? one : other, &high = before > 0.f ? other : one;
    const Fvector lift = up * rise;
    const Fvector lifted = middle_of(low) + lift;
    if (!is_free(middle_of(low), lifted) || !is_free(lifted, middle_of(high)))
        return std::nullopt;

    // Its edge is where the higher surface ends on the way back.
    const Fvector over_low = low.position + lift;
    const auto is_step = [&](const float part) {
        return bears(Fvector().lerp(over_low, high.position, part), high.normal, near, near);
    };
    if (is_step(0.f))
        return std::nullopt;
    float air = 0.f, step = 1.f;
    for (u32 halving = 0; halving < Halvings; ++halving)
    {
        const float middle = (air + step) / 2.f;
        (is_step(middle) ? step : air) = middle;
    }
    const Fvector edge = Fvector().lerp(over_low, high.position, step);
    if (!bears((low.position + edge - lift) * .5f, low.normal, rise + near, near))
        return std::nullopt;
    return Way{true, edge};
}

std::unique_ptr<const SurfaceTile> TileMaker::finish()
{
    constexpr u32 side = u32(SurfaceTile::Side), most = u16(-1);
    xr_vector<Surfel> surfels;
    xr_vector<u32> numbers(m_places.size(), SurfaceTile::None);
    if (!m_places.empty())
        for (u32 index = 0; index < side * side * side; ++index)
        {
            const SurfaceCell cell = SurfaceTile::cell_at(index);
            const u32 first = key_of({cell[0] + Apron, cell[1] + Apron, cell[2] + Apron}, 0);
            for (u32 facing = 0; facing < Surfel::Facings; ++facing)
            {
                const u32 at = m_at[first + facing];
                if (!at || surfels.size() == most)
                    continue;
                const Place& place = m_places[at - 1];
                numbers[at - 1] = u32(surfels.size());
                surfels.push_back({.position = place.position, .normal = place.normal, .fall = fall_from(place),
                    .cell = u16(index), .facing = u8(facing)});
            }
        }

    xr_vector<SurfaceLink> links;
    xr_vector<Fvector> bends;
    std::ranges::sort(m_joints, {}, [&](const Joint& joint) { return std::pair(numbers[joint.from], joint.target); });
    links.reserve(m_joints.size());
    for (const auto& [from, target, way] : m_joints)
    {
        if (numbers[from] == SurfaceTile::None)
            break;
        Surfel& surfel = surfels[numbers[from]];
        if (!surfel.links)
        {
            surfel.first_link = u32(links.size());
            surfel.first_bend = u32(bends.size());
        }
        links.push_back({target, way.bent});
        if (way.bent)
            bends.push_back(way.bend);
        ++surfel.links;
    }
    surfels.shrink_to_fit();
    links.shrink_to_fit();
    bends.shrink_to_fit();
    return std::make_unique<const SurfaceTile>(std::move(surfels), std::move(links), std::move(bends));
}
} // namespace

SurfaceCell SurfaceGrid::cell_of(const Fvector& place) const
{
    const Fvector in_cells = (place - corner) / cell;
    return {iFloor(in_cells.x), iFloor(in_cells.y), iFloor(in_cells.z)};
}

SurfaceTile::SurfaceTile(xr_vector<Surfel> surfels, xr_vector<SurfaceLink> links, xr_vector<Fvector> bends)
    : m_surfels(std::move(surfels)), m_links(std::move(links)), m_bends(std::move(bends))
{
    if (m_surfels.empty())
        return;
    m_rows.reserve(Side * Side + 1);
    u32 next = 0;
    for (u32 row = 0; row <= u32(Side * Side); ++row)
    {
        while (next < m_surfels.size() && m_surfels[next].cell / u32(Side) < row)
            ++next;
        m_rows.push_back(u16(next));
    }
}

SurfaceCell SurfaceTile::cell_at(const u32 index)
{
    return {s32(index % Side), s32(index / (Side * Side)), s32(index / Side % Side)};
}

SurfaceTile::Target SurfaceTile::target_of(const Surfel& surfel, const SurfaceLink link)
{
    const s32 way = link.target / s32(Surfel::Facings);
    SurfaceCell cell = cell_at(surfel.cell);
    cell[0] += way % 3 - 1;
    cell[1] += way / 9 - 1;
    cell[2] += way / 3 % 3 - 1;
    return {cell, link.target % Surfel::Facings};
}

const Fvector& SurfaceTile::bend_of(const Surfel& surfel, const u32 link) const
{
    const std::span<const SurfaceLink> before = links_of(surfel).first(link);
    return m_bends[surfel.first_bend + std::ranges::count(before, true, &SurfaceLink::bent)];
}

u32 SurfaceTile::find(const u32 cell, const u32 facing) const
{
    if (m_rows.empty())
        return None;
    const u32 row = cell / Side;
    for (u32 i = m_rows[row]; i < m_rows[row + 1]; ++i)
        if (m_surfels[i].cell == cell && m_surfels[i].facing == facing)
            return i;
    return None;
}

size_t SurfaceTile::memory() const
{
    return sizeof(*this) + m_surfels.capacity() * sizeof(Surfel) + m_links.capacity() * sizeof(SurfaceLink) +
        m_bends.capacity() * sizeof(Fvector) + m_rows.capacity() * sizeof(u16);
}

Fbox surface_tile_box(const SurfaceGrid& grid, const SurfaceCell& first)
{
    const s32 around = Apron + g_surface_making->inside_within;
    Fbox box;
    for (u32 axis = 0; axis < 3; ++axis)
    {
        box.vMin[axis] = grid.corner[axis] + float(first[axis] - around) * grid.cell;
        box.vMax[axis] = grid.corner[axis] + float(first[axis] + SurfaceTile::Side + around) * grid.cell;
    }
    box.vMin.y -= g_surface_making->falls_deepest;
    return box;
}

std::unique_ptr<const SurfaceTile> make_surface_tile(
    const SurfaceGrid& grid, const SurfaceCell& first, const std::span<const SurfaceTriangle> level)
{
    return TileMaker(grid, first, level).make();
}
} // namespace Nav
