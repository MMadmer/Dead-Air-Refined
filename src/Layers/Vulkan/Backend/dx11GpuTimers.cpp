// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "dx11GpuTimers.h"

namespace xray::render::RENDER_NAMESPACE
{
dx11GpuTimers GpuTimers;

namespace
{
// Plain arrays: a feature may register from a static initialiser.
struct gpu_log_field
{
    pcstr key;
    dx11GpuTimers::FieldValue value;
};
constexpr size_t gpu_log_max_fields = 16;
gpu_log_field g_gpu_log_fields[gpu_log_max_fields];
size_t g_gpu_log_field_count = 0;

using Slot = dx11GpuTimers::Slot;
constexpr Slot NoParent = dx11GpuTimers::Count;

// A slot's name in the log and the slot it is bracketed inside (NoParent: the frame itself, a slot outside it, or
// one never bracketed).
struct slot_info
{
    pcstr name;
    Slot parent;
};
constexpr slot_info g_slots[] = {
    { "frame", NoParent },
    { "scene", dx11GpuTimers::Frame },
    { "shadows", NoParent },
    { "sun", dx11GpuTimers::Frame },
    { "lights", dx11GpuTimers::Frame },
    { "clouds", dx11GpuTimers::Combine },
    { "clouds_march", dx11GpuTimers::Frame },
    { "combine", dx11GpuTimers::Frame },
    { "ao", dx11GpuTimers::Combine },
    { "forward", dx11GpuTimers::Combine },
    { "bloom", dx11GpuTimers::Combine },
    { "aa", dx11GpuTimers::Combine },
    { "post", dx11GpuTimers::Combine },
    { "ripple", dx11GpuTimers::Frame },
    { "join", dx11GpuTimers::Combine },
    { "vrs_rate", dx11GpuTimers::Frame },
    { "vrs_luma", dx11GpuTimers::CombinePost },
    { "gd", dx11GpuTimers::Scene },
    { "grass", dx11GpuTimers::Scene },
    { "grass_gen", dx11GpuTimers::Scene },
    { "snow_prep", dx11GpuTimers::Frame },
    { "snow_grid", dx11GpuTimers::Scene },
    { "snow_layer", dx11GpuTimers::Frame },
    { "shrubs", dx11GpuTimers::Scene },
    { "shrubs_bend", dx11GpuTimers::Frame },
    { "trees", dx11GpuTimers::Scene },
    { "trees_bend", dx11GpuTimers::Frame },
    { "trees_bb", dx11GpuTimers::Scene },
    { "trees_bake", dx11GpuTimers::Frame },
    { "rt_scene", dx11GpuTimers::Frame },
    { "rt_sun", dx11GpuTimers::Frame },
    { "rt_ao", dx11GpuTimers::CombineAO },
    { "rt_refl", dx11GpuTimers::Combine },
    { "rt_gloss", dx11GpuTimers::Combine },
    { "rt_gi", dx11GpuTimers::Combine },
    { "rt_lamps", dx11GpuTimers::Lights },
    { "fire", dx11GpuTimers::CombineForward },
    { "fire_sim", dx11GpuTimers::CombineForward },
    { "ssr", dx11GpuTimers::Combine },
    { "visor", dx11GpuTimers::Frame },
    { "light_smap", dx11GpuTimers::Lights },
    { "light_vol", dx11GpuTimers::Lights },
    { "post_shafts", dx11GpuTimers::CombinePost },
    { "post_upscale", dx11GpuTimers::CombinePost },
    { "post_mblur", dx11GpuTimers::CombinePost },
    { "post_final", dx11GpuTimers::CombinePost },
    { "post_pp", dx11GpuTimers::CombinePost },
    { "prep", dx11GpuTimers::Frame },
    { "scene_prep", dx11GpuTimers::Frame },
    { "cull", dx11GpuTimers::Scene },
    { "targets", dx11GpuTimers::Scene },
    { "hud", dx11GpuTimers::Scene },
    { "static", dx11GpuTimers::Scene },
    { "dynamic", dx11GpuTimers::Scene },
    { "gd_trees", dx11GpuTimers::Scene },
    { "lods", dx11GpuTimers::Scene },
    { "occlusion", dx11GpuTimers::Frame },
    { "wallmarks", dx11GpuTimers::Frame },
    { "msaa_edges", dx11GpuTimers::Frame },
    { "cloud_map", dx11GpuTimers::Frame },
    { "map0", dx11GpuTimers::Sun },
    { "map1", dx11GpuTimers::Sun },
    { "map2", dx11GpuTimers::Sun },
    { "accum0", dx11GpuTimers::Sun },
    { "accum1", dx11GpuTimers::Sun },
    { "accum2", dx11GpuTimers::Sun },
    { "hud_shadow", dx11GpuTimers::Sun },
    { "blend", dx11GpuTimers::Sun },
    { "froxels", dx11GpuTimers::Sun },
    { "emissive", dx11GpuTimers::Frame },
    { "hud_depth", dx11GpuTimers::Lights },
    { "fog", dx11GpuTimers::Lights },
    { "clear", dx11GpuTimers::Combine },
    { "combine1", dx11GpuTimers::Combine },
    { "grab", dx11GpuTimers::Combine },
    { "puddles", dx11GpuTimers::Combine },
    { "velocity", dx11GpuTimers::Combine },
    { "distort", dx11GpuTimers::Combine },
    { "fwd_level", dx11GpuTimers::CombineForward },
    { "fwd_sorted", dx11GpuTimers::CombineForward },
    { "fwd_rain", dx11GpuTimers::CombineForward },
    { "fwd_ppui", dx11GpuTimers::CombineForward },
    { "fwd_volumetric", dx11GpuTimers::CombineForward },
    { "framegen", dx11GpuTimers::Frame },
    { "after", NoParent },
    { "hzb", dx11GpuTimers::After },
    { "present_prep", dx11GpuTimers::After },
};
static_assert(std::size(g_slots) == dx11GpuTimers::Count, "every GPU timer slot has its row");

bool is_rt(Slot slot) { return slot >= dx11GpuTimers::RtScene && slot <= dx11GpuTimers::RtLamps; }
// The slots that run outside the frame, from its end to the present.
bool is_after(Slot slot) { return slot == dx11GpuTimers::After || g_slots[slot].parent == dx11GpuTimers::After; }

struct span
{
    u64 t0, t1;
};

// Sorts spans by their start and merges the ones that touch; returns how many are left.
u32 merge_spans(span* s, u32 n)
{
    std::sort(s, s + n, [](const span& a, const span& b) { return a.t0 < b.t0; });
    u32 m = 0;
    for (u32 i = 0; i < n; ++i)
    {
        if (m && s[i].t0 <= s[m - 1].t1)
            s[m - 1].t1 = std::max(s[m - 1].t1, s[i].t1);
        else
            s[m++] = s[i];
    }
    return m;
}

u64 span_length(const span* s, u32 n)
{
    u64 sum = 0;
    for (u32 i = 0; i < n; ++i)
        sum += s[i].t1 - s[i].t0;
    return sum;
}

// The time two merged lists of spans share.
u64 span_overlap(const span* a, u32 an, const span* b, u32 bn)
{
    u64 sum = 0;
    for (u32 i = 0, k = 0; i < an && k < bn;)
    {
        const u64 t0 = std::max(a[i].t0, b[k].t0), t1 = std::min(a[i].t1, b[k].t1);
        if (t1 > t0)
            sum += t1 - t0;
        if (a[i].t1 < b[k].t1)
            ++i;
        else
            ++k;
    }
    return sum;
}
} // namespace

void dx11GpuTimers::RegisterField(pcstr key, FieldValue value)
{
    for (size_t i = 0; i < g_gpu_log_field_count; ++i)
    {
        if (!xr_strcmp(g_gpu_log_fields[i].key, key))
        {
            g_gpu_log_fields[i].value = value;
            return;
        }
    }
    R_ASSERT2(g_gpu_log_field_count < gpu_log_max_fields, "too many r__gpu_log fields");
    g_gpu_log_fields[g_gpu_log_field_count++] = { key, value };
}

void dx11GpuTimers::LogLine() const
{
    float mean[Count];
    for (u32 i = 0; i < Count; ++i)
        mean[i] = m_sum_frames ? float(m_sum[i] / m_sum_frames) : m_ms[i];
    const u32 frames = m_sum_frames;
    std::fill(std::begin(m_sum), std::end(m_sum), 0.0);
    m_sum_frames = 0;
    const auto ms = [&mean](Slot slot) { return mean[slot]; };

    // snprintf: a field that does not fit is cut, never a crash in the log line.
    string1024 extra;
    int length = std::snprintf(extra, sizeof(extra),
        " ripple=%.3f join=%.3f vrs=%.3f gd=%.3f grass=%.3f grass_gen=%.3f snow_prep=%.3f snow_grid=%.3f "
        "snow_layer=%.3f shrubs=%.3f shrubs_bend=%.3f trees=%.3f trees_bend=%.3f trees_bb=%.3f trees_bake=%.3f rt_scene=%.3f rt_sun=%.3f "
        "rt_ao=%.3f rt_refl=%.3f rt_gloss=%.3f rt_gi=%.3f rt_lamps=%.3f fire=%.3f fire_sim=%.3f ssr=%.3f visor=%.3f light_smap=%.3f light_vol=%.3f "
        "post_shafts=%.3f post_upscale=%.3f post_mblur=%.3f post_final=%.3f post_pp=%.3f",
        ms(Ripple), ms(JoinWait), ms(VrsRate) + ms(VrsLuma), ms(GdCull), ms(Grass), ms(GrassGen), ms(SnowPrep),
        ms(SnowGrid), ms(SnowLayer), ms(Shrubs), ms(ShrubsBend), ms(Trees), ms(TreesBend), ms(TreesBb), ms(TreesBake), ms(RtScene), ms(RtSun),
        ms(RtAO), ms(RtRefl), ms(RtGloss), ms(RtGI), ms(RtLamps), ms(Fire), ms(FireSim), ms(Ssr), ms(Visor), ms(LightSmap), ms(LightVolumes),
        ms(PostShafts), ms(PostUpscale), ms(PostMblur), ms(PostFinal), ms(PostPP));
    for (size_t i = 0; i < g_gpu_log_field_count && length > 0 && size_t(length) < sizeof(extra); ++i)
    {
        const int added = std::snprintf(extra + length, sizeof(extra) - length, " %s=%.3f",
            g_gpu_log_fields[i].key, g_gpu_log_fields[i].value());
        if (added <= 0)
            break;
        length += added;
    }
    // The share of the frame some slot covers, over the frames that logged their anatomy.
    string32 named{};
    if (m_det_frames && m_det_sum[Frame] > 0.0)
        xr_sprintf(named, " named=%.1f", 100.0 * m_named_sum / m_det_sum[Frame]);
    Msg("* [gpu] frame=%.3f scene=%.3f sun=%.3f lights=%.3f clouds=%.3f march=%.3f combine=%.3f ms "
        "(ao=%.3f forward=%.3f bloom=%.3f aa=%.3f post=%.3f)%s frames=%u%s",
        ms(Frame), ms(Scene), ms(Sun), ms(Lights), ms(Clouds), ms(CloudsMarch), ms(Combine), ms(CombineAO),
        ms(CombineForward), ms(CombineBloom), ms(CombineAA), ms(CombinePost), extra, frames, named);
    LogAnatomy();

    // Per frame, thousands of primitives into the input assembler, to the rasterizer (after the culling of the
    // vertex stages), drawn (after the clipping), thousands of vertex shader runs, millions of pixel shader runs.
    if (m_stat_frames)
    {
        const double k = 1.0 / m_stat_frames;
        string512 line{};
        for (u32 i = 0; i < StatSlots; ++i)
        {
            const StatSums& s = m_stat_sum[i];
            string128 part;
            xr_sprintf(part, " %s ia=%.0fk rast=%.0fk drawn=%.0fk vs=%.0fk ps=%.2fM", i == 0 ? "scene" : i == 1 ? "sun" : "lights",
                s.ia_prims * k * 1e-3, s.raster_prims * k * 1e-3, s.drawn_prims * k * 1e-3, s.vs * k * 1e-3, s.ps * k * 1e-6);
            xr_strcat(line, part);
            m_stat_sum[i] = {};
        }
        Msg("* [tris]%s frames=%u", line, m_stat_frames);
        m_stat_frames = 0;
    }
}

pcstr dx11GpuTimers::name(Slot slot) { return slot < Count ? g_slots[slot].name : "?"; }

void dx11GpuTimers::LogAnatomy() const
{
    if (!m_det_frames)
        return;
    const double k = 1.0 / m_det_frames;
    // A parent's children with their time inside it, then the parent's time no child covers.
    const auto group = [this, k](char* line, size_t size, Slot parent, bool head, bool rest, bool (*skip)(Slot)) {
        size_t length = xr_strlen(line);
        const auto add = [&](pcstr format, pcstr key, double value) {
            if (length >= size)
                return;
            const int n = std::snprintf(line + length, size - length, format, key, value);
            if (n > 0)
                length = std::min(size, length + size_t(n));
        };
        if (head)
            add(" %s=%.3f", g_slots[parent].name, m_det_sum[parent] * k);
        for (u32 i = 0; i < Count; ++i)
            if (g_slots[i].parent == parent && !(skip && skip(Slot(i))))
                add(" %s=%.3f", g_slots[i].name, m_in_sum[i] * k);
        if (rest)
            add(" %s_rest=%.3f", g_slots[parent].name, m_rest_sum[parent] * k);
    };
    string2048 line;

    line[0] = 0;
    group(line, sizeof(line), Scene, true, true, nullptr);
    Msg("* [gpu.scene]%s", line);

    line[0] = 0;
    group(line, sizeof(line), Sun, true, true, nullptr);
    Msg("* [gpu.sun]%s", line);

    line[0] = 0;
    group(line, sizeof(line), Combine, true, true, nullptr);
    group(line, sizeof(line), CombineForward, false, true, nullptr);
    group(line, sizeof(line), CombinePost, false, true, nullptr);
    Msg("* [gpu.combine]%s", line);

    line[0] = 0;
    for (u32 i = RtScene; i <= RtLamps; ++i)
    {
        string64 part;
        xr_sprintf(part, " %s=%.3f", g_slots[i].name, m_det_sum[i] * k);
        xr_strcat(line, part);
    }
    Msg("* [gpu.rt]%s", line);

    // The rest of the frame (its own lines and ray tracing apart), the lights' parts, the time no slot covers,
    // and what runs after the frame up to the present.
    line[0] = 0;
    group(line, sizeof(line), Frame, false, false,
        [](Slot slot) { return slot == Scene || slot == Sun || slot == Combine || is_rt(slot); });
    group(line, sizeof(line), Lights, false, true, nullptr);
    {
        string64 part;
        xr_sprintf(part, " gaps=%.3f", (m_det_sum[Frame] - m_named_sum) * k);
        xr_strcat(line, part);
    }
    group(line, sizeof(line), After, true, true, nullptr);
    Msg("* [gpu.rest]%s", line);

    std::fill(std::begin(m_det_sum), std::end(m_det_sum), 0.0);
    std::fill(std::begin(m_in_sum), std::end(m_in_sum), 0.0);
    std::fill(std::begin(m_rest_sum), std::end(m_rest_sum), 0.0);
    m_named_sum = 0.0;
    m_det_frames = 0;
}

void dx11GpuTimers::OnDeviceCreate()
{
    OnDeviceDestroy();
    if (!HW.pDevice)
        return;

    D3D11_QUERY_DESC disjoint{};
    disjoint.Query = D3D11_QUERY_TIMESTAMP_DISJOINT;
    D3D11_QUERY_DESC stamp{};
    stamp.Query = D3D11_QUERY_TIMESTAMP;
    D3D11_QUERY_DESC stats{};
    stats.Query = D3D11_QUERY_PIPELINE_STATISTICS;

    bool ok = true;
    for (FrameQueries& f : m_ring)
    {
        ok = ok && SUCCEEDED(HW.pDevice->CreateQuery(&disjoint, &f.disjoint));
        for (u32 i = 0; i < Count && ok; ++i)
            for (u32 k = 0; k < Pairs && ok; ++k)
            {
                ok = ok && SUCCEEDED(HW.pDevice->CreateQuery(&stamp, &f.begin[i][k]));
                ok = ok && SUCCEEDED(HW.pDevice->CreateQuery(&stamp, &f.end[i][k]));
            }
        // Optional: a device without pipeline statistics keeps its timers.
        for (u32 i = 0; i < StatSlots; ++i)
            if (FAILED(HW.pDevice->CreateQuery(&stats, &f.stats[i])))
                f.stats[i] = nullptr;
        f.pending = false;
        std::fill(std::begin(f.issued), std::end(f.issued), u8(0));
    }
    if (!ok)
    {
        Msg("! [gpu-timers] timestamp queries unavailable - GPU pass timing disabled");
        OnDeviceDestroy();
        return;
    }
    m_enabled = true;
    m_valid = false;
    m_write = 0;
}

void dx11GpuTimers::OnDeviceDestroy()
{
    for (FrameQueries& f : m_ring)
    {
        _RELEASE(f.disjoint);
        for (u32 i = 0; i < Count; ++i)
            for (u32 k = 0; k < Pairs; ++k)
            {
                _RELEASE(f.begin[i][k]);
                _RELEASE(f.end[i][k]);
            }
        for (u32 i = 0; i < StatSlots; ++i)
            _RELEASE(f.stats[i]);
        f.pending = false;
    }
    m_enabled = false;
    m_valid = false;
    m_in_frame = false;
    m_frame_closed = false;
}

void dx11GpuTimers::FrameBegin()
{
    if (!m_enabled)
        return;
    if (m_in_frame)
    {
        // A second render in one presented frame: the first one's span ends here.
        if (!m_frame_closed)
            return;
        End(After);
        Close();
    }
    // The slot about to be overwritten is the oldest one; harvest it first. Three frames of
    // latency is enough for the GPU to have finished it on every driver tried, and a frame
    // that is still in flight is simply skipped - the ring never blocks.
    FrameQueries& f = m_ring[m_write];
    if (f.pending)
        Resolve(f);

    auto* ctx = HW.get_context(HW.IMM_CTX_ID);
    ctx->Begin(f.disjoint);
    std::fill(std::begin(f.issued), std::end(f.issued), u8(0));
    std::fill(std::begin(f.stats_state), std::end(f.stats_state), u8(0));
    // The anatomy is the log's: with r__gpu_log 0 no slot from FirstDetail on writes a timestamp.
    m_detail = ps_r__gpu_log > 0;
    f.detail = m_detail;
    m_in_frame = true;
    m_frame_closed = false;
    Begin(Frame);
}

void dx11GpuTimers::FrameEnd()
{
    if (!m_enabled || !m_in_frame || m_frame_closed)
        return;
    End(Frame);
    if (!m_detail)
    {
        Close();
        return;
    }
    // A frame that logs keeps its queries open up to the present: what follows the render has a slot of its own.
    m_frame_closed = true;
    Begin(After);
}

void dx11GpuTimers::FramePresent()
{
    if (!m_enabled || !m_in_frame)
        return;
    if (!m_frame_closed)
        FrameEnd();
    if (!m_in_frame)
        return;
    End(After);
    Close();
}

void dx11GpuTimers::Close()
{
    FrameQueries& f = m_ring[m_write];
    auto* ctx = HW.get_context(HW.IMM_CTX_ID);
    ctx->End(f.disjoint);
    f.pending = true;
    m_in_frame = false;
    m_frame_closed = false;
    m_write = (m_write + 1) % RingSize;
}

void dx11GpuTimers::Begin(Slot slot)
{
    if (!m_enabled || !m_in_frame || (slot >= FirstDetail && !m_detail))
        return;
    FrameQueries& f = m_ring[m_write];
    if (f.issued[slot] < Pairs)
        HW.get_context(HW.IMM_CTX_ID)->End(f.begin[slot][f.issued[slot]]);
    const int si = stat_index(slot);
    if (si >= 0 && ps_r__gpu_log > 0 && f.stats[si] && f.stats_state[si] == 0)
    {
        HW.get_context(HW.IMM_CTX_ID)->Begin(f.stats[si]);
        f.stats_state[si] = 1;
    }
}

void dx11GpuTimers::End(Slot slot)
{
    if (!m_enabled || !m_in_frame || (slot >= FirstDetail && !m_detail))
        return;
    FrameQueries& f = m_ring[m_write];
    if (f.issued[slot] < Pairs)
        HW.get_context(HW.IMM_CTX_ID)->End(f.end[slot][f.issued[slot]++]);
    const int si = stat_index(slot);
    if (si >= 0 && f.stats_state[si] == 1)
    {
        HW.get_context(HW.IMM_CTX_ID)->End(f.stats[si]);
        f.stats_state[si] = 2;
    }
}

void dx11GpuTimers::Resolve(FrameQueries& f)
{
    auto* ctx = HW.get_context(HW.IMM_CTX_ID);
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj{};
    // DONOTFLUSH: if the GPU has not reached this frame yet, keep the old numbers rather
    // than stall for new ones.
    if (ctx->GetData(f.disjoint, &dj, sizeof(dj), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK)
        return;
    f.pending = false;
    if (dj.Disjoint || dj.Frequency == 0)
    {
        m_valid = false;
        return;
    }
    const double to_ms = 1000.0 / double(dj.Frequency);
    for (u32 i = 0; i < Count; ++i)
    {
        double ms = 0.0;
        Spans& spans = m_spans[i];
        spans.n = 0;
        for (u32 k = 0; k < f.issued[i]; ++k)
        {
            UINT64 t0 = 0, t1 = 0;
            if (ctx->GetData(f.begin[i][k], &t0, sizeof(t0), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK &&
                ctx->GetData(f.end[i][k], &t1, sizeof(t1), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK && t1 >= t0)
            {
                ms += double(t1 - t0) * to_ms;
                spans.t0[spans.n] = t0;
                spans.t1[spans.n++] = t1;
            }
        }
        m_ms[i] = float(ms);
    }
    for (u32 i = 0; i < Count; ++i)
        m_sum[i] += m_ms[i];
    ++m_sum_frames;
    if (f.detail)
        ResolveAnatomy(to_ms);
    // The pipeline statistics, when every one of the three was taken this frame.
    D3D11_QUERY_DATA_PIPELINE_STATISTICS st[StatSlots]{};
    bool all = true;
    for (u32 i = 0; i < StatSlots && all; ++i)
        all = f.stats[i] && f.stats_state[i] == 2 &&
            ctx->GetData(f.stats[i], &st[i], sizeof(st[i]), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK;
    if (all)
    {
        for (u32 i = 0; i < StatSlots; ++i)
        {
            m_stat_sum[i].ia_prims += double(st[i].IAPrimitives);
            m_stat_sum[i].raster_prims += double(st[i].CInvocations);
            m_stat_sum[i].drawn_prims += double(st[i].CPrimitives);
            m_stat_sum[i].vs += double(st[i].VSInvocations);
            m_stat_sum[i].ps += double(st[i].PSInvocations);
        }
        ++m_stat_frames;
    }
    m_valid = true;
}

void dx11GpuTimers::ResolveAnatomy(double to_ms)
{
    // Every slot's brackets merged: a slot bracketed twice over one stretch counts it once here.
    span merged[Count][Pairs];
    u32 count[Count];
    for (u32 i = 0; i < Count; ++i)
    {
        for (u32 k = 0; k < m_spans[i].n; ++k)
            merged[i][k] = { m_spans[i].t0[k], m_spans[i].t1[k] };
        count[i] = merge_spans(merged[i], m_spans[i].n);
    }
    if (!count[Frame])
        return;

    span all[Count * Pairs];
    u32 n = 0;
    for (u32 i = 0; i < Count; ++i)
    {
        const Slot parent = g_slots[i].parent;
        if (parent != NoParent)
            m_in_sum[i] += double(span_overlap(merged[i], count[i], merged[parent], count[parent])) * to_ms;
        if (i != Frame && !is_after(Slot(i)))
            for (u32 k = 0; k < count[i]; ++k)
                all[n++] = merged[i][k];
    }
    // The frame's time some slot covers, at any depth.
    n = merge_spans(all, n);
    m_named_sum += double(span_overlap(all, n, merged[Frame], count[Frame])) * to_ms;

    // Each parent's time no child of it covers.
    for (u32 p = 0; p < Count; ++p)
    {
        n = 0;
        for (u32 i = 0; i < Count; ++i)
            if (g_slots[i].parent == p)
                for (u32 k = 0; k < count[i]; ++k)
                    all[n++] = merged[i][k];
        if (!n)
            continue;
        n = merge_spans(all, n);
        const u64 total = span_length(merged[p], count[p]);
        const u64 covered = span_overlap(all, n, merged[p], count[p]);
        m_rest_sum[p] += double(total - std::min(total, covered)) * to_ms;
    }
    for (u32 i = 0; i < Count; ++i)
        m_det_sum[i] += m_ms[i];
    ++m_det_frames;
}
} // namespace xray::render::RENDER_NAMESPACE
