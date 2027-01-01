#include "stdafx.h"

#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/env/Wind.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/Environment.h"
#include "xrCore/FMesh.hpp"
#include "FTreeVisual.h"
#include "xrCore/Threading/ParallelFor.hpp"
#include "Layers/Vulkan/Render/da_temporal.h"

#include <mutex>

namespace xray::render
{
struct FallenTrees
{
    float smallest, upright, flat, sunk;

    void Read(const Tuning::Section& in)
    {
        in(smallest, "smallest");
        in(upright, "upright");
        in(flat, "flat");
        in(sunk, "sunk");
    }
};
static const Tuning::Table<FallenTrees> g_fallen_trees{"engine_level_trees_fallen"};

struct LevelTreesWind
{
    float frequency, damping, bend_calm, bend_wind, bend_power, lull, gust, gust_event;
    Fvector3 wave;
    Fvector2 response, sway;

    void Read(const Tuning::Section& in)
    {
        in(frequency, "frequency", 0.f);
        in(damping, "damping", 0.f);
        in(bend_calm, "bend_calm");
        in(bend_wind, "bend_wind");
        in(bend_power, "bend_power", 0.f);
        in(wave, "wave");
        in(lull, "lull");
        in(gust, "gust");
        in(gust_event, "gust_event");
        in(response, "response", 0.f, 10.f);
        in(sway, "sway", 0.f, 100.f);
    }
};
static const Tuning::Table<LevelTreesWind> g_level_trees_wind{"engine_level_trees_wind"};

// One wind state per TREE. A tree in a level is several visuals sharing one root (the trunk,
// the crown, ...); each used to carry its own oscillator and its own height from its own
// bounding box, so the crown swung at a different rate and bent by a different profile than
// the trunk - the foliage "living apart from the trunk". The record is keyed by the root
// position (the placement every visual of the model carries) and refcounted by the visuals.
struct TreeWindShared
{
    u64 key{};
    float top{1.f};           // height of the tallest visual above the root (m)
    float omega{};            // natural angular frequency (rad/s), from top
    float q{1.f};             // response, 1 = following the gust field exactly
    float qd{};
    float gust{};
    float deviation{};
    // The state the previous frame drew with (the motion vectors bend the crown with it too).
    float q_prev{1.f};
    float gust_prev{};
    float deviation_prev{};
    Fvector sampled_root{};
    std::atomic<u32> frame{u32(-1)};
    std::mutex update_lock;
    u32 refs{};
    bool settled{};           // the state has been set to its first target (no swing on load)
    // A foliage visual (an alpha-tested leaf_wave card) shares this root. The tree format is
    // what every multiple-use model compiles to, and flora\trunk_wave dresses stumps, logs and
    // snags as readily as the trunk under a crown: the wave, the trunk profile, the flutter
    // and the motors all belong to a plant, and a plant has leaves. A trunk_wave visual with
    // no leaf_wave sibling at its root is wood, and wood stands still.
    bool foliage{};
    // A felled tree keeps its twigs, so leaves alone do not make a plant: the bend is a standing one and on a trunk along
    // the ground it moves the whole length. The root's wood (trunk_wave boxes, world space) decides (tree_wind_lies).
    Fbox wood{};
    float root_y{};
    bool toppled{};
    bool lying{};

