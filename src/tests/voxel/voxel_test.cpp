// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The proof of the voxel terrain core through its public interface, its measurements (argument: bench) and a level's
// terrain to look at in the game (arguments: make <file> <x> <y> <z> <columns along a side> <voxel>; x, y, z its middle).
#include "xrVoxel/xrVoxel.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

namespace
{
std::atomic<int> g_failed{0};
#define CHECK(x, ...) \
    do \
    { \
        if (!(x) && ++g_failed < 40) \
        { \
            std::printf("FAILED line %d: %s ", __LINE__, #x); \
            std::printf("" __VA_ARGS__); \
            std::printf("\n"); \
        } \
    } while (false)

struct Release
{
    void operator()(vox_field* f) const { vox_release(f); }
    void operator()(vox_mesh* m) const { vox_mesh_free(m); }
    void operator()(vox_stream* s) const { vox_stream_destroy(s); }
    void operator()(vox_collider* c) const { vox_collider_destroy(c); }
};
using Field = std::unique_ptr<vox_field, Release>;
using MeshPtr = std::unique_ptr<vox_mesh, Release>;
using Stream = std::unique_ptr<vox_stream, Release>;
using Collider = std::unique_ptr<vox_collider, Release>;

double now() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

struct Random
{
    uint32_t seed;
    uint32_t next() { return seed = seed * 1664525 + 1013904223; }
    float operator()(float lo, float hi) { return lo + (hi - lo) * float(next() >> 8) / float(1 << 24); }
};

const vox_material kMaterials[] = {
    {"grass", "grnd\\grnd_dry_gr", "materials\\grass", 3.f, 1, 2, VOX_MATERIAL_GRASS},
    {"dirt", "grnd\\grnd_land_01", "materials\\earth", 2.f, 2, 1, 0},
    {"rock", "grnd\\grnd_rocks_02", "materials\\stone", 4.f, 2, 2, 0},
    {"base", "grnd\\grnd_concrete_01", "materials\\concrete", 4.f, 3, 3, VOX_MATERIAL_FIXED},
};

constexpr float kOrigin[3] = {0.f, 0.f, 0.f};
constexpr uint64_t kFrozen = 0x049b92082c634ddb;

// A flat field round its middle, its ground 10 m below.
Field make(uint32_t side, float voxel = 0.5f, const float* middle = kOrigin)
{
    const float half = float(side) * voxel * 0.5f;
    const vox_desc d{{middle[0] - half, middle[1] - 50.f, middle[2] - half}, voxel, {side, side}, 512};
    return Field(vox_create(&d, kMaterials, 4, 40.f));
}

vox_op op(uint32_t kind, uint32_t shape, float x, float y, float z, float size)
{
    vox_op o{};
    o.kind = kind;
    o.shape = shape;
    o.a[0] = o.b[0] = x;
    o.a[1] = o.b[1] = y;
    o.a[2] = o.b[2] = z;
    o.size[0] = o.size[1] = o.size[2] = size;
    o.strength = 1.f;
    o.material = VOX_NO_MATERIAL;
    return o;
}

Field edit(const Field& f, const std::vector<vox_op>& ops, vox_edit_info* info = nullptr)
{
    Field out(vox_edit(f.get(), ops.data(), uint32_t(ops.size()), info));
    CHECK(out, "%s", vox_error());
    return out;
}

float top(const Field& f, float x, float z) { return vox_height_at(f.get(), x, z); }

// Hills, a cave with two mouths, a pit and an overhang.
Field landscape(uint32_t side, float voxel = 0.5f, const float* middle = kOrigin)
{
    const float mx = middle[0], my = middle[1], mz = middle[2];
    vox_op hills = op(VOX_NOISE, VOX_RECT, mx, my, mz, float(side) * voxel * 0.5f + 1.f);
    hills.value = 18.f;
    hills.wave = 160.f;
    hills.seed = 7;
    vox_op grain = hills;
    grain.value = 1.2f;
    grain.wave = 14.f;
    vox_op paint = op(VOX_PAINT, VOX_ROUND, mx + 20, my, mz + 10, 24);
    paint.material = 1;
    paint.edge = 6;
    const Field f = edit(make(side, voxel, middle), {hills, grain, paint});
    const float y = top(f, mx, mz);
    vox_op cave = op(VOX_DIG, VOX_ROUND, mx - 14, y - 2.f, mz, 3.f);
    cave.b[0] = mx + 14;
    cave.b[1] = y - 9.f;
    vox_op out = cave;
    out.a[0] = mx + 30;
    out.a[1] = y + 2.f;
    const vox_op pit = op(VOX_DIG, VOX_ROUND, mx + 5, top(f, mx + 5, mz + 30), mz + 30, 4.f);
    vox_op shelf = op(VOX_FILL, VOX_RECT, mx, y + 9.f, mz - 20, 5.f);
    shelf.size[1] = 0.8f;
    shelf.heading = 0.6f;
    shelf.material = 2;
    return edit(f, {cave, out, pit, shelf});
}

// ---- the proofs ---------------------------------------------------------------------------------------------------------

void test_field()
{
    const Field f = make(256);
    CHECK(std::abs(top(f, 3.3f, -7.1f) - -10.f) < 0.01f);
    vox_stats s;
    vox_get_stats(f.get(), &s);
    CHECK(s.shared_tiles == s.tiles - 1 && s.bricks == 0 && s.edited_tiles == 0);
    const float in[3] = {0, -12, 0}, out[3] = {0, -8, 0};
    CHECK(vox_density_at(f.get(), in) < -1.5f && vox_density_at(f.get(), out) > 1.5f);

    // A raise moves the surface, leaves alone what it did not reach, and says where it was.
    vox_op raise = op(VOX_RAISE, VOX_ROUND, 10, 0, 10, 8);
    raise.value = 3;
    raise.edge = 4;
    vox_edit_info info;
    const Field g = edit(f, {raise}, &info);
    CHECK(std::abs(top(g, 10, 10) - -7.f) < 0.02f && std::abs(top(g, 30, 30) - -10.f) < 0.01f);
    CHECK(info.box.lo[0] >= 1.f && info.box.hi[0] <= 19.f && info.added > 150.f && info.removed == 0.f, "%f %f %f", info.box.lo[0], info.box.hi[0], info.added);
    vox_get_stats(g.get(), &s);
    CHECK(s.edited_tiles > 0 && s.edited_tiles < 20 && s.bricks == 0);
    CHECK(vox_hash(f.get()) != vox_hash(g.get()));
    CHECK(edit(g, {op(VOX_PAINT, VOX_ROUND, 1000, 0, 1000, 4)}).get() == g.get());

    // A dig under the surface makes bricks; a wide shallow one folds back to heights.
    const Field cave = edit(f, {op(VOX_DIG, VOX_ROUND, 0, -18, 0, 4)});
    vox_get_stats(cave.get(), &s);
    CHECK(s.bricks > 0);
    float floors[4]{};
    uint32_t n = vox_floors(cave.get(), 0, 0, 1.8f, floors, 4);
    CHECK(n == 2 && std::abs(floors[0] - -10.f) < 0.05f && std::abs(floors[1] - -22.f) < 0.1f, "%u %f %f", n, floors[0], floors[1]);
    const float middle[3] = {0, -18, 0};
    CHECK(vox_material_at(cave.get(), middle) == 2);
    const Field dent = edit(f, {op(VOX_DIG, VOX_ROUND, 0, 8, 0, 20)});
    vox_get_stats(dent.get(), &s);
    CHECK(s.bricks == 0 && std::abs(top(dent, 0, 0) - -12.f) < 0.05f, "%u %f", s.bricks, top(dent, 0, 0));

    // The surface over a cave is raised and lowered without the cave; lowered into it, it opens.
    vox_op up = op(VOX_RAISE, VOX_ROUND, 0, 0, 0, 12);
    up.value = 2;
    n = vox_floors(edit(cave, {up}).get(), 0, 0, 1.8f, floors, 4);
    CHECK(n == 2 && std::abs(floors[0] - -8.f) < 0.05f && std::abs(floors[1] - -22.f) < 0.1f, "%u %f %f", n, floors[0], floors[1]);
    up.value = -6;
    n = vox_floors(edit(cave, {up}).get(), 0, 0, 1.8f, floors, 4);
    CHECK(n == 1 && std::abs(floors[0] - -22.f) < 0.1f, "%u %f", n, floors[0]);

    // A tower that goes leaves the ground as it was, the air that leaned on its walls with it: cut to a height, and dug.
    vox_op tower = op(VOX_FILL, VOX_RECT, 3, -6, 5, 3);
    tower.size[1] = 6;
    const Field towered = edit(f, {tower});
    CHECK(std::abs(top(towered, 3, 5) - 0.f) < 0.05f, "%f", top(towered, 3, 5));
    vox_op cut = op(VOX_LEVEL, VOX_RECT, 3, 0, 5, 3), raised = cut;
    cut.value = -10;
    raised.value = -9.5f;
    raised.size[0] = raised.size[2] = 4;
    vox_op scoop = tower;
    scoop.kind = VOX_DIG;
    scoop.a[1] = scoop.b[1] = -4;
    for (const auto& [by, height] : {std::pair{cut, -10.f}, std::pair{raised, -9.5f}, std::pair{scoop, -10.f}})
    {
        const Field bare = edit(towered, {by});
        for (float z = -0.5f; z <= 10.5f; z += 0.25f)
            for (float x = -2.5f; x <= 8.5f; x += 0.25f)
            {
                const float away = std::max(std::abs(x - 3.f), std::abs(z - 5.f)) - by.size[0], y = top(bare, x, z);
                const bool on = away <= -0.5f;
                CHECK(std::abs(y - (on ? height : -10.f)) < 0.02f || (!on && away < 0.5f && y > -10.01f && y < height + 0.01f), "%u at %.2f %.2f: %f", by.kind, x, z, y);
            }
        vox_get_stats(bare.get(), &s);
        CHECK(s.bricks == 0, "%u: %u", by.kind, s.bricks);
    }

    // Matter that stays in a running game.
    vox_op coat = op(VOX_COAT, VOX_RECT, 0, -20, 0, 40);
    coat.material = 3;
    const Field hard = edit(f, {coat});
    vox_op dig = op(VOX_DIG, VOX_ROUND, 0, -10, 0, 3);
    CHECK(top(edit(hard, {dig}), 0, 0) < -12.f);
    dig.flags = VOX_OP_RUNTIME;
    CHECK(edit(hard, {dig}).get() == hard.get());

    const vox_op wrong = op(99, 0, 0, 0, 0, 1);
    CHECK(!vox_edit(f.get(), &wrong, 1, nullptr) && *vox_error());

    // Digs and fills over hills, caves and walls, again and again: nothing outside an edit's box moves, and nothing inside
    // it by more than its reach.
    Field ground = landscape(256);
    Random random{77};
    for (int i = 0; i < 120; ++i)
    {
        const float x = random(-50, 50), z = random(-50, 50), r = random(1, 4), y = top(ground, x, z) + random(-6, i % 5 ? 3.f : 14.f);
        vox_edit_info made;
        Field next = edit(ground, {op(i & 1 ? VOX_DIG : VOX_FILL, i & 2 ? VOX_RECT : VOX_ROUND, x, y, z, r)}, &made);
        uint32_t outside = 0, through = 0;
        for (float pz = -63.5f; pz < 63; pz += 0.5f)
            for (float px = -63.5f; px < 63; px += 0.5f)
            {
                const float was = top(ground, px, pz), is = top(next, px, pz);
                if (was == is)
                    continue;
                outside += px < made.box.lo[0] || px > made.box.hi[0] || pz < made.box.lo[2] || pz > made.box.hi[2];
                // (A column may open onto a cave below it: it falls to the cave's floor, never to the field's.)
                through += is < made.box.lo[1] || is < -45.f;
            }
        CHECK(!outside && !through, "edit %d at %.2f %.2f %.2f: %u columns outside, %u to the floor", i, x, y, z, outside, through);
        // What is matter and what is air stays so everywhere but at the body.
        uint32_t turned = 0;
        const float reach = r + 1.5f;
        for (float pz = z - reach - 4; pz < z + reach + 4; pz += 0.5f)
            for (float px = x - reach - 4; px < x + reach + 4; px += 0.5f)
                for (float py = std::max(y - 25, -49.f); py < y + 25; py += 0.5f)
                {
                    if (std::abs(px - x) < reach && std::abs(py - y) < reach && std::abs(pz - z) < reach)
                        continue;
                    const float p[3] = {px, py, pz}, was = vox_density_at(ground.get(), p), is = vox_density_at(next.get(), p);
                    turned += (was < -0.01f && is > 0.01f) || (was > 0.01f && is < -0.01f);
                }
        CHECK(!turned, "edit %d (%s) at %.2f %.2f %.2f: %u points turned away from it", i, i & 1 ? "dig" : "fill", x, y, z, turned);
        ground = std::move(next);
    }
}

// Strokes, roads and masks; and what an operation makes is what it made.
void test_strokes()
{
    const Field f = make(256);
    const float line[] = {-30, 0, -10, 10, 0, -10, 10, 0, 30};
    vox_op ridge = op(VOX_RAISE, VOX_PATH, 0, 0, 0, 6);
    ridge.data = line;
    ridge.data_size[0] = 3;
    ridge.data_size[1] = 3;
    ridge.edge = 4;
    ridge.value = 5;
    const Field g = edit(f, {ridge});
    for (const auto& [x, z] : {std::pair{-30.f, -10.f}, {0.f, -10.f}, {10.f, -10.f}, {10.f, 20.f}, {9.f, -9.f}})
        CHECK(std::abs(top(g, x, z) - -5.f) < 0.02f, "%f %f: %f", x, z, top(g, x, z));
    CHECK(top(g, -10, 10) == top(f, -10, 10) && std::abs(top(g, 0, -14) - -7.5f) < 0.05f, "%f", top(g, 0, -14));

    // A road keeps the heights of its points, a tunnel follows them underground.
    const float way[] = {-40, -10, 0, 0, -4, 0, 40, -4, 20};
    vox_op road = op(VOX_RAMP, VOX_PATH, 0, 0, 0, 4);
    road.data = way;
    road.data_size[0] = road.data_size[1] = 3;
    road.edge = 1;
    road.material = 2;
    const Field h = edit(f, {road});
    CHECK(std::abs(top(h, -20, 0) - -7.f) < 0.02f && std::abs(top(h, 20, 10) - -4.f) < 0.02f, "%f %f", top(h, -20, 0), top(h, 20, 10));
    const float on[3] = {-20, -7.2f, 0};
    CHECK(vox_material_at(h.get(), on) == 2);
    const float deep[] = {-30, -20, 0, 0, -26, 10, 30, -20, 0};
    vox_op tunnel = op(VOX_DIG, VOX_PATH, 0, 0, 0, 2.5f);
    tunnel.data = deep;
    tunnel.data_size[0] = tunnel.data_size[1] = 3;
    const Field t = edit(f, {tunnel});
    float floors[4]{};
    CHECK(vox_floors(t.get(), 0, 10, 1.8f, floors, 4) == 2 && std::abs(floors[1] - -28.5f) < 0.15f, "%f", floors[1]);
    CHECK(top(t, 0, 10) == top(f, 0, 10));

    const float mask[] = {0, 1, 0, 1};
    vox_op paint = op(VOX_PAINT, VOX_RECT, 0, 0, 0, 20);
    paint.data = mask;
    paint.data_size[0] = paint.data_size[1] = 2;
    paint.material = 3;
    const Field p = edit(f, {paint});
    const float left[3] = {-17, -10.2f, 0}, right[3] = {19.5f, -10.2f, 0};
    CHECK(vox_material_at(p.get(), left) == 0 && vox_material_at(p.get(), right) == 3);

    // A picture lies within the fall-off and goes on over it as it ends; with the fall-off of a voxel outside the field
    // the outermost columns take all of it.
    std::vector<float> slope_map(33 * 33);
    for (size_t i = 0; i < slope_map.size(); ++i)
        slope_map[i] = -30.f + float(i % 33);
    vox_op imprint = op(VOX_IMPRINT, VOX_RECT, 0, 0, 0, 24);
    imprint.data = slope_map.data();
    imprint.data_size[0] = imprint.data_size[1] = 33;
    imprint.edge = 8;
    const Field laid = edit(f, {imprint});
    CHECK(std::abs(top(laid, -15.5f, 0) - -29.5f) < 0.1f && std::abs(top(laid, 0, 0) - -14.f) < 0.1f &&
            std::abs(top(laid, 15.5f, 10) - 1.5f) < 0.1f,
        "%f %f %f", top(laid, -15.5f, 0), top(laid, 0, 0), top(laid, 15.5f, 10));
    CHECK(top(laid, 25, 0) == top(f, 25, 0) && top(laid, 20, 0) > -10.f && top(laid, 20, 0) < 2.1f, "%f", top(laid, 20, 0));
    imprint.size[0] = imprint.size[2] = 64.5f;
    imprint.edge = 0.5f;
    const Field whole = edit(f, {imprint});
    CHECK(std::abs(top(whole, -64, -64) - -30.f) < 0.05f && std::abs(top(whole, -64, 0) - -30.f) < 0.05f &&
            std::abs(top(whole, 63.5f, 63.5f) - 1.75f) < 0.3f,
        "%f %f %f", top(whole, -64, -64), top(whole, -64, 0), top(whole, 63.5f, 63.5f));

    vox_box box;
    vox_diff(f.get(), g.get(), &box);
    CHECK(box.lo[0] <= -35.f && box.lo[0] >= -44.f && box.hi[2] >= 35.f && box.hi[2] <= 44.f, "%f %f", box.lo[0], box.hi[2]);
    vox_diff(g.get(), g.get(), &box);
    CHECK(box.lo[0] > box.hi[0]);
    vox_diff(f.get(), make(256).get(), &box);
    CHECK(box.lo[0] > box.hi[0]);

    vox_op bad = ridge;
    bad.data = nullptr;
    CHECK(!vox_edit(f.get(), &bad, 1, nullptr));

    // Frozen: a scene written as operations is the same ground under every later library.
    vox_op smooth = op(VOX_SMOOTH, VOX_ROUND, 5, 0, 5, 30), level = op(VOX_LEVEL, VOX_RECT, -20, 0, 25, 9);
    smooth.edge = 8;
    level.value = -6.5f;
    level.edge = 3;
    level.heading = 0.4f;
    vox_op coat = op(VOX_COAT, VOX_ROUND, 5, -10, 5, 6), soften = op(VOX_SOFTEN, VOX_ROUND, -14, -9, 0, 5);
    coat.material = 1;
    soften.edge = 2;
    vox_op slope = op(VOX_RAMP, VOX_ROUND, -50, -10, -50, 5);
    slope.b[0] = -20;
    slope.b[1] = -2;
    std::vector<float> heights(32 * 32);
    for (size_t i = 0; i < heights.size(); ++i)
        heights[i] = -12.f + float(i % 32) * 0.3f + float(i / 32) * 0.1f;
    vox_op map = op(VOX_IMPRINT, VOX_RECT, 40, 0, 40, 18);
    map.data = heights.data();
    map.data_size[0] = map.data_size[1] = 32;
    map.edge = 4;
    const uint64_t hash = vox_hash(edit(landscape(256), {ridge, road, tunnel, paint, smooth, level, coat, soften, slope, map}).get());
    CHECK(hash == kFrozen, "0x%016llx", hash);
}

// A save's edits over a base whose palette is another by now.
void test_palette()
{
    const Field f = make(128);
    vox_op paint = op(VOX_PAINT, VOX_ROUND, 0, 0, 0, 8), pit = op(VOX_DIG, VOX_ROUND, 10, -12, 10, 3);
    paint.material = 3;
    std::vector<uint8_t> bytes;
    vox_save_edits(edit(f, {paint, pit}).get(),
        [](void* ctx, const void* data, uint64_t size) {
            auto& to = *static_cast<std::vector<uint8_t>*>(ctx);
            to.insert(to.end(), static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + size);
        },
        &bytes);
    const vox_material later[] = {kMaterials[0], kMaterials[3], kMaterials[1], kMaterials[2]};
    const Field base(vox_with_materials(f.get(), later, 4));
    const Field back(vox_load_edits(base.get(), bytes.data(), bytes.size(), nullptr));
    CHECK(back, "%s", vox_error());
    const float p[3] = {0, -10.2f, 0}, grass[3] = {20, -10.2f, -20};
    CHECK(vox_material_at(back.get(), p) == 1 && vox_material_at(back.get(), grass) == 0);
}

using Place = std::array<int32_t, 3>;
using Path = std::array<Place, 2>; // a vertex's own place and where it morphs to

// Every chunk's mesh is closed against its neighbours, and where its vertices morph to is the next level's mesh.
void test_meshes()
{
    const Field f = landscape(256);
    for (uint32_t level = 0; level < 3; ++level)
    {
        const int32_t count = 8 >> level, last = count * 4096;
        std::map<std::array<Path, 2>, int> edges;
        std::map<Path, int> vertices;
        size_t triangles = 0, away = 0;
        for (int32_t z = 0; z < count; ++z)
            for (int32_t x = 0; x < count; ++x)
            {
                const MeshPtr m(vox_build_mesh(f.get(), level, x, z, 1));
                CHECK(m);
                const auto place = [&](const int16_t p[3]) { return Place{x * 4096 + p[0], p[1], z * 4096 + p[2]}; };
                for (uint32_t i = 0; i < m->index_count; i += 3)
                {
                    const vox_vertex* v[3];
                    Place p[3];
                    Path w[3];
                    for (int k = 0; k < 3; ++k)
                    {
                        CHECK(m->indices[i + k] < m->vertex_count);
                        v[k] = &m->vertices[m->indices[i + k]];
                        p[k] = place(v[k]->p);
                        w[k] = {p[k], place(v[k]->morph_p)};
                        vertices[w[k]] = 1;
                    }
                    for (int k = 0; k < 3; ++k)
                        ++edges[{w[k], w[(k + 1) % 3]}];
                    ++triangles;
                    // The face looks where its first vertex's normal does.
                    const double ny = double(p[1][2] - p[0][2]) * (p[2][0] - p[0][0]) - double(p[1][0] - p[0][0]) * (p[2][2] - p[0][2]);
                    const float vy = 1.f - float(std::abs(v[0]->n[0]) + std::abs(v[0]->n[1])) / 127.f;
                    away += (ny > 4000. && vy < -0.3f) || (ny < -4000. && vy > 0.3f);
                }
            }
        size_t open = 0;
        for (const auto& [e, n] : edges)
        {
            const auto back = edges.find({e[1], e[0]});
            if (back != edges.end() && back->second == n)
                continue;
            const auto rim = [&](const Path& w) {
                const Place& p = w[0];
                return p[0] <= 128 || p[2] <= 128 || p[0] >= last - 256 || p[2] >= last - 256; };
            open += !(rim(e[0]) && rim(e[1]));
        }
        CHECK(open == 0, "level %u: %zu open edges of %zu", level, open, edges.size());
        CHECK(away <= triangles / 100, "level %u: %zu faces of %zu", level, away, triangles);
        if (level == 2)
            break;
        std::map<Place, int> next;
        for (int32_t z = 0; z < count / 2; ++z)
            for (int32_t x = 0; x < count / 2; ++x)
            {
                const MeshPtr m(vox_build_mesh(f.get(), level + 1, x, z, 0));
                for (uint32_t i = 0; i < m->vertex_count; ++i)
                {
                    const int16_t* p = m->vertices[i].p;
                    next[{(x * 4096 + p[0]) * 2, (p[1] + 32768) * 2 - 32768, (z * 4096 + p[2]) * 2}] = 1;
                }
            }
        size_t stray = 0, reached = 0, missed = 0;
        for (const auto& [w, n] : vertices)
            if (const auto it = next.find(w[1]); it != next.end())
            {
                it->second = 2;
                ++reached;
            }
            else
                ++stray;
        for (const auto& [p, n] : next)
            missed += n == 1 && p[0] > 512 && p[2] > 512 && p[0] < last - 1024 && p[2] < last - 1024;
        CHECK(stray < reached / 10, "level %u: %zu stray of %zu", level, stray, reached);
        CHECK(missed == 0, "level %u: %zu of %zu coarse vertices have nobody", level, missed, next.size());
    }
    const MeshPtr a(vox_build_mesh(f.get(), 0, 3, 3, 1)), b(vox_build_mesh(f.get(), 0, 3, 3, 1));
    CHECK(a->vertex_count == b->vertex_count && !std::memcmp(a->vertices, b->vertices, a->vertex_count * sizeof(vox_vertex)));
}

void test_sky()
{
    const Field f = make(256);
    const float up[3] = {0, 1, 0}, down[3] = {0, -1, 0}, ground[3] = {0, -10, 0};
    CHECK(vox_sky(f.get(), ground, up) > 0.98f);
    vox_op cave = op(VOX_DIG, VOX_ROUND, 0, -22, 0, 4);
    cave.b[0] = 30;
    const Field g = edit(f, {cave});
    const float floor[3] = {15, -26, 0}, roof[3] = {15, -18, 0};
    CHECK(vox_sky(g.get(), floor, up) < 0.02f && vox_sky(g.get(), roof, down) < 0.02f);
    const Field pit = edit(f, {op(VOX_DIG, VOX_RECT, 0, -14, 0, 4.5f)});
    const float bottom[3] = {0, -18.5f, 0}, share = vox_sky(pit.get(), bottom, up);
    CHECK(share > 0.1f && share < 0.6f, "%f", share);
}

void sink(void* ctx, const void* data, uint64_t size)
{
    auto& out = *static_cast<std::vector<uint8_t>*>(ctx);
    out.insert(out.end(), static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + size);
}

void test_file()
{
    const Field f(vox_as_base(landscape(512).get()));
    std::vector<uint8_t> bytes, again;
    CHECK(vox_save(f.get(), sink, &bytes));
    vox_save(f.get(), sink, &again);
    CHECK(bytes == again);
    const Field g(vox_load(bytes.data(), bytes.size()));
    CHECK(g, "%s", vox_error());
    if (!g)
        return;
    CHECK(vox_hash(f.get()) == vox_hash(g.get()));

    vox_edit_info info;
    vox_op raise = op(VOX_RAISE, VOX_ROUND, -60, 0, 20, 5);
    raise.value = 1;
    const Field h = edit(g, {op(VOX_DIG, VOX_ROUND, 40, top(g, 40, 40), 40, 3), raise}, &info);
    std::vector<uint8_t> edits;
    vox_save_edits(h.get(), sink, &edits);
    vox_box box;
    const Field back(vox_load_edits(g.get(), edits.data(), edits.size(), &box));
    CHECK(back && vox_hash(back.get()) == vox_hash(h.get()), "%s", vox_error());
    CHECK(box.lo[0] <= info.box.lo[0] && box.hi[0] >= info.box.hi[0]);
    CHECK(edits.size() < 40000, "%zu", edits.size());
    CHECK(!vox_load(edits.data(), edits.size()) && !vox_load_edits(g.get(), bytes.data(), bytes.size(), &box));

    // Damaged and cut files are refused, never read past.
    Random random{1};
    uint32_t read = 0;
    for (int i = 0; i < 300; ++i)
    {
        std::vector<uint8_t> bad = i % 2 ? edits : bytes;
        const uint32_t r = random.next() >> 4;
        if (i % 3 == 0)
            bad.resize(r % bad.size());
        else
            bad[i % 5 == 0 ? r % 200 : r % bad.size()] ^= uint8_t(1 + r % 255);
        const Field x(i % 2 ? vox_load_edits(g.get(), bad.data(), bad.size(), nullptr) : vox_load(bad.data(), bad.size()));
        read += x != nullptr;
    }
    CHECK(read < 60, "%u", read);
}

struct Hits
{
    std::vector<vox_hit> all;
    static void add(void* ctx, const vox_hit* h, uint32_t n)
    {
        auto& v = static_cast<Hits*>(ctx)->all;
        v.insert(v.end(), h, h + n);
    }
};

Collider collide(const Field& f, uint64_t budget = 64 << 20)
{
    const vox_collider_desc d{1000, 1000, budget, {10, 11, 12, 13}};
    Collider c(vox_collider_create(&d));
    vox_collider_set(c.get(), f.get(), nullptr);
    return c;
}

constexpr float kDown[3] = {0, -1, 0};

void test_rays()
{
    const Field f = landscape(512);
    const Collider c = collide(f);
    CHECK(vox_collider_room(c.get(), 1000, 900) && !vox_collider_room(c.get(), 1001, 0));
    vox_collider_triangles(c.get())[999] = {{1, 2, 3}, 4};
    Random random{3};
    uint32_t missed = 0, off = 0, unlike = 0, wrong = 0;
    vox_hit h;

    // A pit across the outer edge is open there: no rim stands at the border.
    const Field pit = edit(make(256), {op(VOX_DIG, VOX_ROUND, 64, -10, 0, 6)});
    const Collider open = collide(pit);
    for (const auto& [from, dir] : {std::pair<std::array<float, 3>, std::array<float, 3>>{{60.f, -12.f, 0.f}, {1.f, 0.f, 0.f}},
             {{60.f, -12.f, 0.5f}, {0.99f, 0.f, 0.14f}}})
        CHECK(!vox_ray(open.get(), from.data(), dir.data(), 20.f, 0, &h));
    CHECK(top(pit, 63.9f, 0) < -15.5f, "%f", top(pit, 63.9f, 0));

    for (int i = 0; i < 4000; ++i)
    {
        const float x = random(-120, 120), z = random(-120, 120), start[3] = {x, 100, z};
        if (!vox_ray(c.get(), start, kDown, 300, VOX_RAY_CULL, &h))
            ++missed;
        else
            off += std::abs(100.f - h.range - top(f, x, z)) > 0.45f;
        // Any direction: the nearest hit is the least of all hits, and an any-hit query agrees that there is one.
        const float a = random(0, 6.2831853f), y = random(-0.9f, 0.3f), r = std::sqrt(1.f - y * y);
        const float from[3] = {x, top(f, x, z) + random(0, 12), z}, to[3] = {std::cos(a) * r, y, std::sin(a) * r};
        Hits all;
        vox_ray_all(c.get(), from, to, 150, 0, Hits::add, &all);
        float least = 1e9f;
        for (const vox_hit& k : all.all)
            least = std::min(least, k.range);
        const bool any = vox_ray(c.get(), from, to, 150, VOX_RAY_FIRST, &h), nearest = vox_ray(c.get(), from, to, 150, 0, &h);
        unlike += any == all.all.empty() || nearest != any || (nearest && h.range != least);
        if (nearest)
            wrong += h.id < 1024 || h.dummy < 10 || h.dummy > 13 ||
                h.v[0] != vox_collider_vertices(c.get()) + size_t(vox_collider_triangles(c.get())[h.id].v[0]) * 3;
    }
    CHECK(missed == 0 && off <= 60 && unlike == 0 && wrong == 0, "missed %u, off %u, unlike %u, wrong %u", missed, off, unlike, wrong);
    CHECK(vox_collider_triangles(c.get())[999].dummy == 4);

    // A box finds what a search of every triangle about it finds.
    for (int i = 0; i < 200; ++i)
    {
        const float x = random(-100, 100), z = random(-100, 100);
        const float m[3] = {x, top(f, x, z) + random(-1, 1), z}, half[3] = {random(0.1f, 2), random(0.1f, 1), random(0.1f, 2)}, much[3] = {8, 30, 8};
        Hits close, wide;
        vox_box_query(c.get(), m, half, Hits::add, &close);
        vox_box_query(c.get(), m, much, Hits::add, &wide);
        size_t inside = 0;
        for (const vox_hit& t : wide.all)
        {
            bool in = true, apart = false;
            for (int a = 0; a < 3; ++a)
            {
                in &= std::abs((t.v[0][a] + t.v[1][a] + t.v[2][a]) / 3.f - m[a]) < half[a];
                apart |= std::min({t.v[0][a], t.v[1][a], t.v[2][a]}) > m[a] + half[a] || std::max({t.v[0][a], t.v[1][a], t.v[2][a]}) < m[a] - half[a];
            }
            const bool found = std::any_of(close.all.begin(), close.all.end(), [&](const vox_hit& k) { return k.id == t.id; });
            CHECK(!(in && !found) && !(apart && found));
            inside += found;
        }
        CHECK(inside == close.all.size(), "%zu %zu", inside, close.all.size());
    }
}

// Queries of many threads go on through edits, and the chunks kept stay within their room.
void test_collider()
{
    Field f = landscape(512);
    const Collider c = collide(f);
    std::atomic<bool> stop{false};
    std::atomic<uint32_t> missed{0};
    std::vector<std::thread> threads;
    for (uint32_t t = 0; t < 6; ++t)
        threads.emplace_back([&, t] {
            Random random{t * 77 + 5};
            vox_hit h;
            while (!stop)
            {
                const float start[3] = {random(-110, 110), 90, random(-110, 110)}, dir[3] = {0.0998f, -0.99f, 0.0998f};
                missed += !vox_ray(c.get(), start, dir, 400, VOX_RAY_CULL, &h);
            }
        });
    Random random{11};
    vox_hit h;
    for (int i = 0; i < 100; ++i)
    {
        vox_edit_info info;
        const float x = random(-50, 50), z = random(-50, 50), start[3] = {x, 100, z};
        f = edit(f, {op(VOX_DIG, VOX_ROUND, x, top(f, x, z), z, 2.5f)}, &info);
        vox_collider_set(c.get(), f.get(), &info.box);
        vox_collider_tick(c.get());
        CHECK(vox_ray(c.get(), start, kDown, 300, VOX_RAY_CULL, &h) && std::abs(100.f - h.range - top(f, x, z)) < 0.6f, "%f %f", 100.f - h.range, top(f, x, z));
        std::this_thread::yield();
    }
    stop = true;
    for (std::thread& t : threads)
        t.join();
    CHECK(missed == 0, "%u", missed.load());

    const Collider small = collide(f, 4 << 20);
    for (int z = -120; z < 120; z += 8)
        for (int x = -120; x < 120; x += 8)
        {
            const float start[3] = {float(x), 100, float(z)};
            vox_ray(small.get(), start, kDown, 300, 0, &h);
        }
    const double t = now();
    do
    {
        vox_collider_tick(small.get());
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    } while (vox_collider_bytes(small.get()) > (4 << 20) && now() - t < 8000.0);
    CHECK(vox_collider_bytes(small.get()) <= (4 << 20), "%llu", vox_collider_bytes(small.get()));
}

// What a renderer keeps of a stream's frames.
struct View
{
    std::map<uint32_t, std::tuple<uint32_t, int32_t, int32_t>> live;
    std::map<uint32_t, uint64_t> contents;
    uint64_t uploaded = 0;
    void take(const vox_frame& fr)
    {
        for (uint32_t i = 0; i < fr.freed_count; ++i)
            CHECK(live.erase(fr.freed[i]) == 1);
        for (uint32_t i = 0; i < fr.upload_count; ++i)
        {
            const vox_mesh& m = fr.uploads[i];
            CHECK(live.try_emplace(m.id, m.level, m.x, m.z).second);
            uint64_t h = 1469598103934665603ull;
            const auto feed = [&h](const void* data, size_t size) {
                for (const uint8_t *p = static_cast<const uint8_t*>(data), *e = p + size; p < e; ++p)
                    h = (h ^ *p) * 1099511628211ull;
            };
            // The sky far from an edit stays as it was: a difference too faint to mesh a chunk again for.
            for (uint32_t k = 0; k < m.vertex_count; ++k)
            {
                vox_vertex v = m.vertices[k];
                v.sky = v.morph_sky = 0;
                feed(&v, sizeof(v));
            }
            feed(m.indices, m.index_count * 2);
            contents[m.id] = h;
            uploaded += uint64_t(m.vertex_count) * sizeof(vox_vertex) + uint64_t(m.index_count) * 2;
        }
    }
    // What a frame draws: the chunks' places and what they hold.
    std::vector<std::tuple<uint32_t, int32_t, int32_t, uint64_t>> picture(const vox_frame& fr) const
    {
        std::vector<std::tuple<uint32_t, int32_t, int32_t, uint64_t>> out;
        for (uint32_t i = 0; i < fr.draw_count; ++i)
            if (const auto it = live.find(fr.draws[i]); it != live.end())
                out.push_back(std::tuple_cat(it->second, std::tuple{contents.at(fr.draws[i])}));
        std::sort(out.begin(), out.end());
        return out;
    }
    // The chunks drawn cover the field's columns once.
    bool covers(const vox_frame& fr, int32_t side) const
    {
        std::vector<uint8_t> seen(size_t(side) * side);
        for (uint32_t i = 0; i < fr.draw_count; ++i)
        {
            const auto it = live.find(fr.draws[i]);
            if (it == live.end())
                return false;
            const auto [l, x, z] = it->second;
            for (int32_t b = z << l; b < std::min((z + 1) << l, side); ++b)
                for (int32_t a = x << l; a < std::min((x + 1) << l, side); ++a)
                    if (seen[size_t(b) * side + a]++)
                        return false;
        }
        return std::count(seen.begin(), seen.end(), 1) == int64_t(side) * side;
    }
};

void test_stream()
{
    Field f = landscape(1024);
    const vox_stream_desc sd{0, 1.f, 1};
    const Stream s(vox_stream_create(&sd));
    vox_stream_set(s.get(), f.get(), nullptr);
    View view;
    vox_frame fr;
    float eye[3] = {0, 20, 0};
    vox_stream_update(s.get(), eye, ~0ull, 1, &fr);
    view.take(fr);
    CHECK(fr.pending == 0 && view.covers(fr, 32), "pending %u draws %u", fr.pending, fr.draw_count);
    uint32_t bare = 0;
    for (int i = 0; i < 400; ++i)
    {
        eye[0] = float(i) * 0.6f - 100.f;
        eye[2] = std::sin(float(i) * 0.03f) * 120.f;
        vox_stream_update(s.get(), eye, 512 << 10, 0, &fr);
        view.take(fr);
        bare += !view.covers(fr, 32);
        if (i % 40 == 20)
        {
            vox_edit_info info;
            f = edit(f, {op(VOX_DIG, VOX_ROUND, eye[0], top(f, eye[0], eye[2]), eye[2], 3)}, &info);
            vox_stream_set(s.get(), f.get(), &info.box);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(bare == 0, "%u", bare);
    vox_stream_update(s.get(), eye, ~0ull, 1, &fr);
    view.take(fr);
    CHECK(view.covers(fr, 32) && fr.pending == 0);

    float start[VOX_MAX_LEVELS], end[VOX_MAX_LEVELS], over;
    vox_stream_morph(s.get(), start, end, &over);
    for (uint32_t i = 0; i + 1 < VOX_MAX_LEVELS; ++i)
        CHECK(start[i] < end[i] && (end[i + 1] > 1e8f || start[i + 1] >= end[i]), "level %u: %f %f", i, start[i], end[i]);

    const uint64_t was = view.uploaded;
    for (int i = 0; i < 20; ++i)
    {
        eye[0] += 1.f;
        vox_stream_update(s.get(), eye, ~0ull, 1, &fr);
        view.take(fr);
    }
    CHECK(view.uploaded - was < (24 << 20), "%llu", view.uploaded - was);

    // An edit drawn by an old stream is what a new one draws.
    const Stream fresh(vox_stream_create(&sd));
    vox_stream_set(fresh.get(), f.get(), nullptr);
    vox_frame other;
    View seen;
    vox_stream_update(fresh.get(), eye, ~0ull, 1, &other);
    seen.take(other);
    const auto a = view.picture(fr), b = seen.picture(other);
    CHECK(a == b, "%zu %zu", a.size(), b.size());
}

// Takes in what is on its way without waiting for any of it.
void settle(vox_stream* s, const float eye[3], View& view, vox_frame& fr)
{
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    do
    {
        vox_stream_update(s, eye, ~0ull, 0, &fr);
        view.take(fr);
        std::this_thread::yield();
    } while (fr.pending && std::chrono::steady_clock::now() < until);
}

// Edits while chunks are in the threads' hands: none is lost and none stays as it was.
void test_stream_under_edits()
{
    Field f = landscape(512);
    const vox_stream_desc sd{3, 1.f, 1};
    const Stream s(vox_stream_create(&sd));
    vox_stream_set(s.get(), f.get(), nullptr);
    View view;
    vox_frame fr;
    Random r{11};
    float eye[3] = {0, 20, 0};
    for (int i = 0; i < 240; ++i)
    {
        eye[0] = std::sin(float(i) * 0.1f) * 90.f;
        const float x = r(-110.f, 110.f), z = r(-110.f, 110.f);
        vox_edit_info info;
        f = edit(f, {op(i % 3 ? VOX_DIG : VOX_FILL, VOX_ROUND, x, top(f, x, z), z, 2.f)}, &info);
        vox_stream_set(s.get(), f.get(), &info.box);
        vox_stream_update(s.get(), eye, 256 << 10, 0, &fr);
        view.take(fr);
    }
    settle(s.get(), eye, view, fr);
    CHECK(fr.pending == 0 && view.covers(fr, 16), "pending %u draws %u", fr.pending, fr.draw_count);

    const Stream fresh(vox_stream_create(&sd));
    vox_stream_set(fresh.get(), f.get(), nullptr);
    vox_frame other;
    View seen;
    vox_stream_update(fresh.get(), eye, ~0ull, 1, &other);
    seen.take(other);
    const auto a = view.picture(fr), b = seen.picture(other);
    uint32_t apart = 0;
    for (size_t i = 0; i < std::min(a.size(), b.size()); ++i)
        apart += a[i] != b[i];
    CHECK(a == b, "%zu %zu, %u apart", a.size(), b.size(), apart);

    // The first chunks are in the hands when the only edit comes, far from most of them.
    for (int i = 0; i < 12; ++i)
    {
        const Stream first(vox_stream_create(&sd));
        vox_stream_set(first.get(), f.get(), nullptr);
        View had;
        vox_stream_update(first.get(), eye, 0, 0, &fr);
        had.take(fr);
        std::this_thread::sleep_for(std::chrono::microseconds(300 * i));
        vox_edit_info info;
        const Field dug = edit(f, {op(VOX_DIG, VOX_ROUND, 100, top(f, 100, 100), 100, 2.f)}, &info);
        vox_stream_set(first.get(), dug.get(), &info.box);
        settle(first.get(), eye, had, fr);
        CHECK(fr.pending == 0 && had.covers(fr, 16) && fr.draw_count == a.size(), "%d: %u chunks of %zu", i, fr.draw_count, a.size());
    }
}

// One thread edits, streams and moves the collision on while the others ask, mesh, save and load: every answer comes from
// a field as it was when its handle was taken, and nothing is left behind.
void test_threads()
{
    const Field first = landscape(512);
    const uint64_t was = vox_hash(first.get());
    const Collider c = collide(first);
    std::mutex lock;
    vox_retain(first.get());
    Field shared(first.get());
    const auto acquire = [&] {
        std::lock_guard guard(lock);
        vox_retain(shared.get());
        return Field(shared.get());
    };
    std::atomic<bool> stop{false};
    std::atomic<uint32_t> rays{0}, files{0}, chunks{0};
    std::vector<std::thread> pool;
    for (uint32_t t = 0; t < 4; ++t)
        pool.emplace_back([&, t] {
            Random random{t + 1};
            while (!stop)
            {
                const float start[3] = {random(-100, 100), 60.f, random(-100, 100)}, down[3] = {0, -1, 0}, half[3] = {1, 1, 1};
                vox_hit h;
                // (The collision is a step behind or ahead of any handle: the ground is there, where it is depends on the dig.)
                h.range = -1.f;
                CHECK(vox_ray(c.get(), start, down, 200.f, VOX_RAY_NEAREST, &h) && h.range > 10.f && h.range < 110.f, "%.9g %.9g: %g",
                    start[0], start[2], h.range);
                Hits hits;
                const float at[3] = {start[0], 60.f - h.range, start[2]};
                vox_box_query(c.get(), at, half, Hits::add, &hits);
                ++rays;
            }
        });
    for (uint32_t t = 0; t < 2; ++t)
        pool.emplace_back([&, t] {
            Random random{t + 100};
            while (!stop)
            {
                const Field mine = acquire();
                const uint64_t hash = vox_hash(mine.get());
                const int32_t x = int32_t(random(0, 16)), z = int32_t(random(0, 16));
                const MeshPtr a(vox_build_mesh(mine.get(), 0, x, z, 1)), b(vox_build_mesh(mine.get(), 0, x, z, 1));
                CHECK(a->vertex_count == b->vertex_count && !std::memcmp(a->vertices, b->vertices, a->vertex_count * sizeof(vox_vertex)));
                ++chunks;
                if (t)
                {
                    std::vector<uint8_t> bytes;
                    CHECK(vox_save(mine.get(), sink, &bytes));
                    const Field back(vox_load(bytes.data(), bytes.size()));
                    CHECK(back && vox_hash(back.get()) == hash);
                    ++files;
                }
                CHECK(vox_hash(mine.get()) == hash);
            }
        });
    const vox_stream_desc sd{0, 1.f, 1};
    const Stream s(vox_stream_create(&sd));
    vox_stream_set(s.get(), first.get(), nullptr);
    Random random{77};
    vox_frame fr;
    float eye[3] = {0, 20, 0};
    const double end = now() + 1500.0;
    uint32_t edits = 0;
    while (now() < end)
    {
        const float x = random(-100, 100), z = random(-100, 100);
        vox_edit_info info;
        Field next = edit(acquire(), {op(edits & 1 ? VOX_DIG : VOX_FILL, VOX_ROUND, x, top(shared, x, z), z, random(1, 4))}, &info);
        vox_collider_set(c.get(), next.get(), &info.box);
        vox_stream_set(s.get(), next.get(), &info.box);
        {
            std::lock_guard guard(lock);
            shared = std::move(next);
        }
        eye[0] = random(-60, 60);
        vox_stream_update(s.get(), eye, 4 << 20, edits % 16 == 0, &fr);
        vox_collider_tick(c.get());
        ++edits;
    }
    stop = true;
    for (std::thread& t : pool)
        t.join();
    CHECK(vox_hash(first.get()) == was);
    CHECK(edits > 50 && rays > 1000 && chunks > 20 && files > 5, "%u edits %u rays %u chunks %u files", edits, rays.load(), chunks.load(), files.load());
}

// ---- the measurements ----------------------------------------------------------------------------------------------------

void bench()
{
    double t = now();
    const Field f = landscape(2048);
    std::printf("landscape of 1024 x 1024 m at 0.5 m: %.1f ms to make\n", now() - t);
    vox_stats s;
    vox_get_stats(f.get(), &s);
    std::printf("field: %.2f MB, %u tiles, %u bricks\n", double(s.bytes) / 1048576.0, s.tiles, s.bricks);
    for (uint32_t level = 0; level < 3; ++level)
        for (int sky = 0; sky < 2; ++sky)
        {
            size_t vertices = 0, triangles = 0;
            const int32_t side = 64 >> level, n = std::min(side, 16);
            t = now();
            for (int32_t z = 0; z < n; ++z)
                for (int32_t x = 0; x < n; ++x)
                {
                    const MeshPtr m(vox_build_mesh(f.get(), level, side / 2 - n / 2 + x, side / 2 - n / 2 + z, sky));
                    vertices += m->vertex_count;
                    triangles += m->index_count / 3;
                }
            std::printf("mesh level %u sky %d: %.1f us a chunk, %zu vertices, %zu triangles\n", level, sky, (now() - t) * 1000.0 / (n * n), vertices / (n * n), triangles / (n * n));
        }
    {
        const vox_stream_desc sd{0, 1.f, 1};
        const Stream st(vox_stream_create(&sd));
        vox_stream_set(st.get(), f.get(), nullptr);
        vox_frame fr;
        float eye[3] = {0, 20, 0};
        t = now();
        vox_stream_update(st.get(), eye, ~0ull, 1, &fr);
        uint64_t bytes = 0, triangles = 0;
        for (uint32_t i = 0; i < fr.upload_count; ++i)
        {
            bytes += uint64_t(fr.uploads[i].vertex_count) * sizeof(vox_vertex) + uint64_t(fr.uploads[i].index_count) * 2;
            triangles += fr.uploads[i].index_count / 3;
        }
        std::printf("stream, the whole view: %.1f ms, %u draws, %.1f MB, %llu triangles\n", now() - t, fr.draw_count, double(bytes) / 1048576.0, triangles);
        double worst = 0.0, sum = 0.0;
        for (int i = 0; i < 600; ++i)
        {
            eye[0] += 0.1f;
            t = now();
            vox_stream_update(st.get(), eye, 2 << 20, 0, &fr);
            worst = std::max(worst, now() - t);
            sum += now() - t;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        std::printf("stream update on a run: %.3f ms, worst %.3f ms\n", sum / 600.0, worst);
        Field g = edit(f, {});
        double edit_ms = 0.0, shown = 0.0;
        for (int i = 0; i < 40; ++i)
        {
            const float x = eye[0] + float(i % 7) * 3.f, z = eye[2] + float(i / 7) * 3.f;
            t = now();
            vox_edit_info info;
            g = edit(g, {op(VOX_DIG, VOX_ROUND, x, top(g, x, z), z, 1.5f)}, &info);
            edit_ms += now() - t;
            t = now();
            vox_stream_set(st.get(), g.get(), &info.box);
            do
                vox_stream_update(st.get(), eye, 8 << 20, 0, &fr);
            while (fr.pending);
            shown += now() - t;
        }
        std::printf("a dig of 1.5 m: %.3f ms to edit, %.2f ms until it is drawn\n", edit_ms / 40.0, shown / 40.0);
    }
    {
        const Collider c = collide(f);
        Random random{9};
        vox_hit h;
        for (int pass = 0; pass < 2; ++pass)
        {
            t = now();
            uint32_t n = 0;
            for (int i = 0; i < 20000; ++i)
            {
                const float x = random(-100, 100), z = random(-100, 100), a = random(0, 6.2831853f);
                const float start[3] = {x, top(f, x, z) + 1.7f, z}, dir[3] = {std::cos(a) * 0.995f, -0.1f, std::sin(a) * 0.995f};
                n += vox_ray(c.get(), start, dir, 100, VOX_RAY_CULL, &h);
            }
            std::printf("%s rays of 100 m: %.2f us each, %u hit; %.1f MB of chunks\n", pass ? "warm" : "cold", (now() - t) / 20.0, n, double(vox_collider_bytes(c.get())) / 1048576.0);
        }
        t = now();
        size_t found = 0;
        for (int i = 0; i < 20000; ++i)
        {
            const float x = random(-100, 100), z = random(-100, 100), m[3] = {x, top(f, x, z), z}, half[3] = {0.4f, 0.9f, 0.4f};
            Hits hits;
            vox_box_query(c.get(), m, half, Hits::add, &hits);
            found += hits.all.size();
        }
        std::printf("boxes of a man: %.2f us each, %.1f triangles\n", (now() - t) / 20.0, double(found) / 20000.0);
    }
    std::vector<uint8_t> bytes;
    t = now();
    vox_save(f.get(), sink, &bytes);
    std::printf("file: %.2f MB in %.0f ms", double(bytes.size()) / 1048576.0, now() - t);
    t = now();
    const Field g(vox_load(bytes.data(), bytes.size()));
    std::printf(", read in %.0f ms\n", now() - t);
}

// The landscape of the proofs as a level's own file.
bool make_level(char** argv)
{
    const uint32_t side = uint32_t(std::atoi(argv[6]));
    const float voxel = float(std::atof(argv[7])), middle[3] = {float(std::atof(argv[3])), float(std::atof(argv[4])), float(std::atof(argv[5]))};
    const Field f = landscape(side, voxel, middle);
    std::vector<uint8_t> bytes;
    if (!f || !vox_save(f.get(), sink, &bytes))
        return false;
    std::ofstream file(argv[2], std::ios::binary);
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    const bool written = file.flush().good();
    std::printf("%s: %zu bytes, the ground in the middle at %.2f\n", argv[2], bytes.size(), top(f, middle[0], middle[2]));
    return written;
}
} // namespace

int main(int argc, char** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc > 1 && !std::strcmp(argv[1], "bench"))
    {
        bench();
        return 0;
    }
    if (argc == 8 && !std::strcmp(argv[1], "make"))
        return make_level(argv) ? 0 : 1;
    const std::pair<const char*, void (*)()> tests[] = {{"field", test_field}, {"strokes", test_strokes}, {"palette", test_palette}, {"meshes", test_meshes}, {"sky", test_sky}, {"file", test_file},
        {"rays", test_rays}, {"collider", test_collider}, {"stream", test_stream}, {"edits", test_stream_under_edits}, {"threads", test_threads}};
    for (const auto& [name, run] : tests)
    {
        if (argc > 1 && std::strcmp(argv[1], name))
            continue;
        const double t = now();
        const int was = g_failed;
        run();
        std::printf("%-9s %s, %.0f ms\n", name, g_failed == was ? "ok" : "FAILED", now() - t);
    }
    return g_failed ? 1 : 0;
}
