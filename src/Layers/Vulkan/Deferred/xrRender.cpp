// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The renderer's entry (docs/dead-air/VULKAN_RENDERER.md): what the engine gets of it, once the adapter has shown that it
// runs Vulkan 1.3 with what the renderer needs.
#include "stdafx.h"

#include "Layers/Vulkan/Render/dxRenderFactory.h"
#include "Layers/Vulkan/Render/dxUIRender.h"
#include "Layers/Vulkan/Render/dxDebugRender.h"
#include "Layers/Vulkan/Render/DrawUtilities.h"

#include "Include/xrAPI/xrAPI.h"
#include "Include/xrRender/xrRender.h"
#include "Layers/Vulkan/Core/gvk_memory.h"
#include "xrCore/Debug/CrashReport.h"
#include "xrEngine/da_loading_presenter.h"
#include "xrEngine/renderer_required.h"
#include "Layers/Vulkan/Core/gvk_loading.h"

namespace xray::render
{
// r2_test_hw.cpp: whether the engine's adapter passes gvk::ProbeAdapter (a pass is cached per hardware); why not when not.
bool xrRender_test_vulkan(pstr reason, size_t reasonSize);

// The crash report's video memory lines: the figures the core keeps (gvk::NoteVideoMemory), safe in a crashed process.
bool vulkan_gpu_memory(u32 vendorId, u32 deviceId, CrashGpuMemory& figures)
{
    u64 noted[4];
    if (!gvk::NotedVideoMemory(vendorId, deviceId, noted))
        return false;
    figures.localBudget = noted[0];
    figures.localUsage = noted[1];
    figures.nonLocalBudget = noted[2];
    figures.nonLocalUsage = noted[3];
    return true;
}

void Prepare() { gvk::StartAdapters(); }

void Install()
{
    string256 reason{};
    if (!xrRender_test_vulkan(reason, sizeof(reason)))
        renderer_vulkan_required(reason);
    if (!FS.exist("$game_shaders$", RImplementation.getShaderPath()))
        renderer_files_damaged("the renderer's shaders are missing");

    GEnv.Render = &RImplementation;
    GEnv.RenderFactory = &RenderFactoryImpl;
    GEnv.DU = &DUImpl;
    GEnv.UIRender = &UIRenderImpl;
#ifdef DEBUG
    GEnv.DRender = &DebugRenderImpl;
    rdebug_render->Register();
#endif
    xrRender_initconsole();
    CrashReporter::SetGpuMemoryProvider(&vulkan_gpu_memory);
    // the loading screen on a thread and a window of its own, drawn with the renderer's device
    da_loading_presenter_register(&gvk::MakeLoadingBackend);
}
} // namespace xray::render
