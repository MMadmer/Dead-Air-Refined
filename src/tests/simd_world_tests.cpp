// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The kernels of the world: the voxels of the air navigation and the way down the collision tree, at every level of
// instructions against the plain rule; and the loops over keys and matrices that were made faster beside them.
#include "xrCore/xrCore.h"
#include "xrCore/Animation/LoopSeam.h"
#include "xrCore/Cpu.h"
#include "xrCDB/Frustum.h"
#include "xrCDB/xrCDB.h"
#include "xrNav/AirCast.h"

#include "check.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>


namespace
{
// The levels this processor has.
std::vector<simd::Level> levels()
{
    std::vector<simd::Level> have{ simd::Level::Base };
    if (CPU::Has().avx2)
        have.push_back(simd::Level::Avx2);
    if (CPU::Has().avx512)
        have.push_back(simd::Level::Avx512);
    return have;
}

Fvector somewhere(tests::Random& dice, const Fvector& around, float size)
{
    return { around.x + dice(-size, size), around.y + dice(-size, size), around.z + dice(-size, size) };
}

using Corners = std::array<Fvector, 3>;

// Whether the body in the middle of a voxel touches a triangle: its box, its plane and its edges along the three axes.
void cast_plainly(const Corners& corners, const Nav::AirCastGrid& grid, std::vector<u64>& rows)
{
    const Fvector edges[3]{ Fvector().sub(corners[1], corners[0]), Fvector().sub(corners[2], corners[1]), Fvector().sub(corners[0], corners[2]) };
    const Fvector normal = Fvector().crossproduct(edges[0], edges[1]);
    const float along[3]{ std::abs(normal.x), std::abs(normal.y), std::abs(normal.z) };
    const u32 depth = along[0] > along[1] ? (along[0] > along[2] ? 0 : 2) : (along[1] > along[2] ? 1 : 2);
    if (along[depth] < 1e-9f)
        return;
    const float(&half)[3] = grid.half;
    const s32 size[3]{ grid.SIDE, grid.height, grid.SIDE };
    s32 first[3], last[3];
    for (u32 axis = 0; axis < 3; ++axis)
    {
        const auto [low, high] = std::minmax({ corners[0][axis], corners[1][axis], corners[2][axis] });
        first[axis] = std::max(0, s32(std::ceil(low - .5f - half[axis])));
        last[axis] = std::min(size[axis] - 1, s32(std::floor(high - .5f + half[axis])));
    }
    const u32 u = (depth + 1) % 3, v = (depth + 2) % 3;
    const float slope_u = -normal[u] / normal[depth], slope_v = -normal[v] / normal[depth];
    const float reach = std::abs(slope_u) * half[u] + std::abs(slope_v) * half[v] + half[depth];
    for (s32 y = first[1]; y <= last[1]; ++y)
        for (s32 z = first[2]; z <= last[2]; ++z)
            for (s32 x = first[0]; x <= last[0]; ++x)
            {
                const s32 at[3]{ x, y, z };
                const Fvector centre{ float(x) + .5f, float(y) + .5f, float(z) + .5f };
                const float plane = corners[0][depth] + slope_u * (centre[u] - corners[0][u]) + slope_v * (centre[v] - corners[0][v]);
                bool touches = at[depth] >= s32(std::ceil(plane - .5f - reach)) && at[depth] <= s32(std::floor(plane - .5f + reach));
                for (u32 axis = 0; axis < 3 && touches; ++axis)
                {
                    const u32 a = (axis + 1) % 3, b = (axis + 2) % 3;
                    const float turn = normal[axis] < 0.f ? -1.f : 1.f;
                    for (u32 edge = 0; edge < 3 && touches; ++edge)
                    {
                        const float of_a = -edges[edge][b] * turn, of_b = edges[edge][a] * turn;
                        const float rest = std::abs(of_a) * half[a] + std::abs(of_b) * half[b] - of_a * corners[edge][a] - of_b * corners[edge][b];
                        touches = of_a * centre[a] + of_b * centre[b] + rest >= 0.f;
                    }
                }
                if (touches)
                    rows[size_t(y) * grid.SIDE + z] |= u64(1) << x;
            }
}

// A ground of hills with things strewn over it.
struct Scene
{
    std::vector<Fvector> corners;
    std::vector<CDB::TRI> triangles;

