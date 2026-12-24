#include "stdafx.h"

#include "xrEngine/env/EnvironmentFrame.h"

namespace xray::render
{
extern int da_wet_detail();

void CRenderTarget::draw_rain(CBackend& cmd_list, light& RainSetup)
{
    const float fRainFactor = env::frame().weather.wetness;

    // Common calc for quad-rendering
    u32 Offset;
    u32 C = color_rgba(255, 255, 255, 255);
    float d_Z = EPS_S, d_W = 1.f;

    // Common constants (light-related)
    Fvector L_dir;
    Device.mView.transform_dir(L_dir, RainSetup.direction);
    L_dir.normalize();

    Fvector W_dirX;
    Device.mView.transform_dir(W_dirX, Fvector().set(1.0f, 0.0f, 0.0f));
    W_dirX.normalize();

    Fvector W_dirZ;
    Device.mView.transform_dir(W_dirZ, Fvector().set(0.0f, 0.0f, 1.0f));
    W_dirZ.normalize();

    // recalculate d_Z, to perform depth-clipping
    // The pixel shader fades to zero at RainFallof.y now (the 5/20 hardcode is gone), so the
    // hardware clip follows the console value directly.
    const float fRainFar = ps_r3_dyn_wet_surf_far;

    Fvector center_pt;
    center_pt.mad(Device.vCameraPosition, Device.vCameraDirection, fRainFar);
    Device.mFullTransform.transform(center_pt);
    d_Z = center_pt.z;

    // Perform lighting
    {

        // texture adjustment matrix
        // float			fRange				= (SE_SUN_NEAR==sub_phase)?ps_r2_sun_depth_near_scale:ps_r2_sun_depth_far_scale;
        float fRange = 1;
        // 0.3 m of the map's kilometre: what lies on the ground does not keep it dry.
        float fBias = -0.0003f;
        float smapsize = float(RImplementation.o.rain_smapsize);
        float fTexelOffs = (.5f / smapsize);
        float view_dimX = float(RainSetup.X.D[0].maxX - RainSetup.X.D[0].minX) / smapsize;
        float view_dimY = float(RainSetup.X.D[0].maxX - RainSetup.X.D[0].minX) / smapsize;
        float view_sx = float(RainSetup.X.D[0].minX) / smapsize;
        float view_sy = float(RainSetup.X.D[0].minY) / smapsize;
        Fmatrix m_TexelAdjust =
        {
            view_dimX / 2.f, 0.0f, 0.0f, 0.0f,
            0.0f, -view_dimY / 2.f, 0.0f, 0.0f,
            0.0f, 0.0f, fRange, 0.0f,
            view_dimX / 2.f + view_sx + fTexelOffs, view_dimY / 2.f + view_sy + fTexelOffs, fBias, 1.0f
        };

        // compute xforms

        // shadow xform
        Fmatrix m_shadow;
        {
            Fmatrix xf_project;
            xf_project.mul(m_TexelAdjust, RainSetup.X.D[0].combine);
            m_shadow.mul(xf_project, Device.mInvView);
        }

        // clouds xform
        Fmatrix m_clouds_shadow;
        {
            Fmatrix m_xform;
            Fvector normal;
            normal.setHP(1, 0);
            m_xform.identity();
            Fvector localnormal;
            m_xform.transform_dir(localnormal, normal);
            localnormal.normalize();
            m_clouds_shadow.mul(m_xform, Device.mInvView);
        }

        // Make jitter texture
        Fvector2 j0, j1;
        float scale_X = float(Device.dwRenderWidth) / float(TEX_jitter);
        float offset = (.5f / float(TEX_jitter));
        j0.set(offset, offset);
        j1.set(scale_X, scale_X).add(offset);

        // Fill vertex buffer
        FVF::TL2uv* pv = (FVF::TL2uv*)RImplementation.Vertex.Lock(3, g_combine_2UV->vb_stride, Offset);
        pv->set(-1, -1, d_Z, d_W, C, 0, 1, 0, scale_X);
        pv++;
        pv->set(-1, 3, d_Z, d_W, C, 0, -1, 0, -scale_X);
        pv++;
        pv->set(3, -1, d_Z, d_W, C, 2, 1, 2*scale_X, scale_X);
        pv++;
        RImplementation.Vertex.Unlock(3, g_combine_2UV->vb_stride);
        RCache.set_Geometry(g_combine_2UV);

        // The models that wet themselves (k_model_wet_stencil) are left out while they do.
        const u32 mask = da_wet_detail() ? 0x03 : 0x01;

        //	Use for intermediate results
        //	Patch normal
        u_setrt(cmd_list, rt_Accumulator, nullptr, nullptr, rt_MSAADepth);

        cmd_list.set_Element(s_rain->E[1]);
        cmd_list.set_c("Ldynamic_dir", L_dir.x, L_dir.y, L_dir.z, 0.f);
        cmd_list.set_c("WorldX", W_dirX.x, W_dirX.y, W_dirX.z, 0.f);
        cmd_list.set_c("WorldZ", W_dirZ.x, W_dirZ.y, W_dirZ.z, 0.f);
        cmd_list.set_c("m_shadow", m_shadow);
        cmd_list.set_c("m_sunmask", m_clouds_shadow);
        cmd_list.set_c("RainDensity", fRainFactor, 0.f, 0.f, 0.f);
        cmd_list.set_c("RainFallof", ps_r3_dyn_wet_surf_near, ps_r3_dyn_wet_surf_far, 0.f, 0.f);
        if (!RImplementation.o.msaa)
        {
            cmd_list.set_Stencil(TRUE, gvk::CMP_EQUAL, 0x01, mask, 0);
            cmd_list.Render(gvk::PT_TRIANGLELIST, Offset, 0, 3, 0, 1);
        }
        else
        {
            // per pixel execution
            cmd_list.set_Stencil(TRUE, gvk::CMP_EQUAL, 0x01, 0x80 | mask, 0);
            cmd_list.Render(gvk::PT_TRIANGLELIST, Offset, 0, 3, 0, 1);

            // per sample
            cmd_list.set_Element(s_rain_msaa[0]->E[0]);
            cmd_list.set_c("Ldynamic_dir", L_dir.x, L_dir.y, L_dir.z, 0.f);
            cmd_list.set_c("WorldX", W_dirX.x, W_dirX.y, W_dirX.z, 0.f);
            cmd_list.set_c("WorldZ", W_dirZ.x, W_dirZ.y, W_dirZ.z, 0.f);
            cmd_list.set_c("m_shadow", m_shadow);
            cmd_list.set_c("m_sunmask", m_clouds_shadow);
            cmd_list.set_c("RainDensity", fRainFactor, 0.f, 0.f, 0.f);
            cmd_list.set_c("RainFallof", ps_r3_dyn_wet_surf_near, ps_r3_dyn_wet_surf_far, 0.f, 0.f);
            cmd_list.set_CullMode(CULL_NONE);
            cmd_list.set_Stencil(TRUE, gvk::CMP_EQUAL, 0x81, 0x80 | mask, 0);
            cmd_list.Render(gvk::PT_TRIANGLELIST, Offset, 0, 3, 0, 1);
        }

        //	Apply normal and gloss
        cmd_list.set_Element(s_rain->E[2]);

        if (!RImplementation.o.gbuffer_opt)
        {
            u_setrt(cmd_list, rt_Normal, rt_Color, nullptr, rt_MSAADepth);
        }
        else
        {
            u_setrt(cmd_list, rt_Position, rt_Color, nullptr, rt_MSAADepth);
        }

        if (!RImplementation.o.msaa)
        {
            cmd_list.set_Stencil(TRUE, gvk::CMP_EQUAL, 0x01, mask, 0);
            cmd_list.Render(gvk::PT_TRIANGLELIST, Offset, 0, 3, 0, 1);
        }
        else
        {
            // per pixel execution
            cmd_list.set_Stencil(TRUE, gvk::CMP_EQUAL, 0x01, 0x80 | mask, 0);
            cmd_list.Render(gvk::PT_TRIANGLELIST, Offset, 0, 3, 0, 1);

            // per sample
            cmd_list.set_Element(s_rain_msaa[0]->E[1]);
            cmd_list.set_Stencil(TRUE, gvk::CMP_EQUAL, 0x81, 0x80 | mask, 0);
            cmd_list.set_CullMode(CULL_NONE);
            cmd_list.Render(gvk::PT_TRIANGLELIST, Offset, 0, 3, 0, 1);
        }
    }
}
} // namespace xray::render
