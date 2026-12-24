// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "Sound.h"
#include "SoundGeometry.h"

#include "xrMaterialSystem/GameMtlLib.h"

#include <bit>

namespace
{
constexpr u32 MOST_FACES = 32; // on one way: behind so many there is silence whatever comes
constexpr float SAME_FACE = .002f; // metres between two triangles met at their common edge

// A material tells of a sheet of it as walls are built. Whatever is thicker takes 6 dB more with every doubling.
constexpr float SHEET = .25f;
constexpr float DOUBLING = 6.f, THICKEST = 24.f;
constexpr float THIN = .5f; // of two faces turned from each other, nearer than this, the matter is between them

struct FaceMet
{
    float range;
    u32 material;
    bool enters;
};

struct FacesMet
{
    std::array<FaceMet, MOST_FACES> faces;
    u32 count{};
};

// Whether there is a sky: a level is under it when this share of its ground is.
constexpr u32 PLACES_ASKED = 256;
constexpr float GROUND = .7f, OVER_GROUND = .1f, TO_THE_SKY = 500.f, UNDER_THE_SKY = .1f;

constexpr float MOVED = .02f; // what a door is shut or open by
constexpr size_t MOST_OBSTACLES = 48;
constexpr float EDGE = .8f; // of the reach: past it a thing comes and goes with the listener's steps

// The first decibels are heard as they are, and however thick the walls are, no more than the game's constants say is
// taken: what goes on behind a wall is still to be told.
constexpr float WALL_SHARE = 2.5f; // of the decibels of the least a wall leaves
constexpr float HIGHS_SHARE = .01f; // of the millibels a wall takes off the highs beside
SoundBands limited(const SoundBands& loss)
{
    const float least = WALL_SHARE * -gain_to_decibels(psSoundOcclusionScale);
    const float highs = HIGHS_SHARE * psSoundOcclusionHF;
    return SoundBands::each([](float x, float most) { return most > 0.f ? x / std::hypot(1.f, x / most) : 0.f; }, loss,
        { least, least + .5f * highs, least + highs });
}

float loss_of_share(float share) { return -10.f * std::log10(std::clamp(share, 1e-6f, 1.f)); }

SoundGeometry::Surface surface_of(const SGameMtl& material)
{
    const SGameMtl::MtlAcoustics& a = material.Acoustics;
    return {
        .absorption = { a.fAbsorption[0], a.fAbsorption[1], a.fAbsorption[2] },
        .loss = { loss_of_share(a.fTransmission[0]), loss_of_share(a.fTransmission[1]),
            loss_of_share(a.fTransmission[2]) },
        .scattering = a.fScattering,
        // A tree crown, a bush, an occluder or an invisible wall is passable in the game's own material terms (a bullet
        // does not stop there): no wall for a sound either.
        .passes = material.Flags.test(SGameMtl::flPassable) != 0,
    };
}

SGameMtl nameless_material()
{
    SGameMtl material;
    material.Acoustics = { { .10f, .20f, .30f }, .05f, { .100f, .050f, .030f } };
    return material;
}
} // namespace

SoundGeometry::SoundGeometry() { m_surfaces.push_back(surface_of(nameless_material())); }
SoundGeometry::~SoundGeometry() = default;

void SoundGeometry::set_walls(const CDB::MODEL* walls)
{
    m_walls = walls;
    m_obstacles.clear();
    ++m_moved;
    m_surfaces.clear();
    if (walls)
        for (u32 i = 0; i < GMLib.CountMaterial(); ++i)
            m_surfaces.push_back(surface_of(*GMLib.GetMaterialByIdx(u16(i))));
    m_surfaces.push_back(surface_of(nameless_material()));
    m_has_sky = walls && find_sky();
}

