// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// GPU pass timing.
//
// Until this existed the engine had no way to say what a render pass costs on the GPU: every
// CStatTimer measures the CPU side of issuing the commands, which for a GPU-bound pass is
// nothing. Wind lives almost entirely in vertex shaders and the clouds in a raymarch, so
// without this every cost claim for either is a guess.
//
// One disjoint query per frame brackets a set of timestamp pairs. Results are read back three
// frames later without flushing, so the queries never stall the pipeline; the numbers shown
// are therefore a few frames old, which does not matter for a statistic.
//
// Issued from the immediate context only. The engine records parts of the scene on deferred
// contexts, and a timestamp recorded there would resolve at an unpredictable point of the
// executed command list.

namespace xray::render
{
class CGpuTimers
{
public:
    enum Slot : u32
    {
        Frame, // CRender::Render from the CPU/GPU sync point on
        Scene, // G-buffer fill: geometry, trees, grass
        Shadows, // sun shadow cascades (smap rendering)
        Sun, // sun accumulation, cloud shadows included
        Lights, // local lights
        Clouds, // the cloud cache retrace and the sky/cloud composite
        CloudsMarch, // the volumetric march at half resolution
        Combine, // combine + post-processing + AA
        // Parts of Combine
        CombineAO, // ambient occlusion: the traced one or GTAO with its filter
        CombineForward, // forward geometry: water, particles, sorted, volumetric light
        CombineBloom,
        CombineAA, // SMAA/FXAA/TAA
        CombinePost, // sun shafts, upscale, the final combine, flares, pp
        // Each is bracketed where the feature's work is recorded, the ones of today's passes by the frame
        // itself.
        Ripple, // the water ripple steps
        VrsRate, // the VRS rate image
        VrsLuma, // the VRS luminance contrast
        Grass, // the G-buffer grass, parallel lists included
        GrassGen, // blade grass compute: generation, args, ground window, push field
        SnowPrep, // the ground window and the snow depth (stamps, refill, composite)
        SnowGrid, // the near snow grid in the G-buffer
        SnowLayer, // the full-screen snow layer over the G-buffer
        ShrubsBend, // the bushes' bends of the frame (compute)
        Trees, // the upgraded trees in the G-buffer
        Terrain, // the voxel terrain in the G-buffer
        TreesBb, // the upgraded trees' far billboards in the G-buffer
        TreesBake, // the billboards' runtime bake (the trees' atlas, the stock path's level_lods)
        RtScene, // ray tracing: acceleration structure builds
        RtSun, // ray traced sun shadows
        RtAO, // ray traced ambient occlusion
        RtRefl, // ray traced reflections
        RtGloss, // ray traced reflections of glossy surfaces (trace and temporal)
        RtGI, // ray traced global illumination (trace, temporal, filter)
        RtLamps, // ray traced shadows of the local lamps
        EffectVolumes, // the volumes of effects' grids: their light, the march and the picture, all of the frame
        Ssr, // the screen-space reflections of glossy surfaces (trace and temporal)
        Visor, // the steps of the water standing on the mask's glass
        // Parts of Lights
        LightSmap, // the local lamps' shadow maps, every atlas batch
        LightVolumes, // the lamps' instanced volumes (da_light_volumes.cpp), every atlas batch
        RetroSheets, // the signs that return the lamps' light (da_retro_draw.cpp), every atlas batch
        // Parts of CombinePost
        PostShafts, // the screen-space sun shafts
        PostUpscale, // the upscaler
        PostMblur, // the motion blur's tiles
        PostFinal, // combine_2 and the lens flares
        PostPP, // the post-process effectors
        // The frame's anatomy: the slots from Prep on are written only on
        // frames that r__gpu_log logs. Each names its parent in the table of GpuTimers.cpp; a child is bracketed
        // inside its parent, and the log gives its time inside the parent and the parent's time no child covers.
        Prep, // the frame's work ahead of any view: the particles' sprites, the local winds
        Haze, // the volume of the frame's haze
        ScenePrep, // the cluster hierarchy's frame, the automatic levels of detail, the G-buffer's preparation
        SceneCull, // the main view's cluster cull
        SceneTargets, // the G-buffer's targets set and closed
        SceneHud, // the first-person models
        SceneStatic, // the main view's static geometry (normal passes, the clusters' second pass)
        SceneDynamic, // the main view's dynamic geometry (matrix passes)
        SceneLods, // the far levels of detail
        Occlusion, // the lamps' test against the depth pyramid
        Wallmarks, // the wallmarks and the active item's own marks
        CloudMap, // the cloud deck's field
        SunMap0, // a sun cascade's shadow map: casters, details, blades, shrubs, snow
        SunMap1,
        SunMap2,
        SunAccum0, // a sun cascade's accumulation (the near one with its min-max map)
        SunAccum1,
        SunAccum2,
        FlashMap, // a lightning discharge's shadow map, in the one frame it is drawn (da_flash.cpp)
        SunHudShadow, // the first-person self-shadow on the sun term
        SunBlend, // the sun term blended into the accumulator
        SunFroxels, // the froxel volume of a frame without the sun's pass
        SunMinMax, // the cascades' depth ranges of the exact early-out
        Emissive, // the accumulator set and the self-illuminated geometry
        DepthCopy, // the finished G-buffer's depth, copied (da_first_person.h)
        LightFog, // the lamps in the air, and all the air of the froxel volume into the scene
        CombineClear, // the combine's targets cleared and set
        Combine1, // combine_1: the ambient, the sky's light and the fog over the G-buffer
        RetroEyes, // the eyes that return the lamps' light (da_retro_draw.cpp)
        CombineGrab, // the opaque scene's copy (reflections, the upscaler, the bloom)
        CombinePuddles, // the puddles' reflections
        CombineVelocity, // the sky's and the water's velocity, the reactive mask
        CombineDistort, // the distortion mask
        FwdLevel, // forward geometry of second priority: water, glass, the faded portals
        FwdSorted, // strictly sorted geometry: particles, sorted glass
        FwdRain, // rain and thunderbolts
        FwdVolumetric, // the volumetric light's composite
        FrameGen, // frame generation's hudless copy and preparation
        Skinning, // the skeletons' vertices (Render/Skinning.cpp), every flush of the frame
        HzbBuild, // the depth pyramid's builds (da_hzb.cpp), every one of the frame, inside the slots that ask for them
        After, // outside the frame: from the end of CRender::Render to the present (the UI above all)
        AfterHzb, // the temporal state and the depth pyramid kept for the next frame
        PresentPrep, // an HDR output's last pass, the captures of the finished picture, frame generation's present
        // The ray tracing slots' dispatches (Deferred/da_rt_passes.cpp, da_rt_scene.cpp), inside their parents.
        RtSceneBlas, // the moving objects' new structures and the characters' refits
        RtSceneTlas, // the top level
        RtSunTrace,
        RtSunTemporal,
        RtSunFilter1, // the a-trous passes
        RtSunFilter2,
        RtAoTrace,
        RtAoTemporal,
        RtAoUpsample, // the trace into the occlusion target: a copy at full resolution
        RtAoFilter, // the guided filter
        RtGlossTrace,
        RtGlossTemporal,
        RtGiTrace,
        RtGiTemporal,
        RtGiCache, // the world cache's clear and resolve
        RtGiFilter1, // the a-trous passes
        RtGiFilter2,
        RtGiFilter3,
        // The plants' G-buffer draws inside `trees` (da_trees.cpp): the cut with its pass break, the wood near and
        // far, the foliage near and far, the flowers.
        VegCut,
        VegWood,
        VegWoodFar,
        VegLeaf,
        VegLeafFar,
        VegBloom,
        Count
    };
    static constexpr Slot FirstDetail = Prep;