    bool plant() const { return foliage && !lying; }
};

static xr_map<u64, TreeWindShared*> g_tree_wind_shared;
static std::mutex g_tree_wind_shared_lock;

static u64 tree_wind_key(const Fvector& root)
{
    // 5 cm cells: the visuals of one model carry the same placement to the bit.
    const auto q = [](float v) { return u64(u32(iFloor(v * 20.f) + 0x100000)) & 0x1FFFFFu; };
    return q(root.x) | (q(root.y) << 21) | (q(root.z) << 42);
}

// Wood lies when the placement turns the model's up axis far off the vertical, when it is low for its horizontal reach (the
// diagonal, the same at any yaw), or when much of its height hangs below the root. A root without wood never lies.
static bool tree_wind_lies(const TreeWindShared& s)
{
    if (!s.wood.is_valid())
        return false;
    const Fvector size = Fvector().sub(s.wood.vMax, s.wood.vMin);
    const FallenTrees& fallen = *g_fallen_trees;
    if (std::max({size.x, size.y, size.z}) < fallen.smallest)
        return false;
    const float reach = _sqrt(size.x * size.x + size.z * size.z);
    return s.toppled || size.y < fallen.flat * reach || s.root_y - s.wood.vMin.y > fallen.sunk * size.y;
}

static TreeWindShared* tree_wind_shared_acquire(const Fvector& root, float top, bool foliage, bool toppled, const Fbox* wood)
{
    std::lock_guard lock(g_tree_wind_shared_lock);
    const u64 key = tree_wind_key(root);
    TreeWindShared*& s = g_tree_wind_shared[key];
    if (!s)
    {
        s = xr_new<TreeWindShared>();
        s->key = key;
        s->wood.invalidate();
        s->root_y = root.y;
    }
    ++s->refs;
    s->top = std::max(s->top, top);
    s->foliage |= foliage;
    s->toppled |= toppled;
    if (wood)
        s->wood.merge(*wood);
    s->lying = tree_wind_lies(*s);
    // Natural frequency from the real height, f = frequency / sqrt(H) Hz.
    s->omega = PI_MUL_2 * g_level_trees_wind->frequency / _sqrt(std::max(s->top, 1.f));
    return s;
}

static void tree_wind_shared_addref(TreeWindShared* s)
{
    if (!s)
        return;
    std::lock_guard lock(g_tree_wind_shared_lock);
    ++s->refs;
}

static void tree_wind_shared_release(TreeWindShared* s)
{
    if (!s)
        return;
    std::lock_guard lock(g_tree_wind_shared_lock);
    if (--s->refs == 0)
    {
        g_tree_wind_shared.erase(s->key);
        xr_delete(s);
    }
}
} // namespace xray::render

namespace xray::render
{
FTreeVisual::FTreeVisual() {}
FTreeVisual::~FTreeVisual() { tree_wind_shared_release(m_shared); }
void FTreeVisual::Release() { CRenderVisual::Release(); }
void FTreeVisual::Load(const char* N, IReader* data, u32 dwFlags)
{
    CRenderVisual::Load(N, data, dwFlags);

    const VertexElement* vFormat = nullptr;

    // read vertices
    R_ASSERT(data->find_chunk(OGF_GCONTAINER));
    {
        // verts
        u32 ID = data->r_u32();
        m_vb_id = ID;
        vBase = data->r_u32();
        vCount = data->r_u32();
        vFormat = RImplementation.getVB_Format(ID);

        VERIFY(!p_rm_Vertices);
        p_rm_Vertices = RImplementation.getVB(ID);
        p_rm_Vertices->AddRef();
        vBase += p_rm_Vertices->First();

        // indices
        dwPrimitives = 0;
        ID = data->r_u32();
        m_ib_id = ID;
        iBase = data->r_u32();
        iCount = data->r_u32();
        dwPrimitives = iCount / 3;

        VERIFY(!p_rm_Indices);
        p_rm_Indices = RImplementation.getIB(ID);
        p_rm_Indices->AddRef();
        iBase += p_rm_Indices->First();
    }

    // load tree-def
    R_ASSERT(data->find_chunk(OGF_TREEDEF2));
    {
        data->r(&xform, sizeof(xform));
        data->r(&c_scale, sizeof(c_scale));
        c_scale.rgb.mul(.5f);
        c_scale.hemi *= .5f;
        c_scale.sun *= .5f;
        data->r(&c_bias, sizeof(c_bias));
        c_bias.rgb.mul(.5f);
        c_bias.hemi *= .5f;
        c_bias.sun *= .5f;
        // Msg				("hemi[%f / %f], sun[%f / %f]",c_scale.hemi,c_bias.hemi,c_scale.sun,c_bias.sun);
    }

    // One wind state per tree, registered by the root; the tallest visual sets the height.
    // The box of a level visual is world-space, so the top is measured from the root - a
    // crown visual's own box starts at its lowest branch and said nothing about the tree.
    // Foliage is what the blender compiled as alpha-tested (uber_deffer names that pixel
    // shader "_aref"): the leaf_wave cards of a crown or a bush, never a trunk_wave trunk.
    bool foliage = false;
    if (shader && shader->E[0] && !shader->E[0]->passes.empty())
    {
        const ref_ps& ps = shader->E[0]->passes[0]->program->ps;
        foliage = ps && ps->cName.c_str() && strstr(ps->cName.c_str(), "_aref");
    }
    const bool toppled = xform.j.y < g_fallen_trees->upright * xform.j.magnitude();
    m_shared = tree_wind_shared_acquire(
        xform.c, std::max(vis.box.vMax.y - xform.c.y, 1.f), foliage, toppled, foliage ? nullptr : &vis.box);

    // Geom
    rm_geom.create(vFormat, *p_rm_Vertices, *p_rm_Indices);
}

// What the tree shaders take from a frame's wind.
struct FTreeVisual_setup
{
    Fvector4 wave;
    Fvector4 wind;

