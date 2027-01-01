// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a bullet finds behind a face of a level, and what the bullets and the blasts of a fight cost over one.
#include "xrCore/xrCore.h"
#include "xrCore/Threading/TaskManager.hpp"

#include "xrGame/base/combat/Ballistics.h"
#include "xrGame/base/combat/Behind.h"
#include "xrGame/base/combat/Blast.h"

#include "check.h"

#include <algorithm>
#include <array>
#include <initializer_list>
#include <memory>
#include <vector>

namespace
{
using Kind = combat::Behind::Kind;

// The faces of a small level; the material of a triangle says which face it belongs to, or what it is made of.
struct Faces
{
    xr_vector<Fvector> verts;
    xr_vector<CDB::TRI> tris;

    // Clockwise for who looks at its front.
    void quad(const Fvector& a, const Fvector& b, const Fvector& c, const Fvector& d, const u32 material)
    {
        const u32 first = u32(verts.size());
        verts.insert(verts.end(), {a, b, c, d});
        for (const auto& [i, j, k] : {std::array{0u, 1u, 2u}, std::array{0u, 2u, 3u}})
        {
            CDB::TRI& triangle = tris.emplace_back();
            triangle.verts[0] = first + i;
            triangle.verts[1] = first + j;
            triangle.verts[2] = first + k;
            triangle.dummy = 0;
            triangle.face.material = material;
        }
    }

    // All its fronts look outwards.
    void box(const Fvector& centre, const Fvector& half, const u32 material)
    {
        for (int axis = 0; axis < 3; ++axis)
        {
            for (const float side : {-1.f, 1.f})
            {
                Fvector out{}, u{}, v{};
                out[axis] = side * half[axis];
                u[(axis + 1) % 3] = half[(axis + 1) % 3];
                v[(axis + 2) % 3] = half[(axis + 2) % 3] * side;
                const Fvector middle = Fvector().add(centre, out);
                const auto corner = [&](const float along_u, const float along_v) {
                    return Fvector().mad(middle, u, along_u).mad(v, along_v);
                };
                quad(corner(-1.f, -1.f), corner(1.f, -1.f), corner(1.f, 1.f), corner(-1.f, 1.f), material);
            }
        }
    }

    [[nodiscard]] std::unique_ptr<CDB::MODEL> build() const
    {
        auto model = std::make_unique<CDB::MODEL>();
        model->build(verts.data(), u32(verts.size()), tris.data(), u32(tris.size()));
        return model;
    }
};

// A face across the line: whether the line meets its front, and whether it gets in by it.
struct Side
{
    float at;
    bool front;
    bool hard{};
};
constexpr bool front = true, back = false, hard = true;

struct Found
{
    Kind kind;
    float distance;
    int side;
};

Found behind(const std::initializer_list<Side> sides, const float reach = 1000.f)
{
    Faces faces;
    for (const Side& side : sides)
    {
        const float z = side.at, x = side.front ? 1.f : -1.f;
        faces.quad({-x, -1.f, z}, {-x, 1.f, z}, {x, 1.f, z}, {x, -1.f, z}, u32(&side - sides.begin()));
    }
    const auto model = faces.build();
    const auto side_of = [&](const int triangle) { return triangle < 0 ? -1 : int(model->get_tris()[triangle].face.material); };

    const Fvector point{.3f, .1f, 0.f}, direction{0.f, 0.f, 1.f};
    CDB::COLLIDER collider;
    collider.ray_query(0, model.get(), Fvector().mad(point, direction, -1.f), direction, 1.0005f);
    int entry = -1;
    for (size_t i = 0; i < collider.r_count(); ++i)
    {
        if (side_of(collider.r_begin()[i].id) == 0)
            entry = collider.r_begin()[i].id;
    }
    CHECK(entry >= 0);
    const combat::Behind found = combat::look_behind(collider, *model, point, direction, entry, reach,
        [&](const int triangle) { return !sides.begin()[side_of(triangle)].hard; });
    return {found.kind, found.distance, side_of(found.triangle)};
}

bool is(const Found& found, const Kind kind, const float distance = 0.f, const int side = -1)
{
    return found.kind == kind && std::fabs(found.distance - distance) < 1e-3f && found.side == side;
}
} // namespace

