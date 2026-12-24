// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The targets a frame needs for a part of itself only, and the passes that use them. From the two each target gets its
// life, and targets whose lives never meet lie in the same video memory (FrameMemory.h). A target the next frame reads -
// a history, the exposure, the motion vectors, a shadow map - is not one of them: it keeps memory of its own.
#pragma once

#include "xrCore/xrCore.h"
#include "Layers/Vulkan/Core/gvk_vertex.h"

namespace xray::render
{
// The parts of a frame in the order the renderer runs them (CRender::Render, CRenderTarget::phase_combine), each begun by
// enter_frame_pass (FrameMemory.h).
enum class FramePass : u8
{
    GBuffer,
    Rain,              // the wet surfaces
    Snow,              // the snow's layer over them
    RtSun,             // the sun's traced shadow
    Lights,            // the sun, the lamps, the lit air
    Occlusion,         // ambient occlusion, traced or of the screen
    GlobalIllumination,
    Gloss,             // the glossy surfaces' traced reflections
    ScreenReflections, // the same of the screen
    Combine,           // the sky, the clouds and the lit scene
    Grab,              // the copy of the opaque scene
    Reflections,       // the water's and the puddles'
    Forward,           // what is drawn over the opaque scene
    Reactive,
    Exposure,
    Bloom,
    LocalExposure,
    Distortion,
    AntiAliasing,
    SunShafts,
    Upscale,
    MotionBlur,
    Display,           // the output transform
    PostProcess,
    Menu,              // the main menu without a world behind it, in place of a frame
    Count
};

enum class FrameTarget : u8
{
    Color,
    Accumulator,
    Generic0,
    Generic,
    Generic1,
    Generic2,
    SceneGrab,
    Reactive,
    Upscaled,
    PostDisplay,
    SunShaftsMask,
    SunShaftsMaskSmoothed,
    SunShaftsPass0,
    SmaaEdges,
    SmaaBlend,
    Occlusion,
    GtaoRaw,
    GtaoFiltered,
    SsrRaw,
    SsrDistance,
    Ssr,
    Bloom0, // the levels in turn (blender_da_bloom.h)
    Bloom1,
    Bloom2,
    Bloom3,
    Bloom4,
    Bloom5,
    BloomTemp0,
    BloomTemp1,
    BloomTemp2,
    BloomTemp3,
    BloomTemp4,
    BloomTemp5,
    LocalExposure,
    LocalExposureTemp,
    BlurMotion,
    BlurTiles,
    BlurNear,
    RtSunRaw,
    RtSun,
    RtGuide,
    RtLamps,
    RtOcclusionRaw,
    RtReflectionsAsked,
    RtReflections,
    RtGlossRaw,
    RtGlossDistance,
    RtGloss,
    RtGiRaw,
    RtGiDepth,
    RtGiTemp,
    RtGi,
    Count
};
constexpr u32 frame_target_count = u32(FrameTarget::Count);

// What a renderer is made with and keeps while its targets live. A pass that is switched on and off meanwhile counts as one
// that runs.
enum FrameOption : u32
{
    FrameUpscale = 1 << 0,
    FrameHdr = 1 << 1,
    FrameAdvanced = 1 << 2, // volumetric lights
    FrameRtShadows = 1 << 3,
    FrameRtLamps = 1 << 4,
    FrameRtOcclusion = 1 << 5,
    FrameRtOcclusionHalf = 1 << 6, // at half the scene's size
    FrameRtReflections = 1 << 7,
    FrameRtGloss = 1 << 8,
    FrameRtGi = 1 << 9,
};

struct FrameSetup
{
    u32 options = 0; // FrameOption
    u32 width = 0, height = 0; // of the scene
    u32 display_width = 0, display_height = 0;
};

struct FrameShape
{
    u32 width = 0, height = 0;
    gvk::LegacyFormat format = gvk::FMT_UNKNOWN;
    bool storage = false; // compute shaders write it
};

// The motion blur's tile in pixels of the scene, which is also the longest half motion (the reach of one neighbouring tile).
constexpr u32 frame_blur_tile = 20;

pcstr frame_target_name(FrameTarget target);
pcstr frame_pass_name(FramePass pass);
// False when a renderer of this setup has no such target.
bool frame_target_shape(FrameTarget target, const FrameSetup& setup, FrameShape& shape);
// The passes during which the target holds something, a bit each: from one that makes its contents to the last one that
// needs them, as often as it is made anew. 0 when it is not there, every pass when it holds what an earlier frame left.
u32 frame_target_life(FrameTarget target, u32 options);

// What the device asks of a target's memory. Zero bytes: the target is not there.
struct FrameNeeds
{
    u64 size = 0, alignment = 1;
    u32 memory_types = 0; // a bit for each type of the device's memory it can lie in
    bool alone = false;   // it takes no memory but its own
};

struct FramePlace
{
    static constexpr u32 own = ~0u;
    u32 heap = own; // `own`: memory of its own
    u64 offset = 0;
};

struct FramePlan
{
    struct Heap
    {
        u64 size = 0;
        u32 memory_types = 0;
    };
    xr_vector<Heap> heaps;
    FramePlace places[frame_target_count];
};

// Lays the targets out: two lie over one another only when no pass needs both.
FramePlan plan_frame_memory(u32 options, const FrameNeeds (&needs)[frame_target_count]);
} // namespace xray::render