    void OnDeviceCreate();
    void OnDeviceDestroy();

    // Call once per frame around the whole render, on the immediate context. FramePresent ends the timed span of a
    // frame r__gpu_log logs right before the present (the After slot), and is a no-op on every other frame.
    void FrameBegin();
    void FrameEnd();
    void FramePresent();

    // A slot bracketed several times in a frame (a population's view and shadow bends, the lights' after them) sums
    // its brackets, Pairs of them at the most.
    void Begin(Slot slot);
    void End(Slot slot);
    // The same bracket, with the slot's name as a scope of the card (CGpuTimerScope).
    void Enter(Slot slot);
    void Leave(Slot slot);

    // Last resolved frame. valid() is false until the first readback lands and whenever the
    // clock was disjoint (power state change, overclock).
    bool valid() const { return m_valid; }
    float ms(Slot slot) const { return m_ms[slot]; }

    bool enabled() const { return m_enabled; }
    // This frame writes its anatomy: the slots from FirstDetail on.
    bool detailed() const { return m_in_frame && m_detail; }

    // A field of the r__gpu_log line that is not a direct-queue slot (compute-queue job times, the
    // async path): registered once by its feature, printed as key=%.3f after the slot fields.
    using FieldValue = float (*)();
    static void RegisterField(pcstr key, FieldValue value);