    explicit Scene(u32 count)
    {
        tests::Random dice{ 41 };
        for (u32 i = 0; i < count; ++i)
        {
            const Fvector at{ dice(-60.f, 60.f), dice(-3.f, 3.f), dice(-60.f, 60.f) };
            const float size = dice.below(20) ? dice(.1f, 2.f) : 15.f;
            CDB::TRI triangle{};
            for (u32& corner : triangle.verts)
            {
                corner = u32(corners.size());
                corners.push_back(somewhere(dice, at, size));
            }
            triangle.dummy = i;
            triangles.push_back(triangle);
        }
    }
};

struct Box
{
    float low[3], high[3];
};
Box box_of(const CDB::Node& node, u32 branch)
{
    Box box;
    for (int axis = 0; axis < 3; ++axis)
    {
        box.low[axis] = node.origin[axis] + float(node.lo[axis][branch]) * node.step[axis];
        box.high[axis] = node.origin[axis] + float(node.hi[axis][branch]) * node.step[axis];
    }
    return box;
}
bool met_by_ray(const CDB::Node& node, u32 branch, const float* start, const float* inverse, float range)
{
    float in = -FLT_MAX, out = FLT_MAX;
    for (int axis = 0; axis < 3; ++axis)
    {
        const float from = (node.origin[axis] - start[axis]) * inverse[axis], step = node.step[axis] * inverse[axis];
        const float a = from + float(node.lo[axis][branch]) * step, b = from + float(node.hi[axis][branch]) * step;
        in = std::max(in, std::min(a, b));
        out = std::min(out, std::max(a, b));
    }
    out *= 1.0000006f;
    return out >= 0.f && out >= in && in <= range;
}
// The triangles below a node whose boxes a query meets, in their order.
template <typename Meets>
void collect(const CDB::Node* nodes, u32 number, const Meets& meets, std::vector<u32>& found)
{
    const CDB::Node& node = nodes[number];
    for (u32 i = 0; node.there >> i; ++i)
        if (meets(node, i))
            node.branch[i] & 1 ? found.push_back(node.branch[i] >> 1) : collect(nodes, node.branch[i] >> 1, meets, found);
}

struct Taken
{
    std::vector<u32> numbers;
    u32 most; // and then enough

    static bool take(void* taker, const u32* numbers, u32 count)
    {
        Taken& taken = *static_cast<Taken*>(taker);
        for (u32 i = 0; i < count; ++i)
        {
            taken.numbers.push_back(numbers[i]);
            if (taken.numbers.size() == taken.most)
                return false;
        }
        return true;
    }
};
} // namespace

TEST(simd_world, triangles_fill_the_voxels_they_touch)
{
    tests::Random dice{ 7 };
    constexpr float voxel = .25f;
    const Fvector corner{ 100.f, -20.f, 40.f };
    for (const s32 height : { 64, 192 })
        for (const Fvector& half : { Fvector{ .5f, .5f, .5f }, Fvector{ 1.4f, 3.6f, 1.4f }, Fvector{ 6.f, 2.f, 6.f } })
        {
            Nav::AirCastGrid grid{ { corner.x, corner.y, corner.z }, voxel, { half.x, half.y, half.z }, height };
            std::vector<Corners> triangles;
            for (u32 i = 0; i < 120; ++i)
            {
                const Fvector at{ corner.x + dice(-2.f, 18.f), corner.y + dice(-2.f, float(height) * voxel + 2.f), corner.z + dice(-2.f, 18.f) };
                const float size = i % 4 ? dice(.05f, 1.5f) : 12.f;
                Corners& made = triangles.emplace_back();
                for (Fvector& one : made)
                    one = somewhere(dice, at, size);
                if (i % 9 == 0) // flat along an axis, on the very side of a voxel
                    made[0][i % 3] = made[1][i % 3] = made[2][i % 3] = corner[i % 3] + float(i % 60) * voxel;
                if (i % 40 == 0) // no area
                    made[2] = made[1];
            }
            std::vector<u64> wanted(size_t(height) * grid.SIDE);
            for (const Corners& triangle : triangles)
            {
                Corners inside;
                for (int i = 0; i < 3; ++i)
                    for (int axis = 0; axis < 3; ++axis)
                        inside[i][axis] = (triangle[i][axis] - corner[axis]) * (1.f / voxel);
                cast_plainly(inside, grid, wanted);
            }
            for (const simd::Level level : levels())
            {
                std::vector<u64> got(wanted.size());
                simd::air_cast.at(level).add(&triangles[0][0].x, triangles.size(), grid, got.data());
                size_t wrong = 0;
                for (size_t row = 0; row < got.size(); ++row)
                    wrong += got[row] != wanted[row];
                CHECK(!wrong, "%s: %zu rows of a column %d high differ", simd::name(level), wrong, height);
            }
        }
}

