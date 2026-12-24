#pragma once

#include "Layers/Vulkan/Render/ColorMapManager.h"

namespace xray::render
{
class light;
// The state of a feature lane behind one pointer, defined in the lane's own file so that this header does not change with the lane's work.
struct DaVrsTargets;
struct DaRtTargets;
class FrameMemory;

class CRenderTarget
{
    u32 dwWidth[R__NUM_CONTEXTS];
    u32 dwHeight[R__NUM_CONTEXTS];
    u32 dwAccumulatorClearMark;

public:
    u32 dwLightMarkerID;

#ifdef DEBUG
    struct dbg_line_t
    {
        Fvector P0, P1;
        u32 color;
    };
    xr_vector<std::pair<Fsphere, Fcolor>> dbg_spheres;
    xr_vector<dbg_line_t> dbg_lines;
    xr_vector<Fplane> dbg_planes;
#endif

    // What the targets of a part of the frame lie in (Render/FrameTargets.h names them).
    xr_unique_ptr<FrameMemory> frame_memory;

    // Base targets: the finished picture and the interface, in a display's codes. The swap chain's own buffer, but with an
    // HDR output half floats that go above 1, and the swap chain's buffer is rt_Output (phase_output).
    xr_vector<ref_rt> rt_Base;
    ref_rt rt_Base_Depth;
    ref_rt rt_Output;
    ref_rt rt_OutputSdr; // made by the first capture

    // MRT-path
    ref_rt rt_Depth; // Z-buffer like - initial depth
    ref_rt rt_Generic; // what the spatial and temporal passes draw the scene into; its image then becomes rt_Generic_0's
    ref_rt rt_Position; // 64bit: the normal's xy, the view depth, the material and the hemisphere
    ref_rt rt_Color; // 64/32bit,fat	(r,g,b,specular-gloss)	(or decompressed MET-8-8-8-8)

