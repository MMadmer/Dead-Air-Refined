#pragma once

#include "Common/Common.hpp"

#include "xrEngine/stdafx.h"

#include "xrEngine/vis_common.h"
#include "xrEngine/Render.h"
#include "xrEngine/IGame_Level.h"

#include "xrParticles/psystem.h"

#ifdef _DEBUG
#define D3D_DEBUG_INFO
#endif
#include <D3D9.h>

#include <D3D11.h>
#include <D3DCompiler.h>

#if __has_include(<dxgi1_4.h>)
#include <dxgi1_4.h>
#define HAS_DXGI1_4
#endif

#if __has_include(<dxgi1_5.h>)
#include <dxgi1_5.h>
#define HAS_DXGI1_5
#endif

#if __has_include(<d3d11_2.h>)
#include <d3d11_2.h>
#define HAS_DX11_2
#endif

#if __has_include(<d3d11_3.h>)
#include <d3d11_3.h>
#define HAS_DX11_3
#endif

#include <tracy/TracyD3D11.hpp>
#include "Layers/Vulkan/Core/gvk_alias.h"

#define R_GL 0
#define R_R1 1
#define R_R2 2
#define R_R3 3
#define R_R4 4
#define RENDER R_R4

#include "Layers/Vulkan/Backend/CommonTypes.h"

#include "Layers/Vulkan/Backend/dx11HW.h"

#include "Layers/Vulkan/Render/Shader.h"

#include "Layers/Vulkan/Render/R_Backend.h"
#include "Layers/Vulkan/Render/R_Backend_Runtime.h"

#include "Layers/Vulkan/Render/Blender.h"
#include "Layers/Vulkan/Render/Blender_CLSID.h"

#include "Common/_d3d_extensions.h"

#include "Layers/Vulkan/Render/ResourceManager.h"
#include "Layers/Vulkan/Render/xrRender_console.h"

#include "r2.h"
#include "r4_rendertarget.h"

namespace xray::render::RENDER_NAMESPACE
{
IC void jitter(CBlender_Compile& C)
{
    //	C.r_Sampler	("jitter0",	JITTER(0), true, gvk::TADDRESS_WRAP, gvk::TEXF_POINT, gvk::TEXF_NONE, gvk::TEXF_POINT);
    //	C.r_Sampler	("jitter1",	JITTER(1), true, gvk::TADDRESS_WRAP, gvk::TEXF_POINT, gvk::TEXF_NONE, gvk::TEXF_POINT);
    //	C.r_Sampler	("jitter2",	JITTER(2), true, gvk::TADDRESS_WRAP, gvk::TEXF_POINT, gvk::TEXF_NONE, gvk::TEXF_POINT);
    //	C.r_Sampler	("jitter3",	JITTER(3), true, gvk::TADDRESS_WRAP, gvk::TEXF_POINT, gvk::TEXF_NONE, gvk::TEXF_POINT);
    C.r_dx11Texture("jitter0", JITTER(0));
    C.r_dx11Texture("jitter1", JITTER(1));
    C.r_dx11Texture("jitter2", JITTER(2));
    C.r_dx11Texture("jitter3", JITTER(3));
    C.r_dx11Texture("jitter4", JITTER(4));
    C.r_dx11Texture("jitterMipped", r2_jitter_mipped);
    C.r_dx11Sampler("smp_jitter");
}
} // namespace xray::render::RENDER_NAMESPACE