TEST(simd_world, a_tree_is_walked_alike_at_every_level)
{
    for (const u32 count : { 2u, 3u, 9u, 2500u })
    {
        const Scene scene(count);
        CDB::Tree tree;
        tree.build(scene.corners.data(), scene.triangles.data(), count);
        const CDB::Node* const nodes = tree.root();
        const auto numbers = CDB::numbers_of(scene.triangles.data());
        std::vector<u32> all;
        collect(nodes, 0, [](const CDB::Node&, u32) { return true; }, all);
        std::ranges::sort(all);
        CHECK(all.size() == count && all.front() == 0 && all.back() == count - 1, "%zu of %u triangles are in the tree", all.size(), count);

        tests::Random dice{ 19 };
        for (u32 i = 0; i < 150; ++i)
        {
            const Fvector start = somewhere(dice, {}, i % 3 ? 40.f : 3.f);
            Fvector dir = somewhere(dice, {}, 1.f);
            if (i % 5 == 0)
                dir[i % 3] = 0.f;
            dir.normalize_safe();
            float inverse[3];
            for (int axis = 0; axis < 3; ++axis)
                inverse[axis] = 1.f / (std::abs(dir[axis]) < 1e-18f ? std::copysign(1e-18f, dir[axis]) : dir[axis]);
            const float range = dice(1.f, 120.f), reach = dice(.1f, 9.f);
            const Box asked{ { start.x - reach, start.y - reach, start.z - reach }, { start.x + reach, start.y + reach, start.z + reach } };

            std::vector<u32> on_ray, in_box;
            collect(nodes, 0, [&](const CDB::Node& node, u32 branch) { return met_by_ray(node, branch, &start.x, inverse, range); }, on_ray);
            collect(nodes, 0, [&](const CDB::Node& node, u32 branch) {
                const Box box = box_of(node, branch);
                bool meets = true;
                for (int axis = 0; axis < 3; ++axis)
                    meets = meets && box.low[axis] <= asked.high[axis] && box.high[axis] >= asked.low[axis];
                return meets;
            }, in_box);

            // A made-up distance: every triangle on the ray lies somewhere along it, a third of them off it.
            const auto distance = [&](u32 number) { return number % 3 ? float(number * 37 % 1000) * range / 900.f : FLT_MAX; };
            struct Nearest
            {
                const decltype(distance)& of;
                float range;
                std::vector<u32> numbers;
            };
            std::vector<u32> asked_for;
            for (const simd::Level level : levels())
            {
                const TreeWalkKernels& walk = simd::tree_walk.at(level);
                for (const u32 together : { 1u, 8u, TreeWalkKernels::HELD })
                    for (const u32 most : { u32(-1), 5u })
                    {
                        const auto same = [most](const Taken& taken, const std::vector<u32>& wanted) {
                            return std::ranges::equal(taken.numbers, std::span(wanted).first(std::min<size_t>(wanted.size(), most)));
                        };
                        Taken ray{ {}, most }, box{ {}, most };
                        walk.ray(nodes, numbers, &start.x, inverse, range, together, &ray, Taken::take);
                        walk.box(nodes, numbers, asked.low, asked.high, together, &box, Taken::take);
                        CHECK(same(ray, on_ray), "%s: a ray through %u triangles, %u together", simd::name(level), count, together);
                        CHECK(same(box, in_box), "%s: a box among %u triangles, %u together", simd::name(level), count, together);
                    }
                Nearest nearest{ distance, range, {} };
                walk.nearest(nodes, numbers, &start.x, inverse, range, &nearest, [](void* taker, u32 number) {
                    Nearest& so_far = *static_cast<Nearest*>(taker);
                    so_far.numbers.push_back(number);
                    so_far.range = std::min(so_far.range, so_far.of(number));
                    return so_far.range;
                });
                if (level == simd::Level::Base)
                    asked_for = nearest.numbers;
                CHECK(nearest.numbers == asked_for, "%s: the closest first goes another way", simd::name(level));
                for (const u32 number : nearest.numbers)
                    CHECK(std::ranges::find(on_ray, number) != on_ray.end(), "%s: %u is not on the ray", simd::name(level), number);
            }
        }
    }
}