    //
    ref_rt rt_Accumulator; // 64bit		(r,g,b,specular)
    ref_rt rt_ui;        // 32bit		(r,g,b,a)				// 3D PDA: UI rasterized to texture ($user$ui)
    // The scene from the sky to the output transform (da_display.h), linear light at the frame's exposure: rt_Generic_0,
    // rt_Generic, rt_SSR (docs/dead-air/OUTPUT_TRANSFORM.md).
    static constexpr gvk::LegacyFormat kSceneFormat = gvk::FMT_A16B16G16R16F;
    ref_rt rt_Generic_0; // 64bit		(r,g,b)					// post-process, intermidiate results, etc.
    ref_rt rt_Generic_1; // 32bit		(r,g,b,a)				// post-process, intermidiate results, etc.
    //	Igor: for volumetric lights
    ref_rt rt_Generic_2; // 32bit		(r,g,b,a)				// post-process, intermidiate results, etc.
    ref_rt rt_SSR; // the scene as combine_1 left it, for what the forward passes read and what is told against them
    ref_rt rt_SSR_display; // the same in display colours, with a shader that asks for it (CRender::scene_copy_displayed)
    ref_rt rt_Traced_display; // the traced reflections in display colours, likewise (CRender::traced_displayed)
    // The baked, level-wide water map is deliberately NOT here. Nothing in the frame renders
    // into it, so it is not a render target: it is a CPU bake uploaded as a plain immutable
    // texture under "$user$water_field" by r4_water_field.cpp.
    // Ripple simulation ping-pong ("$user$water_ripple0/1"): R = height now, G = height one
    // step back, over a window of env::WaterFrame::ripple_size metres snapped to whole
    // texels around the camera (da_water_rip). Empty below the tier that runs the field.
    // The ripple field's state, (height, velocity) - the name every reader binds - and the two
    // complex scratch buffers its spectral solver ping-pongs through (see the phase).
    ref_rt rt_WaterRipple;
    ref_rt rt_WaterRippleFFT[2];
    // How much of the visor the screen spans, metres. Not the visor's width: the eye is a few
    // centimetres behind the glass and the game's field of view cuts a window out of it, and that
    // window is what the screen shows edge to edge. Twelve centimetres puts a millimetre of glass
    // at sixteen pixels of a 1080p screen, which is where a two-millimetre bead stops being a dot
    // and starts having an inside - the scale every photograph of rain on a window is taken at.
    // Shared by the step (cell size, and from it the step length) and the optics (slope per mm).
    static constexpr float visor_width_m = 0.12f;
    ref_rt rt_VisorDrops; // the water on the visor: the finished step, under the name readers bind
    ref_rt rt_VisorDropsTmp; // what a step is drawn into; the two then exchange their images
    ref_rt rt_SunShaftsMask;
    ref_rt rt_SunShaftsMaskSmoothed;
    ref_rt rt_SunShaftsPass0;
    // SMAA working targets (edge mask / blend weights)
    ref_rt rt_smaa_edges;
    ref_rt rt_smaa_blend;
    // The native TAA's history: the previous resolved frame, folded under 1 (da_scene_fold), 16-bit. The resolve reads
    // one of the two and writes the other. They are there while it runs (taa_follow).
    ref_rt rt_taa_history;
    ref_rt rt_taa_resolve;
    // Upscaling (da_upscaler.h). rt_Render_Depth is the scene depth at render size: the base depth itself unless an
    // upscaler runs, then a target of its own, apart from the display-size base depth the back buffer, the flares, the
    // tracers and the UI use.
    ref_rt rt_Render_Depth;
    ref_rt rt_Reactive; // R8, render size: how much the transparent passes changed each pixel
    ref_rt rt_Upscaled; // RGBA16F + UAV, display size: the upscaler's output
    ref_rt rt_Upscaled_display; // the same in display colours, with a last pass that states no light
    // The display's size, RGBA8, RGBA16F with an HDR output: combine_2 and the flares, phase_pp's input.
    ref_rt rt_PostDisplay;
    ref_texture t_velocity; // "$user$velocity": the motion vectors, when the velocity pass made them
    // The motion vectors (shaders/r3/da_velocity.h): NDC(current) - NDC(previous), unjittered,
    // y up, RG16F at render size. MRT 2 of the G-buffer on the frames that want them.
    ref_rt rt_Velocity;
    // The exposure meter (r4_rendertarget_phase_exposure.cpp): the exposed light at 256x256, blurred while a distortion
    // that blurs is in the frame, the blur's second target, and the mean luminance of the picture's blocks.
    ref_rt rt_Bloom_1;
    ref_rt rt_Bloom_2;
    ref_rt rt_da_meter;
    // The picture of a save, 128x128 (r4_rendertarget_phase_save_picture.cpp).
    ref_rt rt_Save_Picture;
    // The bloom pyramid (r4_rendertarget_phase_da_bloom.cpp, blender_da_bloom.h): RGBA16F levels from half the
    // render size down to 1/64, the horizontal blur's targets, the bright pass's history pair.
    ref_rt rt_da_bloom[6];
    ref_rt rt_da_bloom_temp[6];
    ref_rt rt_da_bloom_hist[2];
    // Local exposure (r4_rendertarget_phase_da_local_exposure.cpp): the frame's log luminance and its square, blurred,
    // and the followed mean of the frame.
    ref_rt rt_da_lexp;
    ref_rt rt_da_lexp_temp;
    ref_rt rt_da_lexp_mean;
    // Motion blur (r4_rendertarget_phase_da_mblur.cpp): the longest motion of each tile, and of it and its neighbours.
    ref_rt rt_da_mblur_vz;
    ref_rt rt_da_mblur_tile;
    ref_rt rt_da_mblur_near;

    ref_rt rt_LUM_pool[2]; // 1xfp32,1x1,		exp-result -> scaler
    ref_texture t_LUM_src; // source
    ref_texture t_LUM_dest; // destination & usage for current frame

