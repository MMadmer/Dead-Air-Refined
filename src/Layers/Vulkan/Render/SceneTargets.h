// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The targets the scene is drawn into, and how a list of commands is turned to them. They are a part of the frame's
// targets, its passes among them (CRenderTarget, Deferred/r4_rendertarget.h), which makes them and sets their sizes.
#pragma once

namespace xray::render
{
class SceneTargets
{
protected:
    u32 dwWidth[R__NUM_CONTEXTS];
    u32 dwHeight[R__NUM_CONTEXTS];

public:
    // Base targets: the finished picture and the interface, in a display's codes. The swap chain's own buffer, but with an
    // HDR output half floats that go above 1, and the swap chain's buffer is rt_Output (phase_output).
    xr_vector<ref_rt> rt_Base;
    ref_rt rt_Base_Depth;

    // The G-buffer.
    ref_rt rt_Position; // 64bit: the normal's xy, the view depth, the material and the hemisphere
    ref_rt rt_Color; // 64/32bit,fat	(r,g,b,specular-gloss)	(or decompressed MET-8-8-8-8)
    // The motion vectors (shaders/r3/da_velocity.h): NDC(current) - NDC(previous), unjittered,
    // y up, RG16F at render size. MRT 2 of the G-buffer on the frames that want them.
    ref_rt rt_Velocity;
    // Upscaling (da_upscaler.h). rt_Render_Depth is the scene depth at render size: the base depth itself unless an
    // upscaler runs, then a target of its own, apart from the display-size base depth the back buffer, the flares, the
    // tracers and the UI use.
    ref_rt rt_Render_Depth;
    ref_rt rt_depth_copy; // depth as the g-buffer left it, readable during light accumulation

    ref_rt rt_Accumulator; // 64bit		(r,g,b,specular)
    // The scene from the sky to the output transform (da_display.h), linear light at the frame's exposure: rt_Generic_0,
    // the frame's rt_Generic and rt_SSR (docs/dead-air/OUTPUT_TRANSFORM.md).
    static constexpr gvk::LegacyFormat kSceneFormat = gvk::FMT_A16B16G16R16F;
    ref_rt rt_Generic_0; // 64bit		(r,g,b)					// post-process, intermidiate results, etc.
    ref_rt rt_Generic_1; // 32bit		(r,g,b,a)				// post-process, intermidiate results, etc.

    // The deck's transmittance between the camera and the sun, 1 = clear, read back from the cloud map: the lens flare,
    // the sun's sprite and the shafts fade with it.
    float cloud_sun_visibility{1.f};

    virtual ~SceneTargets() = default;

    gvk::RenderTargetView* get_base_rt() { return rt_Base[HW.CurrentBackBuffer]->pRT; }
    gvk::DepthStencilView* get_base_zb() { return rt_Base_Depth->pZRT[CHW::IMM_CTX_ID]; }
    // The size of what the list draws into.
    u32 get_width(CBackend& cmd_list) { return dwWidth[cmd_list.context_id]; }
    u32 get_height(CBackend& cmd_list) { return dwHeight[cmd_list.context_id]; }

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
    // What the passes inside the scene leave bound for whatever renders next: the back buffer and
    // its depth - or the scene depth alone while an upscaler runs (the sizes differ then).
    void u_setrt_scene_base(CBackend& cmd_list);
    // The same G-buffer targets and states on a parallel context that draws part of the scene
    // (its list executes inside phase_scene_begin/phase_scene_end of the immediate context).
    void phase_scene_begin_parallel(CBackend& cmd_list, bool velocity);
    // The targets of the marks (da_decals.cpp): the albedo, or the gloss and the normal, whose masks are set after each
    // draw's element.
    void phase_decals(CBackend& cmd_list, bool surface);
    void phase_decals_masks(CBackend& cmd_list);
    // The depth the G-buffer left, copied into $user$depth_copy.
    void copy_depth(CBackend& cmd_list);
};
} // namespace xray::render
