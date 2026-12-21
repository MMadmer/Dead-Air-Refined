// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The Vulkan renderer module, the game's one renderer (docs/dead-air/VULKAN_RENDERER.md): one mode, offered where the
// adapter runs Vulkan 1.3 with what the layer needs.
#include "stdafx.h"

#include "Layers/Vulkan/Render/dxRenderFactory.h"
#include "Layers/Vulkan/Render/dxUIRender.h"
#include "Layers/Vulkan/Render/dxDebugRender.h"
#include "Layers/Vulkan/Render/DrawUtilities.h"

#include "Include/xrRender/xrRender.h"
#include "Layers/Vulkan/Core/vk_api.h"
#include "xrCore/Debug/CrashReport.h"
#include "xrEngine/da_loading_presenter.h"
#include "Layers/Vulkan/Core/gvk_loading.h"

namespace xray::render::RENDER_NAMESPACE
{
// Id 8: old scripts compare the renderer's id, and every id from 4 up takes their paths for the full renderer.
constexpr pcstr RENDERER_R6_MODE = "renderer_r6"; // id 8

// r2_test_hw.cpp: whether the engine's adapter passes gvk::ProbeAdapter (a pass is cached per hardware); why not when not.
bool xrRender_test_vulkan(pstr reason, size_t reasonSize);

// The crash report's video memory lines: the figures the core keeps (gvk::NoteVideoMemory), safe in a crashed process.
bool vulkan_gpu_memory(u32 vendorId, u32 deviceId, CrashGpuMemory& figures)
{
    UINT64 noted[4];
    if (!gvk::NotedVideoMemory(vendorId, deviceId, noted))
        return false;
    figures.localBudget = noted[0];
    figures.localUsage = noted[1];
    figures.nonLocalBudget = noted[2];
    figures.nonLocalUsage = noted[3];
    return true;
}

class R6RendererModule final : public RendererModule
{
    xr_vector<std::pair<pcstr, int>> modes;
    string256 reason{};

public:
    const xr_vector<std::pair<pcstr, int>>& ObtainSupportedModes() override
    {
        ZoneScoped;

        if (modes.empty() && xrRender_test_vulkan(reason, sizeof(reason)))
            modes.emplace_back(RENDERER_R6_MODE, 8);
        return modes;
    }

    pcstr UnavailableReason() override { return reason; }

    bool CheckGameRequirements() override
    {
        if (!FS.exist("$game_shaders$", RImplementation.getShaderPath()))
        {
            Log("~ No shaders found for xrRender_R6");
            return false;
        }
        return true;
    }

    void SetupEnv(pcstr mode) override
    {
        ZoneScoped;
        UNUSED(mode);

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

    void ClearEnv() override
    {
        modes.clear();

        if (GEnv.Render == &RImplementation)
        {
            GEnv.Render = nullptr;
            GEnv.RenderFactory = nullptr;
            GEnv.DU = nullptr;
            GEnv.UIRender = nullptr;
            GEnv.DRender = nullptr;
#ifdef DEBUG
            rdebug_render->Unregister();
#endif
        }
    }
} static s_r6_module;

RendererModule* GetRendererModule()
{
    return &s_r6_module;
}
} // namespace xray::render::RENDER_NAMESPACE