    // smap
    ref_rt rt_smap_surf; // 32bit,		color
    ref_rt rt_smap_depth; // 24(32) bit,	depth
    ref_rt rt_smap_rain;
    ref_rt rt_smap_rain_static, rt_smap_rain_cover;
    ref_rt rt_smap_flash;
    // The sun's exact early-out (r4_rendertarget_accum_direct.cpp, render_phase_sun.cpp): the 8x8
    // blocks' depth range of a cascade, the ranges over 3x3 blocks of the three cascades one under the other, and the
    // accumulation's elements.
    ref_rt rt_gvk_sun_tile;
    ref_rt rt_gvk_sun_mm;
    // The elements of s_gvk_sun: the light of a near or middle cascade, its seam alone, the far cascade's light, the
    // blocks' ranges and the ranges over 3x3 of them.
    enum SunElement : u32 { SunLight, SunSeam, SunFar, SunBlocks, SunBlocksSpread };
    ref_shader s_gvk_sun;
    void gvk_sun_minmax(CBackend& cmd_list, u32 cascade);
    // Whether a cascade's ranges are to be built: the filter that reads them is compiled in from the sun quality the
    // shaders were made with (shadow.h, SUN_QUALITY > 2), and a cascade kept from an earlier frame keeps the rows
    // built with it.
    bool gvk_sun_ranges_due(u32 cascade, bool map_drawn) const { return m_gvk_sun_read && (map_drawn || !m_gvk_sun_built[cascade]); }
    bool m_gvk_sun_read{};
    bool m_gvk_sun_built[R__NUM_SUN_CASCADES]{};
    ref_rt rt_smap_hud; // first-person hands and item, for self-shadowing only

    // Textures
    ref_texture t_material;
    ref_texture t_noise[TEX_jitter_count];
    ref_texture t_noise_mipped;
    // SMAA lookup tables baked into the binary (smaa_luts.h)
    ref_texture t_smaa_area;
    ref_texture t_smaa_search;
    // GTAO blue-noise tile (gtao_noise.h)
    ref_texture t_blue_noise;

private:
    // OCCq
    ref_shader s_light_marker;

    // Accum
    ref_shader s_accum_mask;
    ref_shader s_accum_reflected;

    //	first-person self-shadow
    ref_shader s_hud_shadow;
    ref_shader s_flash;
    // HUD eye space -> self-shadow texel space, rebuilt every frame the pass runs.
    Fmatrix m_hud_shadow_xform{ Fidentity };
    // Reconstruction parameters of the narrow HUD projection, in the layout the deferred
    // position decompression uses: (HorzTan, VertTan, 2*HorzTan/width, 2*VertTan/height).
    Fvector4 m_hud_pos_decompress{};

    //	Rain
    ref_shader s_rain;

    ref_geom g_accum_point;
    ref_geom g_accum_spot;
    ref_geom g_accum_omnipart;

    VertexStagingBuffer g_accum_point_vb;
    IndexStagingBuffer g_accum_point_ib;

    VertexStagingBuffer g_accum_omnip_vb;
    IndexStagingBuffer g_accum_omnip_ib;

    VertexStagingBuffer g_accum_spot_vb;
    IndexStagingBuffer g_accum_spot_ib;

    // The ambient occlusion combine_1 reads, the screen's (r2_ssao_mode) or the ray traced one.
    ref_rt rt_ssao_temp;
    // The name combine_1 reads it by, and the one lit texel that stands there on a frame without occlusion.
    ref_texture t_ao;
    gvk::Texture2D* m_ao_none{};
    // GTAO: view-z and the raw occlusion at the render size. Made with the first of the two that runs.
    ref_rt rt_gtao;
    ref_shader s_gtao;
    void ao_create();
    // The temporal pass (gtao_temporal.ps): the filtered AO of the frame, the history pair, which one was written last,
    // and the view-projection it was written under.
    ref_rt rt_gtao_cur;
    ref_rt rt_gtao_hist[2];
    u32 m_gtao_hist = 0;
    u32 m_gtao_frame = 0;
    Fmatrix m_gtao_prev_vp;
    void phase_gtao_temporal(CBackend& cmd_list);

    ref_shader s_da_exposure;
    ref_shader s_da_save_picture;

