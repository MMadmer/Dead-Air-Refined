// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The automatic levels of detail (da_autolod.h).
#include "stdafx.h"
#include "da_autolod.h"
#include "da_mesh_simplify.h"
#include "VertexCacheOrder.h"
#include "xrAssets/Cooked.h"
#include "xrAssets/Lane.h"

#include <atomic>
#include <memory>
#include <optional>

namespace xray::render
{
// Raise when the reducer's output or what is kept of it changes.
constexpr u32 kAutoLodVersion = 2;
constexpr u32 kMaxLods = 8;
constexpr u32 kLods = DaAutoLodSource{}.levels; // of a model drawn by itself

struct DaAutoLod
{
    std::atomic<int> refs{1};
    std::atomic<bool> ready{};
    std::atomic<bool> failed{}; // it is done and there is no chain
    // The source.
    xr_vector<float> pos, attr;
    xr_vector<u16> bones, idx;
    u32 verts{}, levels{};
    xr_vector<VertexElement> decl;
    gvk::Buffer* vb{};
    float radius{};
    // The chain: every level's triangles one after the other, each level's first index, triangles and screen size.
    xr_vector<u16> indices;
    u32 first[kMaxLods]{}, tris[kMaxLods]{};
    float size[kMaxLods]{};
    float deviation[kMaxLods]{};
    u32 lods{1};
    gvk::Buffer* ib{};
    ref_geom geom;