TEST(combat_behind, a_solid_ends_at_its_back)
{
    CHECK(is(behind({{0.f, front}, {.2f, back}}), Kind::solid, .2f, 1));
    CHECK(is(behind({{0.f, front}, {.2f, back}, {3.f, front}, {3.2f, back}}), Kind::solid, .2f, 1));
    // A hill is no sheet, however far its other side is.
    CHECK(is(behind({{0.f, front}, {180.f, back}}), Kind::solid, 180.f, 1));
    CHECK(is(behind({{0.f, front}, {180.f, back}}, 100.f), Kind::sheet));
}

TEST(combat_behind, a_sheet_has_no_back)
{
    CHECK(is(behind({{0.f, front}}), Kind::sheet));
    // Both its sides are faces.
    CHECK(is(behind({{0.f, front}, {0.f, back}, {3.f, back}}), Kind::sheet));
    CHECK(is(behind({{0.f, front}, {.001f, back}, {3.f, front}}), Kind::sheet));
    // A fence before a wall, a fence around a wall: what stands behind it is met by its own face.
    CHECK(is(behind({{0.f, front}, {3.f, front}, {3.2f, back}}), Kind::sheet));
    CHECK(is(behind({{0.f, front}, {3.f, front}, {3.2f, back}, {6.f, back}}), Kind::sheet));
    CHECK(is(behind({{0.f, front}, {3.f, front, hard}, {3.2f, back}, {6.f, back}}), Kind::sheet));
}

TEST(combat_behind, solids_stand_in_one_another)
{
    // A pipe in a wall, and a pipe nothing gets into.
    CHECK(is(behind({{0.f, front}, {.05f, front}, {.1f, back}, {.2f, back}}), Kind::overlap, .05f, 1));
    CHECK(is(behind({{0.f, front}, {.05f, front, hard}, {.1f, back}, {.2f, back}}), Kind::barrier, .05f, 1));
    // Two slabs side by side are one solid, two with air between them are two.
    CHECK(is(behind({{0.f, front}, {.2f, back}, {.2005f, front}, {.4f, back}}), Kind::solid, .4f, 3));
    CHECK(is(behind({{0.f, front}, {.2f, back}, {.3f, front}, {.4f, back}}), Kind::solid, .2f, 1));
    CHECK(is(behind({{0.f, front}, {.2f, back}, {.2f, front, hard}, {.4f, back}}), Kind::barrier, .2f, 2));
    // A slab before a sheet ends where the sheet stands.
    CHECK(is(behind({{0.f, front}, {.2f, back}, {.2f, front}}), Kind::solid, .2f, 1));
    // A tin sheet on concrete.
    CHECK(is(behind({{0.f, front}, {.001f, front, hard}, {.5f, back}}), Kind::barrier, 0.f, 1));
}

namespace
{
enum : u32
{
    wood,
    concrete,
};
const combat::Surface surfaces[]{{.3f, 100.f, true}, {1.f, 100.f, true}};

// A yard of 200 x 200 metres full of crates, posts and walls.
std::unique_ptr<CDB::MODEL> make_yard()
{
    tests::Random random{20261224};
    Faces faces;
    for (int x = -20; x < 20; ++x)
    {
        for (int z = -20; z < 20; ++z)
            faces.quad({x * 5.f, 0.f, z * 5.f}, {x * 5.f, 0.f, z * 5.f + 5.f}, {x * 5.f + 5.f, 0.f, z * 5.f + 5.f},
                {x * 5.f + 5.f, 0.f, z * 5.f}, concrete);
    }
    for (int i = 0; i < 4000; ++i)
    {
        const Fvector half{random(.05f, 1.5f), random(.2f, 2.f), random(.05f, 1.5f)};
        faces.box({random(-100.f, 100.f), half.y, random(-100.f, 100.f)}, half, i % 3 ? wood : concrete);
    }
    return faces.build();
}

struct Flying
{
    combat::Flight flight;
    float time{};
    RandomStream random{0, 0};
    u32 contacts{};
    bool ended{};