    // Combine
    ref_geom g_combine;
    ref_geom g_combine_VP; // xy=p,zw=tc
    ref_geom g_combine_2UV;
    ref_geom g_combine_cuboid;
    ref_geom g_aa_blur;
    ref_geom g_aa_AA;
    ref_shader s_combine;
    ref_shader s_combine_volumetric;
    ref_shader s_fxaa;
    ref_shader s_smaa;
    ref_shader s_taa;
    ref_shader s_da_bloom[4]; // six elements each (blender_da_bloom.h)
    ref_shader s_da_lexp; // the local exposure's maps (blender_da_local_exposure.h)
    ref_shader s_da_mblur; // the motion blur's tile passes
    ref_shader s_sunshafts;
    ref_shader s_puddle_refl; // world reflections in rain puddles, fullscreen pass
    ref_shader s_water_ripple; // the ripple field's real-space step; created on first use by its phase
    ref_shader s_water_ripple_fft; // its FFT pass (element 0 reads scratch a, 1 reads b)
    ref_shader s_water_ripple_prop; // its Fourier-space step
    ref_shader s_visor_drops; // the visor drop field's step; created on first use by its phase
    // The cloud deck field, rendered once per frame over a square of the deck plane around the
    // camera; the sun passes, the shafts and the visible deck all read it instead of evaluating
    // the field's noise per pixel.
    ref_rt rt_cloud_map;
    ref_rt rt_clouds[2]; // the volumetric march at half resolution: current, history
    ref_shader s_clouds_march;
    ref_shader s_clouds_composite;
    ref_rt rt_depth_copy; // depth as the g-buffer left it, readable during light accumulation
    gvk::Texture2D* cloud_readback[2]{}; // one texel of the cloud map, the sun's column, two frames deep
    // The cloud map's halves (phase_cloud_map): the frame its pass last ran in, the half it drew. The target lives as
    // long as these do, so a target made anew starts with the whole map.
    u32 cloud_map_frame{}, cloud_map_half{};
    ref_shader s_cloud_map;
    ref_geom g_fxaa;
    // The upscale slot: 0 the identity stretch, 1 the depth upscale, 2 the reactive mask.
    ref_shader s_upscale;
    ref_shader s_combine_display; // combine_2 reading rt_Upscaled instead of generic0
    ref_shader s_scene_display; // SceneDisplay
    // Motion vectors the G-buffer cannot carry: the sky's and the forward water surface's.
    // Created on first use by their phases.
    ref_shader s_sky_velocity;
    ref_shader s_water_velocity;

public:
    ref_shader s_postprocess;
    ref_shader s_postprocess_display; // phase_pp reading rt_PostDisplay
    ref_geom g_postprocess;
    ref_shader s_output; // da_output.s, with an HDR output
    ref_shader s_menu;
    ref_shader s_menu_display; // the menu over the display-size targets (upscaling)
    ref_geom g_menu;
    // The unit volumes of the lamps (du_sphere, du_cone, du_sphere_part), for the instanced light volumes.
    const ref_geom& volume_point() const { return g_accum_point; }
    const ref_geom& volume_spot() const { return g_accum_spot; }
    const ref_geom& volume_omnipart() const { return g_accum_omnipart; }
    // The deck's transmittance between the camera and the sun, 1 = clear, read back from the cloud map: the lens flare,
    // the sun's sprite and the shafts fade with it.
    float cloud_sun_visibility{1.f};
private:
    float im_noise_time;
    u32 im_noise_shift_w;
    u32 im_noise_shift_h;

    float param_blur;
    float param_gray;
    float param_duality_h;
    float param_duality_v;
    float param_noise;
    float param_noise_scale;
    float param_noise_fps;
    u32 param_color_base;
    u32 param_color_gray;
    Fvector param_color_add;

    //	Color mapping
    float param_color_map_influence;
    float param_color_map_interpolate;
    ColorMapManager color_map_manager;