TEST(simd_world, one_hit_is_one_of_all_the_hits)
{
    const Scene scene(2500);
    CDB::MODEL model;
    model.build(scene.corners.data(), u32(scene.corners.size()), scene.triangles.data(), u32(scene.triangles.size()));
    CDB::COLLIDER all, one;
    tests::Random dice{ 23 };
    u32 met = 0;
    for (u32 i = 0; i < 400; ++i)
    {
        const Fvector start = somewhere(dice, {}, 30.f);
        const Fvector dir = somewhere(dice, {}, 1.f).normalize_safe();
        for (const u32 cull : { 0u, u32(CDB::OPT_CULL) })
        {
            all.ray_query(cull, &model, start, dir, 80.f);
            const CDB::RESULT* nearest = nullptr;
            for (const CDB::RESULT& hit : *all.r_get())
                if (!nearest || hit.range < nearest->range || (hit.range == nearest->range && hit.id < nearest->id))
                    nearest = &hit;
            met += nearest != nullptr;

            one.ray_query(cull | CDB::OPT_ONLYNEAREST, &model, start, dir, 80.f);
            CHECK(one.r_count() == (nearest ? 1u : 0u) && (!nearest || (one.r_begin()->id == nearest->id && one.r_begin()->range == nearest->range)));
            one.ray_query(cull | CDB::OPT_ONLYFIRST, &model, start, dir, 80.f);
            CHECK(one.r_count() == (nearest ? 1u : 0u) && (!nearest || one.r_begin()->id == all.r_begin()->id));
            CDB::RAY_HIT hit;
            const bool found = CDB::ray_nearest(cull, model, start, dir, 80.f, nullptr, nullptr, hit);
            CHECK(found == (nearest != nullptr) && (!found || (hit.id == u32(nearest->id) && hit.range == nearest->range)));
        }
    }
    CHECK(met > 200, "%u rays met anything: they say little", met);
}

TEST(simd_world, a_view_holds_the_triangles_that_reach_into_it)
{
    const Scene scene(2500);
    CDB::MODEL model;
    model.build(scene.corners.data(), u32(scene.corners.size()), scene.triangles.data(), u32(scene.triangles.size()));
    CDB::COLLIDER asked;
    tests::Random dice{ 29 };
    for (u32 i = 0; i < 40; ++i)
    {
        Fmatrix view, projection, full;
        view.setHPB(dice(-PI, PI), dice(-1.f, 1.f), 0.f);
        view.c = somewhere(dice, {}, 40.f);
        view.invert();
        projection.build_projection(deg2rad(60.f), 9.f / 16.f, .1f, 70.f);
        full.mul(projection, view);
        CFrustum frustum;
        frustum.CreateFromMatrix(full, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);

        std::vector<u32> wanted, got;
        for (u32 number = 0; number < scene.triangles.size(); ++number)
        {
            sPoly corners, clipped;
            for (const u32 corner : scene.triangles[number].verts)
                corners.push_back(scene.corners[corner]);
            if (frustum.ClipPoly(corners, clipped))
                wanted.push_back(number);
        }
        asked.frustum_query(CDB::OPT_FULL_TEST, &model, frustum);
        for (const CDB::RESULT& one : *asked.r_get())
            got.push_back(u32(one.id));
        std::ranges::sort(got);
        CHECK(got == wanted, "%zu triangles, not %zu", got.size(), wanted.size());
    }
}

TEST(simd_world, a_product_of_matrices_is_that_of_its_numbers)
{
    tests::Random dice{ 3 };
    for (u32 i = 0; i < 200; ++i)
    {
        Fmatrix a, b, product;
        for (u32 at = 0; at < 16; ++at)
        {
            a[at / 4][at % 4] = dice(-8.f, 8.f);
            b[at / 4][at % 4] = dice(-8.f, 8.f);
        }
        product.mul(a, b);
        bool same = true;
        for (u32 row = 0; row < 4; ++row)
            for (u32 column = 0; column < 4; ++column)
                same = same && product[row][column] == a[0][column] * b[row][0] + a[1][column] * b[row][1] + a[2][column] * b[row][2] + a[3][column] * b[row][3];
        CHECK(same);
    }
}