bool SoundGeometry::find_sky() const
{
    // A voxel terrain is laid under the open sky, whatever is built on it or dug in it.
    if (m_walls->get_terrain())
        return true;

    const std::span faces(m_walls->get_tris(), m_walls->get_tris_count());
    const Fvector* corners = m_walls->get_verts();
    const size_t step = std::max(faces.size() / PLACES_ASKED, size_t(1));
    float all = 0.f, open = 0.f;
    for (size_t i = 0; i < faces.size(); i += step)
    {
        const Fvector &a = corners[faces[i].verts[0]], &b = corners[faces[i].verts[1]], &c = corners[faces[i].verts[2]];
        Fvector normal;
        normal.mknormal_non_normalized(a, b, c);
        const float area = normal.magnitude();
        if (normal.y <= GROUND * area)
            continue;
        const Fvector at = Fvector(a).add(b).add(c).div(3.f).add(Fvector{ 0.f, OVER_GROUND, 0.f });
        all += area;
        if (clear(at, Fvector(at).add(Fvector{ 0.f, TO_THE_SKY, 0.f })))
            open += area;
    }
    return open > all * UNDER_THE_SKY;
}

void SoundGeometry::set_veils(IReader* file)
{
    m_veils.reset();
    if (!file)
        return;

    R_ASSERT(file->find_chunk(0));
    [[maybe_unused]] const u32 version = file->r_u32();
    VERIFY2(version == 0, "Invalid SOM version");
    IReader* geometry = file->open_chunk(1);
    VERIFY2(geometry, "Corrupted SOM file");
    if (!geometry)
        return;

    struct Sheet
    {
        Fvector3 v1, v2, v3;
        u32 two_sided;
        float share; // of the volume it lets through
    };
    CDB::Collector faces;
    const auto* sheets = static_cast<const Sheet*>(geometry->pointer());
    for (const Sheet& s : std::span(sheets, geometry->length() / sizeof(Sheet)))
    {
        const u32 share = std::bit_cast<u32>(s.share);
        faces.add_face_packed_D(s.v1, s.v2, s.v3, share, .01f);
        if (s.two_sided)
            faces.add_face_packed_D(s.v3, s.v2, s.v1, share, .01f);
    }
    geometry->close();
    m_veils = xr_make_unique<CDB::MODEL>();
    m_veils->build(faces.getV(), u32(faces.getVS()), faces.getT(), u32(faces.getTS()));
}

void SoundGeometry::set_obstacles(std::span<const SoundObstacle> obstacles, const Fvector& around, float reach)
{
    m_told.clear();
    for (const SoundObstacle& obstacle : obstacles)
    {
        const Fobb& box = obstacle.box;
        m_told.push_back({ .thing = obstacle.thing,
            .distance = box.m_translate.distance_to(around),
            .centre = box.m_translate,
            .axes = { box.m_rotate.i, box.m_rotate.j, box.m_rotate.k },
            .half = box.m_halfsize,
            .radius = box.m_halfsize.magnitude(),
            .surface = &surface(obstacle.material),
            .counted = { box.m_translate, box.m_rotate.i, box.m_rotate.k } });
    }
    if (m_told.size() > MOST_OBSTACLES)
    {
        const auto first_left_out = m_told.begin() + MOST_OBSTACLES;
        std::ranges::nth_element(m_told, first_left_out, {}, &Obstacle::distance);
        reach = std::min(reach, first_left_out->distance);
        m_told.erase(first_left_out, m_told.end());
    }
    std::ranges::sort(m_told, {}, &Obstacle::thing);

    // One that is here and was not, or the other way round, has moved unless it is where the reach ends.
    bool moved = false;
    const auto count_if_near = [&](const Obstacle& one) {
        moved = moved || one.centre.distance_to(around) < EDGE * reach;
    };
    auto known = m_obstacles.begin();
    for (Obstacle& told : m_told)
    {
        for (; known != m_obstacles.end() && known->thing < told.thing; ++known)
            count_if_near(*known);
        if (known == m_obstacles.end() || known->thing != told.thing)
        {
            count_if_near(told);
            continue;
        }
        const Pose &last = known->counted, &now = told.counted;
        if (last.centre.similar(now.centre, MOVED) && last.right.similar(now.right, MOVED) &&
            last.ahead.similar(now.ahead, MOVED))
            told.counted = last;
        else
            moved = true;
        ++known;
    }
    for (; known != m_obstacles.end(); ++known)
        count_if_near(*known);
    m_obstacles.swap(m_told);
    if (moved)
        ++m_moved;
}