    //	Igor: used for volumetric lights
    bool m_bHasActiveVolumetric;
    Fmatrix m_mblur_viewproj{};
    u32 m_mblur_frame{};
    bool m_mblur_history_valid{};
    u32 m_da_bloom_frame{}; // the frame the bloom pyramid last ran (its history is the previous frame's)
    u32 m_da_bloom_hist{}; // the history target the last bright pass wrote
    bool m_da_bloom_ran{}; // the pyramid is this frame's: combine_2 adds it
    u32 m_da_lexp_frame{}; // the frame the local exposure's maps were last made
    float m_da_lexp_strength{}; // the local exposure of this frame, 0: combine_2 leaves it out
    float m_nv_gain{1.f}; // the night vision's gain in the exposure the meter last wrote
    bool m_da_mblur_ran{}; // the motion blur's tiles are this frame's: combine_2 gathers along them
    Fmatrix m_da_mblur_prev{}; // this frame's view space to the previous frame's clip space

    // The frame the motion vectors were cleared and bound on.
    u32 m_velocity_frame{ u32(-1) };
    // r__motion_vectors: made on first use, only when the shader ships with the content.
    ref_shader s_velocity_debug;
    bool m_velocity_debug_tried{};
    // The TAA history targets take turns: true = the last resolve wrote rt_taa_resolve, which is
    // this frame's history, and this frame writes rt_taa_history.
    bool m_taa_history_in_resolve{};
    bool m_scene_exchanged{}; // rt_Generic_0 has rt_Generic's image, and the other way round
    bool m_scene_displayed{}; // rt_Generic_0 holds the colours of a display (show_scene)

public:
    CRenderTarget();
    ~CRenderTarget();

    // The motion vectors were rendered this frame; rt_Velocity holds them.
    bool velocity_ready() const { return rt_Velocity && m_velocity_frame == Device.dwFrame; }
    void phase_velocity_debug(); // r__motion_vectors: the vectors over the finished frame

    void build_textures();

    void accum_point_geom_create();
    void accum_point_geom_destroy();
    void accum_omnip_geom_create();
    void accum_omnip_geom_destroy();
    void accum_spot_geom_create();
    void accum_spot_geom_destroy();

    gvk::RenderTargetView* get_base_rt() { return rt_Base[HW.CurrentBackBuffer]->pRT; }
    gvk::DepthStencilView* get_base_zb() { return rt_Base_Depth->pZRT[CHW::IMM_CTX_ID]; }

    void u_setrt(CBackend& cmd_list, const ref_rt& _1, const ref_rt& _2, const ref_rt& _3, gvk::DepthStencilView* zb);
    void u_setrt(CBackend& cmd_list, const ref_rt& _1, const ref_rt& _2, const ref_rt& _3, const ref_rt& _zb)
    {
        u_setrt(cmd_list, _1, _2, _3, _zb ? _zb->pZRT[cmd_list.context_id] : nullptr);
    }
    void u_setrt(CBackend& cmd_list, const ref_rt& _1, const ref_rt& _2, gvk::DepthStencilView* zb);
    void u_setrt(CBackend& cmd_list, const ref_rt& _1, const ref_rt& _2, const ref_rt& _zb)
    {
        u_setrt(cmd_list, _1, _2, _zb ? _zb->pZRT[cmd_list.context_id] : nullptr);
    }
    void u_setrt(CBackend& cmd_list, u32 W, u32 H, gvk::RenderTargetView* _1, gvk::RenderTargetView* _2, gvk::RenderTargetView* _3,
        gvk::DepthStencilView* zb);
    void u_setrt(CBackend& cmd_list, u32 W, u32 H, gvk::RenderTargetView* _1, gvk::RenderTargetView* _2, gvk::RenderTargetView* _3,
        const ref_rt& _zb)
    {
        u_setrt(cmd_list, W, H, _1, _2, _3, _zb ? _zb->pZRT[cmd_list.context_id] : nullptr);
    }

    void u_compute_texgen_screen(CBackend& cmd_list, Fmatrix& dest);
    void u_calc_tc_noise(Fvector2& p0, Fvector2& p1);
    void u_calc_tc_duality_ss(Fvector2& r0, Fvector2& r1, Fvector2& l0, Fvector2& l1);
    const ref_shader& post_process() const;
    bool u_need_PP();
    bool u_need_CM();

