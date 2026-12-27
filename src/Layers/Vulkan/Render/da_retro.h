// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What returns the light of a lamp to the one who bears it (docs/dead-air/SPECULAR.md, "Eyes and signs"). The main view
// notes the eyes and the marked sheets of what it lists; Deferred/da_retro_draw.h draws them.
#pragma once

#include "RetroLight.h"

namespace xray::render
{
class CKinematics;
class dxRender_Visual;

namespace retro
{
class Config;
}

// What a sheet is drawn from: the level's geometry, a model's, a part of a skeleton.
enum class RetroMesh : u8
{
    level,
    model,
    skin,
    count,
    none = count,
};

// What of a view returns light.
struct RetroView
{
    struct Sheet
    {
        dxRender_Visual* visual;
        Fmatrix xform;
        Fsphere bounds; // world
        float ssa; // what it was listed with: its level of detail
        u32 number; // of its look (retro::Config)
        RetroMesh mesh;
    };
    xr_vector<Sheet> sheets;
    xr_vector<retro::Eye> eyes; // world

    void clear()
    {
        sheets.clear();
        eyes.clear();
    }
};

// What the game and the modules say of them. From any thread.
const retro::Config& da_retro_config();
// The look of a shader's first texture, for Shader::retro; 0 where it returns nothing. From any thread.
u16 da_retro_sheet_of(pcstr texture);
// The eyes of a model that has just been loaded. From any thread.
xr_vector<retro::Eye> da_retro_eyes_of(pcstr name, CKinematics& model);

void da_retro_add_sheet(RetroView& view, dxRender_Visual& visual, const Fmatrix& xform, float ssa);
void da_retro_add_eyes(RetroView& view, const CKinematics& model, const Fmatrix& xform);
} // namespace xray::render
