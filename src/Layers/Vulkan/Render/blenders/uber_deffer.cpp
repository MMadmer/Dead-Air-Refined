#include "stdafx.h"
#include "uber_deffer.h"

namespace xray::render::RENDER_NAMESPACE
{
void fix_texture_name(pstr fn);

bool uber_deffer(CBlender_Compile& C, bool hq, LPCSTR _vspec, LPCSTR _pspec, BOOL _aref, LPCSTR _detail_replace,
    bool DO_NOT_FINISH, bool zwrite, LPCSTR mesh_ms, LPCSTR ps_define)
{
    // Uber-parse
    string256 fname, fnameA, fnameB;
    xr_strcpy(fname, C.L_textures[0].c_str()); //. andy if (strext(fname)) *strext(fname)=0;
    fix_texture_name(fname);
    ref_texture _t;
    _t.create(fname);
    bool bump = _t.bump_exist();

    // detect lmap
    bool lmap = true;
    if (C.L_textures.size() < 3)
        lmap = false;
    else
    {
        pcstr tex = C.L_textures[2].c_str();
        if (tex[0] == 'l' && tex[1] == 'm' && tex[2] == 'a' && tex[3] == 'p')
            lmap = true;
        else
            lmap = false;
    }

    string256 ps, vs, dt;
    strconcat(sizeof(vs), vs, "deffer_", _vspec, lmap ? "_lmh" : "");
    strconcat(sizeof(ps), ps, "deffer_", _pspec, lmap ? "_lmh" : "");
    xr_strcpy(dt, sizeof(dt), _detail_replace ? _detail_replace : (C.detail_texture ? C.detail_texture : ""));

    // detect detail bump
    string256 texDetailBump = {'\0'};
    string256 texDetailBumpX = {'\0'};
    bool bHasDetailBump = false;
    if (C.bDetail_Bump)
    {
        LPCSTR detail_bump_texture = RImplementation.Resources->m_textures_description.GetBumpName(dt).c_str();
        // Detect and use detail bump. c_str() of an empty shared_str is "", never null, so the
        // pointer test used to pass an empty name through, and the length VERIFYs below are gone in
        // release - leaving a texture literally named "#" and the wrong shader variant. Without a
        // bump name the material renders with details and no bump, which is what it has.
        if (detail_bump_texture && xr_strlen(detail_bump_texture) > 2)
        {
            bHasDetailBump = true;
            xr_strcpy(texDetailBump, sizeof(texDetailBump), detail_bump_texture);
            xr_strcpy(texDetailBumpX, sizeof(texDetailBumpX), detail_bump_texture);
            VERIFY(xr_strlen(texDetailBump) > 2);
            VERIFY(xr_strlen(texDetailBumpX) > 2);
            xr_strcat(texDetailBumpX, "#");
        }
    }

    if (_aref)
    {
        xr_strcat(ps, "_aref");
    }

    if (!bump)
    {
        fnameA[0] = fnameB[0] = 0;
        xr_strcat(vs, "_flat");
        xr_strcat(ps, "_flat");
        if (hq && (C.bDetail_Diffuse || C.bDetail_Bump))
        {
            xr_strcat(vs, "_d");
            xr_strcat(ps, "_d");
        }

        if (hq && C.bUseSteepParallax && 0 == xr_strcmp(_pspec, "impl"))
        {
            string_path fn;
            if (FS.exist(fn, _game_shaders_, ps, "_steep.ps"))
                xr_strcat(ps, "_steep");
        }
    }
    else
    {
        xr_strcpy(fnameA, _t.bump_get().c_str());
        strconcat(sizeof(fnameB), fnameB, fnameA, "#");
        xr_strcat(vs, "_bump");
        if (hq && C.bUseSteepParallax)
        {
            xr_strcat(ps, "_steep");
        }
        else
        {
            xr_strcat(ps, "_bump");
        }
        if (hq && (C.bDetail_Diffuse || C.bDetail_Bump))
        {
            xr_strcat(vs, "_d");
            if (bHasDetailBump)
                xr_strcat(ps, "_db"); // bump & detail & hq
            else
                xr_strcat(ps, "_d");
        }
    }

    // HQ
    if (bump && hq)
    {
        xr_strcat(vs, "-hq");
        xr_strcat(ps, "-hq");
    }

// Uber-construct
    // The grass mesh shader emits what the flat detail vertex shaders do (v2p_flat) and nothing else.
    if (mesh_ms && (bump || lmap || hq))
        return false;
    if (bump && hq && RImplementation.o.tessellation && C.TessMethod != 0)
    {
        char hs[256], ds[256]; // = "DX11" DELIMITER "tess", ds[256] = "DX11" DELIMITER "tess";
        char params[256] = "(";

        if (C.TessMethod == CBlender_Compile::TESS_PN || C.TessMethod == CBlender_Compile::TESS_PN_HM)
        {
            RImplementation.addShaderOption("TESS_PN", "1");
            xr_strcat(params, "TESS_PN,");
        }

        if (C.TessMethod == CBlender_Compile::TESS_HM || C.TessMethod == CBlender_Compile::TESS_PN_HM)
        {
            RImplementation.addShaderOption("TESS_HM", "1");
            xr_strcat(params, "TESS_HM,");
        }

        if (lmap)
        {
            RImplementation.addShaderOption("USE_LM_HEMI", "1");
            xr_strcat(params, "USE_LM_HEMI,");
        }

        if (C.bDetail_Diffuse)
        {
            RImplementation.addShaderOption("USE_TDETAIL", "1");
            xr_strcat(params, "USE_TDETAIL,");
        }

        if (C.bDetail_Bump)
        {
            RImplementation.addShaderOption("USE_TDETAIL_BUMP", "1");
            xr_strcat(params, "USE_TDETAIL_BUMP,");
        }

        xr_strcat(params, ")");

        strconcat(sizeof(vs), vs, "deffer_", _vspec, "_bump", params);
        strconcat(sizeof(ps), ps, "deffer_", _pspec, _aref ? "_aref" : "", "_bump", params);
        strconcat(sizeof(hs), hs, "DX11" DELIMITER "tess", params);
        strconcat(sizeof(ds), ds, "DX11" DELIMITER "tess", params);

        VERIFY(strstr(vs, "bump") != nullptr);
        VERIFY(strstr(ps, "bump") != nullptr);
        C.r_TessPass(vs, hs, ds, "null", ps, FALSE, TRUE, zwrite);
        RImplementation.clearAllShaderOptions();
        u32 stage = C.r_dx11Sampler("smp_bump_ds");
        if (stage != -1)
        {
            C.i_Address(stage, gvk::TADDRESS_WRAP);
            C.i_dx11FilterAnizo(stage, TRUE);
        }
        if (ps_r2_ls_flags_ext.test(R2FLAGEXT_WIREFRAME))
            C.R().SetRS(gvk::RS_FILLMODE, gvk::LEGACY_FILL_WIREFRAME);
        C.r_dx11Texture("s_tbump", fnameA);
        C.r_dx11Texture("s_tbumpX", fnameB); // should be before base bump
        if (bHasDetailBump)
        {
            C.r_dx11Texture("s_tdetailBumpX", texDetailBumpX);
        }
    }
    else
    {
        // The caller's variant: its own shader object (the name) compiled with the macro (the option).
        if (ps_define)
        {
            xr_strcat(ps, "(");
            xr_strcat(ps, ps_define);
            xr_strcat(ps, ",)");
            RImplementation.addShaderOption(ps_define, "1");
        }
        if (mesh_ms)
            C.r_Pass(mesh_ms, "deffer_detail_cull#as", static_cast<LPCSTR>(ps), false, TRUE, BOOL(zwrite));
        else
            C.r_Pass(vs, ps, FALSE, TRUE, zwrite);
        if (ps_define)
            RImplementation.clearAllShaderOptions();
    }
    // C.r_Sampler("s_base", C.L_textures[0], false, gvk::TADDRESS_WRAP,
    // gvk::TEXF_ANISOTROPIC,gvk::TEXF_LINEAR,
    // gvk::TEXF_ANISOTROPIC);
    // C.r_Sampler("s_bumpX", fnameB, false, gvk::TADDRESS_WRAP,
    // gvk::TEXF_ANISOTROPIC,gvk::TEXF_LINEAR,
    // gvk::TEXF_ANISOTROPIC); // should be before base bump
    // C.r_Sampler("s_bump", fnameA, false, gvk::TADDRESS_WRAP,
    // gvk::TEXF_ANISOTROPIC,gvk::TEXF_LINEAR,
    // gvk::TEXF_ANISOTROPIC);
    // C.r_Sampler("s_bumpD", dt, false, gvk::TADDRESS_WRAP,
    // gvk::TEXF_ANISOTROPIC,gvk::TEXF_LINEAR,
    // gvk::TEXF_ANISOTROPIC);
    // C.r_Sampler("s_detail", dt, false, gvk::TADDRESS_WRAP,
    // gvk::TEXF_ANISOTROPIC, gvk::TEXF_LINEAR,
    // gvk::TEXF_ANISOTROPIC);
    C.r_dx11Texture("s_base", C.L_textures[0]);
    C.r_dx11Texture("s_bumpX", fnameB); // should be before base bump
    C.r_dx11Texture("s_bump", fnameA);
    C.r_dx11Texture("s_bumpD", dt);
    C.r_dx11Texture("s_detail", dt);
    if (bHasDetailBump)
    {
        C.r_dx11Texture("s_detailBump", texDetailBump);
        C.r_dx11Texture("s_detailBumpX", texDetailBumpX);
        VERIFY(xr_strlen(texDetailBump) > 2);
        VERIFY(xr_strlen(texDetailBumpX) > 2);
    }
    C.r_dx11Sampler("smp_base");
    // The baked puddle fill map (Level_load.cpp), which is what places puddles for the G-buffer
    // half of da_puddles.h. Bound unconditionally: both calls look the name up in the compiled
    // shader's constant table and return silently when it is not there, so this reaches exactly
    // the deferred shaders that include the header and nothing else. It MUST stay identical to
    // the binding in da_puddle_refl.s - the two passes compute the same mask and a puddle whose
    // halves disagree lays its reflection outside the water.
    C.r_dx11Texture("s_puddle_fill", r2_RT_puddle_fill);
    // The ripple field, for the rings a puddle carries (da_puddles.h reads it through
    // da_wf_ripple_slope). Same silent-skip contract, same twin in da_puddle_refl.s.
    C.r_dx11Texture("s_water_ripple", r2_RT_water_ripple "0");
    // The baked water field: no puddle under a pond (da_puddles.h). Same silent-skip contract, same twin in
    // da_puddle_refl.s.
    C.r_dx11Texture("s_water_field", r2_RT_water_field);
    // Blade grass cover under the ground tint of deffer_impl_flat.ps (da_grass_blades.cpp publishes it
    // per level). Same silent-skip contract.
    C.r_dx11Texture("s_grass_cover", "$user$grass_cover");
    // The communities' clumps and the tufts' shade around the camera (da_grass_blades.cpp fill_clumps, update_tufts).
    C.r_dx11Texture("s_grass_clumps", "$user$grass_clumps");
    C.r_dx11Texture("s_grass_tufts", "$user$grass_tufts");
    C.r_dx11Sampler("smp_rtlinear");
    if (lmap)
    {
        // C.r_Sampler("s_hemi", C.L_textures[2], false, gvk::TADDRESS_CLAMP, gvk::TEXF_LINEAR, gvk::TEXF_NONE,
        // gvk::TEXF_LINEAR);
        C.r_dx11Texture("s_hemi", C.L_textures[2]);
        C.r_dx11Sampler("smp_rtlinear");
    }

    if (!DO_NOT_FINISH)
        C.r_End();
    return true;
}

void uber_shadow(CBlender_Compile& C, LPCSTR _vspec, LPCSTR detailReplace)
{
    // Uber-parse
    string256 fname, fnameA, fnameB;
    xr_strcpy(fname, C.L_textures[0].c_str()); //. andy if (strext(fname)) *strext(fname)=0;
    fix_texture_name(fname);
    ref_texture _t;
    _t.create(fname);
    bool bump = _t.bump_exist();

    // detect lmap
    bool lmap = true;
    if (C.L_textures.size() < 3)
        lmap = false;
    else
    {
        pcstr tex = C.L_textures[2].c_str();
        if (tex[0] == 'l' && tex[1] == 'm' && tex[2] == 'a' && tex[3] == 'p')
            lmap = true;
        else
            lmap = false;
    }

    string256 vs, dt;
    xr_strcpy(dt, sizeof(dt), detailReplace ? detailReplace : (C.detail_texture ? C.detail_texture : ""));

    // detect detail bump
    string256 texDetailBump = {'\0'};
    string256 texDetailBumpX = {'\0'};
    bool bHasDetailBump = false;
    if (C.bDetail_Bump)
    {
        LPCSTR detail_bump_texture = RImplementation.Resources->m_textures_description.GetBumpName(dt).c_str();
        //  Detect and use detail bump
        if (detail_bump_texture)
        {
            bHasDetailBump = true;
            xr_strcpy(texDetailBump, sizeof(texDetailBump), detail_bump_texture);
            xr_strcpy(texDetailBumpX, sizeof(texDetailBumpX), detail_bump_texture);
            xr_strcat(texDetailBumpX, "#");
        }
    }

    if (!bump)
    {
        fnameA[0] = fnameB[0] = 0;
    }
    else
    {
        xr_strcpy(fnameA, _t.bump_get().c_str());
        strconcat(sizeof(fnameB), fnameB, fnameA, "#");
    }

    if (bump && RImplementation.o.tessellation && C.TessMethod != 0)
    {
        char hs[256], ds[256]; // = "DX11" DELIMITER "tess", ds[256] = "DX11" DELIMITER "tess";
        char params[256] = "(";

        if (C.TessMethod == CBlender_Compile::TESS_PN || C.TessMethod == CBlender_Compile::TESS_PN_HM)
        {
            RImplementation.addShaderOption("TESS_PN", "1");
            xr_strcat(params, "TESS_PN,");
        }

        if (C.TessMethod == CBlender_Compile::TESS_HM || C.TessMethod == CBlender_Compile::TESS_PN_HM)
        {
            RImplementation.addShaderOption("TESS_HM", "1");
            xr_strcat(params, "TESS_HM,");
        }

        if (lmap)
        {
            RImplementation.addShaderOption("USE_LM_HEMI", "1");
            xr_strcat(params, "USE_LM_HEMI,");
        }

        if (C.bDetail_Diffuse)
        {
            RImplementation.addShaderOption("USE_TDETAIL", "1");
            xr_strcat(params, "USE_TDETAIL,");
        }

        if (C.bDetail_Bump)
        {
            RImplementation.addShaderOption("USE_TDETAIL_BUMP", "1");
            xr_strcat(params, "USE_TDETAIL_BUMP,");
        }

        xr_strcat(params, ")");

        strconcat(sizeof(vs), vs, "deffer_", _vspec, "_bump", params);
        strconcat(sizeof(hs), hs, "DX11" DELIMITER "tess", params);
        strconcat(sizeof(ds), ds, "DX11" DELIMITER "tess_shadow", params);

        C.r_TessPass(vs, hs, ds, "null", "dumb", FALSE, TRUE, TRUE, FALSE);
        RImplementation.clearAllShaderOptions();
        C.r_dx11Texture("s_base", C.L_textures[0]);
        C.r_dx11Texture("s_bumpX", fnameB); // should be before base bump
        C.r_dx11Texture("s_bump", fnameA);
        if (bHasDetailBump)
        {
            C.r_dx11Texture("s_detailBump", texDetailBump);
            C.r_dx11Texture("s_detailBumpX", texDetailBumpX);
        }
        u32 stage = C.r_dx11Sampler("smp_bump_ds");
        if (stage != -1)
        {
            C.i_Address(stage, gvk::TADDRESS_WRAP);
            C.i_dx11FilterAnizo(stage, TRUE);
        }
        if (ps_r2_ls_flags_ext.test(R2FLAGEXT_WIREFRAME))
            C.R().SetRS(gvk::RS_FILLMODE, gvk::LEGACY_FILL_WIREFRAME);
    }
    else
        C.r_Pass("shadow_direct_base", "dumb", FALSE, TRUE, TRUE, FALSE);
}

void uber_detail_mesh_depth(CBlender_Compile& C, LPCSTR mesh_ms)
{
    C.r_Pass(mesh_ms, "deffer_detail_cull#as", "deffer_detail_mesh_depth", false, TRUE, TRUE);
    C.r_dx11Texture("s_base", C.L_textures[0]);
    C.r_dx11Sampler("smp_base");
}
} // namespace xray::render::RENDER_NAMESPACE