    void phase_scene_prepare();
    void phase_scene_begin();
    // The same G-buffer targets and states on a parallel context that draws part of the scene
    // (its list executes inside phase_scene_begin/phase_scene_end of the immediate context).
    void phase_scene_begin_parallel(CBackend& cmd_list, bool velocity);
    void phase_scene_end();
    void phase_gtao(CBackend& cmd_list);
    void phase_wallmarks();
    // The targets of the marks (da_decals.cpp): the albedo, or the gloss and the normal, whose masks are set after each
    // draw's element.
    void phase_decals(CBackend& cmd_list, bool surface);
    void phase_decals_masks(CBackend& cmd_list);

    void phase_smap_direct(CBackend& cmd_list, light *L, u32 sub_phase);
    // A map of the rain's square (r3_R_rain.cpp) to draw into, seen by `combine`.
    void phase_smap_ortho(CBackend& cmd_list, const ref_rt& map, const Fmatrix& combine);
    void phase_smap_direct_tsh(CBackend& cmd_list, light *L, u32 sub_phase);
    void phase_smap_spot_clear(CBackend& cmd_list);
    void phase_smap_spot(CBackend& cmd_list, light* L);
    void phase_accumulator(CBackend& cmd_list);
    void phase_vol_accumulator(CBackend& cmd_list);

    //	First-person self-shadow: the caster map, and its application to the HUD pixels
    void phase_smap_hud(CBackend& cmd_list);
    void phase_hud_shadow(CBackend& cmd_list);
    // The light of a lightning discharge into the accumulator (da_flash.cpp).
    void phase_flash(CBackend& cmd_list);
    bool hud_shadow_available() const { return !!s_hud_shadow && !!rt_smap_hud; }
    u32 hud_smap_size() const { return rt_smap_hud ? rt_smap_hud->dwWidth : 0; }
    void set_hud_shadow_params(const Fmatrix& xform, const Fvector4& decompress)
    {
        m_hud_shadow_xform = xform;
        m_hud_pos_decompress = decompress;
    }

    void phase_rain(CBackend& cmd_list);
    void draw_rain(CBackend& cmd_list, light& RainSetup);

    bool enable_scissor(light* L); // true if intersects near plane


    void draw_volume(CBackend& cmd_list, light* L);
    void accum_direct_cascade(CBackend& cmd_list, u32 sub_phase, Fmatrix& xform, Fmatrix& xform_prev, float fBias);
    void accum_direct_blend(CBackend& cmd_list);
    // The froxel volume of the light in the air (r4_rendertarget_phase_froxels.cpp): each cascade's matrix as the sun
    // accumulates it, the air and its sun, every batch of the lamps' shadow atlas, then all of it into the volumetric
    // light target. phase_froxel_air `lamps`: for the lamps alone, the cascades' maps being gone.
    void froxels_create();
    void froxels_destroy();
    void froxels_note_cascade(u32 cascade, const Fmatrix& m_shadow);
    bool phase_froxel_air(CBackend& cmd_list, bool lamps);
    void phase_froxel_lamps(CBackend& cmd_list, const struct DaLvAir& air);
    void phase_froxel_apply(CBackend& cmd_list);
    bool froxels_ran() const; // the volume is this frame's
    struct DaFroxels* m_froxels{};
    // The screen-space glossy reflections (r4_rendertarget_phase_ssr.cpp) where the traced ones do not run: the trace
    // and its temporal pass before combine_1, which writes the linear colour the next frame's trace reads.
    void ssr_create();
    void ssr_destroy();
    void phase_ssr(CBackend& cmd_list);
    const ref_rt* ssr_scene_target(); // combine_1's third target this frame, or null
    bool ssr_ran() const; // combine_1 reads them this frame
    struct DaSsr* m_ssr{};
    void accum_reflected(CBackend& cmd_list, light* L);