    ~DaAutoLod()
    {
        geom.destroy();
        _RELEASE(ib);
        _RELEASE(vb);
    }
};

namespace
{
// The reducer's attribute weights (the normal, the tangent and the binormal per component; the texture set's per its
// range) and constants: the border line, the degree penalty, positions in centimetres.
constexpr float kNormalWeight = 16.f, kTangentWeight = 0.1f, kUvWeight = 0.5f;
constexpr float kEdgeWeight = 512.f, kDegreePenalty = 100.f, kPositionScale = 100.f;
// The levels: a half of the full one each step, the reducer's floor of 64 triangles; the size of the reference view's
// half width that a level's deviation may cover, and the crossfade's time.
constexpr u32 kFloorTris = 64, kFloorTrisOfMany = 24;
constexpr float kFadeTime = 0.5f;

struct State
{
    std::atomic<u32> built{0}, found{0}, uploaded{0}, skipped{0};
    std::atomic<u64> tris_in{0}, tris_lods{0};
};
State g;

// What the store keeps of a chain (docs/dead-air/ASSETS.md, "Cooked data"): these, then the indices of all.
struct CookedLevel
{
    u32 first, tris;
    float deviation;
};

Assets::Recipe recipe_of(const DaAutoLod& L)
{
    Assets::Recipe recipe("autolod", kAutoLodVersion);
    recipe.add_bytes(L.pos.data(), L.pos.size() * sizeof(float));
    recipe.add_bytes(L.attr.data(), L.attr.size() * sizeof(float));
    recipe.add_bytes(L.bones.data(), L.bones.size() * sizeof(u16));
    recipe.add_bytes(L.idx.data(), L.idx.size() * sizeof(u16));
    recipe.add_bytes(&L.levels, sizeof(L.levels));
    return recipe;
}

bool take_cooked(DaAutoLod& L, const Assets::Recipe& recipe)
{
    const Assets::Cooked piece = Assets::cooked().find(recipe);
    const std::span<const CookedLevel> chain = piece.all<CookedLevel>(0);
    if (chain.empty() || chain.size() > kMaxLods)
        return false;
    const std::span<const u16> indices = piece.all<u16>(1);
    if (std::ranges::any_of(chain, [&](const CookedLevel& level) { return size_t(level.first) + size_t(level.tris) * 3 > indices.size(); }))
        return false;
    L.indices.assign(indices.begin(), indices.end());
    L.lods = u32(chain.size());
    for (u32 i = 0; i < L.lods; ++i)
        std::tie(L.first[i], L.tris[i], L.deviation[i]) = std::tie(chain[i].first, chain[i].tris, chain[i].deviation);
    return true;
}

void keep_cooked(const DaAutoLod& L, const Assets::Recipe& recipe)
{
    CookedLevel chain[kMaxLods];
    for (u32 i = 0; i < L.lods; ++i)
        chain[i] = {L.first[i], L.tris[i], L.deviation[i]};
    const Platform::Bytes parts[] = {Platform::bytes_of(std::span<const CookedLevel>(chain, L.lods)),
        Platform::bytes_of(L.indices)};
    Assets::cooked().keep(recipe, parts);
}

// The next level: its triangles in the order that lets the vertices already worked out be taken again.
void add_level(DaAutoLod& L, const auto& triangles)
{
    constexpr u32 kCache = 24;
    xr_vector<u16> level(triangles.begin(), triangles.end());
    const xr_vector<u32> former = vertex_cache_order(level, L.verts, kCache);
    L.first[L.lods] = u32(L.indices.size());
    L.tris[L.lods++] = u32(level.size() / 3);
    std::ranges::transform(level, std::back_inserter(L.indices), [&](const u16 index) { return u16(former[index]); });
}

// The chain: each level from the full one at half the last one's target, until a level stops gaining.
void build(DaAutoLod& L)
{
    const u32 tris0 = u32(L.idx.size() / 3);
    L.lods = 0;
    add_level(L, L.idx);
    // The weights: the texture set's by its range (0.5 over the larger of its extents and 1).
    constexpr u32 na = 11;
    float lo[2] = {3.4e38f, 3.4e38f}, hi[2] = {-3.4e38f, -3.4e38f};
    for (u32 v = 0; v < L.verts; ++v)
        for (u32 k = 0; k < 2; ++k)
        {
            lo[k] = std::min(lo[k], L.attr[size_t(v) * na + 9 + k]);
            hi[k] = std::max(hi[k], L.attr[size_t(v) * na + 9 + k]);
        }
    const float uv_range = std::max({hi[0] - lo[0], hi[1] - lo[1], 0.f});
    const float uvw = kUvWeight / std::max(1.f, uv_range);
    const float weights[na] = {kNormalWeight, kNormalWeight, kNormalWeight, kTangentWeight, kTangentWeight, kTangentWeight,
        kTangentWeight, kTangentWeight, kTangentWeight, uvw, uvw};
    // The bones' regions as seams: a triangle by its first corner's strongest bone.
    xr_vector<u32> tri_ids(tris0);
    for (u32 t = 0; t < tris0; ++t)
        tri_ids[t] = L.bones[L.idx[t * 3]];
    da_mesh::SimplifyInput in;
    in.positions = L.pos.data();
    in.attributes = L.attr.data();
    in.vertex_count = L.verts;
    in.attr_count = na;
    in.attr_weights = weights;
    da_mesh::SimplifyOptions opt;
    opt.edge_weight = kEdgeWeight;
    opt.degree_penalty = kDegreePenalty;
    opt.limit_error_to_area = false;
    opt.position_scale = kPositionScale;
    u32 last = tris0;
    const u32 floor = L.levels > kLods ? kFloorTrisOfMany : kFloorTris;
    for (u32 level = 1; level < L.levels; ++level)
    {
        const u32 target = std::max(floor, tris0 >> level);
        if (target >= last)
            break;
        std::vector<u32> idx(L.idx.begin(), L.idx.end());
        opt.target_tris = target;
        in.tri_ids = level < kLods ? tri_ids.data() : nullptr;
        const da_mesh::SimplifyResult r = da_mesh::simplify(in, idx, opt);
        // A level that saves little more than the last is not worth a switch.
        if (!r.tris || r.tris * 10 > last * 9)
            break;
        add_level(L, idx);
        L.deviation[level] = r.deviation;
        last = r.tris;
    }
}

// A chain on its way over the lane: a loader looks it up in the store, and one that is not there is built by a maker.
class Building final : public Assets::Work
{
public:
    explicit Building(DaAutoLod* lod, std::optional<Assets::Recipe> missing = {}) : m_lod(lod), m_missing(std::move(missing))
    {
        da_autolod_addref(lod);
    }
    ~Building() override { da_autolod_release(m_lod); }

