#include "stdafx.h"
#include "Layers/Vulkan/Render/du_cone.h"

#include "Layers/Vulkan/Deferred/da_vrs.h"

namespace xray::render::RENDER_NAMESPACE
{
// extern Fvector du_cone_vertices[DU_CONE_NUMVERTEX];


void CRenderTarget::accum_volumetric(CBackend& cmd_list, light* L)
{
    // if (L->flags.type != IRender_Light::SPOT) return;
    if (!L->flags.bVolumetric)
        return;

    phase_vol_accumulator(cmd_list);

    ref_shader shader = L->flags.bShadow ? L->s_volumetric : L->s_volumetric_unshadowed;
    if (!shader)
        shader = L->flags.bShadow ? s_accum_volume : s_accum_volume_unshadowed;

    // *** assume accumulator setted up ***
    // *****************************	Mask by stencil		*************************************
    {
        // setup xform
        L->xform_calc();
        cmd_list.set_xform_world(L->m_xform);
        cmd_list.set_xform_view(Device.mView);
        cmd_list.set_xform_project(da_jitter_project(Device.mProject));
        enable_scissor(L);

        // enable_dbt_bounds				(L);
    }

    cmd_list.set_ColorWriteEnable();
    cmd_list.set_CullMode(CULL_NONE); // back

    // 2D texgens
    Fmatrix m_Texgen;
    u_compute_texgen_screen(cmd_list, m_Texgen);
    Fmatrix m_Texgen_J;
    u_compute_texgen_jitter(cmd_list, m_Texgen_J);

    // Shadow xform (+texture adjustment matrix)
    Fmatrix m_Shadow, m_Lmap;
    Fmatrix mFrustumSrc;
    CFrustum ClipFrustum;
    {
        const float smapSize = float(RImplementation.o.smapsize);
        const float texelOffset = .5f / smapSize;
        const float depthRange = ps_r2_ls_depth_scale;
        const float depthBias = ps_r2_ls_depth_bias;
        const auto makeTexelAdjust = [&](float viewDim, float viewX, float viewY)
        {
            return Fmatrix{
                viewDim / 2.f, 0.f, 0.f, 0.f,
                0.f, -viewDim / 2.f, 0.f, 0.f,
                0.f, 0.f, depthRange, 0.f,
                viewDim / 2.f + viewX + texelOffset,
                viewDim / 2.f + viewY + texelOffset,
                depthBias, 1.f
            };
        };

        const Fmatrix xfView = L->X.S.view;
        Fmatrix xf_project;
        const Fmatrix lmapAdjust = makeTexelAdjust(1.f, 0.f, 0.f);
        xf_project.mul(lmapAdjust, L->X.S.project);
        m_Lmap.mul(xfView, Device.mInvView);
        m_Lmap.mulA_44(xf_project);

        if (L->flags.bShadow)
        {
            const float viewDim = float(L->X.S.size - 2) / smapSize;
            const float viewX = float(L->X.S.posX + 1) / smapSize;
            const float viewY = float(L->X.S.posY + 1) / smapSize;
            const Fmatrix shadowAdjust = makeTexelAdjust(viewDim, viewX, viewY);
            xf_project.mul(shadowAdjust, L->X.S.project);
            m_Shadow.mul(xfView, Device.mInvView);
            m_Shadow.mulA_44(xf_project);
        }
        else
            m_Shadow = m_Lmap;

        // Compute light frustum in world space
        mFrustumSrc.mul(L->X.S.project, xfView);
        ClipFrustum.CreateFromMatrix(mFrustumSrc, FRUSTUM_P_ALL);
        //	Adjust frustum far plane
        //	4 - far, 5 - near
        ClipFrustum.planes[4].d -= (ClipFrustum.planes[4].d + ClipFrustum.planes[5].d) * (1 - L->m_volumetric_distance);
    }

    //	Calculate camera space AABB
    // xform BB
    /*
    Fbox	BB;
    Fvector	rr; rr.set(L->spatial.sphere.R,L->spatial.sphere.R,L->spatial.sphere.R);
    BB.setb	(L->spatial.sphere.P, rr);

    Fbox	bbp; bbp.invalidate();
    for (u32 i=0; i<8; i++)		{
        Fvector		pt;
        BB.getpoint	(i,pt);
        //Device.mFullTransform.transform	(pt);
        Device.mFullTransform.transform	(mView);
        bbp.modify	(pt);
    }
    */

    //	Calculate camera space AABB
    //	Adjust AABB according to the adjusted distance for the light volume
    Fbox aabb;

    // float	scaledRadius = L->spatial.sphere.R * (1+L->m_volumetric_distance)*0.5f;
    float scaledRadius = L->spatial.sphere.R * L->m_volumetric_distance;
    Fvector rr = Fvector().set(scaledRadius, scaledRadius, scaledRadius);
    Fvector pt = L->spatial.sphere.P;
    pt.sub(L->position);
    pt.mul(L->m_volumetric_distance);
    pt.add(L->position);
    //	Don't adjust AABB
    // float	scaledRadius = L->spatial.sphere.R;
    // Fvector	rr = Fvector().set(scaledRadius,scaledRadius,scaledRadius);
    // Fvector pt = L->spatial.sphere.P;
    Device.mView.transform(pt);
    aabb.setb(pt, rr);
    /*
        //	Calculate presise AABB assuming we are drawing for the spot light
        {
            aabb.invalidate();
            Fmatrix	transform;
            transform.mul( Device.mView, L->m_xform);
            for (u32 i=0; i<DU_CONE_NUMVERTEX; ++i)
            {
                Fvector		pt = du_cone_vertices[i];
                transform.transform(pt);
                aabb.modify(pt);
            }
        }
    */
    // Common constants
    float fQuality = L->m_volumetric_quality;
    int iNumSlises = int(float(VOLUMETRIC_SLICES) * fQuality);
    //			min 10 surfaces
    iNumSlises = _max(10, iNumSlises);
    //	Adjust slice intensity
    fQuality = float(iNumSlises) / float(VOLUMETRIC_SLICES);
    Fvector L_dir, L_clr, L_pos;
    float L_spec;
    L_clr.set(L->color.r, L->color.g, L->color.b);
    L_clr.mul(L->m_volumetric_intensity);
    L_clr.mul(L->m_volumetric_distance);
    L_clr.mul(1 / fQuality);
    L_clr.mul(L->get_LOD());
    L_spec = u_diffuse2s(L_clr);
    Device.mView.transform_tiny(L_pos, L->position);
    Device.mView.transform_dir(L_dir, L->direction);
    L_dir.normalize();

    // Draw volume with projective texgen
    {
        /*
        // Select shader
        u32		_id					= 0;
        if (L->flags.bShadow)		{
            bool	bFullSize			= (L->X.S.size == RImplementation.o.smapsize);
            if (L->X.S.transluent)	_id	= SE_L_TRANSLUENT;
            else if		(bFullSize)	_id	= SE_L_FULLSIZE;
            else					_id	= SE_L_NORMAL;
        } else {
            _id						= SE_L_UNSHADOWED;
            m_Shadow				= m_Lmap;
        }
        cmd_list.set_Element			(shader->E[ _id ]	);
        */

        cmd_list.set_Element(shader->E[0]);

        // Constants
        float att_R = L->m_volumetric_distance * L->range * .95f;
        float att_factor = 1.f / (att_R * att_R);
        cmd_list.set_c("Ldynamic_pos", L_pos.x, L_pos.y, L_pos.z, att_factor);
        cmd_list.set_c("Ldynamic_color", L_clr.x, L_clr.y, L_clr.z, L_spec);
        cmd_list.set_c("m_texgen", m_Texgen);
        cmd_list.set_c("m_texgen_J", m_Texgen_J);
        cmd_list.set_c("m_shadow", m_Shadow);
        cmd_list.set_ca("m_lmap", 0, m_Lmap._11, m_Lmap._21, m_Lmap._31, m_Lmap._41);
        cmd_list.set_ca("m_lmap", 1, m_Lmap._12, m_Lmap._22, m_Lmap._32, m_Lmap._42);
        cmd_list.set_c("vMinBounds", aabb.x1, aabb.y1, aabb.z1, 0.f);
        //	Increase camera-space aabb z size to compensate decrease of slices number
        cmd_list.set_c("vMaxBounds", aabb.x2, aabb.y2, aabb.z1 + (aabb.z2 - aabb.z1) / fQuality, 0.f);

        //	Set up user clip planes
        {
            static shared_str strFrustumClipPlane("FrustumClipPlane");
            //	TODO: Check if it's equivalent to the previouse code.
            // cmd_list.set_ClipPlanes (TRUE,ClipFrustum.planes,ClipFrustum.p_count);

            //	Transform frustum to clip space
            Fmatrix PlaneTransform;
            PlaneTransform.transpose(Device.mInvFullTransform);
            // HW.pDevice->SetRenderState(gvk::RS_CLIPPLANEENABLE, 0x3F);

            for (int i = 0; i < 6; ++i)
            {
                Fvector4& ClipPlane = *(Fvector4*)&ClipFrustum.planes[i].n.x;
                Fvector4 TransformedPlane;
                PlaneTransform.transform(TransformedPlane, ClipPlane);
                TransformedPlane.mul(-1.0f);
                cmd_list.set_ca(strFrustumClipPlane, i, TransformedPlane);
                // HW.pDevice->SetClipPlane( i, &TransformedPlane.x);
            }
            /*
            for ( int i=0; i<6; ++i)
            {
                Fvector4	TransformedPlane;
                ClipTransform.transform(TransformedPlane, UnitClipPlanes[i]);
                TransformedPlane.normalize_as_plane();
                cmd_list.set_ca(strOOBBClipPlane, i, TransformedPlane);
            }
            */

            /*
            //	Transform frustum to clip space
            Fmatrix PlaneTransform;
            PlaneTransform.transpose(Device.mInvFullTransform);
            HW.pDevice->SetRenderState(gvk::RS_CLIPPLANEENABLE, 0x3F);

            for ( int i=0; i<6; ++i)
            {
                Fvector4	&ClipPlane = *(Fvector4*)&ClipFrustum.planes[i].n.x;
                Fvector4	TransformedPlane;
                PlaneTransform.transform(TransformedPlane, ClipPlane);
                TransformedPlane.mul(-1.0f);
                HW.pDevice->SetClipPlane( i, &TransformedPlane.x);
            }
            */
        }

        /*
        float	clip[4];
        clip[0] = 1;
        clip[1] =
        clip[2] =
        clip[3] = 0;
        HW.pDevice->SetClipPlane( 0, clip);
        */

        // Fetch4 : enable
        //		if (RImplementation.o.HW_smap_FETCH4)	{
        //. we hacked the shader to force smap on S0
        //#			define FOURCC_GET4  MAKEFOURCC('G','E','T','4')
        //			HW.pDevice->SetSamplerState	( 0, gvk::SAMP_MIPMAPLODBIAS, FOURCC_GET4 );
        //		}

        cmd_list.set_ColorWriteEnable(gvk::COLORWRITEENABLE_RED | gvk::COLORWRITEENABLE_GREEN | gvk::COLORWRITEENABLE_BLUE);

        cmd_list.set_Geometry(g_accum_volumetric);
        //	Igor: no need to do it per sub-sample. Plain AA will go just fine.
        {
            da_vrs_scope vrs(cmd_list, VrsPass::LightsVolumetric);
            cmd_list.Render(gvk::PT_TRIANGLELIST, 0, 0, VOLUMETRIC_SLICES * 4, 0, VOLUMETRIC_SLICES * 2);
        }

        cmd_list.set_ColorWriteEnable();

        // Fetch4 : disable
        //		if (RImplementation.o.HW_smap_FETCH4)	{
        //. we hacked the shader to force smap on S0
        //#			define FOURCC_GET1  MAKEFOURCC('G','E','T','1')
        //			HW.pDevice->SetSamplerState	( 0, gvk::SAMP_MIPMAPLODBIAS, FOURCC_GET1 );
        //		}

        //	Restore clip planes
        cmd_list.set_ClipPlanes(FALSE, (Fmatrix*)nullptr, 0);
    }
    /*
        // blend-copy
        if (!RImplementation.o.fp16_blend)	{
            u_setrt						(rt_Accumulator,NULL,NULL,get_base_zb());
            cmd_list.set_Element			(s_accum_mask->E[SE_MASK_ACCUM_VOL]	);
            cmd_list.set_c				("m_texgen",		m_Texgen);
            cmd_list.set_c				("m_texgen_J",		m_Texgen_J	);
            draw_volume					(L);
        }
    */
    cmd_list.set_Scissor(nullptr);
}
} // namespace xray::render::RENDER_NAMESPACE
