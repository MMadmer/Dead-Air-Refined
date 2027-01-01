// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The reed beds in the ray tracing scene (docs/dead-air/GRASS.md, reed beds). The blades live in the frame's buffers
// alone, so the rays have clumps of their own: a disc of a community's ground grown here from the rows the generation
// reads (r3\da_grass_gen.cs, r3\da_grass_common.h), as headed as on the day the level was loaded and as tall as the
// grass is set (r__detail_height), without the wind, the pushes and the snow. The colours are the hit's (r3\rt\rt_geometry.hlsli), of the day it is.

#include "stdafx.h"
#include "da_reeds.h"
#include "da_reeds_rays.h"
#include "da_veg.h"
#include "da_veg_internal.h"
#include "da_grass_blades.h"
#include "da_grass_data.h"
#include "xrCore/Threading/ParallelFor.hpp"
#include "xrCore/Tuning.h"

namespace xray::render
{
extern float ps_r__Detail_height;

namespace
{
using namespace da_veg;

constexpr u32 kVertexBytes = 20;

// configs\engine\reed_beds.ltx. (A class of depth and a variant are a byte of a model's key each: place.)
struct Clumps
{
    float clump, spread, depth_step;
    u32 depth_classes, variants;
    float bed_from, bed_reach;
    float leaf_round, stem_round, head_round; // degrees
    std::array<float, 5> cattail_along, cattail_wide;
    std::array<float, 4> panicle_along, panicle_wide;

    void Read(const Tuning::Section& in)
    {
        in(clump, "clump", 0.1f, 100.f);
        in(spread, "spread");
        in(depth_step, "depth_step", 0.01f);
        in(depth_classes, "depth_classes", 1, 255);
        in(variants, "variants", 1, 255);
        in(bed_from, "bed_from");
        in(bed_reach, "bed_reach");
        in(leaf_round, "leaf_round");
        in(stem_round, "stem_round");
        in(head_round, "head_round");
        in(cattail_along, "cattail_along");
        in(cattail_wide, "cattail_wide");
        in(panicle_along, "panicle_along");
        in(panicle_wide, "panicle_wide");
    }
};
const Tuning::Table<Clumps> g_clumps{"engine_reed_beds_rays"};

enum Part : u32
{
    ptLeaf,
    ptStemLeaf,
    ptCulm,
    ptHead,
};

struct Vertex
{
    Fvector p;
    u32 normal; // octahedral, snorm16 x 2
    u32 look;   // species 6 bits, part 2, last year's 1, the blade's hash 7, t along it 8, its height in the canopy 8
};
static_assert(sizeof(Vertex) == kVertexBytes);

// What a model is a clump of: a patch of `species`, one of the community's, under `water` metres.
struct Kind
{
    u32 community{}, species{}, seed{};
    float water{};
};

struct Built
{
    xr_vector<Kind> kinds;
    xr_vector<DaReedRays::Clump> clumps;
    bool placed{};

