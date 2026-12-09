#include "stdafx.h"

namespace xray::render::RENDER_NAMESPACE
{
// startup
void CRenderTarget::phase_scene_prepare()
{
    PIX_EVENT(phase_scene_prepare);
    // Clear depth & stencil
    // u_setrt	( Device.dwWidth,Device.dwHeight, get_base_rt(), nullptr, nullptr, get_base_zb() );
    // CHK_DX	( HW.pDevice->Clear	( 0L, NULL, gvk::LEGACY_CLEAR_ZBUFFER|gvk::LEGACY_CLEAR_STENCIL, 0x0, 1.0f, 0L) );
    //	Igor: soft particles

    const auto& env = g_pGamePersistent->Environment().CurrentEnv;
    const float fValue = env.m_fSunShaftsIntensity * g_pGamePersistent->Environment().cloud_sun_visibility;
    // if (fValue<0.0001) FlagSunShafts = 0;

    //	TODO: DX11: Check if complete clear of _ALL_ rendertargets will increase
    //	FPS. Make check for SLI configuration.
    if (RImplementation.o.advancedpp && (ps_r2_ls_flags.test(R2FLAG_SOFT_PARTICLES | R2FLAG_DOF) ||
                                            ((ps_r_sun_shafts > 0) && (fValue >= 0.0001)) || (ps_r_ssao > 0)))
    {
        //	TODO: DX11: Check if we need to set RT here.
        u_setrt(RCache, Device.dwRenderWidth, Device.dwRenderHeight, rt_Position->pRT, 0, 0, rt_MSAADepth);

        const Fcolor color{}; // black
        RCache.ClearRT(rt_Position, color);
        // RCache.ClearRT(rt_Normal, color);
        // RCache.ClearRT(rt_Color, color);
        if (!RImplementation.o.msaa)
            RCache.ClearZB(rt_Render_Depth, 1.0f, 0);
        else
        {
            RCache.ClearRT(rt_Color, color);
            RCache.ClearRT(rt_Accumulator, color);
            RCache.ClearZB(rt_MSAADepth, 1.0f, 0);
            RCache.ClearZB(get_base_zb(), 1.0f, 0);
        }
    }
    else
    {
        //	TODO: DX11: Check if we need to set RT here.
        if (!da_upscaler_active())
            u_setrt(RCache, Device.dwWidth, Device.dwHeight, get_base_rt(), 0, 0, rt_MSAADepth);
        else // the display-size back buffer cannot pair with the render-size depth
            u_setrt(RCache, Device.dwRenderWidth, Device.dwRenderHeight, nullptr, nullptr, nullptr, rt_MSAADepth);
        RCache.ClearZB(rt_MSAADepth, 1.0f, 0);
        // da_sky_velocity.ps tells the sky by position z == 0: without this clear it would keep the
        // z of whatever covered those pixels in an earlier frame.
        if (rt_Velocity && RImplementation.o.gbuffer_opt && (da_motion_vectors_active() || ps_r__motion_vectors))
            RCache.ClearRT(rt_Position, {});
    }

    // The scene's viewport: nothing between here and the first pass that sets one would give the
    // render size back after the display-size frame before (the sizes equal without an upscaler).
    if (da_upscaler_active())
        RImplementation.rmNormal(RCache);

    //	Igor: for volumetric lights
    m_bHasActiveVolumetric = false;
    //	Clear later if try to draw volumetric
}

// begin
void CRenderTarget::phase_scene_begin()
{
    // Targets, use accumulator for temporary storage
    if (!RImplementation.o.gbuffer_opt)
    {
        if (RImplementation.o.albedo_wo)
            u_setrt(RCache, rt_Position, rt_Normal, rt_Accumulator, rt_MSAADepth);
        else
            u_setrt(RCache, rt_Position, rt_Normal, rt_Color, rt_MSAADepth);
    }
    else
    {
        // MRT 2 holds the motion vectors on the frames that want them (shaders/r3/da_velocity.h).
        // Every G-buffer shader writes them; with nothing bound there the write goes nowhere.
        const bool velocity = rt_Velocity && (da_motion_vectors_active() || ps_r__motion_vectors);
        const ref_rt& albedo = RImplementation.o.albedo_wo ? rt_Accumulator : rt_Color;
        if (velocity)
        {
            u_setrt(RCache, rt_Position, albedo, rt_Velocity, rt_MSAADepth);
            // Once a frame: a split scene begins twice and its second part adds to the first.
            if (m_velocity_frame != Device.dwFrame)
            {
                RCache.ClearRT(rt_Velocity, {});
                m_velocity_frame = Device.dwFrame;
            }
        }
        else
            u_setrt(RCache, rt_Position, albedo, rt_MSAADepth);
        // Movers report their previous transforms only while the vectors are drawn.
        RCache.xforms.m_motion_pass = velocity;
        // else								u_setrt		(rt_Position,	rt_Color, rt_Normal,		rt_MSAADepth);
    }

    // Stencil - write 0x1 at pixel pos
    RCache.set_Stencil(
        TRUE, gvk::CMP_ALWAYS, 0x01, 0xff, 0x7f, gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_REPLACE, gvk::LEGACY_STENCILOP_KEEP);

    // Misc		- draw only front-faces
    //	TODO: DX11: siable two-sided stencil here
    // CHK_DX(HW.pDevice->SetRenderState	( gvk::RS_TWOSIDEDSTENCILMODE,FALSE				));
    RCache.set_CullMode(CULL_CCW);
    RCache.set_ColorWriteEnable();
}

void CRenderTarget::phase_scene_begin_parallel(CBackend& cmd_list, bool velocity)
{
    if (!RImplementation.o.gbuffer_opt)
    {
        const ref_rt& third = RImplementation.o.albedo_wo ? rt_Accumulator : rt_Color;
        u_setrt(cmd_list, rt_Position, rt_Normal, third, rt_MSAADepth);
    }
    else
    {
        // Velocity: what phase_scene_begin decided; it clears them before this list runs.
        const ref_rt& albedo = RImplementation.o.albedo_wo ? rt_Accumulator : rt_Color;
        if (velocity)
            u_setrt(cmd_list, rt_Position, albedo, rt_Velocity, rt_MSAADepth);
        else
            u_setrt(cmd_list, rt_Position, albedo, rt_MSAADepth);
        cmd_list.xforms.m_motion_pass = velocity;
    }
    RImplementation.rmNormal(cmd_list);
    cmd_list.set_Stencil(
        TRUE, gvk::CMP_ALWAYS, 0x01, 0xff, 0x7f, gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_REPLACE, gvk::LEGACY_STENCILOP_KEEP);
    cmd_list.set_CullMode(CULL_CCW);
    cmd_list.set_ColorWriteEnable();
}

void CRenderTarget::disable_aniso()
{
    // Disable ANISO
    //	TODO: DX11: disable aniso here
    // for (u32 i=0; i<HW.Caps.raster.dwStages; i++)
    //	CHK_DX(HW.pDevice->SetSamplerState( i, gvk::SAMP_MAXANISOTROPY, 1	));
}

// end
void CRenderTarget::phase_scene_end()
{
    disable_aniso();

    // The motion vectors belong to the G-buffer alone: nothing drawn after it may land in them,
    // and a target still bound reads as zeros to the passes that sample it.
    if (RCache.xforms.m_motion_pass)
    {
        RCache.set_RT(nullptr, 2);
        RCache.xforms.m_motion_pass = false;
    }

    if (!RImplementation.o.albedo_wo)
        return;

    // transfer from "rt_Accumulator" into "rt_Color"
    u_setrt(RCache, rt_Color, nullptr, nullptr, rt_MSAADepth);
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(TRUE, gvk::CMP_LESSEQUAL, 0x01, 0xff, 0x00); // stencil should be >= 1
    if (RImplementation.o.nvstencil)
        u_stencil_optimize(RCache, CRenderTarget::SO_Combine);
    RCache.set_Stencil(TRUE, gvk::CMP_LESSEQUAL, 0x01, 0xff, 0x00); // stencil should be >= 1
    RCache.set_ColorWriteEnable();

    // common calc for quad-rendering
    u32 Offset;
    u32 C = color_rgba(255, 255, 255, 255);
    float _w = float(Device.dwRenderWidth);
    float _h = float(Device.dwRenderHeight);
    Fvector2 p0, p1;
    p0.set(.5f / _w, .5f / _h);
    p1.set((_w + .5f) / _w, (_h + .5f) / _h);
    float d_Z = EPS_S, d_W = 1.f;

    // Fill vertex buffer
    FVF::TL* pv = (FVF::TL*)RImplementation.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(EPS, float(_h + EPS), d_Z, d_W, C, p0.x, p1.y);
    pv++;
    pv->set(EPS, EPS, d_Z, d_W, C, p0.x, p0.y);
    pv++;
    pv->set(float(_w + EPS), float(_h + EPS), d_Z, d_W, C, p1.x, p1.y);
    pv++;
    pv->set(float(_w + EPS), EPS, d_Z, d_W, C, p1.x, p0.y);
    pv++;
    RImplementation.Vertex.Unlock(4, g_combine->vb_stride);

    // if (stencil>=1 && aref_pass)	stencil = light_id
    RCache.set_Element(s_accum_mask->E[SE_MASK_ALBEDO]); // masker
    RCache.set_Geometry(g_combine);
    RCache.Render(gvk::PT_TRIANGLELIST, Offset, 0, 4, 0, 2);
}
} // namespace xray::render::RENDER_NAMESPACE
