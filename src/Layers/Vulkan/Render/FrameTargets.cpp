// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "FrameTargets.h"

#include "Layers/Vulkan/Backend/TextureUtils.h"
#include "Layers/Vulkan/Render/blenders/blender_da_bloom.h"
#include "Layers/Vulkan/Render/blenders/blender_da_local_exposure.h"
#include "Layers/Vulkan/Render/blenders/blender_da_ssr.h"

#include <algorithm>
#include <functional>

namespace xray::render
{
namespace frame_tables
{
enum class Extent : u8
{
    Scene,
    HalfScene,
    Display,
    BlurTiles,
    Bloom,         // half of the scene, then a half of the level before
    LocalExposure, // the scene's shape at kLocalExposureHeight
};

struct TargetSpec
{
    FrameTarget target;
    pcstr name;
    gvk::LegacyFormat format;
    Extent extent = Extent::Scene;
    bool storage = false;
    u32 needs = 0; // it is there with one of these options
    u8 level = 0;
};

using enum FrameTarget;
constexpr gvk::LegacyFormat kScene = CRenderTarget::kSceneFormat;
constexpr gvk::LegacyFormat kHalf4 = gvk::FMT_A16B16G16R16F, kHalf2 = gvk::FMT_G16R16F, kHalf1 = gvk::FMT_R16F;
constexpr gvk::LegacyFormat kByte4 = gvk::FMT_A8R8G8B8;

constexpr TargetSpec kTargets[] = {
    {Color, r2_RT_albedo, kByte4},
    {Accumulator, r2_RT_accum, kHalf4},
    {Generic0, r2_RT_generic0, kScene},
    {Generic, r2_RT_generic, kScene},
    {Generic1, r2_RT_generic1, kByte4},
    {Generic2, r2_RT_generic2, kHalf4, Extent::Scene, false, FrameAdvanced},
    {SceneGrab, r2_RT_SSR, kScene},
    // Streamline's Vulkan side has no R8_UNORM among the formats it describes images by.
    {Reactive, r2_RT_reactive, kHalf1},
    {Upscaled, r2_RT_upscaled, kHalf4, Extent::Display, true, FrameUpscale},
    // Of an HDR output it is kHalf4 (frame_target_shape).
    {PostDisplay, r2_RT_post_display, kByte4, Extent::Display, false, FrameUpscale | FrameHdr},
    // Wide gradients added to the scene, with a mask in the alpha.
    {SunShaftsMask, r2_RT_SunShaftsMask, gvk::FMT_A16B16G16R16},
    {SunShaftsMaskSmoothed, r2_RT_SunShaftsMaskSmoothed, gvk::FMT_A16B16G16R16},
    {SunShaftsPass0, r2_RT_SunShaftsPass0, gvk::FMT_A16B16G16R16},
    // The edge mask lives in RG, the blend weights use all four channels.
    {SmaaEdges, r2_RT_smaa_edges, kByte4},
    {SmaaBlend, r2_RT_smaa_blend, kByte4},
    {Occlusion, r2_RT_ssao_temp, kHalf1, Extent::Scene, true},
    // x the view z (the filter's guide), y the raw occlusion.
    {GtaoRaw, r2_RT_gtao, kHalf2, Extent::Scene, true},
    {GtaoFiltered, r2_RT_gtao_cur, kHalf1},
    {SsrRaw, da_ssr_raw_rt, kHalf4, Extent::HalfScene},
    {SsrDistance, da_ssr_dist_rt, kHalf1, Extent::HalfScene},
    {Ssr, da_ssr_rt, kHalf4},
    {Bloom0, da_bloom_level_rt[0], kHalf4, Extent::Bloom, false, 0, 0},
    {Bloom1, da_bloom_level_rt[1], kHalf4, Extent::Bloom, false, 0, 1},
    {Bloom2, da_bloom_level_rt[2], kHalf4, Extent::Bloom, false, 0, 2},
    {Bloom3, da_bloom_level_rt[3], kHalf4, Extent::Bloom, false, 0, 3},
    {Bloom4, da_bloom_level_rt[4], kHalf4, Extent::Bloom, false, 0, 4},
    {Bloom5, da_bloom_level_rt[5], kHalf4, Extent::Bloom, false, 0, 5},
    {BloomTemp0, da_bloom_temp_rt[0], kHalf4, Extent::Bloom, false, 0, 0},
    {BloomTemp1, da_bloom_temp_rt[1], kHalf4, Extent::Bloom, false, 0, 1},
    {BloomTemp2, da_bloom_temp_rt[2], kHalf4, Extent::Bloom, false, 0, 2},
    {BloomTemp3, da_bloom_temp_rt[3], kHalf4, Extent::Bloom, false, 0, 3},
    {BloomTemp4, da_bloom_temp_rt[4], kHalf4, Extent::Bloom, false, 0, 4},
    {BloomTemp5, da_bloom_temp_rt[5], kHalf4, Extent::Bloom, false, 0, 5},
    {LocalExposure, da_lexp_rt, kHalf2, Extent::LocalExposure},
    {LocalExposureTemp, da_lexp_temp_rt, kHalf2, Extent::LocalExposure},
    {BlurMotion, r2_RT_da_mblur_vz, kHalf4},
    {BlurTiles, r2_RT_da_mblur_tile, kHalf2, Extent::BlurTiles},
    {BlurNear, r2_RT_da_mblur_near, kHalf2, Extent::BlurTiles},
    {RtSunRaw, r2_RT_rt_sun_raw, kHalf2, Extent::Scene, true, FrameRtShadows},
    {RtSun, r2_RT_rt_sun, gvk::FMT_L8, Extent::Scene, true, FrameRtShadows},
    {RtGuide, r2_RT_rt_guide, FMT_G32R32UI, Extent::Scene, true, FrameRtShadows | FrameRtOcclusion | FrameRtGi},
    // Two bits a lamp, the count of its rays that reached the pixel (rt_light_shadow.hlsl), every lamp in one texel.
    {RtLamps, r2_RT_rt_lamps, FMT_G32R32UI, Extent::Scene, true, FrameRtLamps},
    // Half of the scene's size at some qualities (frame_target_shape).
    {RtOcclusionRaw, r2_RT_rt_ao_half, kHalf2, Extent::Scene, true, FrameRtOcclusion},
    {RtReflectionsAsked, r2_RT_rt_refl_req, kHalf4, Extent::Scene, false, FrameRtReflections},
    {RtReflections, r2_RT_rt_refl, kHalf4, Extent::Scene, true, FrameRtReflections},
    // One pixel of each 2x2 block a frame, the four in turn; the global illumination's too.
    {RtGlossRaw, r2_RT_rt_gloss_raw, kHalf4, Extent::HalfScene, true, FrameRtGloss},
    {RtGlossDistance, r2_RT_rt_gloss_dist, kHalf1, Extent::HalfScene, true, FrameRtGloss},
    {RtGloss, r2_RT_rt_gloss, kHalf4, Extent::Scene, true, FrameRtGloss},
    {RtGiRaw, r2_RT_rt_gi_raw, kHalf4, Extent::HalfScene, true, FrameRtGi},
    {RtGiDepth, r2_RT_rt_gi_z, gvk::FMT_R32F, Extent::HalfScene, true, FrameRtGi},
    {RtGiTemp, r2_RT_rt_gi_tmp, kHalf4, Extent::Scene, true, FrameRtGi},
    {RtGi, r2_RT_rt_gi, kHalf4, Extent::Scene, true, FrameRtGi},
};

constexpr u32 kLocalExposureHeight = 90;

constexpr bool in_the_order_of_the_enum()
{
    for (u32 i = 0; i < std::size(kTargets); ++i)
    {
        if (u32(kTargets[i].target) != i)
            return false;
    }
    return std::size(kTargets) == frame_target_count;
}
static_assert(in_the_order_of_the_enum());

enum class Use : u8
{
    Make, // nothing of what the target held is needed: a clear, a write of every pixel that is read later
    Need, // the pass reads it or draws over it
};

struct PassUse
{
    FramePass pass;
    Use use;
    FrameTarget target;
    u32 without = 0; // not so in a renderer with one of these options
};

using enum Use;
constexpr PassUse kUses[] = {
    {FramePass::GBuffer, Make, Color},

    // The patched normals lie in the accumulator until the second half lays them over the G-buffer.
    {FramePass::Rain, Make, Accumulator},
    {FramePass::Rain, Need, Color},

    {FramePass::Snow, Make, Accumulator},
    {FramePass::Snow, Make, Generic1},
    {FramePass::Snow, Need, Color},

    // The filters' guide is made by the first traced pass that asks for it, this one or a later one.
    {FramePass::RtSun, Make, RtGuide},
    {FramePass::RtSun, Make, RtSunRaw},
    {FramePass::RtSun, Make, RtSun},

    {FramePass::Lights, Make, Accumulator},
    {FramePass::Lights, Make, Generic2},
    {FramePass::Lights, Make, RtLamps},
    {FramePass::Lights, Need, Color},
    {FramePass::Lights, Need, RtSun},

    {FramePass::Occlusion, Make, RtOcclusionRaw},
    {FramePass::Occlusion, Make, GtaoRaw},
    {FramePass::Occlusion, Make, GtaoFiltered},
    {FramePass::Occlusion, Make, Occlusion},
    {FramePass::Occlusion, Need, RtGuide},

    {FramePass::GlobalIllumination, Make, RtGiRaw},
    {FramePass::GlobalIllumination, Make, RtGiDepth},
    {FramePass::GlobalIllumination, Make, RtGiTemp},
    {FramePass::GlobalIllumination, Make, RtGi},
    {FramePass::GlobalIllumination, Need, Color},
    {FramePass::GlobalIllumination, Need, Accumulator},
    {FramePass::GlobalIllumination, Need, RtGuide},
    {FramePass::GlobalIllumination, Need, RtLamps},

    {FramePass::Gloss, Make, RtGlossRaw},
    {FramePass::Gloss, Make, RtGlossDistance},
    {FramePass::Gloss, Make, RtGloss},
    {FramePass::Gloss, Need, Color},
    {FramePass::Gloss, Need, RtLamps},

    {FramePass::ScreenReflections, Make, SsrRaw},
    {FramePass::ScreenReflections, Make, SsrDistance},
    {FramePass::ScreenReflections, Make, Ssr},
    {FramePass::ScreenReflections, Need, Color},
    // r__rt_debug shows what the traced passes made (da_rt_debug_pass).
    {FramePass::ScreenReflections, Need, RtSun},

    {FramePass::Combine, Make, Generic0},
    {FramePass::Combine, Need, Color},
    {FramePass::Combine, Need, Accumulator},
    {FramePass::Combine, Need, Occlusion},
    {FramePass::Combine, Need, RtGi},
    {FramePass::Combine, Need, RtGloss},
    {FramePass::Combine, Need, Ssr},

    {FramePass::Grab, Make, SceneGrab},
    {FramePass::Grab, Need, Generic0},

    {FramePass::Reflections, Make, RtReflectionsAsked},
    {FramePass::Reflections, Make, RtReflections},
    {FramePass::Reflections, Need, SceneGrab},
    {FramePass::Reflections, Need, RtLamps},
    {FramePass::Reflections, Need, Generic0},

    {FramePass::Forward, Need, Generic0},
    {FramePass::Forward, Need, Generic2},
    {FramePass::Forward, Need, SceneGrab},
    {FramePass::Forward, Need, RtReflectionsAsked},
    {FramePass::Forward, Need, RtReflections},

    {FramePass::Reactive, Make, Reactive},
    {FramePass::Reactive, Need, Generic0},
    {FramePass::Reactive, Need, SceneGrab},

    {FramePass::Exposure, Need, Generic2},
    {FramePass::Exposure, Need, SceneGrab},

    {FramePass::Bloom, Make, Bloom0},
    {FramePass::Bloom, Make, Bloom1},
    {FramePass::Bloom, Make, Bloom2},
    {FramePass::Bloom, Make, Bloom3},
    {FramePass::Bloom, Make, Bloom4},
    {FramePass::Bloom, Make, Bloom5},
    {FramePass::Bloom, Make, BloomTemp0},
    {FramePass::Bloom, Make, BloomTemp1},
    {FramePass::Bloom, Make, BloomTemp2},
    {FramePass::Bloom, Make, BloomTemp3},
    {FramePass::Bloom, Make, BloomTemp4},
    {FramePass::Bloom, Make, BloomTemp5},
    {FramePass::Bloom, Need, Generic0},
    {FramePass::Bloom, Need, SceneGrab},

    {FramePass::LocalExposure, Make, LocalExposure},
    {FramePass::LocalExposure, Make, LocalExposureTemp},
    {FramePass::LocalExposure, Need, Generic0},

    {FramePass::Distortion, Make, Generic1},

    // Each of these passes draws the scene into the other target, and the two exchange their images.
    {FramePass::AntiAliasing, Make, Generic},
    {FramePass::AntiAliasing, Make, SmaaEdges},
    {FramePass::AntiAliasing, Make, SmaaBlend},
    {FramePass::AntiAliasing, Need, Generic0},
    {FramePass::AntiAliasing, Need, Reactive},

    {FramePass::SunShafts, Make, Generic},
    {FramePass::SunShafts, Make, SunShaftsMask},
    {FramePass::SunShafts, Make, SunShaftsMaskSmoothed},
    {FramePass::SunShafts, Make, SunShaftsPass0},
    {FramePass::SunShafts, Need, Generic0},

    {FramePass::Upscale, Make, Upscaled},
    {FramePass::Upscale, Need, Generic0},
    {FramePass::Upscale, Need, Reactive},

    {FramePass::MotionBlur, Make, BlurMotion},
    {FramePass::MotionBlur, Make, BlurTiles},
    {FramePass::MotionBlur, Make, BlurNear},

    // The picture goes to the post process through a target of the display's size, or through the G-buffer's colour.
    {FramePass::Display, Make, PostDisplay},
    {FramePass::Display, Make, Color, FrameUpscale | FrameHdr},
    {FramePass::Display, Need, Generic0, FrameUpscale},
    {FramePass::Display, Need, Upscaled},
    {FramePass::Display, Need, Generic1},
    {FramePass::Display, Need, Bloom0},
    {FramePass::Display, Need, LocalExposure},
    {FramePass::Display, Need, BlurMotion},
    {FramePass::Display, Need, BlurNear},

    {FramePass::PostProcess, Need, PostDisplay},
    {FramePass::PostProcess, Need, Color, FrameUpscale | FrameHdr},

    // The menu's picture and its distortion mask: of the display's size with an upscaler.
    {FramePass::Menu, Make, PostDisplay},
    {FramePass::Menu, Make, Upscaled},
    {FramePass::Menu, Make, Generic0},
    {FramePass::Menu, Make, Generic1},
};
static_assert(std::ranges::is_sorted(kUses, {}, &PassUse::pass));

constexpr pcstr kPassNames[] = {"G-buffer", "Rain", "Snow", "Sun", "Lights", "Occlusion", "GI", "Gloss", "SSR", "Combine",
    "Grab", "Reflections", "Forward", "Reactive", "Exposure", "Bloom", "Local exposure", "Distortion", "Antialiasing",
    "Sun shafts", "Upscale", "Motion blur", "Display", "Post process", "Menu"};
static_assert(std::size(kPassNames) == u32(FramePass::Count) && u32(FramePass::Count) < 32);

// More would not be found in one piece on a card that is nearly full.
constexpr u64 kLargestHeap = 256ull << 20;

static bool there(const TargetSpec& spec, u32 options) { return !spec.needs || spec.needs & options; }

static u32 life(FrameTarget target, u32 options)
{
    if (!there(kTargets[u32(target)], options))
        return 0;
    u32 passes = 0, last = 0;
    for (const PassUse& use : kUses)
    {
        if (use.target != target || use.without & options)
            continue;
        const u32 pass = u32(use.pass);
        if (use.use == Make)
            passes |= 1u << pass;
        else if (!passes)
            return (1u << u32(FramePass::Count)) - 1;
        else
            passes |= (2u << pass) - (1u << last);
        last = pass;
    }
    return passes;
}
} // namespace frame_tables

pcstr frame_target_name(FrameTarget target) { return frame_tables::kTargets[u32(target)].name; }
pcstr frame_pass_name(FramePass pass) { return frame_tables::kPassNames[u32(pass)]; }

bool frame_target_shape(FrameTarget target, const FrameSetup& setup, FrameShape& shape)
{
    using frame_tables::Extent;
    const frame_tables::TargetSpec& spec = frame_tables::kTargets[u32(target)];
    shape = {};
    if (!frame_tables::there(spec, setup.options))
        return false;
    shape.format = spec.format;
    shape.storage = spec.storage;
    Extent extent = spec.extent;
    if (target == FrameTarget::PostDisplay && setup.options & FrameHdr)
        shape.format = frame_tables::kHalf4; // it goes above 1
    if (target == FrameTarget::RtOcclusionRaw && setup.options & FrameRtOcclusionHalf)
        extent = Extent::HalfScene;

    const auto side = [&](u32 scene, u32 display) -> u32
    {
        switch (extent)
        {
        case Extent::HalfScene: return (scene + 1) / 2;
        case Extent::Display: return display;
        case Extent::BlurTiles: return (scene + frame_blur_tile - 1) / frame_blur_tile;
        case Extent::Bloom: return std::max(1u, (scene + (2u << spec.level) - 1) / (2u << spec.level));
        default: return scene;
        }
    };
    shape.width = side(setup.width, setup.display_width);
    shape.height = side(setup.height, setup.display_height);
    if (extent == Extent::LocalExposure)
    {
        shape.width = std::max(1u, frame_tables::kLocalExposureHeight * setup.width / std::max(1u, setup.height));
        shape.height = frame_tables::kLocalExposureHeight;
    }
    return true;
}

u32 frame_target_life(FrameTarget target, u32 options)
{
    // The two exchange their images (CRT::swap_surface): each lives as long as either of them.
    if (target == FrameTarget::Generic0 || target == FrameTarget::Generic)
        return frame_tables::life(FrameTarget::Generic0, options) | frame_tables::life(FrameTarget::Generic, options);
    return frame_tables::life(target, options);
}

FramePlan plan_frame_memory(u32 options, const FrameNeeds (&needs)[frame_target_count])
{
    FramePlan plan;
    u32 lives[frame_target_count]{};
    xr_vector<u32> order;
    for (u32 i = 0; i < frame_target_count; ++i)
    {
        if (!needs[i].size || needs[i].alone)
            continue;
        lives[i] = frame_target_life(FrameTarget(i), options);
        order.push_back(i);
    }
    // The large ones first, each at the lowest place that is free throughout its life, where its heap grows least.
    std::ranges::stable_sort(order, std::greater{}, [&](u32 i) { return needs[i].size; });
    xr_vector<std::pair<u64, u64>> taken;
    for (const u32 target : order)
    {
        const FrameNeeds& asked = needs[target];
        FramePlace best;
        u64 least = ~0ull;
        for (u32 h = 0; h < plan.heaps.size(); ++h)
        {
            const FramePlan::Heap& heap = plan.heaps[h];
            if (!(heap.memory_types & asked.memory_types))
                continue;
            taken.clear();
            for (const u32 other : order)
            {
                const FramePlace& place = plan.places[other];
                if (place.heap == h && lives[other] & lives[target])
                    taken.emplace_back(place.offset, place.offset + needs[other].size);
            }
            std::ranges::sort(taken);
            u64 offset = 0;
            for (const auto& [begin, end] : taken)
            {
                if (offset + asked.size <= begin)
                    break;
                offset = std::max(offset, (end + asked.alignment - 1) / asked.alignment * asked.alignment);
            }
            const u64 end = offset + asked.size;
            const u64 growth = end > heap.size ? end - heap.size : 0;
            if (growth < least && (!growth || end <= frame_tables::kLargestHeap))
            {
                least = growth;
                best = {h, offset};
            }
        }
        if (best.heap == FramePlace::own)
        {
            best = {u32(plan.heaps.size()), 0};
            plan.heaps.push_back({0, asked.memory_types});
        }
        FramePlan::Heap& heap = plan.heaps[best.heap];
        heap.size = std::max(heap.size, best.offset + asked.size);
        heap.memory_types &= asked.memory_types;
        plan.places[target] = best;
    }
    return plan;
}
} // namespace xray::render
