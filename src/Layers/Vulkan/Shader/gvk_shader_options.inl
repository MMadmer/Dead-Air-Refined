// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Every macro a shader of the renderer is compiled with, and the permutations a release brings compiled
// (docs/dead-air/vulkan-native/SHADERS.md, section 6). The one list of them: the renderer takes its macros from it
// (r4_shaders.cpp), GrizzlyShaders compiles the release's pack by it, the shader checks walk it (tools/qa/shader_options.py,
// which reads a declaration as one line of the forms below).
//
// A value is the macros it defines, "A=1 B=2"; "" defines none. The first value is the one a preset that does not name the
// setting has.
//
//   GVK_CONSTANT(macro, value)             Every engine shader has it.
//   GVK_SETTING(id, "value", ...)          A setting of the player's.
//   GVK_NUMBER(id, macro, "number", ...)   A setting that is a number: the numbers the presets set.
//   GVK_SWITCH(id, "value", ...)           A switch of the console or the command line: its first value alone is packed.
//   GVK_PASS(id, "files", "value", ...)    What a pass adds to a shader of its own: the starts of the files' paths, all of
//                                          them for "".
//   GVK_NATIVE(id, "value", ...)           What a native pass (.hlsl) is compiled with.
//   GVK_DEVICE(id, macro, "number", ...)   A property of the graphics card; "" where it has none.
//   GVK_PRESET(name, "id=value ...")       A quality preset: the place of the value in its setting's list, or the number.
//   GVK_LEFT_OUT("part")                   Files with this in the name belong to no pass of this renderer: not packed.

#ifndef GVK_CONSTANT
#define GVK_CONSTANT(...)
#endif
#ifndef GVK_SETTING
#define GVK_SETTING(...)
#endif
#ifndef GVK_NUMBER
#define GVK_NUMBER(...)
#endif
#ifndef GVK_SWITCH
#define GVK_SWITCH(...)
#endif
#ifndef GVK_PASS
#define GVK_PASS(...)
#endif
#ifndef GVK_NATIVE
#define GVK_NATIVE(...)
#endif
#ifndef GVK_DEVICE
#define GVK_DEVICE(...)
#endif
#ifndef GVK_PRESET
#define GVK_PRESET(...)
#endif
#ifndef GVK_LEFT_OUT
#define GVK_LEFT_OUT(...)
#endif

// What every renderer of this engine has: the macros stay for the shaders of mods that ask for them. The sun's cascades are
// one array view of s_smap (shadow.h), the normal and the material word lie in the position target (gbuffer_pack.h), the
// ambient occlusion is a pass of its own that combine_1 samples. The original's combine_1.ps, which does not, computes its
// own in ssao.ps, and that file does nothing without a quality.
GVK_CONSTANT(FP16_FILTER, "1")
GVK_CONSTANT(FP16_BLEND, "1")
GVK_CONSTANT(USE_HWSMAP, "1")
GVK_CONSTANT(USE_HWSMAP_PCF, "1")
GVK_CONSTANT(USE_BRANCHING, "1")
GVK_CONSTANT(USE_VTF, "1")
GVK_CONSTANT(SM_5, "1")
GVK_CONSTANT(SAD4_SUPPORTED, "1")
GVK_CONSTANT(SMAP_ARRAY, "1")
GVK_CONSTANT(GBUFFER_OPTIMIZATION, "1")
GVK_CONSTANT(USE_GTAO, "1")
GVK_CONSTANT(SSAO_QUALITY, "3")