u32 SoundGeometry::state() const { return m_moved + (m_walls ? m_walls->terrain_serial() : 0); }

bool SoundGeometry::Obstacle::stands(
    const Fvector& from, const Fvector& way, float length, float& in, float& out) const
{
    if (surface->passes)
        return false;
    Fvector to_centre;
    to_centre.sub(centre, from);
    const float along = to_centre.dotproduct(way);
    if (to_centre.square_magnitude() - _sqr(along) > _sqr(radius) || along < -radius || along > length + radius)
        return false;
    in = -flt_max;
    out = flt_max;
    for (int i = 0; i < 3; ++i)
    {
        const float middle = to_centre.dotproduct(axes[i]), speed = way.dotproduct(axes[i]);
        if (std::abs(speed) < EPS_S)
        {
            if (std::abs(middle) > half[i])
                return false;
            continue;
        }
        const float a = (middle - half[i]) / speed, b = (middle + half[i]) / speed;
        in = std::max(in, std::min(a, b));
        out = std::min(out, std::max(a, b));
    }
    return in < out && in > 0.f && out < length;
}

SoundGeometry::Crossing SoundGeometry::cross(const Fvector& from, const Fvector& to) const
{
    Crossing crossing;
    Fvector way;
    way.sub(to, from);
    const float length = way.magnitude();
    if (length <= EPS_L)
        return crossing;
    way.div(length);

    if (m_veils)
    {
        struct Query
        {
            const CDB::TRI* sheets;
            float share;
        } query{ m_veils->get_tris(), 1.f };
        CDB::ray_visit(CDB::OPT_CULL, *m_veils, from, way, length, [](void* context, const CDB::RAY_HIT& hit) {
            auto& [sheets, share] = *static_cast<Query*>(context);
            share *= std::bit_cast<float>(sheets[hit.id].dummy);
            return true;
        }, &query);
        const float loss = -gain_to_decibels(query.share);
        crossing.loss = { loss, loss, loss };
    }
    const auto block = [&crossing](float in, float out) {
        crossing.first = crossing.blocked ? std::min(crossing.first, in) : in;
        crossing.last = std::max(crossing.last, out);
        crossing.blocked = true;
    };
    for (const Obstacle& obstacle : m_obstacles)
        if (float in, out; obstacle.stands(from, way, length, in, out))
        {
            block(in, out);
            crossing.loss += obstacle.surface->loss;
        }
    const auto done = [&crossing] {
        crossing.whole = crossing.loss;
        crossing.loss = limited(crossing.loss);
        return crossing;
    };
    if (!m_walls)
        return done();

    struct Query
    {
        const SoundGeometry& geometry;
        const Fvector& way;
        FacesMet met;
    } query{ *this, way, {} };
    CDB::ray_visit(0, *m_walls, from, way, length, [](void* context, const CDB::RAY_HIT& hit) {
        auto& [geometry, along, met] = *static_cast<Query*>(context);
        if (geometry.surface(hit.material).passes)
            return true;
        Fvector normal;
        normal.mknormal_non_normalized(hit.verts[0], hit.verts[1], hit.verts[2]);
        met.faces[met.count++] = { hit.range, hit.material, normal.dotproduct(along) < 0.f };
        return met.count < MOST_FACES;
    }, &query);

    const std::span faces(query.met.faces.data(), query.met.count);
    if (faces.empty())
        return done();
    std::ranges::sort(faces, {}, [](const FaceMet& f) { return std::pair(f.range, f.enters); });
    block(faces.front().range, faces.back().range);
    for (size_t i = 0; i < faces.size(); ++i)
    {
        const FaceMet& face = faces[i];
        while (i + 1 < faces.size() && faces[i + 1].enters == face.enters && faces[i + 1].range - face.range < SAME_FACE)
            ++i;
        float thickness = 0.f;
        if (i + 1 < faces.size() && faces[i + 1].enters != face.enters)
        {
            const float between = faces[i + 1].range - face.range;
            if (face.enters || between < THIN)
            {
                thickness = between;
                ++i;
                while (i + 1 < faces.size() && faces[i + 1].enters != face.enters &&
                    faces[i + 1].range - faces[i].range < SAME_FACE)
                    ++i;
            }
        }
        const float more = std::min(DOUBLING * std::log2(std::max(thickness / SHEET, 1.f)), THICKEST);
        crossing.loss += surface(face.material).loss;
        crossing.loss += { more, more, more };
    }
    return done();
}

