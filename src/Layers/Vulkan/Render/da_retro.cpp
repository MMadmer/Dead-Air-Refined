// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "da_retro.h"

#include "FSkinned.h"
#include "FVisual.h"
#include "RetroConfig.h"
#include "SkeletonCustom.h"
#include "xrCore/FMesh.hpp"

namespace xray::render
{
namespace
{
RetroMesh mesh_of(dxRender_Visual& visual)
{
    if (skeleton_part(&visual))
        return RetroMesh::skin;
    if (visual.Type != MT_NORMAL && visual.Type != MT_PROGRESSIVE)
        return RetroMesh::none;
    return visual.has_own_vertices() ? RetroMesh::model : RetroMesh::level;
}
} // namespace

const retro::Config& da_retro_config()
{
    // Read once, by whichever thread loads the first shader or model; the modules are in place by then.
    static const retro::Config config = [] {
        string_path path;
        return FS.exist(path, "$game_config$", "dead_air_x64_retroreflection.ltx") ? retro::Config(CInifile(path, TRUE)) :
                                                                                     retro::Config();
    }();
    return config;
}

u16 da_retro_sheet_of(pcstr texture) { return u16(da_retro_config().sheet_of(texture)); }

xr_vector<retro::Eye> da_retro_eyes_of(pcstr name, CKinematics& model)
{
    xr_vector<retro::Eye> out;
    float scale = 1.f;
    const retro::Config::Eyes* const eyes = da_retro_config().eyes_of(name, scale);
    if (!eyes)
        return out;
    xr_vector<Fmatrix> rest;
    model.LL_GetBindTransform(rest);
    for (const retro::Config::EyePlace& place : eyes->places)
    {
        const u16 bone = model.LL_BoneID(place.bone.c_str());
        if (bone == BI_NONE)
        {
            Msg("! [retroreflection] [%s]: the model '%s' has no bone '%s'", eyes->section.c_str(), name, place.bone.c_str());
            continue;
        }
        retro::Eye& eye = out.emplace_back();
        if (place.placed)
            eye.place.mul(place.place, scale);
        else
            eye.place = rest[bone].c;
        eye.axis = place.axis;
        eye.light = eyes->light;
        eye.radius = eyes->radius * scale;
        eye.width = eyes->width;
        eye.bone = bone;
    }
    return out;
}

void da_retro_add_sheet(RetroView& view, dxRender_Visual& visual, const Fmatrix& xform, float ssa)
{
    const RetroMesh mesh = mesh_of(visual);
    if (mesh == RetroMesh::none)
        return;
    RetroView::Sheet& sheet = view.sheets.emplace_back();
    sheet.visual = &visual;
    sheet.xform = xform;
    xform.transform_tiny(sheet.bounds.P, visual.vis.sphere.P);
    sheet.bounds.R = visual.vis.sphere.R * std::max({xform.i.magnitude(), xform.j.magnitude(), xform.k.magnitude()});
    sheet.ssa = ssa;
    sheet.number = visual.shader->retro;
    sheet.mesh = mesh;
}

void da_retro_add_eyes(RetroView& view, const CKinematics& model, const Fmatrix& xform)
{
    for (retro::Eye eye : model.eyes)
    {
        if (!model.LL_GetBoneVisible(eye.bone))
            continue;
        Fmatrix pose;
        pose.mul_43(xform, model.LL_GetTransform_R(eye.bone));
        pose.transform_tiny(eye.place);
        pose.transform_dir(eye.axis);
        eye.axis.normalize_safe();
        view.eyes.push_back(eye);
    }
}
} // namespace xray::render