namespace
{
// A bone that swings once in a clip and stops short of where it began.
std::vector<CKeyQR> swinging(u32 frames, float share, float size)
{
    std::vector<CKeyQR> keys;
    for (u32 i = 0; i < frames; ++i)
    {
        const float half = .5f * size * std::sin(PI_MUL_2 * share * float(i) / float(frames - 1) + .7f);
        keys.push_back({ s16(std::sin(half) * KEY_Quant), 0, 0, s16(std::cos(half) * KEY_Quant) });
    }
    return keys;
}
float turned(const CKeyQR& key) { return 2.f * std::atan2(float(key.x), float(key.w)); }
} // namespace

TEST(simd_world, a_loop_closes_and_keeps_its_middle)
{
    constexpr u32 frames = 61;
    const std::vector<CKeyQR> keys = swinging(frames, .94f, .8f);
    xr_vector<anim_loop::RawTrack> tracks(1);
    tracks[0].r = keys.data();
    xr_vector<anim_loop::BuiltTrack> built;
    const anim_loop::Result closed = anim_loop::Close(tracks, { u16(-1) }, frames, 0, built);
    CHECK(closed.rebuilt == 1 && !closed.parted && closed.worst_after < closed.worst_before, "%u rebuilt, %g to %g", closed.rebuilt,
        closed.worst_before, closed.worst_after);
    if (built.empty() || !built[0].rot)
        return;
    const xr_vector<CKeyQR>& made = built[0].r;
    CHECK(made.size() == frames && made.front() == made.back());
    for (u32 i = 13; i < 47; ++i)
        CHECK(made[i] == keys[i], "key %u is another one", i);
    const auto step = [&](u32 i) { return turned(made[(i + 1) % (frames - 1)]) - turned(made[i % (frames - 1)]); };
    float kink = 0.f;
    for (u32 i = 0; i + 1 < frames; ++i)
        kink = std::max(kink, std::abs(step(i + 1) - step(i)));
    CHECK(kink < .02f, "the turn changes by %g in a frame", kink);
}

TEST(simd_world, bones_that_hold_each_other_are_not_parted)
{
    // Two arms from one root, a metre long; one hand moves along with the other, and only one arm has a seam to close.
    constexpr u32 frames = 61;
    const std::vector<CKeyQR> still(frames, CKeyQR{ 0, 0, 0, s16(KEY_Quant) }), open = swinging(frames, .94f, .8f);
    xr_vector<anim_loop::RawTrack> tracks(5);
    xr_vector<anim_loop::BuiltTrack> built;
    for (anim_loop::RawTrack& track : tracks)
    {
        track.flags = flRKeyAbsent;
        track.r = still.data();
    }
    tracks[1].flags = 0;
    tracks[1].r = open.data();
    tracks[2].init_t = tracks[4].init_t = { 0.f, 0.f, 1.f };
    const xr_vector<u16> parents{ u16(-1), 0, 1, 0, 3 };
    // The other hand stands still: the way between the two is as long as the swing, and the seam may change a little of it.
    CHECK(anim_loop::Close(tracks, parents, frames, 0, built).rebuilt == 1);
    // It does the same, but its keys are no loop to be rebuilt: its hand and the first one's stay together in the clip.
    std::vector<CKeyQT16> places;
    for (const CKeyQR& key : open)
    {
        const float turn = turned(key);
        places.push_back({ 0, s16(-std::sin(turn) * 32000.f), s16(std::cos(turn) * 32000.f) });
    }
    tracks[4].flags = flRKeyAbsent | flTKeyPresent | flTKey16IsBit;
    tracks[4].t = places.data();
    tracks[4].size_t_ = { 1.f / 32000.f, 1.f / 32000.f, 1.f / 32000.f };
    tracks[4].init_t = {};
    const anim_loop::Result both = anim_loop::Close(tracks, parents, frames, 0, built);
    CHECK(both.rebuilt == 2 || both.parted, "%u rebuilt, parted %d", both.rebuilt, int(both.parted));
}