bool SoundGeometry::clear(const Fvector& from, const Fvector& to) const
{
    Fvector way;
    way.sub(to, from);
    const float length = way.magnitude();
    if (length <= EPS_L)
        return true;
    way.div(length);
    for (const Obstacle& obstacle : m_obstacles)
        if (float in, out; obstacle.stands(from, way, length, in, out))
            return false;
    if (!m_walls)
        return true;
    struct Query
    {
        const SoundGeometry& geometry;
        bool clear;
    } query{ *this, true };
    CDB::ray_visit(0, *m_walls, from, way, length, [](void* context, const CDB::RAY_HIT& hit) {
        auto& [geometry, free] = *static_cast<Query*>(context);
        return free = geometry.surface(hit.material).passes;
    }, &query);
    return query.clear;
}

bool SoundGeometry::nearest(const Fvector& from, const Fvector& direction, float range, Hit& hit) const
{
    hit = { .range = range };
    for (const Obstacle& obstacle : m_obstacles)
        if (float in, out; obstacle.stands(from, direction, range, in, out) && in < hit.range)
        {
            hit.range = in;
            hit.surface = obstacle.surface;
            // Of the side it came in by.
            const Fvector at = Fvector(from).mad(direction, in).sub(obstacle.centre);
            float most = -1.f;
            for (int i = 0; i < 3; ++i)
                if (const float deep = std::abs(at.dotproduct(obstacle.axes[i])) / std::max(obstacle.half[i], EPS_S);
                    deep > most)
                {
                    most = deep;
                    hit.normal = obstacle.axes[i];
                }
            if (hit.normal.dotproduct(direction) > 0.f)
                hit.normal.invert();
        }
    if (!m_walls)
        return hit.surface;
    struct Query
    {
        const SoundGeometry& geometry;
        const Fvector& direction;
        Hit& hit;
    } query{ *this, direction, hit };
    CDB::ray_visit(0, *m_walls, from, direction, range, [](void* context, const CDB::RAY_HIT& met) {
        auto& [geometry, along, found] = *static_cast<Query*>(context);
        const Surface& surface = geometry.surface(met.material);
        if (surface.passes || met.range >= found.range)
            return true;
        found.range = met.range;
        found.surface = &surface;
        found.normal.mknormal(met.verts[0], met.verts[1], met.verts[2]);
        if (found.normal.dotproduct(along) > 0.f)
            found.normal.invert();
        return true;
    }, &query);
    return hit.surface;
}

float SoundGeometry::sky_over(const Fvector& at) const
{
    if (!m_walls)
        return 1.f;
    if (!m_has_sky)
        return 0.f;
    // Straight up counts as two of the seven that lean by some forty degrees.
    constexpr int LEANING = 7;
    constexpr float FAR_UP = 80.f, RISE = .77f, LIFT = .3f;
    const float level = std::sqrt(1.f - RISE * RISE);
    const Fvector from{ at.x, at.y + LIFT, at.z };
    const auto open = [this, &from](const Fvector& way) { return clear(from, Fvector(from).mad(way, FAR_UP)); };
    int count = open({ 0.f, 1.f, 0.f }) ? 2 : 0;
    for (int i = 0; i < LEANING; ++i)
    {
        const float turn = PI_MUL_2 * float(i) / float(LEANING);
        count += open({ std::cos(turn) * level, RISE, std::sin(turn) * level });
    }
    return float(count) / float(LEANING + 2);
}