GVK_SETTING(SoftWater, "", "USE_SOFT_WATER=1")
GVK_SETTING(SoftParticles, "", "USE_SOFT_PARTICLES=1")
GVK_SETTING(DepthOfField, "", "USE_DOF=1")
GVK_SETTING(Technicolor, "", "USE_TECHICOLOR=1")
GVK_SETTING(Vignette, "", "USE_VIGNETTE=1")
// The dirt on the visor is a mask's and is switched per frame: compiled in wherever there is a post-process to draw it.
GVK_SETTING(LensDirt, "", "USE_LENS_DIRT=1")
GVK_SETTING(LensWater, "", "USE_LENS_WATER=1")
// Off, the water shows the sky's cube map alone; SSR_QUALITY picks the length of the march (ogse_reflections.h).
GVK_SETTING(Reflections, "", "USE_REFLECTIONS=1 SSR_QUALITY=1", "USE_REFLECTIONS=1 SSR_QUALITY=2", "USE_REFLECTIONS=1 SSR_QUALITY=3", "USE_REFLECTIONS=1 SSR_QUALITY=4")
// Dithers the start of each pixel's ray: the steps of the march become fine noise instead of terraces.
GVK_SETTING(ReflectionJitter, "", "SSR_JITTER=1")
GVK_SETTING(ScreenShafts, "", "USE_SSHAFTS=1")
GVK_SETTING(SunShafts, "", "SUN_SHAFTS_QUALITY=1", "SUN_SHAFTS_QUALITY=2", "SUN_SHAFTS_QUALITY=3")
GVK_SETTING(SunQuality, "", "SUN_QUALITY=1", "SUN_QUALITY=2", "SUN_QUALITY=3", "SUN_QUALITY=4")
GVK_SETTING(SteepParallax, "", "ALLOW_STEEPPARALLAX=1")
// The side of the shadow map a shader samples: the sun's, or the smaller one of the rain's cover (RainBlender.cpp).
GVK_NUMBER(ShadowMap, SMAP_size, "2048", "1536", "1024", "512")

GVK_SWITCH(StaticSun, "", "USE_R2_STATIC_SUN=1")
GVK_SWITCH(FilmGrain, "", "USE_FILMGRAIN=1")
GVK_SWITCH(ForcedGloss, "", "FORCE_GLOSS=0.500000")

GVK_PASS(Skinning, "", "SKIN_NONE=1", "SKIN_0=1")
// uber_deffer.cpp: every stage of a pass is compiled with what the pass adds, its shadow's dumb.ps with it.
GVK_PASS(Tessellation, "deffer_ dx11/tess", "", "TESS_PN=1", "TESS_HM=1", "TESS_PN=1 TESS_HM=1")
GVK_PASS(TessellatedLightMap, "deffer_ dx11/tess dumb", "", "USE_LM_HEMI=1")
GVK_PASS(TessellatedDetail, "deffer_ dx11/tess dumb", "", "USE_TDETAIL=1", "USE_TDETAIL_BUMP=1", "USE_TDETAIL=1 USE_TDETAIL_BUMP=1")
GVK_PASS(WetModel, "deffer_ dx11/tess", "", "DA_MODEL_WET=1")
GVK_PASS(StockDetail, "deffer_", "", "DA_STOCK_DETAIL=1")

GVK_NATIVE(SkinnedVertex, "", "SKIN_QUANTISED=1")
GVK_NATIVE(SunShadow, "RT_SUN_SETTLED=1", "RT_SUN_DIRECT=1")
GVK_NATIVE(Atrous, "", "RT_ATROUS_FIRST=1")
GVK_NATIVE(AmbientOcclusion, "RT_AO_HALF=1", "RT_AO_INTERLEAVED=1")

GVK_DEVICE(WaveLanes, GRIZZLY_WAVE_LANES, "", "8", "16", "32", "64")

GVK_PRESET(Extreme, "SoftWater=1 SoftParticles=1 DepthOfField=1 LensDirt=1 LensWater=1 Reflections=4 ReflectionJitter=1 ScreenShafts=1 SunShafts=3 SunQuality=4 SteepParallax=1 ShadowMap=2048")
GVK_PRESET(High, "SoftWater=1 SoftParticles=1 DepthOfField=1 LensDirt=1 LensWater=1 Reflections=3 ReflectionJitter=1 ScreenShafts=1 SunShafts=2 SunQuality=3 SteepParallax=1 ShadowMap=2048")
GVK_PRESET(Default, "SoftWater=1 SoftParticles=1 DepthOfField=1 LensDirt=1 LensWater=1 Reflections=2 ReflectionJitter=1 ScreenShafts=1 SunShafts=1 SunQuality=2 SteepParallax=1 ShadowMap=2048")
GVK_PRESET(Low, "DepthOfField=1 LensDirt=1 Reflections=1 ReflectionJitter=1 SunQuality=1 ShadowMap=1536")
GVK_PRESET(Minimum, "DepthOfField=1 LensDirt=1 ShadowMap=1024")

GVK_LEFT_OUT("_msaa")

#undef GVK_CONSTANT
#undef GVK_SETTING
#undef GVK_NUMBER
#undef GVK_SWITCH
#undef GVK_PASS
#undef GVK_NATIVE
#undef GVK_DEVICE
#undef GVK_PRESET
#undef GVK_LEFT_OUT