    GpuBuffer vertices, indices;
    xr_vector<DaReedRays::Model> models; // of the kinds, each in its place
    float height{}; // r__detail_height they were grown at
    bool grown{};
} s_built;

// ---- the shaders' arithmetic (r3\da_grass_hash.h, r3\da_grass_common.h) --------------------------------------------

u32 hash(u32 x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    return x ^ (x >> 16);
}
float u01(u32 x) { return float(x >> 8) * (1.f / 16777216.f); }
u32 cell_seed(int x, int z, u32 salt) { return hash(u32(x) * 0x9E3779B1u ^ hash(u32(z) + salt)); }
float mix(float a, float b, float k) { return a + (b - a) * k; }
float sat(float x) { return std::clamp(x, 0.f, 1.f); }
Fvector add(const Fvector& a, const Fvector& b, float k) { return {a.x + b.x * k, a.y + b.y * k, a.z + b.z * k}; }
Fvector unit(Fvector v) { return v.square_magnitude() > 1e-12f ? v.normalize() : Fvector{0.f, 1.f, 0.f}; }
Fvector cross(const Fvector& a, const Fvector& b) { return Fvector().crossproduct(a, b); }
// v turned about the unit axis A by the angle whose sine and cosine are given.
Fvector turned(const Fvector& v, const Fvector& A, float sa, float ca)
{
    Fvector r = add(Fvector().mul(v, ca), cross(A, v), sa);
    return add(r, A, A.dotproduct(v) * (1.f - ca));
}

// The value of the clonal patch at (x, z) (grass_patch).
float patch_of(float x, float z, float size, u32 salt)
{
    const float qx = x / std::max(size, 0.25f), qz = z / std::max(size, 0.25f);
    const float ph = float(salt & 1023u) * 0.0061359f;
    const float wx = std::sin(qz * 1.37f + ph) + 0.5f * std::sin(qx * 2.71f - ph);
    const float wz = std::sin(qx * 1.19f + 2.f * ph) + 0.5f * std::sin(qz * 2.33f + ph);
    return u01(hash(cell_seed(iFloor(qx + wx * 0.4f), iFloor(qz + wz * 0.4f), salt) ^ 0xA7C3u));
}

struct Tuft
{
    float x{}, z{}, distance{};
    u32 id{};
};
// The tuft of species p at (x, z) (grass_clump).
Tuft tuft_of(float x, float z, float cell, u32 p)
{
    cell = std::max(cell, 0.02f);
    const float qx = x / cell, qz = z / cell;
    const int bx = iFloor(qx), bz = iFloor(qz);
    Tuft t;
    float best = flt_max;
    for (int j = -1; j <= 1; ++j)
        for (int i = -1; i <= 1; ++i)
        {
            const u32 h = cell_seed(bx + i, bz + j, 0x2545F491u + p * 0x3B9Du);
            const float px = float(bx + i) + u01(h), pz = float(bz + j) + u01(hash(h));
            const float d2 = _sqr(qx - px) + _sqr(qz - pz);
            if (d2 >= best)
                continue;
            best = d2;
            t = {px * cell, pz * cell, _sqrt(d2) * cell, cell_seed(bx + i, bz + j, 0x7F4A7C15u + p * 0x3B9Du)};
        }
    return t;
}

// The width along a leaf (grass_leaf_width): the outlines of what grows in a bed.
float leaf_width(float t, u32 outline)
{
    if (outline == 4) // strap
        return mix(0.75f, 1.f, smoothstep(0.f, 0.15f, t)) * sat(1.f - _sqr(sat((t - 0.5f) * 2.f)));
    if (outline == 3) // bristle
        return std::pow(sat(1.f - t), 0.45f);
    return (t + 0.35f) * std::pow(sat(1.f - t), 0.9f) / 0.53f;
}

// A blade at rest: the curve of grass_ctrl and the turn of its upper part (grass_warp_of).
struct Blade
{
    Fvector root{};
    float fx{}, fz{1.f}; // the way it faces
    float height{}, width{}, tilt{}, bend{}, droop{};
    float fold_t{2.f}, fold_a{}, fold_w{0.1f};

