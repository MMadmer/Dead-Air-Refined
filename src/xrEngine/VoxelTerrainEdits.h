// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The edits of a voxel terrain as text (docs/dead-air/VOXEL_TERRAIN.md, "Edits as text"): what a script asks for and
// what a module lays over another's terrain, read into the core's operations.
#pragma once

#include "xrCommon/xr_vector.h"
#include "xrCore/XMS/xms_luadata.h"
#include "xrVoxel/xrVoxel.h"

struct ENGINE_API CVoxelTerrainEdits
{
    xr_vector<vox_op> ops;

    // One edit more, its materials by the names of `field`. False with `why` when it is not one.
    bool Add(const XMS::LuaValue& edit, const vox_field* field, xr_string& why);

private:
    xr_vector<xr_vector<float>> m_paths; // what the operations point at
};

// The field with the modules' `overlay.voxels` of a level laid over it, in module order, as the level's own: `field`
// itself when there are none. `box` is what they changed.
vox_field* LayModuleEdits(pcstr level, vox_field* field, vox_box& box);