    void load() override
    {
        DaAutoLod& L = *m_lod;
        // A chain whose models are all gone is not worth building.
        if (L.refs.load() == 1)
            return;
        if (m_missing)
        {
            build(L);
            keep_cooked(L, *m_missing);
        }
        else
        {
            const Assets::Recipe recipe = recipe_of(L);
            if (!take_cooked(L, recipe))
            {
                Assets::lane().add(
                    std::make_unique<Building>(m_lod, recipe), {Assets::Priority::Derived, -float(L.idx.size())});
                return;
            }
            ++g.found;
        }
        ++g.built;
        // The levels' indices as the chain's own index buffer, drawn over the model's vertex buffer.
        if (L.lods > 1)
        {
            gvk::BufferDesc desc{};
            desc.ByteWidth = u32(L.indices.size() * 2 + 3) & ~3u;
            desc.Usage = gvk::USAGE_IMMUTABLE;
            desc.BindFlags = gvk::BIND_INDEX_BUFFER;
            L.indices.resize(desc.ByteWidth / 2, 0);
            const gvk::SubresourceData data{L.indices.data(), 0, 0};
            if (gvk::Failed(HW.pDevice->CreateBuffer(&desc, &data, &L.ib)))
                Msg("! [autolod] no buffer for a chain of %zu triangles", L.indices.size() / 3);
        }
        // Neither the source nor the chain is read again.
        xr_release(L.indices, L.pos, L.attr, L.bones, L.idx);
        m_come = true;
    }

