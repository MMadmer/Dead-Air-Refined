#include "stdafx.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/Environment.h"

#include "da_vrs.h"
#include "Layers/Vulkan/Render/da_temporal.h"

namespace xray::render
{
//////////////////////////////////////////////////////////////////////////
// tables to calculate view-frustum bounds in world space
// note: D3D uses [0..1] range for Z
namespace accum_direct
{
static Fvector3 corners[8] =
{
    { -1, -1, 0.7f }, { -1, -1, +1   },
    { -1, +1, +1   }, { -1, +1, 0.7f },
    { +1, +1, +1   }, { +1, +1, 0.7f },
    { +1, -1, +1   }, { +1, -1, 0.7f }
};

static u16 facetable[16][3] =
{
    { 3, 2, 1 },
    { 3, 1, 0 },
    { 7, 6, 5 },
    { 5, 6, 4 },
    { 3, 5, 2 },
    { 4, 2, 5 },
    { 1, 6, 7 },
    { 7, 0, 1 },

    { 5, 3, 0 },
    { 7, 5, 0 },

    { 1, 4, 6 },
    { 2, 4, 1 },
};
} // namespace accum_direct

// The far-shadow distance fade (r__sun_shadow_fade). Read by accum_sun_far.ps only; for
// near/middle the constant silently goes nowhere.
// The cloud-shadow projection: view space -> the cloud field's UV, looking along the sun with
// the wind heading as "up", shifted downwind by the cloud-level travel the wind service
// accumulates. One builder for every sun pass, so the cascades, the far pass and the
// volumetric shafts cannot disagree about where the clouds are.
static Fmatrix da_cloud_shadow_xform(const Fvector& /*sun_direction*/)
{
    // The shader walks the receiver up the sun ray to the deck plane itself (da_clouds.h),
    // so all it needs from here is view space -> world space. The sun direction and the
    // deck's drift reach it through the global constants.
    return Device.mInvView;
}

static void da_set_sun_shadow_consts(CBackend& cmd_list, u32 /*sub_phase*/)
{
    cmd_list.set_c("da_sun_far_fade", 0.75f * ps_r__sun_shadow_fade, ps_r__sun_shadow_fade, 0.f, 0.f);
}

// The seams between the cascades (r3\da_sun_seam.h): over the outer band of the near and the middle map the light goes
// over into the next map's. Every cascade is rendered before any is accumulated: the pass that hands over draws its
// share of the band after its own pixels and leaves the band unmarked in the stencil, the next one adds the rest.
struct SunSeam
{
    bool on{}; // the frame has seams
    bool band{}; // this draw is the band's alone
};

static void da_set_sun_blend(CBackend& cmd_list, u32 sub_phase, const SunSeam& seam, const Fmatrix& texel_adjust)
{
    const bool next = seam.on && sub_phase != SE_SUN_FAR, prev = seam.on && sub_phase != SE_SUN_NEAR;
    const auto map = [&](pcstr name, u32 cascade) {
        Fmatrix xf, m;
        xf.mul(texel_adjust, RImplementation.r_sun.m_sun_cascades[cascade].xform);
        m.mul(xf, Device.mInvView);
        cmd_list.set_c(name, m);
    };
    if (next)
        map("m_shadow_next", sub_phase == SE_SUN_NEAR ? 1 : 2);
    if (prev)
        map("m_shadow_prev", sub_phase == SE_SUN_FAR ? 1 : 0);
    cmd_list.set_c("da_sun_blend", ps_r__sun_cascade_blend, seam.band ? 1.f : 0.f, next ? 1.f : 0.f, prev ? 1.f : 0.f);
}

bool CRenderTarget::gvk_sun_early() const
{
    return s_gvk_sun && rt_gvk_sun_mm && rt_gvk_sun_tile;
}

// The exact early-out of the sun's filter (shadow.h gvk_sun_uniform): the depth range of every 8x8 block of the
// cascade's map, then the range over the 3x3 blocks round each block, into the cascade's rows of rt_gvk_sun_mm.
void CRenderTarget::gvk_sun_minmax(CBackend& cmd_list, u32 cascade)
{
    PIX_EVENT_CTX(cmd_list, gvk_sun_minmax);
    m_gvk_sun_built[cascade] = true;
    const u32 blocks = rt_gvk_sun_tile->dwWidth;
    rt_smap_depth->set_slice_read(cascade);

    // da_fullscreen's quad: xy the clip-space corner, zw the texture coordinate.
    u32 offset;
    FVF::TL* pv = (FVF::TL*)RImplementation.Vertex.Lock(4, g_combine->vb_stride, offset);
    pv++->set(-1.f, 1.f, 0.f, 1.f, 0u, 0.f, 0.f);
    pv++->set(-1.f, -1.f, 0.f, 0.f, 0u, 0.f, 0.f);
    pv++->set(1.f, 1.f, 1.f, 1.f, 0u, 0.f, 0.f);
    pv->set(1.f, -1.f, 1.f, 0.f, 0u, 0.f, 0.f);
    RImplementation.Vertex.Unlock(4, g_combine->vb_stride);

    cmd_list.set_pass_targets(rt_gvk_sun_tile, nullptr, nullptr, nullptr);
    cmd_list.set_Geometry(g_combine);
    cmd_list.set_Element(s_gvk_sun->E[2]);
    cmd_list.set_CullMode(CULL_NONE);
    cmd_list.set_Stencil(FALSE);
    cmd_list.set_Z(FALSE);
    cmd_list.set_ZFunc(gvk::CMP_ALWAYS);
    cmd_list.set_ColorWriteEnable();
    cmd_list.set_c("gvk_sun_mm", 0.f, float(blocks), 0.f, float(RImplementation.o.smapsize));
    cmd_list.Render(gvk::PT_TRIANGLELIST, offset, 0, 4, 0, 2);

    cmd_list.set_pass_targets(rt_gvk_sun_mm, nullptr, nullptr, nullptr);
    cmd_list.SetViewport({0u, cascade * blocks, blocks, blocks, 0.f, 1.f});
    cmd_list.set_Element(s_gvk_sun->E[3]);
    cmd_list.set_CullMode(CULL_NONE);
    cmd_list.set_Stencil(FALSE);
    cmd_list.set_Z(FALSE);
    cmd_list.set_ZFunc(gvk::CMP_ALWAYS);
    cmd_list.set_ColorWriteEnable();
    cmd_list.set_c("gvk_sun_mm", float(cascade * blocks), float(blocks), 0.f, 0.f);
    cmd_list.Render(gvk::PT_TRIANGLELIST, offset, 0, 4, 0, 2);
}

void CRenderTarget::accum_direct_cascade(CBackend& cmd_list, u32 sub_phase, Fmatrix& xform, Fmatrix& xform_prev, float fBias)
{
    phase_accumulator(cmd_list);

    //	choose correct element for the sun shader
    u32 uiElementIndex = sub_phase;
    // The early-out's elements (r2_rendertarget.cpp, CBlender_gvk_sun): the same passes over accum_sun_all*.ps.
    const bool gvk = gvk_sun_early();
    const u32 gvk_element = sub_phase == SE_SUN_FAR ? 1 : 0;
    // The seam apart (CBlender_gvk_sun_split): a near or middle cascade's, while bit 7 of the stencil is free over the
    // light's marker (the sun's is the frame's first).
    const bool gvk_apart = gvk && s_gvk_sun_split && !RImplementation.o.msaa && dwLightMarkerID < 0x80;
    const bool gvk_split = gvk_apart && sub_phase != SE_SUN_FAR;
    SunSeam seam{gvk_apart && ps_r__sun_cascade_blend > 0.f};
    const bool gvk_seam = gvk_split && seam.on;

    //	TODO: Remove half pixe offset
    // *** assume accumulator setted up ***
    light* fuckingsun = (light*)RImplementation.Lights.sun._get();

    // Common calc for quad-rendering
    u32 Offset;
    u32 C = color_rgba(255, 255, 255, 255);
    float _w = float(Device.dwRenderWidth);
    float _h = float(Device.dwRenderHeight);
    Fvector2 p0, p1;
    p0.set(.5f / _w, .5f / _h);
    p1.set((_w + .5f) / _w, (_h + .5f) / _h);
    float d_Z = EPS_S, d_W = 1.f;

    // Common constants (light-related)
    Fvector L_dir, L_clr;
    float L_spec;
    L_clr.set(fuckingsun->color.r, fuckingsun->color.g, fuckingsun->color.b);
    L_spec = u_diffuse2s(L_clr);
    Device.mView.transform_dir(L_dir, fuckingsun->direction);
    L_dir.normalize();

    // Perform masking (only once - on the first/near phase)
    cmd_list.set_CullMode(CULL_NONE);
    if (SE_SUN_NEAR == sub_phase)
    {
        PIX_EVENT_CTX(cmd_list, Masking);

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
        cmd_list.set_Geometry(g_combine);

        // setup
        float intensity = 0.3f * fuckingsun->color.r + 0.48f * fuckingsun->color.g + 0.22f * fuckingsun->color.b;
        Fvector dir = L_dir;
        dir.normalize().mul(-_sqrt(intensity + EPS));
        cmd_list.set_Element(s_accum_mask->E[SE_MASK_DIRECT]); // masker
        cmd_list.set_c("Ldynamic_dir", dir.x, dir.y, dir.z, 0.f);

        if (!RImplementation.o.msaa)
        {
            cmd_list.set_Stencil(TRUE, gvk::CMP_LESSEQUAL, dwLightMarkerID, 0x01, 0xff,
                gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_REPLACE, gvk::LEGACY_STENCILOP_KEEP);
            cmd_list.Render(gvk::PT_TRIANGLELIST, Offset, 0, 4, 0, 2);
        }
        else
        {
            // per pixel rendering // checked Holger
            cmd_list.set_Stencil(TRUE, gvk::CMP_EQUAL, dwLightMarkerID, 0x81, 0x7f,
                gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_REPLACE, gvk::LEGACY_STENCILOP_KEEP);
            cmd_list.Render(gvk::PT_TRIANGLELIST, Offset, 0, 4, 0, 2);

            // per sample rendering
            cmd_list.set_Element(s_accum_mask_msaa[0]->E[SE_MASK_DIRECT]); // masker
            cmd_list.set_CullMode(CULL_NONE);
            cmd_list.set_Stencil(TRUE, gvk::CMP_EQUAL, dwLightMarkerID | 0x80, 0x81, 0x7f,
                gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_REPLACE, gvk::LEGACY_STENCILOP_KEEP);
            cmd_list.Render(gvk::PT_TRIANGLELIST, Offset, 0, 4, 0, 2);
            cmd_list.set_Stencil(TRUE, gvk::CMP_LESSEQUAL, dwLightMarkerID, 0x01, 0xff,
                    gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_REPLACE, gvk::LEGACY_STENCILOP_KEEP);
        }
    }

    // recalculate d_Z, to perform depth-clipping
    Fvector center_pt;
    center_pt.mad(Device.vCameraPosition, Device.vCameraDirection, ps_r2_sun_near);
    Device.mFullTransform.transform(center_pt);
    d_Z = center_pt.z;

    PIX_EVENT_CTX(cmd_list, Perform_lighting);

    // Perform lighting
    {
        phase_accumulator(cmd_list);
        cmd_list.set_CullMode(CULL_CCW);
        cmd_list.set_ColorWriteEnable();

        float fRange = (SE_SUN_NEAR == sub_phase) ? ps_r2_sun_depth_near_scale : ps_r2_sun_depth_far_scale;
        Fmatrix m_TexelAdjust =
        {
            0.5f, 0.0f, 0.0f, 0.0f,
            0.0f, -0.5f, 0.0f, 0.0f,
            0.0f, 0.0f, fRange, 0.0f,
            0.5f, 0.5f, fBias, 1.0f
        };

        // compute xforms

        // shadow xform
        Fmatrix m_shadow;
        {
            Fmatrix xf_project;
            xf_project.mul(m_TexelAdjust, fuckingsun->X.D[sub_phase].combine);
            m_shadow.mul(xf_project, Device.mInvView);

            // tsm-bias
            if (SE_SUN_FAR == sub_phase)
            {
                Fvector bias;
                bias.mul(L_dir, ps_r2_sun_tsm_bias);
                Fmatrix bias_t;
                bias_t.translate(bias);
                m_shadow.mulB_44(bias_t);
            }
        }
        froxels_note_cascade(sub_phase, m_shadow);

        // clouds xform - one builder for every sun pass (see da_cloud_shadow_xform)
        const Fmatrix m_clouds_shadow = da_cloud_shadow_xform(fuckingsun->direction);

        // Compute textgen texture for pixel shader, for possitions texture.
        Fmatrix m_Texgen;
        m_Texgen.identity();
        cmd_list.xforms.set_W(m_Texgen);
        cmd_list.xforms.set_V(Device.mView);
        cmd_list.xforms.set_P(da_jitter_project(Device.mProject));
        u_compute_texgen_screen(cmd_list, m_Texgen);

        // Make jitter texture
        Fvector2 j0, j1;
        float scale_X = float(Device.dwRenderWidth) / float(TEX_jitter);
        float offset = (.5f / float(TEX_jitter));
        j0.set(offset, offset);
        j1.set(scale_X, scale_X).add(offset);

        // Fill vertex buffer
        constexpr u32 st_vertices = u32(std::size(accum_direct::corners));
        constexpr u32 st_primitives = u32(std::size(accum_direct::facetable));

        u32  i_offset;
        u16* pib = RImplementation.Index.Lock(sizeof(accum_direct::facetable) / sizeof(u16), i_offset);
        CopyMemory(pib, &accum_direct::facetable, sizeof(accum_direct::facetable));
        RImplementation.Index.Unlock(sizeof(accum_direct::facetable) / sizeof(u16));

        // corners
        constexpr u32 ver_count = sizeof(accum_direct::corners) / sizeof(Fvector3);
        Fvector4* pv = (Fvector4*)RImplementation.Vertex.Lock(ver_count, g_combine_cuboid.stride(), Offset);

        Fmatrix inv_XDcombine;
        if (/*ps_r2_ls_flags_ext.is(R2FLAGEXT_SUN_ZCULLING) &&*/ sub_phase == SE_SUN_FAR)
            inv_XDcombine.invert(xform_prev);
        else
            inv_XDcombine.invert(xform);

        for (u32 i = 0; i < ver_count; ++i)
        {
            Fvector3 tmp_vec;
            inv_XDcombine.transform(tmp_vec, accum_direct::corners[i]);
            pv->set(tmp_vec.x, tmp_vec.y, tmp_vec.z, 1);
            pv++;
        }
        RImplementation.Vertex.Unlock(ver_count, g_combine_cuboid.stride());
        cmd_list.set_Geometry(g_combine_cuboid);

        // setup
        // An element of the pass and its constants (the seam apart draws two).
        const auto bind = [&](ref_selement& element)
        {
            cmd_list.set_Element(element);
            // STRICTLY after set_Element - see da_set_sun_shadow_consts.
            da_set_sun_shadow_consts(cmd_list, sub_phase);
            if (gvk)
            {
                const u32 blocks = rt_gvk_sun_tile->dwWidth;
                cmd_list.set_c("gvk_sun_mm", float(sub_phase * blocks), float(blocks), 0.f, 0.f);
            }
            cmd_list.set_c("m_texgen", m_Texgen);
            cmd_list.set_c("Ldynamic_dir", L_dir.x, L_dir.y, L_dir.z, 0.f);
            {
                // Cascade diagnostic (r__dbg_sun_cascades): near=R, middle=G, far=B - the sun
                // light of each cascade is tinted so a visible wedge lands on a colour border.
                float tr = 1.f, tg = 1.f, tb = 1.f;
                if (ps_r__dbg_sun_cascades)
                {
                    tr = (SE_SUN_NEAR == sub_phase) ? 1.4f : 0.25f;
                    tg = (SE_SUN_MIDDLE == sub_phase) ? 1.4f : 0.25f;
                    tb = (SE_SUN_NEAR != sub_phase && SE_SUN_MIDDLE != sub_phase) ? 1.4f : 0.25f;
                }
                cmd_list.set_c("Ldynamic_color", L_clr.x * tr, L_clr.y * tg, L_clr.z * tb, L_spec);
            }
            cmd_list.set_c("m_shadow", m_shadow);
            cmd_list.set_c("m_sunmask", m_clouds_shadow);
            da_set_sun_blend(cmd_list, sub_phase, seam, m_TexelAdjust);

            // Pass view vector projected in shadow space to far pixel shader
            // Needed for shadow fading.
            if (sub_phase == SE_SUN_FAR)
            {
                Fvector3 view_viewspace;
                view_viewspace.set(0, 0, 1);

                m_shadow.transform_dir(view_viewspace);
                Fvector4 view_projlightspace;
                view_projlightspace.set(view_viewspace.x, view_viewspace.y, 0, 0);
                view_projlightspace.normalize();

                cmd_list.set_c("view_shadow_proj", view_projlightspace);
            }
        };
        // (Without a seam the pass has no discard to take apart: the light's element alone, under its early tests.)
        bind(gvk_seam ? s_gvk_sun_split->E[1] :
            (gvk_split ? s_gvk_sun_split->E[0] : (gvk ? s_gvk_sun->E[gvk_element] : s_accum_direct->E[uiElementIndex])));

        // Enable Z function only for near and middle cascades, the far one is restricted by only stencil.
        if ((SE_SUN_NEAR == sub_phase || SE_SUN_MIDDLE == sub_phase))
            cmd_list.set_ZFunc(gvk::CMP_GREATEREQUAL);
        else if (!ps_r2_ls_flags_ext.is(R2FLAGEXT_SUN_ZCULLING))
            cmd_list.set_ZFunc(gvk::CMP_ALWAYS);
        else
            cmd_list.set_ZFunc(gvk::CMP_LESS);

        u32 st_mask = 0xFE;
        gvk::LegacyStencilOp st_pass = gvk::LEGACY_STENCILOP_ZERO;

        if (sub_phase == SE_SUN_FAR)
        {
            st_mask = 0x00;
            st_pass = gvk::LEGACY_STENCILOP_KEEP;
        }

        // setup stencil
        if (!RImplementation.o.msaa)
        {
            da_vrs_scope vrs(cmd_list, VrsPass::SunLight);
            if (gvk_seam)
            {
                // The seam's pass: the pixels the cascade keeps take bit 7 over the marker, the ones it leaves to the
                // next cascade stay at the bare marker, as the single pass's discard left them.
                cmd_list.set_ColorWriteEnable(0);
                cmd_list.set_Stencil(TRUE, gvk::CMP_LESSEQUAL, dwLightMarkerID | 0x80, 0x7f, 0x80, gvk::LEGACY_STENCILOP_KEEP,
                    gvk::LEGACY_STENCILOP_REPLACE, gvk::LEGACY_STENCILOP_KEEP);
                cmd_list.Render(gvk::PT_TRIANGLELIST, Offset, 0, st_vertices, 0, st_primitives);
                // The light of the marked pixels alone; they return to the geometry's bit, as the single pass leaves them.
                bind(s_gvk_sun_split->E[0]);
                cmd_list.set_ZFunc(gvk::CMP_GREATEREQUAL);
                cmd_list.set_ColorWriteEnable();
                cmd_list.set_Stencil(TRUE, gvk::CMP_EQUAL, dwLightMarkerID | 0x80, 0xff, st_mask, gvk::LEGACY_STENCILOP_KEEP,
                    st_pass, gvk::LEGACY_STENCILOP_KEEP);
                cmd_list.Render(gvk::PT_TRIANGLELIST, Offset, 0, st_vertices, 0, st_primitives);
                // The band's share of this map: what is left at the bare marker inside it, and stays so for the next one.
                seam.band = true;
                bind(s_gvk_sun_split->E[0]);
                cmd_list.set_ZFunc(gvk::CMP_GREATEREQUAL);
                cmd_list.set_ColorWriteEnable();
                cmd_list.set_Stencil(TRUE, gvk::CMP_LESSEQUAL, dwLightMarkerID, 0xff, 0x00);
                cmd_list.Render(gvk::PT_TRIANGLELIST, Offset, 0, st_vertices, 0, st_primitives);
            }
            else
            {
                cmd_list.set_Stencil(TRUE, gvk::CMP_LESSEQUAL, dwLightMarkerID, 0xff, st_mask,
                    gvk::LEGACY_STENCILOP_KEEP, st_pass, gvk::LEGACY_STENCILOP_KEEP);
                cmd_list.Render(gvk::PT_TRIANGLELIST, Offset, 0, st_vertices, 0, st_primitives);
            }
        }
        else
        {
            // per pixel
            // cmd_list.set_Stencil	(TRUE,gvk::CMP_EQUAL,dwLightMarkerID,0xff,0x00);
            cmd_list.set_Stencil(TRUE, gvk::CMP_EQUAL, dwLightMarkerID, 0xff, st_mask,
                gvk::LEGACY_STENCILOP_KEEP, st_pass, gvk::LEGACY_STENCILOP_KEEP);
            cmd_list.Render(gvk::PT_TRIANGLELIST, Offset, 0, st_vertices, 0, st_primitives);

            // per sample
            cmd_list.set_Element(s_accum_direct_msaa[0]->E[uiElementIndex]);

            if ((SE_SUN_NEAR == sub_phase || SE_SUN_MIDDLE == sub_phase))
                cmd_list.set_ZFunc(gvk::CMP_GREATEREQUAL);
            else if (!ps_r2_ls_flags_ext.is(R2FLAGEXT_SUN_ZCULLING))
                cmd_list.set_ZFunc(gvk::CMP_ALWAYS);
            else
                cmd_list.set_ZFunc(gvk::CMP_LESS);

            cmd_list.set_Stencil(TRUE, gvk::CMP_EQUAL, dwLightMarkerID | 0x80, 0xff, st_mask,
                gvk::LEGACY_STENCILOP_KEEP, st_pass, gvk::LEGACY_STENCILOP_KEEP);
            cmd_list.set_CullMode(CULL_NONE);
            cmd_list.Render(gvk::PT_TRIANGLELIST, Offset, 0, st_vertices, 0, st_primitives);
            cmd_list.set_Stencil(TRUE, gvk::CMP_LESSEQUAL, dwLightMarkerID, 0xff, 0x00);
        }

        // The sunlit air, once every cascade is in its slice (r4_rendertarget_phase_froxels.cpp).
        if (sub_phase == SE_SUN_FAR)
        {
            da_vrs_scope vrs(cmd_list, VrsPass::SunVolumetric);
            phase_froxels(cmd_list);
        }
    }
}

void CRenderTarget::accum_direct_blend(CBackend& cmd_list)
{
    PIX_EVENT_CTX(cmd_list, accum_direct_blend);
    increment_light_marker(cmd_list);
}
} // namespace xray::render