    void da_exposure_create();
    void phase_exposure(bool blurred); // blurred: the final pass reads the meter's picture
    void da_save_picture_create();
    // The finished frame reduced to the picture of a save; the target keeps the texture.
    gvk::Resource* phase_save_picture();
    void da_bloom_create();
    void phase_da_bloom();
    void da_local_exposure_create();
    void phase_da_local_exposure();
    void da_mblur_create();
    // previous: this frame's view space to the previous frame's clip space (the camera's motion without vectors).
    void phase_da_mblur(const Fmatrix& previous);
    void set_da_mblur_constants(bool on);
    void phase_fxaa();
    void phase_smaa();
    void phase_taa(const Fmatrix& reproject);
    // Whether the native TAA runs this frame: its history comes and goes with it.
    bool taa_follow(bool wanted);
    bool taa_ready() const { return rt_taa_history && rt_taa_history->pRT && rt_taa_resolve && rt_taa_resolve->pRT; }
    void phase_sunshafts();
    void phase_da_puddle_refl(); // world reflections in rain puddles
    void phase_water_ripple(); // fixed steps of the interaction ripple field
    void phase_visor_drops(); // fixed steps of the water standing on the actor's visor
    void phase_cloud_map();
    void dump_cloud_map();
    void phase_clouds_march();
    void phase_clouds_composite();
    // The depth the G-buffer left, copied into $user$depth_copy.
    void copy_depth(CBackend& cmd_list);
    // The frame after the lamps: its passes in the order of FramePass, and what they hand on to one another.
    void phase_combine();
    struct FrameEnd;
    void pass_occlusion();
    void pass_combine(FrameEnd& end);
    void pass_grab();
    void pass_reflections();
    void pass_forward(FrameEnd& end);
    void pass_reactive(FrameEnd& end);
    void pass_exposure(FrameEnd& end);
    void pass_distortion(const FrameEnd& end);
    void pass_antialiasing(FrameEnd& end);
    void pass_sunshafts();
    void pass_upscale(const FrameEnd& end);
    void pass_motion_blur(const FrameEnd& end);
    void pass_display(FrameEnd& end);
    void pass_post_process(const FrameEnd& end);
    // A pass has drawn the scene anew into rt_Generic: the two targets of the scene exchange their images.
    void exchange_scene();
    // Each has its own image again, whose place in memory is planned for what is drawn into it first (FrameTargets.cpp).
    void restore_scene();
    // The elements of s_scene_display (blender_da_scene_display.h).
    enum class SceneDisplay : u8
    {
        Display,
        Light,
        UpscaledDisplay,
        TracedDisplay
    };
    void phase_scene_display(const ref_rt& target, SceneDisplay element);
    // The scene as `reader` is made for it: light, or the colours of a display where it states no light
    // (docs/dead-air/OUTPUT_TRANSFORM.md, section 3). Before each pass between the anti-aliasing and the last one that
    // reads the scene.
    void scene_for(const ShaderElement& reader);
    void show_scene(bool displayed);
    void phase_combine_volumetric();
    void phase_pp();
    // The picture as the display takes it (r4_rendertarget_phase_output.cpp): into the swap chain's buffer at the frame's
    // end, into a target of that buffer's size and format, and with 8 bits a channel in sRGB for whatever keeps it.
    void phase_output();
    void copy_output(const ref_rt& target);
    const ref_rt& sdr_picture();
    void output_pass(const ref_rt& target, u32 element);
    // The upscale slot (r4_rendertarget_phase_upscale.cpp).
    bool upscale_ready() const; // the targets and shaders it needs exist
    void phase_reactive(); // rt_Reactive from the opaque scene grab against the finished scene
    bool m_taa_reactive = false; // this frame's reactive mask is there for native TAA
    void phase_upscale(); // generic0 -> rt_Upscaled through the backend, then the depth upscale
    void phase_upscale_identity(); // the identity backend: a bilinear stretch into rt_Upscaled
    void phase_depth_upscale(); // the render-size scene depth into the display-size base depth
    // Motion vectors after the forward pass (r4_rendertarget_phase_sky_water_velocity.cpp): the
    // sky pixels, then the water surface over them. The forward pass consumes its draw lists,
    // so the water is collected before it.
    void phase_sky_velocity();
    void phase_water_velocity_collect();
    void phase_water_velocity();
    // What the passes inside the scene leave bound for whatever renders next: the back buffer and
    // its depth - or the scene depth alone while an upscaler runs (the sizes differ then).
    void u_setrt_scene_base(CBackend& cmd_list);