    bool finish() override
    {
        DaAutoLod& L = *m_lod;
        // (The chain may be a maker's by now.)
        if (!m_come || !L.ib)
        {
            L.failed = m_come;
            return true;
        }
        L.decl.push_back(gvk::DECL_END());
        L.geom.create(L.decl.data(), L.vb, L.ib);
        // The screen sizes: the full level 2, each next where its deviation is the pixel error's share of the reference
        // view's half width (960 pixels), never above half the last one's.
        L.size[0] = 2.f;
        const float px = std::max(ps_r__autolod_px, 0.1f);
        for (u32 i = 1; i < L.lods; ++i)
        {
            const float distance = L.deviation[i] * 960.f / px;
            float s = 1.7778f * L.radius / std::max(0.01f, distance + L.radius);
            if (s > L.size[i - 1])
                s = L.size[i - 1] * 0.5f;
            L.size[i] = s;
            g.tris_lods += L.tris[i];
        }
        L.ready = true;
        ++g.uploaded;
        return true;
    }

private:
    DaAutoLod* m_lod;
    std::optional<Assets::Recipe> m_missing;
    bool m_come{};
};
} // namespace

DaAutoLod* da_autolod_request(const DaAutoLodSource& s)
{
    if (!ps_r__autolod || !s.positions || !s.attributes || !s.bones || !s.indices ||
        s.index_count / 3 < (s.levels > kLods ? kFloorTrisOfMany * 2 : u32(ps_r__autolod_min_tris)) || s.vertex_count == 0)
    {
        ++g.skipped;
        return nullptr;
    }
    DaAutoLod* L = xr_new<DaAutoLod>();
    L->verts = s.vertex_count;
    L->pos.assign(s.positions, s.positions + size_t(s.vertex_count) * 3);
    L->attr.assign(s.attributes, s.attributes + size_t(s.vertex_count) * 11);
    L->bones.assign(s.bones, s.bones + s.vertex_count);
    L->idx.assign(s.indices, s.indices + s.index_count);
    L->radius = s.radius;
    L->levels = std::min(s.levels, kMaxLods);
    return L;
}

void da_autolod_start(DaAutoLod* L, const SGeometry& geometry)
{
    L->decl = geometry.dcl->dcl_code;
    L->vb = geometry.vb;
    L->vb->AddRef();
    g.tris_in += L->idx.size() / 3;
    Assets::lane().add(std::make_unique<Building>(L), {Assets::Priority::Prefetch});
}

void da_autolod_addref(DaAutoLod* L)
{
    if (L)
        L->refs.fetch_add(1);
}

void da_autolod_release(DaAutoLod* L)
{
    if (L && L->refs.fetch_sub(1) == 1)
        xr_delete(L);
}

bool da_autolod_choose(DaAutoLod* L, CBackend& cmd, const Fsphere& sphere, DaAutoLodState& st, DaAutoLodDraw& out)
{
    if (!L || !L->ready || !ps_r__autolod)
        return false;
    const Fmatrix& W = cmd.xforms.m_w;
    // The main view's passes by their projection (the camera's, its jitter aside); a shadow map's or the first-person
    // view's (its own near plane) takes the current level.
    const Fmatrix& P = cmd.xforms.m_p;
    const auto near_eq = [](float a, float b) { return std::abs(a - b) <= 1e-4f * std::max(std::abs(b), 1e-6f); };
    const bool main = near_eq(P.i.x, Device.mProject.i.x) && near_eq(P.j.y, Device.mProject.j.y) &&
        near_eq(P.c.z, Device.mProject.c.z) && P._34_ != 0.f;
    if (main)
    {
        // The screen size: the bounding sphere's diameter over the view's smaller extent (the larger projection term).
        Fvector c;
        W.transform_tiny(c, sphere.P);
        const float scale = std::sqrt(std::max({W.i.square_magnitude(), W.j.square_magnitude(), W.k.square_magnitude()}));
        const float size = da_autolod_size(sphere.R * scale, Device.vCameraPosition.distance_to(c));
        // The coarsest level whose size the model's still reaches; a coarser one only a twentieth under its size (the
        // value filter's dead band against a model standing on a threshold).
        u32 want = 0;
        for (u32 i = L->lods; i-- > 1;)
        {
            const float limit = i > st.current ? L->size[i] * 0.95f : L->size[i];
            if (size <= limit)
            {
                want = i;
                break;
            }
        }
        const float now = Device.fTimeGlobal;
        if (st.since < 0.f)
        {
            st.current = st.previous = u8(want);
            st.since = now - kFadeTime;
        }
        else if (want != st.current)
        {
            st.previous = st.current;
            st.current = u8(want);
            st.since = now;
        }
        out.t = std::clamp((now - st.since) / kFadeTime, 0.f, 1.f);
    }
    else
        out.t = 1.f;
    const u32 cur = std::min<u32>(st.current, L->lods - 1), prev = std::min<u32>(st.previous, L->lods - 1);
    out.geom = &L->geom;
    out.first[0] = L->first[cur];
    out.tris[0] = L->tris[cur];
    out.count = 1;
    if (main && out.t < 1.f && prev != cur)
    {
        out.first[1] = L->first[prev];
        out.tris[1] = L->tris[prev];
        out.count = 2;
    }
    return true;
}

bool da_autolod_coarsest(const DaAutoLod& L, DaAutoLodDraw& out)
{
    if (!L.ready)
        return L.failed;
    out.geom = &L.geom;
    out.first[0] = L.first[L.lods - 1];
    out.tris[0] = L.tris[L.lods - 1];
    out.count = 1;
    return true;
}

DaAutoLodLevels da_autolod_levels(const DaAutoLod& L)
{
    if (!L.ready || !ps_r__autolod)
        return {};
    return {&L.geom, L.lods, L.first, L.tris, L.size};
}

float da_autolod_size(const float radius, const float distance)
{
    const float multiple = std::max(Device.mProject.i.x, Device.mProject.j.y);
    return multiple * radius / std::max(0.01f, distance) * std::max(ps_r__autolod_scale, 0.01f);
}

void da_autolod_stats()
{
    Msg("* [autolod] %u chains built (%u found in the store), %u on the GPU, %u meshes left whole; %llu triangles in, "
        "%llu in their coarser levels",
        u32(g.built), u32(g.found), u32(g.uploaded), u32(g.skipped), (unsigned long long)g.tris_in.load(),
        (unsigned long long)g.tris_lods.load());
}
} // namespace xray::render