    void calculate(const env::WindFrame& air)
    {
        const LevelTreesWind& tuned = *g_level_trees_wind;
        wind.set(_sin(air.dir), 0, _cos(air.dir), 0);
        // The bend is the wind's alone, never a weather cycle's tree amplitude: Dead Air's cycles leave it out or zero it
        // for hours (the storm's own keys). Drag bends a tree with the square of the speed; its crown streamlining as it
        // bends brings that down (the Vogel exponent of trees). The shader caps the total bend
        // at 0.50*H, so a gale cannot fold a crown over.
        wind.mul(tuned.bend_calm + tuned.bend_wind * powf(std::max(air.norm, 0.f), tuned.bend_power));

        // The wave over the level is fixed, its phase the wind's clock of the trees: a crown swings at its own natural
        // frequency.
        wave.set(tuned.wave.x, tuned.wave.y, tuned.wave.z, air.tree_phase);
        wave.div(PI_MUL_2);
    }
};
constexpr float tree_scale = 1.f / float(FTreeVisual_quant);

// This frame's setup and the previous frame's: the first caller of a frame computes them and every render thread reads
// the same record.
struct FTreeVisual_frame
{
    std::atomic<u32> frame{u32(-1)};
    std::mutex lock;
    FTreeVisual_setup current;
    FTreeVisual_setup previous;
};
static FTreeVisual_frame g_tree_visual_frame;

static FTreeVisual_frame& GetTreeVisualFrame()
{
    FTreeVisual_frame& f = g_tree_visual_frame;
    const u32 frame = Device.dwFrame;
    if (f.frame.load(std::memory_order_acquire) != frame)
    {
        std::lock_guard guard(f.lock);
        if (f.frame.load(std::memory_order_relaxed) != frame)
        {
            f.current.calculate(env::frame().wind);
            f.previous.calculate(da_environment_prev().wind);
            f.frame.store(frame, std::memory_order_release);
        }
    }
    return f;
}

void FTreeVisual::FrameWind(Fvector4& wave, Fvector4& wind, Fvector4& wave_prev, Fvector4& wind_prev)
{
    const FTreeVisual_frame& frame = GetTreeVisualFrame();
    wave = frame.current.wave;
    wind = frame.current.wind;
    wave_prev = frame.previous.wave;
    wind_prev = frame.previous.wind;
}

Fvector4 FTreeVisual::tree_wind_row() const
{
    // w carries two things (decoded by da_tree_row_valid / da_tree_row_gate in the shaders):
    // 1 + gate for a visual on its own analytic field, 3 + gate when the shared root sample
    // is valid; 0 stays the older producers' "no state, full bend". The gate is the root's
    // foliage on standing wood: a stump, a log or a felled tree reads 0 and the wind passes it by.
    if (!m_shared)
        return Fvector4{1.f, 0.f, 0.f, 2.f};
    const float gate = m_shared->plant() ? 1.f : 0.f;
    const auto& s = *m_shared;
    // A quantized key can also join distinct nearby roots. Those visuals keep their own
    // analytic field instead of borrowing the other root's shader sample.
    const bool same_root = s.sampled_root.x == xform.c.x && s.sampled_root.z == xform.c.z;
    return Fvector4{s.top, s.gust, s.deviation, (same_root ? 3.f : 1.f) + gate};
}

bool FTreeVisual::NeedsWindUpdate() const
{
    return m_shared && m_shared->frame.load(std::memory_order_acquire) != Device.dwFrame;
}

void FTreeVisual::PrepareWind(const xr_vector<FTreeVisual*>& visuals)
{
    const auto integrate = [&visuals](const TaskRange<size_t>& range)
    {
        for (size_t i = range.begin(); i != range.end(); ++i)
            visuals[i]->UpdateWindState();
    };
    // Workers touch only tree-local state and immutable frame inputs. Join before the
    // draw code reads it; small lists stay inline to avoid scheduling overhead.
    xr_parallel_for("trees: wind", TaskRange<size_t>(0, visuals.size(), visuals.size() >= 256 ? 64 : 256), integrate);
}

void FTreeVisual::UpdateWindState() const
{
    TreeWindShared* s = m_shared;
    if (!s)
        return;
    const u32 frame = Device.dwFrame;
    if (s->frame.load(std::memory_order_acquire) == frame)
        return;
    // Publish completion after integration, not before it. Concurrent cascades may share
    // this tree; only the first caller integrates, while readers acquire the finished state.
    std::lock_guard lock(s->update_lock);
    if (s->frame.load(std::memory_order_relaxed) == frame)
        return;
    if (s->omega <= 0.f)
        return;
    // What the previous frame drew with, when it integrated this tree; otherwise (first sight,
    // back from a visibility gap, a history reset) the new state, and the crown's own motion
    // reads as none for that one frame.
    const bool continuous = s->settled && s->frame.load(std::memory_order_relaxed) + 1 == frame && !da_history_reset();
    const float q_last = s->q, gust_last = s->gust, deviation_last = s->deviation;
    const LevelTreesWind& tuned = *g_level_trees_wind;
    const env::WindFrame& air = env::frame().wind;
    s->gust = air.GustAt(xform.c.x, xform.c.z);
    s->deviation = air.DeviationAt(xform.c.x, xform.c.z);
    s->sampled_root = xform.c;

    // The target is the gust field at THIS root - the tongue passing over it - lifted by a
    // gust event. The shader uses the state IN PLACE of the field's instantaneous value, so
    // the crown follows the tongues through its own inertia (lags one, overshoots a little
    // after it). Multiplying the field by a ringing copy of itself, as before, squared the
    // lull-to-tongue contrast and rocked every crown.
    const float target = (tuned.lull + tuned.gust * s->gust) * (1.f + tuned.gust_event * air.gust_event);

    // Frozen wind (QA shots) holds the crown at its field: the state then depends on the frozen
    // field alone, not on how long the ring-down has run.
    if (!s->settled || air.frozen)
    {
        // The first frame after a load starts AT the field, not at 1: every crown on the level
        // swinging down to its lull at once was a visible settle.
        s->q = target;
        s->qd = 0.f;
        s->settled = true;
    }

    float dt = Device.fTimeDelta;
    if (dt <= 0.f || dt > 0.25f)
        dt = 0.016f;
    // Semi-implicit Euler, sub-stepped so a stiff bush (omega ~4) stays stable at any frame
    // rate. Foliage damps a crown hard (0.04-0.09 is the bare trunk).
    const float zeta = tuned.damping;
    const float w = s->omega;
    const u32 steps = std::max(1u, u32(dt * w * 4.f) + 1);
    const float h = dt / float(steps);
    for (u32 i = 0; i < steps; ++i)
    {
        const float acc = w * w * (target - s->q) - 2.f * zeta * w * s->qd;
        s->qd += acc * h;
        s->q += s->qd * h;
    }
    // Wide enough for the natural undershoot after a tongue passes: pinning at the floor held
    // the crown at a flat half-sway for a second.
    s->q = clampr(s->q, tuned.response.x, tuned.response.y);

    // wind_dbg: one tree's response against its target, twice a second, so the ring-down can
    // be read as numbers rather than trusted from a screenshot.
    if (ps_e_wind_dbg)
    {
        static std::mutex debug_lock;
        std::lock_guard debug_guard(debug_lock);
        static u64 watched = s->key;
        static float next = 0.f;
        if (watched == s->key && Device.fTimeGlobal >= next)
        {
            next = Device.fTimeGlobal + 0.5f;
            Msg("* [wind-tree] target=%.3f q=%.3f qd=%.3f omega=%.2f top=%.1f", target, s->q, s->qd, s->omega, s->top);
        }
    }
    s->q_prev = continuous ? q_last : s->q;
    s->gust_prev = continuous ? gust_last : s->gust;
    s->deviation_prev = continuous ? deviation_last : s->deviation;
    s->frame.store(frame, std::memory_order_release);
}

Fvector4 FTreeVisual::wind_state_row(float s) const
{
    UpdateWindState();
    // The shader's sway phase advances one radian a second; the factor turns that into this
    // tree's own natural frequency.
    const float omega = m_shared ? m_shared->omega : 0.f;
    const float q = m_shared ? m_shared->q : 0.f; // 0 = no state, the shader falls back to the field
    const float freq_k = omega > 0.f ? clampr(omega, g_level_trees_wind->sway.x, g_level_trees_wind->sway.y) : 0.f;
    return Fvector4{s * c_scale.sun, s * c_bias.sun, q, freq_k};
}

Fvector4 FTreeVisual::wind_prev_row() const
{
    if (!m_shared)
        return Fvector4{0.f, 0.f, 0.f, 0.f};
    const TreeWindShared& s = *m_shared;
    const float freq_k = s.omega > 0.f ? clampr(s.omega, g_level_trees_wind->sway.x, g_level_trees_wind->sway.y) : 0.f;
    return Fvector4{s.q_prev, freq_k, s.gust_prev, s.deviation_prev};
}

void FTreeVisual::Render(CBackend& cmd_list, float /*LOD*/, bool use_fast_geo)
{
    FTreeVisual_frame& frame = GetTreeVisualFrame();
    FTreeVisual_setup& tvs = frame.current;
// setup constants
    Fmatrix xform_v;
    xform_v.mul_43(cmd_list.get_xform_view(), xform);
    cmd_list.tree.set_m_xform_v(xform_v); // matrix
    float s = ps_r__Tree_SBC;
    cmd_list.tree.set_m_xform(xform); // matrix
    cmd_list.tree.set_consts(tree_scale, tree_scale, 0, 0); // consts/scale
    cmd_list.tree.set_wave(tvs.wave); // wave
    // The shadow passes take the same wind: a crown's shadow is the crown's, not a stiff copy.
    cmd_list.tree.set_wind(tvs.wind); // wind
    s *= g_level_trees->light;
    cmd_list.tree.set_c_scale(s * c_scale.rgb.x, s * c_scale.rgb.y, s * c_scale.rgb.z, s * c_scale.hemi); // scale
    cmd_list.tree.set_c_bias(s * c_bias.rgb.x, s * c_bias.rgb.y, s * c_bias.rgb.z, s * c_bias.hemi); // bias
    const Fvector4 row = wind_state_row(s);
    cmd_list.tree.set_c_sun(row.x, row.y, row.z, row.w); // sun + crown wind state
    const Fvector4 tree = tree_wind_row();
    cmd_list.tree.set_c_tree(tree.x, tree.y, tree.z, tree.w);
    // The previous frame's wind for the motion vectors (G-buffer shaders only declare these).
    cmd_list.tree.set_wave_prev(frame.previous.wave);
    cmd_list.tree.set_wind_prev(frame.previous.wind);
    cmd_list.tree.set_c_tree_prev(wind_prev_row());
}

bool FTreeVisual::GetInstancedDraw(float /*LOD*/, VisualDraw& /*draw*/) { return false; }

void FTreeVisual::SetupInstancedGlobals(CBackend& cmd_list)
{
    FTreeVisual_frame& frame = GetTreeVisualFrame();
    FTreeVisual_setup& tvs = frame.current;
    cmd_list.tree.set_consts(tree_scale, tree_scale, 0, 0);
    cmd_list.tree.set_wave(tvs.wave);
    cmd_list.tree.set_wind(tvs.wind);
    cmd_list.tree.set_wave_prev(frame.previous.wave);
    cmd_list.tree.set_wind_prev(frame.previous.wind);
}

void FTreeVisual::FillInstanceData(CBackend& cmd_list, FTreeVisualInstanceData& data) const
{
    Fmatrix xform_v;
    xform_v.mul_43(cmd_list.get_xform_view(), xform);

    // Match the existing constant-buffer matrix packing.
    data.vectors[0].set(xform.i.x, xform.j.x, xform.k.x, xform.c.x);
    data.vectors[1].set(xform.i.y, xform.j.y, xform.k.y, xform.c.y);
    data.vectors[2].set(xform.i.z, xform.j.z, xform.k.z, xform.c.z);
    data.vectors[3].set(xform_v.i.x, xform_v.j.x, xform_v.k.x, xform_v.c.x);
    data.vectors[4].set(xform_v.i.y, xform_v.j.y, xform_v.k.y, xform_v.c.y);
    data.vectors[5].set(xform_v.i.z, xform_v.j.z, xform_v.k.z, xform_v.c.z);

    const float scale = ps_r__Tree_SBC * g_level_trees->light;
    data.vectors[6].set(scale * c_scale.rgb.x, scale * c_scale.rgb.y, scale * c_scale.rgb.z,
        scale * c_scale.hemi);
    data.vectors[7].set(scale * c_bias.rgb.x, scale * c_bias.rgb.y, scale * c_bias.rgb.z,
        scale * c_bias.hemi);
    data.vectors[8] = wind_state_row(scale);
    data.vectors[9] = tree_wind_row();
    data.vectors[10] = wind_prev_row();
}

#define PCOPY(a) a = pFrom->a
void FTreeVisual::Copy(CRenderVisual* pSrc)
{
    CRenderVisual::Copy(pSrc);

    FTreeVisual* pFrom = smart_cast<FTreeVisual*>(pSrc);

    PCOPY(rm_geom);
    PCOPY(m_shared);
    tree_wind_shared_addref(m_shared);
    PCOPY(p_rm_Vertices);
    if (p_rm_Vertices)
        p_rm_Vertices->AddRef();
    PCOPY(m_vb_id);
    PCOPY(m_ib_id);
    PCOPY(vBase);
    PCOPY(vCount);
    PCOPY(vStride);
    PCOPY(p_rm_Indices);
    if (p_rm_Indices)
        p_rm_Indices->AddRef();
    PCOPY(iBase);
    PCOPY(iCount);
    PCOPY(dwPrimitives);

    PCOPY(xform);
    PCOPY(c_scale);
    PCOPY(c_bias);
}

bool FTreeVisual::rigid() const { return !m_shared || !m_shared->plant(); }

bool FTreeVisual::lying() const { return m_shared && m_shared->lying; }

FTreeVisualColors FTreeVisual::colors() const
{
    return FTreeVisualColors{Fvector4{c_scale.rgb.x, c_scale.rgb.y, c_scale.rgb.z, c_scale.hemi},
        Fvector4{c_bias.rgb.x, c_bias.rgb.y, c_bias.rgb.z, c_bias.hemi}, c_scale.sun, c_bias.sun};
}

float FTreeVisual::wind_height() const { return m_shared ? m_shared->top : 0.f; }

FTreeVisualWind FTreeVisual::wind_state() const
{
    // The rows FillInstanceData writes, taken apart per root: rows 8 (zw), 9 (xyz) and 10.
    const Fvector4 state = wind_state_row(1.f);
    const Fvector4 tree = tree_wind_row();
    FTreeVisualWind wind;
    wind.now.set(state.z, state.w, tree.y, tree.z);
    wind.previous = wind_prev_row();
    wind.height = tree.x;
    wind.gate = m_shared && m_shared->plant() ? 1.f : 0.f;
    return wind;
}

bool FTreeVisual::window(u32 index, VisualDraw& draw) const
{
    if (!rm_geom || index)
        return false;
    draw.geometry = &*rm_geom;
    draw.base_vertex = vBase;
    draw.vertex_count = vCount;
    draw.start_index = iBase;
    draw.primitive_count = dwPrimitives;
    return true;
}

//-----------------------------------------------------------------------------------
// Stripified Tree
//-----------------------------------------------------------------------------------
FTreeVisual_ST::FTreeVisual_ST() {}
FTreeVisual_ST::~FTreeVisual_ST() {}
void FTreeVisual_ST::Release() { inherited::Release(); }
void FTreeVisual_ST::Load(const char* N, IReader* data, u32 dwFlags) { inherited::Load(N, data, dwFlags); }
void FTreeVisual_ST::Render(CBackend& cmd_list, float LOD, bool use_fast_geo)
{
    inherited::Render(cmd_list, LOD, use_fast_geo);
    cmd_list.set_Geometry(rm_geom);
    cmd_list.Render(gvk::PT_TRIANGLELIST, vBase, 0, vCount, iBase, dwPrimitives);
    cmd_list.stat.r.s_flora.add(vCount);
}
bool FTreeVisual_ST::GetInstancedDraw(float /*LOD*/, VisualDraw& draw)
{
    if (!rm_geom)
        return false;

    draw.geometry = &*rm_geom;
    draw.base_vertex = vBase;
    draw.vertex_count = vCount;
    draw.start_index = iBase;
    draw.primitive_count = dwPrimitives;
    return true;
}
void FTreeVisual_ST::Copy(CRenderVisual* pSrc) { inherited::Copy(pSrc); }
//-----------------------------------------------------------------------------------
// Progressive Tree
//-----------------------------------------------------------------------------------
FTreeVisual_PM::FTreeVisual_PM()
{
    pSWI = nullptr;
    last_lod = 0;
}
FTreeVisual_PM::~FTreeVisual_PM() {}
void FTreeVisual_PM::Release() { inherited::Release(); }
void FTreeVisual_PM::Load(const char* N, IReader* data, u32 dwFlags)
{
    inherited::Load(N, data, dwFlags);
    R_ASSERT(data->find_chunk(OGF_SWICONTAINER));
    {
        u32 ID = data->r_u32();
        pSWI = RImplementation.getSWI(ID);
    }
}
u32 FTreeVisual_PM::SelectLOD(float LOD)
{
    int lod_id = last_lod;
    if (LOD >= 0.f)
    {
        lod_id = iFloor((1.f - LOD) * float(pSWI->count - 1) + 0.5f);
        last_lod = lod_id;
    }
    VERIFY(lod_id >= 0 && lod_id < int(pSWI->count));
    return u32(lod_id);
}
void FTreeVisual_PM::Render(CBackend& cmd_list, float LOD, bool use_fast_geo)
{
    inherited::Render(cmd_list, LOD, use_fast_geo);
    FSlideWindow& SW = pSWI->sw[SelectLOD(LOD)];
    cmd_list.set_Geometry(rm_geom);
    cmd_list.Render(gvk::PT_TRIANGLELIST, vBase, 0, SW.num_verts, iBase + SW.offset, SW.num_tris);
    cmd_list.stat.r.s_flora.add(SW.num_verts);
}
bool FTreeVisual_PM::GetInstancedDraw(float LOD, VisualDraw& draw)
{
    if (!rm_geom || !pSWI || !pSWI->count)
        return false;

    FSlideWindow& window = pSWI->sw[SelectLOD(LOD)];
    draw.geometry = &*rm_geom;
    draw.base_vertex = vBase;
    draw.vertex_count = window.num_verts;
    draw.start_index = iBase + window.offset;
    draw.primitive_count = window.num_tris;
    return true;
}

bool FTreeVisual_PM::window(u32 index, VisualDraw& draw) const
{
    if (!rm_geom || !pSWI || index >= pSWI->count)
        return false;
    const FSlideWindow& sw = pSWI->sw[index];
    draw.geometry = &*rm_geom;
    draw.base_vertex = vBase;
    draw.vertex_count = sw.num_verts;
    draw.start_index = iBase + sw.offset;
    draw.primitive_count = sw.num_tris;
    return true;
}
void FTreeVisual_PM::Copy(CRenderVisual* pSrc)
{
    inherited::Copy(pSrc);
    FTreeVisual_PM* pFrom = smart_cast<FTreeVisual_PM*>(pSrc);
    PCOPY(pSWI);
}
} // namespace xray::render