    bool operator==(const Flying& other) const
    {
        return contacts == other.contacts && ended == other.ended && time == other.time &&
            flight.origin.x == other.flight.origin.x && flight.origin.y == other.flight.origin.y &&
            flight.origin.z == other.flight.origin.z;
    }
};

// A frame of a bullet over the level alone: the way it goes, the faces it meets and what is behind them.
void fly(CDB::COLLIDER& collider, const CDB::MODEL& level, Flying& bullet, float left)
{
    const combat::Bullet armour{.armor_piercing = .6f};
    for (u32 contacts = 0; left > EPS && !bullet.ended; ++contacts)
    {
        const combat::Chord chord = combat::chord(bullet.flight, bullet.time, bullet.time + left, 1000.f);
        const float skin = bullet.time == 0.f && bullet.contacts ? combat::g_faces->one_place : 0.f;
        const Fvector start = Fvector().mad(chord.from, chord.direction, skin);
        collider.ray_query(CDB::OPT_ONLYNEAREST, &level, start, chord.direction, std::max(EPS, chord.length - skin));
        if (!collider.r_count())
        {
            left -= chord.end - chord.begin;
            bullet.time = chord.end;
            continue;
        }

        const CDB::RESULT face = *collider.r_begin();
        const float distance = face.range + skin, moment = chord.time_at(distance);
        const Fvector point = Fvector().mad(chord.from, chord.direction, distance);
        const Fvector normal = Fvector().mknormal(face.verts[0], face.verts[1], face.verts[2]);
        const combat::Surface& surface = surfaces[level.get_tris()[face.id].face.material];
        ++bullet.contacts;
        left -= moment - chord.begin;

        const combat::Strike strike = combat::strike(armour, chord.direction, bullet.flight.velocity_at(moment).magnitude(),
            normal, surface, {.65f, .5f}, bullet.random);
        if (strike.outcome == combat::Outcome::stopped || contacts == 32)
        {
            bullet.ended = true;
            break;
        }
        combat::Behind solid;
        if (strike.outcome == combat::Outcome::passed && normal.dotproduct(chord.direction) < 0.f)
            solid = combat::look_behind(collider, level, point, chord.direction, face.id, 1000.f, [&](const int triangle) {
                return combat::face_share(armour.armor_piercing, surfaces[level.get_tris()[triangle].face.material].resistance) > 0.f;
            });
        const float through = solid.kind == Kind::sheet ? combat::g_strikes->sheet_thickness : solid.distance;
        const float speed = strike.speed - surface.density * through;
        bullet.ended = solid.kind == Kind::barrier || speed < 1.f;
        bullet.flight.origin = solid.kind == Kind::solid ? Fvector().mad(point, chord.direction, solid.distance) : point;
        bullet.flight.velocity.mul(strike.direction, std::max(1.f, speed));
        bullet.time = 0.f;
    }
}

template <typename Pass>
double best_ms(Pass&& pass)
{
    double best = 1e9;
    for (int i = 0; i < 7; ++i)
    {
        const tests::Stopwatch watch;
        pass();
        best = std::min(best, watch.ms());
    }
    return best;
}
} // namespace

TEST(combat_bench, bullets)
{
    constexpr int frames = 8;
    constexpr size_t block = 16;
    const auto level = make_yard();
    for (const size_t count : {16u, 64u, 128u, 256u, 1024u})
    {
        tests::Random random{7};
        std::vector<Flying> fired(count);
        for (size_t i = 0; i < count; ++i)
        {
            fired[i].flight.origin.set(random(-60.f, 60.f), random(1.f, 5.f), random(-60.f, 60.f));
            fired[i].flight.velocity.set(random(-1.f, 1.f), random(-.1f, .1f), random(-1.f, 1.f)).normalize_safe().mul(700.f);
            fired[i].flight.gravity = 9.81f;
            fired[i].flight.drag = 1.5f;
            fired[i].random = RandomStream(7, u32(i));
        }

        std::vector<Flying> alone, shared;
        CDB::COLLIDER collider;
        const double alone_ms = best_ms([&] {
            alone = fired;
            for (int frame = 0; frame < frames; ++frame)
            {
                for (Flying& bullet : alone)
                    fly(collider, *level, bullet, 1.f / 60.f);
            }
        });
        std::vector<CDB::COLLIDER> colliders((count + block - 1) / block);
        const double shared_ms = best_ms([&] {
            shared = fired;
            for (int frame = 0; frame < frames; ++frame)
                TaskScheduler->ForEachIndex("colliders", colliders.size(), [&](const size_t index) {
                    for (size_t i = index * block, end = std::min(count, i + block); i < end; ++i)
                        fly(colliders[index], *level, shared[i], 1.f / 60.f);
                });
        });
        CHECK(alone == shared, "%zu bullets", count);
        u32 contacts = 0;
        for (const Flying& bullet : alone)
            contacts += bullet.contacts;
        const double per_bullet = 1e6 / double(count * frames);
        printf("    %4zu bullets: %6.0f ns a bullet and frame on one thread, %6.0f ns in blocks of %zu, %.2f contacts\n", count,
            alone_ms * per_bullet, shared_ms * per_bullet, block, double(contacts) / double(count));
    }
}

