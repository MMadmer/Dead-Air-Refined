// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Ray tracing: availability, the per-frame latch of the settings and what the frame asks of it
// (da_rt.h).

#include "stdafx.h"

#include "da_rt.h"
#include "da_rt_device.h"
#include "xrCore/Tuning.h"

namespace xray::render
{
namespace
{
struct DaRtLatch
{
    bool live[u32(RtEffect::Count)]{};
    u32 quality{1};
};
DaRtLatch g_rt_latch;

// The global illumination over the stock ambient (combine_1).
struct RtAmbient
{
    float occlusion{}, floor{}, gain{};

    void Read(const Tuning::Section& in)
    {
        in(occlusion, "occlusion");
        in(floor, "floor");
        in(gain, "gain");
    }
};
const Tuning::Table<RtAmbient> g_rt_ambient{"engine_ray_tracing_ambient"};

bool da_rt_setting(RtEffect effect)
{
    switch (effect)
    {
    case RtEffect::Reflections: return ps_r__rt_reflections != 0;
    case RtEffect::Shadows: return ps_r__rt_shadows != 0;
    case RtEffect::AO: return ps_r__rtao != 0;
    case RtEffect::GI: return ps_r__rt_gi != 0;
    default: return false;
    }
}
} // namespace

bool da_rt_available()
{
    return da_rt_device_ready();
}

void da_rt_frame_begin()
{
    DaRtLatch latch;
    latch.quality = std::min(ps_r__rt_quality, 3u);
    const bool traceable = da_rt_available() && da_rt_scene_ready();
    for (u32 i = 0; i < u32(RtEffect::Count); ++i)
    {
        const auto effect = RtEffect(i);
        latch.live[i] = traceable && da_rt_setting(effect) && da_rt_pass_ready(effect) && da_rt_targets_ready(effect);
    }
    // The middle cascade may be reused from an earlier frame (r__sun_cache_ms): a map drawn with the
    // other set of static casters would double or lose their shadows until it expires.
    if (latch.live[u32(RtEffect::Shadows)] != g_rt_latch.live[u32(RtEffect::Shadows)])
    {
        for (auto& cache : RImplementation.r_sun.m_smap_cache)
            cache.valid = false;
    }
    g_rt_latch = latch;
}

bool da_rt_live(RtEffect effect) { return effect < RtEffect::Count && g_rt_latch.live[u32(effect)]; }

const DaRtTier& da_rt_tier() { return da_rt_tier_of(g_rt_latch.quality); }

Fvector4 da_rt_constants()
{
    const auto flag = [](RtEffect effect) { return da_rt_live(effect) ? 1.f : 0.f; };
    // 2: the glossy surfaces' reflections ran too (combine_1 reads them).
    const float reflections = flag(RtEffect::Reflections) * (da_rt_gloss_ran() ? 2.f : 1.f);
    return {reflections, flag(RtEffect::Shadows), flag(RtEffect::AO), float(g_rt_latch.quality)};
}

Fvector4 da_rt_gi_constants()
{
    if (!da_rt_live(RtEffect::GI) || !da_rt_gi_ran())
        return {0.f, 0.f, 0.f, 0.f};
    return {1.f, g_rt_ambient->occlusion, g_rt_ambient->floor, g_rt_ambient->gain};
}

bool da_rt_skip_static_casters() { return da_rt_live(RtEffect::Shadows); }

// The denoisers reproject with the motion vectors.
bool da_rt_wants_motion() { return da_rt_live(RtEffect::Shadows) || da_rt_live(RtEffect::AO) || da_rt_live(RtEffect::GI); }

// Asked when the targets are created (renderer start, vid_restart), where the RTAO setting changes.
bool da_rt_needs_ao_targets()
{
    return ps_r__rtao && da_rt_available() && da_rt_pass_ready(RtEffect::AO);
}
} // namespace xray::render
