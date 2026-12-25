// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the files of the scene are compiled with, on top of the backend's.
#pragma once

#include "Layers/Vulkan/Backend/stdafx.h"

#include "xrEngine/vis_common.h"
#include "xrEngine/Render.h"
#include "xrEngine/IGame_Level.h"

#include "Layers/Vulkan/Render/Shader.h"

#include "Layers/Vulkan/Render/R_Backend.h"
#include "Layers/Vulkan/Render/R_Backend_Runtime.h"

#include "Layers/Vulkan/Render/Blender.h"
#include "Layers/Vulkan/Render/Blender_CLSID.h"

#include "Common/light_material.h"

#include "Layers/Vulkan/Render/ResourceManager.h"
#include "Layers/Vulkan/Render/xrRender_console.h"

#include "Layers/Vulkan/Render/Renderer.h"
#include "Layers/Vulkan/Render/SceneTargets.h"

namespace xray::render
{
IC void jitter(CBlender_Compile& C)
{
    C.r_dx11Texture("jitter0", JITTER(0));
    C.r_dx11Texture("jitter1", JITTER(1));
    C.r_dx11Texture("jitter2", JITTER(2));
    C.r_dx11Texture("jitter3", JITTER(3));
    C.r_dx11Texture("jitterMipped", r2_jitter_mipped);
    C.r_dx11Sampler("smp_jitter");
}
} // namespace xray::render
