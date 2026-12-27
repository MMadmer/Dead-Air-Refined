// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The automatic levels of detail (da_autolod.h).
#include "stdafx.h"
#include "da_autolod.h"
#include "da_mesh_simplify.h"
#include "xrAssets/Cooked.h"
#include "xrAssets/Lane.h"

#include <atomic>
#include <memory>
#include <optional>

namespace xray::render
{
// Raise when the reducer's output or what is kept of it changes.
constexpr u32 kAutoLodVersion = 1;
constexpr u32 kMaxLods = 4;

struct DaAutoLod
{
    std::atomic<int> refs{1};
    std::atomic<bool> ready{};
    std::atomic<bool> failed{}; // it is done and there is no chain
    // The source.
    xr_vector<float> pos, attr;
    xr_vector<u16> bones, idx;
    u32 verts{};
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
constexpr u32 kFloorTris = 64;
constexpr float kFadeTime = 0.5f;

struct State
{
    std::atomic<u32> built{0}, found{0}, uploaded{0}, skipped{0};
    std::atomic<u64> tris_in{0}, tris_lods{0};
};
State g;

// What the store keeps of a chain (docs/dead-air/ASSETS.md, "Cooked data"): this, then the coarser levels' indices.
struct CookedChain
{
    u32 lods;
    u32 first[kMaxLods], tris[kMaxLods];
    float deviation[kMaxLods];
};

Assets::Recipe recipe_of(const DaAutoLod& L)
{
    Assets::Recipe recipe("autolod", kAutoLodVersion);
    recipe.add_bytes(L.pos.data(), L.pos.size() * sizeof(float));
    recipe.add_bytes(L.attr.data(), L.attr.size() * sizeof(float));
    recipe.add_bytes(L.bones.data(), L.bones.size() * sizeof(u16));
    recipe.add_bytes(L.idx.data(), L.idx.size() * sizeof(u16));
    return recipe;
}

bool take_cooked(DaAutoLod& L, const Assets::Recipe& recipe)
{
    const Assets::Cooked piece = Assets::cooked().find(recipe);
    const CookedChain* const chain = piece.one<CookedChain>(0);
    if (!chain || !chain->lods || chain->lods > kMaxLods)
        return false;
    const std::span<const u16> coarser = piece.all<u16>(1);
    const size_t whole = L.indices.size() + coarser.size();
    for (u32 i = 0; i < chain->lods; ++i)
        if (size_t(chain->first[i]) + size_t(chain->tris[i]) * 3 > whole)
            return false;
    L.indices.insert(L.indices.end(), coarser.begin(), coarser.end());
    L.lods = chain->lods;
    std::ranges::copy(chain->first, L.first);
    std::ranges::copy(chain->tris, L.tris);
    std::ranges::copy(chain->deviation, L.deviation);
    return true;
}

void keep_cooked(const DaAutoLod& L, const Assets::Recipe& recipe)
{
    CookedChain chain{.lods = L.lods};
    std::ranges::copy(L.first, chain.first);
    std::ranges::copy(L.tris, chain.tris);
    std::ranges::copy(L.deviation, chain.deviation);
    const Platform::Bytes parts[] = {Platform::bytes_of(&chain, sizeof(chain)),
        Platform::bytes_of(std::span(L.indices).subspan(L.idx.size()))};
    Assets::cooked().keep(recipe, parts);
}

// The full level alone.
void begin_chain(DaAutoLod& L)
{
    L.indices.assign(L.idx.begin(), L.idx.end());
    L.first[0] = 0;
    L.tris[0] = u32(L.idx.size() / 3);
    L.lods = 1;
}

// The chain: each level from the full one at half the last one's target, until a level stops gaining.
void build(DaAutoLod& L)
{
    const u32 tris0 = L.tris[0];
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
    in.tri_ids = tri_ids.data();
    da_mesh::SimplifyOptions opt;
    opt.edge_weight = kEdgeWeight;
    opt.degree_penalty = kDegreePenalty;
    opt.limit_error_to_area = false;
    opt.position_scale = kPositionScale;
    u32 last = tris0;
    for (u32 level = 1; level < kMaxLods; ++level)
    {
        const u32 target = std::max(kFloorTris, tris0 >> level);
        if (target >= last)
            break;
        std::vector<u32> idx(L.idx.begin(), L.idx.end());
        opt.target_tris = target;
        const da_mesh::SimplifyResult r = da_mesh::simplify(in, idx, opt);
        // A level that saves little more than the last is not worth a switch.
        if (!r.tris || r.tris * 10 > last * 9)
            break;
        L.first[level] = u32(L.indices.size());
        L.tris[level] = r.tris;
        L.deviation[level] = r.deviation;
        for (u32 i : idx)
            L.indices.push_back(u16(i));
        L.lods = level + 1;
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
            begin_chain(L);
            const Assets::Recipe recipe = recipe_of(L);
            if (!take_cooked(L, recipe))
            {
                Assets::lane().add(
                    std::make_unique<Building>(m_lod, recipe), {Assets::Priority::Derived, -float(L.tris[0])});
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
        s.index_count / 3 < u32(ps_r__autolod_min_tris) || s.vertex_count == 0)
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
        const float r = sphere.R * scale;
        const float multiple = std::max(0.5f * Device.mProject.i.x, 0.5f * Device.mProject.j.y);
        const float size =
            2.f * multiple * r / std::max(0.01f, Device.vCameraPosition.distance_to(c)) * std::max(ps_r__autolod_scale, 0.01f);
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

void da_autolod_stats()
{
    Msg("* [autolod] %u chains built (%u found in the store), %u on the GPU, %u meshes left whole; %llu triangles in, "
        "%llu in their coarser levels",
        u32(g.built), u32(g.found), u32(g.uploaded), u32(g.skipped), (unsigned long long)g.tris_in.load(),
        (unsigned long long)g.tris_lods.load());
}
} // namespace xray::render