    // One ripple step: the real-space pass, then the spectral dispatches.
    void phase_water_ripple_step(CBackend& cmd_list, const struct DaRippleStep& step, int index);
    // Variable rate shading
    DaVrsTargets* m_da_vrs{};
    // Ray tracing
    DaRtTargets* m_da_rt{};
    // The combine's own resources the ray tracing passes draw with (the AO slot's GTAO targets and
    // filter, the fullscreen quad, the puddle pass): r4_rendertarget_phase_rt.cpp.
    friend struct DaRtAccess;

    u32 get_width(CBackend& cmd_list) { return dwWidth[cmd_list.context_id]; }
    u32 get_height(CBackend& cmd_list) { return dwHeight[cmd_list.context_id]; }

    void set_blur(float f) { param_blur = f; }
    void set_gray(float f) { param_gray = f; }
    void set_duality_h(float f) { param_duality_h = _abs(f); }
    void set_duality_v(float f) { param_duality_v = _abs(f); }
    void set_noise(float f) { param_noise = f; }
    void set_noise_scale(float f) { param_noise_scale = f; }
    void set_noise_fps(float f) { param_noise_fps = _abs(f) + EPS_S; }
    void set_color_base(u32 f) { param_color_base = f; }
    void set_color_gray(u32 f) { param_color_gray = f; }
    void set_color_add(const Fvector& f) { param_color_add = f; }
    void set_cm_imfluence(float f) { param_color_map_influence = f; }
    void set_cm_interpolate(float f) { param_color_map_interpolate = f; }
    void set_cm_textures(const shared_str& tex0, const shared_str& tex1)
    {
        color_map_manager.SetTextures(tex0, tex1);
    }

    //	Need to reset stencil only when marker overflows.
    //	Don't clear when render for the first time
    void reset_light_marker(CBackend& cmd_list, bool bResetStencil = false);
    void increment_light_marker(CBackend& cmd_list);

#ifdef DEBUG
    void dbg_addline(const Fvector& P0, const Fvector& P1, u32 c)
    {
        dbg_lines.emplace_back(dbg_line_t{ P0, P1, c });
    }

    void dbg_addbox(const Fbox& box, const u32& color)
    {
        Fvector c, r;
        box.getcenter(c);
        box.getradius(r);
        dbg_addbox(c, r.x, r.y, r.z, color);
    }

    void dbg_addbox(const Fvector& c, float rx, float ry, float rz, u32 color)
    {
        Fvector p1, p2, p3, p4, p5, p6, p7, p8;

        p1.set(c.x + rx, c.y + ry, c.z + rz);
        p2.set(c.x + rx, c.y - ry, c.z + rz);
        p3.set(c.x - rx, c.y - ry, c.z + rz);
        p4.set(c.x - rx, c.y + ry, c.z + rz);

        p5.set(c.x + rx, c.y + ry, c.z - rz);
        p6.set(c.x + rx, c.y - ry, c.z - rz);
        p7.set(c.x - rx, c.y - ry, c.z - rz);
        p8.set(c.x - rx, c.y + ry, c.z - rz);

        dbg_addline(p1, p2, color);
        dbg_addline(p2, p3, color);
        dbg_addline(p3, p4, color);
        dbg_addline(p4, p1, color);

        dbg_addline(p5, p6, color);
        dbg_addline(p6, p7, color);
        dbg_addline(p7, p8, color);
        dbg_addline(p8, p5, color);

        dbg_addline(p1, p5, color);
        dbg_addline(p2, p6, color);
        dbg_addline(p3, p7, color);
        dbg_addline(p4, p8, color);
    }
    void dbg_addplane(Fplane& P0, u32 /*c*/) { dbg_planes.emplace_back(P0); }
#else
    void dbg_addline(Fvector& /*P0*/, Fvector& /*P1*/, u32 /*c*/) {}
    void dbg_addplane(Fplane& /*P0*/, u32 /*c*/) {}
#endif
};
} // namespace xray::render