    // The "[gpu]" line of r__gpu_log and the anatomy's lines after it; nothing else writes them. Slot values are the
    // mean of every frame resolved since the previous line (one frame alone varies by 5-10 %).
    void LogLine() const;

private:
    static constexpr u32 RingSize = 4, Pairs = 8;
    // A slot costs two timestamps a bracket: more slots than this is a design error, not a finer picture.
    static_assert(Count <= 113, "too many GPU timer slots");
    // The geometry's own count (r__gpu_log only): the pipeline statistics of the G-buffer, the sun (its cascades with
    // its accumulation) and the local lights (their shadow maps with theirs) - what reaches the input assembler, the
    // rasterizer and the pixel shader. Taken on the GPU, so the command lists the scene records on deferred contexts
    // count too. The three never overlap; each is taken over its first bracket of the frame.
    static constexpr u32 StatSlots = 3;
    static int stat_index(Slot slot) { return slot == Scene ? 0 : slot == Sun ? 1 : slot == Lights ? 2 : -1; }

    struct FrameQueries
    {
        gvk::Query* disjoint{};
        gvk::Query* begin[Count][Pairs]{};
        gvk::Query* end[Count][Pairs]{};
        u8 issued[Count]{};
        gvk::Query* stats[StatSlots]{};
        u8 stats_state[StatSlots]{}; // 0 none, 1 begun, 2 ended
        u32 frame{};
        bool pending{};
        bool detail{}; // the slots from FirstDetail on were written
    };
    // A slot's brackets of the frame being resolved, on the GPU's clock.
    struct Spans
    {
        u64 t0[Pairs], t1[Pairs];
        u32 n{};
    };
    struct StatSums
    {
        double ia_prims{}, raster_prims{}, drawn_prims{}, vs{}, ps{};
    };

    // Resolve the oldest frame if its results are ready; returns without waiting otherwise.
    void Resolve(FrameQueries& f);
    // The passes of a resolved frame, for the profiler's line of time.
    void TellHistory(u32 frame, double to_ms) const;
    // The anatomy of a resolved frame that logged: every slot inside its parent, every parent's time no child covers.
    void ResolveAnatomy(double to_ms);
    // The lines after "[gpu]": [gpu.scene], [gpu.sun], [gpu.combine], [gpu.rt], [gpu.rest].
    void LogAnatomy() const;
    void Close();

    FrameQueries m_ring[RingSize];
    u32 m_write{};
    float m_ms[Count]{};
    // Sums since the last log line; the log line consumes them.
    mutable double m_sum[Count]{};
    mutable u32 m_sum_frames{};
    mutable StatSums m_stat_sum[StatSlots]{};
    mutable u32 m_stat_frames{};
    Spans m_spans[Count]{};
    // Sums over the logged frames since the last log line: a slot, a slot inside its parent, a parent's time no child
    // covers, and the frame's time some slot covers.
    mutable double m_det_sum[Count]{}, m_in_sum[Count]{}, m_rest_sum[Count]{}, m_named_sum{};
    mutable u32 m_det_frames{};
    bool m_valid{};
    bool m_enabled{};
    bool m_in_frame{};
    bool m_detail{}; // this frame writes the slots from FirstDetail on
    bool m_zones[Count]{}; // the slots whose zones the profiler's recording has open
    bool m_frame_closed{}; // the Frame slot ended, the After slot runs until FramePresent
};

extern CGpuTimers GpuTimers;

// Scoped bracket. The card knows the slot by its name too (gvk::UserDefinedAnnotation), timers or none.
class CGpuTimerScope
{
    CGpuTimers::Slot m_slot;
    bool m_on;

public:
    explicit CGpuTimerScope(CGpuTimers::Slot slot) : m_slot(slot), m_on(true) { GpuTimers.Enter(slot); }
    // A bracket only where `on` holds: code shared by several views times one of them.
    CGpuTimerScope(CGpuTimers::Slot slot, bool on) : m_slot(slot), m_on(on)
    {
        if (on)
            GpuTimers.Enter(slot);
    }
    ~CGpuTimerScope()
    {
        if (m_on)
            GpuTimers.Leave(m_slot);
    }
};
} // namespace xray::render
