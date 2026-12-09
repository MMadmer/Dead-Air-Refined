// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// TEMP-DIAG: the switches of the speed wave (docs/dead-air/vulkan-native/PLAN.md, P1...P4). Every proposal of
// the wave is on unless the command line names it off: -gvk_off <hexadecimal mask of the bits below>. The mask is
// read once, before the shader cache's tag is made, so a proposal's shader macro and its C++ half always agree.
// The file, its users and the macros go when the wave is closed.
#pragma once

namespace gvk_switch
{
enum : u32
{
    CloudSkip = 1u << 0,   // C1: the cloud march leaves texels under geometry early
    FireScissor = 1u << 1, // F1: the fire's draw is bound to its box on the screen
    FireCompute = 1u << 2, // F2: the fluid simulation's steps as compute
    AnisoLod = 1u << 3,    // G1: an explicit level for the anisotropic reads of the geometry buffer
    SunEarly = 1u << 4,    // S1: the exact early-out of the sun's accumulation
    SunMerge = 1u << 5,    // S3: one accumulation after the three maps
    SunCache = 1u << 6,    // S2: the static casters of the far cascades kept between frames
    HzbSingle = 1u << 7,   // V1: the depth pyramid in one dispatch
    WoodOpaque = 1u << 8,  // V2: wood drawn without discard
    VegPrepass = 1u << 9,  // V3: a depth pass for alpha-tested vegetation
    // One more saving per card, found by its engineer inside the card's own files.
    FrameExtra = 1u << 10, // P1 / P4: clouds, fire, the geometry buffer's reads
    SunExtra = 1u << 11,   // P2: the sun
    VegExtra = 1u << 12,   // P3: vegetation
    All = (1u << 13) - 1,
};

struct Macro
{
    u32 bit;
    pcstr name;
};

// The macro a shader of the Vulkan renderer sees, defined to 1, while its proposal is on.
inline constexpr Macro k_macros[] = {
    {CloudSkip, "GVK_CLOUD_SKIP"}, {FireScissor, "GVK_FIRE_SCISSOR"}, {FireCompute, "GVK_FIRE_COMPUTE"},
    {AnisoLod, "GVK_ANISO_LOD"},   {SunEarly, "GVK_SUN_EARLY"},       {SunMerge, "GVK_SUN_MERGE"},
    {SunCache, "GVK_SUN_CACHE"},   {HzbSingle, "GVK_HZB_SINGLE"},     {WoodOpaque, "GVK_WOOD_OPAQUE"},
    {VegPrepass, "GVK_VEG_PREPASS"}, {FrameExtra, "GVK_FRAME_EXTRA"}, {SunExtra, "GVK_SUN_EXTRA"},
    {VegExtra, "GVK_VEG_EXTRA"},
};

inline u32 mask()
{
    static const u32 value = []
    {
        pcstr at = strstr(Core.Params, "-gvk_off ");
        const u32 off = at ? u32(strtoul(at + 9, nullptr, 16)) : 0;
        return All & ~off;
    }();
    return value;
}

inline bool on(u32 bit) { return (mask() & bit) != 0; }
} // namespace gvk_switch