    Fvector P2{}, P3{}, S{}, Pk{};
    void place()
    {
        S.set(fz, 0.f, -fx);
        const float st = std::sin(tilt), ct = std::cos(tilt);
        P3 = add(root, {fx * st, ct, fz * st}, height);
        P3 = add(P3, {fx * 0.25f, -0.45f, fz * 0.25f}, droop * height);
        P3.y = std::max(P3.y, root.y + 0.03f * height);
        const Fvector chord = add(P3, root, -1.f);
        const Fvector up = unit(add(cross(chord, S), {0.f, 1.f, 0.f}, 1e-5f));
        P2 = add(add(root, chord, 2.f / 3.f), up, bend * height);
        if (fold_t < 1.f)
            Pk = bezier(fold_t);
    }
    Fvector bezier(float t) const
    {
        const float u = 1.f - t;
        Fvector p = Fvector().mul(root, u * u * u + 3.f * u * u * t);
        p = add(p, P2, 3.f * u * t * t);
        return add(p, P3, t * t * t);
    }
    void at(float t, Fvector& P, Fvector& T) const
    {
        const float u = 1.f - std::max(t, 0.02f), v = std::max(t, 0.02f);
        P = bezier(t);
        T = add(Fvector().mul(add(P2, root, -1.f), 6.f * u * v), add(P3, P2, -1.f), 3.f * v * v);
        if (t <= fold_t)
            return;
        const float k = sat((t - fold_t) / fold_w), a = fold_a * k * k * (3.f - 2.f * k);
        const float sa = std::sin(a), ca = std::cos(a);
        P = add(Pk, turned(add(P, Pk, -1.f), S, sa, ca), 1.f);
        T = turned(T, S, sa, ca);
        P.y = std::max(P.y, root.y + 0.02f * height);
    }
};

struct Rows
{
    bool read{};
    DaGrassRows r;
};

struct Mesh
{
    xr_vector<Vertex> v;
    xr_vector<u32> i;
};

// What a blade's vertices share.
struct Look
{
    u32 bits{};
    float ground{}, canopy{1.f}, lift{}; // its root's height, the canopy over it, a stem leaf's share of it more
};

u32 pack_normal(const Fvector& n)
{
    const float k = 1.f / std::max(_abs(n.x) + _abs(n.y) + _abs(n.z), 1e-6f);
    float x = n.x * k, z = n.z * k;
    if (n.y < 0.f)
    {
        const float ox = x;
        x = (1.f - _abs(z)) * (x >= 0.f ? 1.f : -1.f);
        z = (1.f - _abs(ox)) * (z >= 0.f ? 1.f : -1.f);
    }
    return (u32(iFloor(x * 32767.f + 0.5f)) & 0xFFFFu) | (u32(iFloor(z * 32767.f + 0.5f)) << 16);
}

void vertex(Mesh& m, const Look& L, const Fvector& P, const Fvector& n, float t)
{
    const float y = sat((P.y - L.ground) / L.canopy + L.lift);
    m.v.push_back({P, pack_normal(unit(n)), L.bits | (u32(sat(t) * 255.f + 0.5f) << 16) | (u32(y * 255.f + 0.5f) << 24)});
}

// Two vertices across the ribbon at P, its normal rounded over the width; the row before it joined on.
void row(Mesh& m, const Look& L, const Fvector& P, const Fvector& n, const Fvector& side, float half, float t, float round, bool join)
{
    const u32 at = u32(m.v.size());
    const float s = std::sin(round), c = std::cos(round);
    for (const float k : {-1.f, 1.f})
        vertex(m, L, add(P, side, half * k), add(Fvector().mul(n, c), side, s * k), t);
    if (join)
        m.i.insert(m.i.end(), {at - 2, at - 1, at, at, at - 1, at + 1});
}

void leaf(Mesh& m, const Look& L, const Blade& B, u32 outline, u32 rows)
{
    for (u32 r = 0; r <= rows; ++r)
    {
        const float t = std::pow(float(r) / float(rows), 0.8f);
        Fvector P, T;
        B.at(t, P, T);
        const Fvector n = unit(cross(T, B.S));
        if (r < rows)
        {
            row(m, L, P, n, B.S, 0.5f * B.width * leaf_width(t, outline), t, deg2rad(g_clumps->leaf_round), r != 0);
            continue;
        }
        const u32 at = u32(m.v.size());
        vertex(m, L, P, n, 1.f);
        m.i.insert(m.i.end(), {at - 2, at - 1, at});
    }
}

// (A ribbon shows two parts in pi of its width on average, a round stem all of it.)
void stem(Mesh& m, const Look& L, const Blade& B)
{
    constexpr float rows[] = {0.f, 0.35f, 0.7f, 1.f};
    for (const float t : rows)
    {
        Fvector P, T;
        B.at(t, P, T);
        row(m, L, P, unit(cross(T, B.S)), B.S, 0.25f * PI * B.width * mix(1.f, 0.7f, t), t, deg2rad(g_clumps->stem_round), t > 0.f);
    }
}

// A head as two ribbons across each other: a cattail's velvet with the bare male spike over it, or a panicle, as wide
// as what its branches cover.
void head(Mesh& m, const Look& L, const Fvector& top, const Fvector& axis, float length, float width, bool velvet)
{
    using Outline = std::span<const float>;
    const Clumps& of = *g_clumps;
    const Outline at = velvet ? Outline(of.cattail_along) : Outline(of.panicle_along);
    const Outline wide = velvet ? Outline(of.cattail_wide) : Outline(of.panicle_wide);
    const float turned = deg2rad(of.head_round);
    const Fvector X = unit(cross(axis, _abs(axis.x) < 0.9f ? Fvector{1.f, 0.f, 0.f} : Fvector{0.f, 0.f, 1.f}));
    const Fvector Y = cross(axis, X);
    for (u32 k = 0; k < 2; ++k)
        for (size_t r = 0; r < at.size(); ++r)
            row(m, L, add(top, axis, length * at[r]), k ? X : Y, k ? Y : X, 0.5f * width * wide[r], at[r], turned, r != 0);
}

// A lane of species p at (x, z) of the clump's own ground, y 0 the bed under `water` metres (grass_evaluate).
void grow_lane(Mesh& m, const DaGrassRows& R, u32 p, float x, float z, float water, u32 seed)
{
    const Fvector4 *P = R.prof, *K = R.seas;
    float h[16], q[8];
    u32 s = seed;
    for (float& v : h)
        v = u01(s = hash(s + 0x6C8E9CF5u));
    for (float& v : q)
        v = u01(s = hash(s + 0x6C8E9CF5u));
    if (water > P[27].y * mix(0.75f, 1.25f, u01(hash(seed ^ 0x3A7Eu))))
        return;
    const bool culm = h[2] < P[6].y;
    const Tuft tuft = tuft_of(x, z, P[5].x, p);
    if (u01(hash(tuft.id ^ 0xC0C0u)) >= P[5].w)
        return;
    x = mix(x, tuft.x, P[5].y);
    z = mix(z, tuft.z, P[5].y);
    const float hc = u01(hash(tuft.id ^ 0x51u));
    const float wear = K[4].w, hset = ps_r__Detail_height;

    // The blade's day (grass_life_at).
    const bool thatch = h[3] < K[0].w;
    const float hrel = thatch ? (culm ? mix(0.4f, 0.9f, h[5]) : mix(0.25f, 0.5f, h[5])) : K[0].x;
    const float lodging = thatch ? K[1].x : K[1].y * (1.f - K[0].z), lodge_at = mix(h[6], hc, 0.5f);
    const float lodge = smoothstep(lodge_at - 0.06f, lodge_at + 0.06f, lodging);
    const float stage = thatch ? 1.f : K[1].w, headed_share = thatch ? K[3].w : K[1].z;

    const float hv = P[31].x;
    const float height_k = mix(0.85f, 1.15f, mix(0.5f, hc, P[19].x)) * hset * mix(1.f - 0.6f * hv, 1.f + 0.6f * hv, u01(hash(tuft.id ^ 0x4B1Du)));
    const float runts = P[31].y * (culm ? 0.5f : 1.f);
    float own = (culm ? mix(P[1].x, P[1].y, h[7]) : mix(P[0].x, P[0].y, h[7])) / (1.f - runts * (culm ? 0.275f : 0.375f));
    if (q[0] < runts)
        own *= culm ? mix(0.6f, 0.85f, q[1]) : mix(0.45f, 0.8f, q[1]);

    Blade B;
    B.root.set(x, 0.f, z);
    B.height = (own + water / std::max(height_k, 0.1f)) * hrel * height_k * (thatch && culm ? mix(1.f, 0.7f, lodge) : 1.f);
    if (B.height <= water + 0.02f)
        return;
    B.width = culm ? mix(P[1].z, P[1].w, h[11]) : mix(P[0].z, P[0].w, h[11]);
    B.tilt = culm ? mix(P[2].z, P[2].w, h[9]) : mix(P[2].x, P[2].y, h[9]);
    B.bend = culm ? mix(P[3].z, P[3].w, h[10]) : mix(P[3].x, P[3].y, h[10]);
    if (culm)
    {
        const bool leans = q[2] < P[30].x * mix(0.35f, 1.f, thatch ? 1.f : wear);
        B.tilt += P[30].y * (leans ? mix(0.4f, 1.f, q[3]) : 0.45f * q[3]);
        B.bend += leans ? 0.04f + 0.12f * q[4] : 0.f;
    }
    else
    {
        B.tilt *= mix(0.75f, 1.3f, u01(hash(tuft.id ^ 0x5A1Fu)));
        const float outer = sat(tuft.distance / std::max(0.5f * P[5].x, 0.01f));
        if (q[2] < P[28].x * mix(0.5f, 1.5f, outer) * mix(0.7f, 1.3f, wear))
            B.tilt = mix(B.tilt, std::max(P[28].y, B.tilt), mix(0.5f, 1.f, q[3]));
    }
    B.tilt = mix(std::min(B.tilt, deg2rad(84.f)), deg2rad(80.f), lodge);
    B.bend = mix(B.bend, 0.04f, lodge);
    B.droop = culm ? 0.f : mix(P[4].x, P[4].y, h[10]) * (1.f - lodge);
    const auto facing = [](float& fx, float& fz, float tx, float tz, float k) {
        fx = mix(fx, tx, k) + 1e-5f;
        fz = mix(fz, tz, k);
        const float l = 1.f / _sqrt(fx * fx + fz * fz);
        fx *= l;
        fz *= l;
    };
    const float own_way = h[8] * PI_MUL_2, tuft_way = u01(hash(tuft.id ^ 0xFACEu)) * PI_MUL_2;
    B.fx = std::cos(own_way);
    B.fz = std::sin(own_way);
    facing(B.fx, B.fz, std::cos(tuft_way), std::sin(tuft_way), P[8].w);
    const float ax = x - tuft.x, az = z - tuft.z;
    if (const float al = _sqrt(ax * ax + az * az); al > 1e-4f)
        facing(B.fx, B.fz, ax / al, az / al, P[5].z);

    // Where the blade turns over (grass_warp_of).
    if (culm)
    {
        if (q[5] < P[30].z * (thatch ? 1.f : smoothstep(0.35f, 1.f, wear)))
        {
            B.fold_t = q[6] < 0.5f ? 0.35f : q[6] < 0.85f ? 0.6f : 0.15f;
            B.fold_a = deg2rad(mix(50.f, 165.f, q[7]));
            B.fold_w = 0.05f;
        }
    }
    else
    {
        const float worn = thatch ? 1.f : wear;
        if (q[5] < mix(P[28].z, P[28].w, worn) * (thatch ? 0.8f : 0.6f))
        {
            B.fold_t = 0.35f + 0.45f * q[6];
            B.fold_a = deg2rad(mix(45.f, 150.f, q[7] * mix(0.6f, 1.f, worn)));
            B.fold_w = mix(0.12f, 0.45f, h[13]);
        }
        else
        {
            B.fold_t = 0.55f + 0.3f * q[6];
            B.fold_a = std::min(P[27].z * mix(0.65f, 1.4f, worn) * (0.15f + 2.55f * q[7] * q[7]), 2.6f);
            B.fold_w = std::min(mix(0.2f, 0.45f, h[13]), 0.98f - B.fold_t);
        }
        B.height *= 1.f + std::min((1.f / (0.1f + 0.9f * B.fold_t) - 1.f) * sat(B.fold_a / PI_DIV_2), 0.6f);
    }

    Look L;
    L.canopy = std::max(P[0].y * K[0].x * hset * mix(1.f, 0.6f, wear), 0.12f) * (thatch ? 1.f : std::max(std::cos(B.tilt), 0.4f));
    const auto look = [&](u32 part) { L.bits = p | (u32(part) << 6) | (thatch ? 0x100u : 0u) | ((hash(seed ^ 0x51u) & 0x7Fu) << 9); };
    const u32 outline = u32(P[19].y + 0.5f);
    if (!culm)
    {
        look(ptLeaf);
        const bool pair = P[6].w > 0.5f;
        const float fx = B.fx, fz = B.fz;
        for (u32 k = 0; k < (pair ? 2u : 1u); ++k)
        {
            const float yaw = pair ? P[8].x * (k ? 1.f : -1.f) : 0.f, sy = std::sin(yaw), cy = std::cos(yaw);
            B.fx = fx * cy - fz * sy;
            B.fz = fx * sy + fz * cy;
            B.place();
            leaf(m, L, B, outline, B.height > 0.4f ? 4 : 3);
        }
        return;
    }

    const bool headed = h[12] < P[7].x * headed_share;
    const float head_len = headed ? mix(P[10].y, P[10].z, h[13]) * hset : 0.f;
    if (headed)
    {
        const float heavy = sat(head_len / std::max(0.2f * hset, 0.05f)) * mix(0.6f, 1.4f, h[13]);
        B.tilt += 0.12f * smoothstep(0.3f, 0.8f, stage) * heavy;
        B.bend += 0.08f * smoothstep(0.3f, 0.8f, stage) * heavy;
    }
    B.place();
    look(ptCulm);
    stem(m, L, B);
    Fvector top, along;
    B.at(1.f, top, along);
    along = unit(along);
    if (headed)
    {
        look(ptHead);
        const float nod = mix(P[7].y, P[7].z, h[15]) * smoothstep(0.3f, 0.8f, stage);
        const Fvector fwd{B.fx, 0.f, B.fz};
        const Fvector out = unit(add(fwd, along, -fwd.dotproduct(along)));
        head(m, L, top, unit(add(Fvector().mul(along, std::cos(nod)), out, std::sin(nod))), head_len, mix(P[11].x, P[11].y, h[14]), P[19].w > 0.5f);
    }

    // The leaves up the stem, two-ranked, spiral or in pairs.
    const u32 leaves = u32(P[6].z), mode = u32(P[25].y + 0.5f), nodes = mode == 2 ? (leaves + 1) / 2 : leaves;
    look(ptStemLeaf);
    L.lift = 0.5f;
    const float phase = u01(hash(seed ^ 0xCA01u)) * PI_MUL_2;
    for (u32 k = 0; k < leaves; ++k)
    {
        float u[6];
        u32 ls = hash(seed ^ (0xCA0Bu + k * 0x9E3779B9u));
        for (float& v : u)
            v = u01(ls = hash(ls + 0x6C8E9CF5u));
        const u32 node = mode == 2 ? k / 2 : k;
        const float rel = nodes > 1 ? float(node) / float(nodes - 1) : 0.5f, size = mix(1.f, P[25].x, rel);
        const float way = phase + (u[0] - 0.5f) * 0.5f +
            (mode == 1 ? float(k) * 2.3999632f : (k & 1 ? PI : 0.f) + (mode == 2 ? float(node) * PI_DIV_2 : 0.f));
        Blade l;
        Fvector tangent;
        B.at(mix(P[24].z, P[24].w, rel), l.root, tangent);
        l.fx = std::cos(way);
        l.fz = std::sin(way);
        l.height = mix(P[23].x, P[23].y, u[1]) * size * height_k * hrel;
        l.width = mix(P[23].z, P[23].w, u[2]) * size;
        l.tilt = mix(P[24].x, P[24].y, u[3]);
        l.bend = P[25].z * mix(0.7f, 1.3f, u[4]);
        l.droop = P[25].w * mix(0.6f, 1.4f, u[5]);
        if (l.root.y < water)
            continue;
        l.place();
        leaf(m, L, l, outline, 3);
    }
}

// A clump of community C whose patch is species `main` of it.
void grow(Mesh& m, const DaGrassCommunity& C, u32 main, const Rows* rows, float water, u32 seed)
{
    float cum[da_community_species], sum = 0.f, dens[da_community_species], most = 0.f;
    for (u32 k = 0; k < C.count; ++k)
    {
        const Rows& R = rows[C.species[k]];
        cum[k] = sum += C.share[k];
        dens[k] = R.r.prof[6].x * R.r.seas[2].w * R.r.seas[3].z;
        most = std::max(most, dens[k]);
    }
    const float radius = g_clumps->clump;
    const u32 lanes = u32(PI * _sqr(radius) * most + 0.5f);
    for (u32 n = 0; n < lanes; ++n)
    {
        const u32 lane = hash(seed + n * 0x9E3779B9u);
        const float r = radius * _sqrt(u01(hash(lane ^ 1u))), a = u01(hash(lane ^ 2u)) * PI_MUL_2;
        u32 k = main;
        if (u01(hash(lane ^ 0x5EC1u)) < C.scattered)
        {
            const float v = u01(hash(lane ^ 0x5EC2u)) * sum;
            for (k = 0; k + 1 < C.count && v >= cum[k]; ++k)
                ;
        }
        if (u01(hash(lane ^ 3u)) * most < dens[k])
            grow_lane(m, rows[C.species[k]].r, C.species[k], r * std::cos(a), r * std::sin(a), water, lane);
    }
}

void place(const xr_vector<DaReedBed>& beds, float emerge)
{
    s_built.placed = true;
    const DaSeasonData& D = da_season_data();
    const Clumps& law = *g_clumps;
    xr_map<u32, u32> models; // community, its species, the depth's class, the variant -> the model
    for (const DaReedBed& b : beds)
    {
        if (b.community < 0 || b.community >= s32(da_grass_communities))
            continue;
        const DaGrassCommunity& C = D.communities[b.community];
        if (!C.used || !C.count)
            continue;
        float sum = 0.f;
        for (u32 k = 0; k < C.count; ++k)
            sum += C.share[k];
        const u32 depth = b.depth > 0.f ? std::min(1u + u32(b.depth / law.depth_step), law.depth_classes - 1) : 0u;
        const float water = depth ? (float(depth) - 0.5f) * law.depth_step : 0.f;
        // As many clumps as cover the bed, on the sunflower's spiral.
        const u32 count = std::max(1u, u32(_sqr(b.r / law.clump) + 0.5f));
        const float radius = b.r / _sqrt(float(count)), scale = radius / law.clump;
        for (u32 n = 0; n < count; ++n)
        {
            const float r = count > 1 ? (b.r - radius) * _sqrt((float(n) + 0.5f) / float(count)) * law.spread : 0.f, a = float(n) * 2.3999632f;
            const float x = b.x + r * std::cos(a), z = b.z + r * std::sin(a);
            const float v = patch_of(x, z, C.patch, 0x7A7Cu + u32(b.community) * 0x1F3Du) * sum;
            u32 main = 0;
            for (float c = C.share[0]; main + 1 < C.count && v >= c; c += C.share[++main])
                ;
            const u32 h = cell_seed(iFloor(x * 8.f), iFloor(z * 8.f), 0x52EEDu);
            const u32 key = u32(b.community) | (main << 8) | (depth << 16) | ((h % law.variants) << 24);
            const auto [it, fresh] = models.try_emplace(key, u32(s_built.kinds.size()));
            if (fresh)
                s_built.kinds.push_back({u32(b.community), main, hash(key), water});
            // On the bed under it, the surface where the clump was grown to have it.
            const float ground = b.depth > 0.f ? b.y_bed + b.depth / std::max(emerge, 0.01f) - water :
                                                 ground_at(x, z, b.y_bed + law.bed_from, law.bed_reach, b.y_bed);
            DaReedRays::Clump& c = s_built.clumps.emplace_back();
            c.world.rotateY(u01(hash(h)) * PI_MUL_2);
            c.world.i.mul(scale);
            c.world.k.mul(scale);
            c.world.c.set(x, ground, z);
            c.model = it->second;
            c.foot = ground;
            c.sky = da_grass_sky_at(x, z);
        }
    }
}

// The kinds' models at the height of the plants now.
bool grow_models()
{
    CTimer timer;
    timer.Start();
    s_built.height = ps_r__Detail_height;
    const DaSeasonData& D = da_season_data();
    xr_vector<Rows> rows(da_grass_species);
    for (const Kind& kind : s_built.kinds)
    {
        const DaGrassCommunity& C = D.communities[kind.community];
        for (u32 k = 0; k < C.count; ++k)
        {
            Rows& R = rows[C.species[k]];
            if (!std::exchange(R.read, true))
                da_grass_species_rows(C.species[k], R.r);
        }
    }
    xr_vector<Mesh> clumps(s_built.kinds.size());
    xr_parallel_for("reeds: clumps", TaskRange<size_t>(0, clumps.size(), 1), [&](const TaskRange<size_t>& range) {
        for (size_t i = range.begin(); i != range.end(); ++i)
        {
            const Kind& kind = s_built.kinds[i];
            grow(clumps[i], D.communities[kind.community], kind.species, rows.data(), kind.water, kind.seed);
        }
    });
    Mesh m;
    s_built.models.clear();
    for (const Mesh& clump : clumps)
    {
        s_built.models.push_back({u32(m.v.size()), u32(clump.v.size()), u32(m.i.size()), u32(clump.i.size())});
        m.v.insert(m.v.end(), clump.v.begin(), clump.v.end());
        m.i.insert(m.i.end(), clump.i.begin(), clump.i.end());
    }
    if (m.i.empty())
        return false;
    if (!make_buffer(s_built.vertices, u32(m.v.size()) * kVertexBytes, m.v.data(), false, true, 0, "reeds ray vertices") ||
        !make_buffer(s_built.indices, u32(m.i.size() * sizeof(u32)), m.i.data(), false, true, 0, "reeds ray indices"))
    {
        Msg("! [reeds] no memory for the clumps of the ray tracing scene");
        da_reeds_rays_release();
        return false;
    }
    Msg("* [reeds] ray tracing: %u clumps of %u models, %u triangles in them, %.1f MB (%.1f ms)", u32(s_built.clumps.size()),
        u32(s_built.models.size()), u32(m.i.size() / 3), (s_built.vertices.bytes + s_built.indices.bytes) / 1048576.f,
        timer.GetElapsed_sec() * 1000.f);
    s_built.grown = true;
    return true;
}
} // namespace

bool da_reeds_rays_of(const xr_vector<DaReedBed>& beds, float emerge, DaReedRays& out)
{
    out.tables = da_grass_tables();
    if (!out.tables)
        return false;
    if (!s_built.placed)
        place(beds, emerge);
    if (s_built.clumps.empty() || (!s_built.grown && !grow_models()))
        return false;
    out.vertices = s_built.vertices.buf;
    out.indices = s_built.indices.buf;
    out.models = s_built.models;
    out.clumps = s_built.clumps;
    return true;
}

bool da_reeds_rays_outgrown()
{
    return s_built.grown && !fsimilar(s_built.height, ps_r__Detail_height);
}

void da_reeds_rays_forget_models()
{
    s_built.vertices.release();
    s_built.indices.release();
    s_built.models.clear();
    s_built.grown = false;
}

void da_reeds_rays_release()
{
    da_reeds_rays_forget_models();
    s_built.kinds.clear();
    s_built.clumps.clear();
    s_built.placed = false;
}
} // namespace xray::render