TEST(combat_bench, what_is_behind_a_face)
{
    struct Entry
    {
        Fvector point, direction;
        int triangle;
    };
    const auto level = make_yard();
    CDB::COLLIDER collider;
    tests::Random random{11};
    std::vector<Entry> entries;
    while (entries.size() < 2000)
    {
        const Fvector from{random(-60.f, 60.f), random(1.f, 5.f), random(-60.f, 60.f)};
        const Fvector direction = Fvector().set(random(-1.f, 1.f), random(-.1f, .1f), random(-1.f, 1.f)).normalize_safe();
        collider.ray_query(CDB::OPT_ONLYNEAREST | CDB::OPT_CULL, level.get(), from, direction, 200.f);
        if (collider.r_count())
            entries.push_back({Fvector().mad(from, direction, collider.r_begin()->range), direction, collider.r_begin()->id});
    }

    size_t solids = 0;
    const double search = best_ms([&] {
        solids = 0;
        for (const Entry& entry : entries)
            solids += combat::look_behind(collider, *level, entry.point, entry.direction, entry.triangle, 1000.f, [&](const int face) {
                return level->get_tris()[face].face.material == wood;
            }).kind == Kind::solid;
    });
    size_t faces = 0;
    const double every = best_ms([&] {
        faces = 0;
        for (const Entry& entry : entries)
        {
            collider.ray_query(0, level.get(), entry.point, entry.direction, 100.f);
            std::ranges::sort(*collider.r_get(), {}, &CDB::RESULT::range);
            faces += collider.r_count();
        }
    });
    printf("    the first face that decides: %5.0f ns, %.2f are solids\n", search * 1e6 / double(entries.size()),
        double(solids) / double(entries.size()));
    printf("    every face within 100 m:     %5.0f ns, %.1f faces\n", every * 1e6 / double(entries.size()),
        double(faces) / double(entries.size()));
}

TEST(combat_bench, blast)
{
    const auto level = make_yard();
    const combat::BlastSource source = combat::BlastSource::box({0.f, 1.f, 0.f}, {.05f, .05f, .05f});
    for (const size_t count : {10u, 40u})
    {
        tests::Random random{13};
        std::vector<combat::BlastBody> bodies;
        for (size_t i = 0; i < count; ++i)
        {
            Fmatrix place;
            place.rotateY(random(0.f, PI_MUL_2));
            place.c.set(random(-9.f, 9.f), 0.f, random(-9.f, 9.f));
            bodies.emplace_back(place, Fvector{0.f, .9f, 0.f}, Fvector{.36f, .9f, .31f});
        }
        const auto measure = [&](CDB::COLLIDER& collider, const combat::BlastBody& body) {
            return combat::blast_share(source, 10.f, body, [&](const Fvector& from, const Fvector& direction, const float range) {
                collider.ray_query(CDB::OPT_CULL, level.get(), from, direction, range);
                float share = 1.f;
                for (const CDB::RESULT& face : *collider.r_get())
                    share *= 1.f - surfaces[level->get_tris()[face.id].face.material].resistance;
                return share;
            });
        };

        std::vector<float> alone(count), shared(count);
        CDB::COLLIDER collider;
        const double alone_ms = best_ms([&] {
            for (size_t i = 0; i < count; ++i)
                alone[i] = measure(collider, bodies[i]);
        });
        std::vector<CDB::COLLIDER> colliders(count);
        const double shared_ms = best_ms([&] {
            TaskScheduler->ForEachIndex("colliders", count, [&](const size_t i) { shared[i] = measure(colliders[i], bodies[i]); });
        });
        CHECK(alone == shared, "%zu victims", count);
        printf("    %2zu victims: %6.0f ns a victim on one thread, %6.0f ns shared\n", count, alone_ms * 1e6 / double(count),
            shared_ms * 1e6 / double(count));
    }
}
