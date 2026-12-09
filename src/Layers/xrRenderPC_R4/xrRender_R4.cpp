#include "stdafx.h"

#include "Layers/xrRender/dxRenderFactory.h"
#include "Layers/xrRender/dxUIRender.h"
#include "Layers/xrRender/dxDebugRender.h"
#include "Layers/xrRender/D3DUtils.h"
#include "Layers/xrRenderDX11/da_directx_engine.h"

#include "Include/xrRender/xrRender.h"

namespace xray::render::RENDER_NAMESPACE
{
constexpr pcstr RENDERER_R2A_MODE  = "renderer_r2a";  // id 1
constexpr pcstr RENDERER_R2_MODE   = "renderer_r2";   // id 2
constexpr pcstr RENDERER_R2_5_MODE = "renderer_r2.5"; // id 3
constexpr pcstr RENDERER_R3_MODE   = "renderer_r3";   // id 4
constexpr pcstr RENDERER_R4_MODE   = "renderer_r4";   // id 5

class R4RendererModule final : public RendererModule
{
    xr_vector<std::pair<pcstr, int>> modes;

public:
    BOOL CheckCanAddMode() const
    {
        // don't duplicate
        if (!modes.empty())
        {
            return FALSE;
        }
        return xrRender_test_hw();
    }

    const xr_vector<std::pair<pcstr, int>>& ObtainSupportedModes() override
    {
        ZoneScoped;

        const BOOL result = CheckCanAddMode();
        if (result == FALSE)
            return modes;

        // Every mode is this one D3D11 module. Below R4 they only take a feature-level 10 device
        // (no SM5, no compute: the water ripple solver and the GTAO filter do not even compile
        // there and run as stubs), and R2 the advanced post-processing on top. So a card with
        // feature level 11 is offered R4 alone; the rest stay for hardware without it and for
        // the -r3 / -r2.5 / -r2 keys, to debug with.
        const bool dx11 = result == TRUE + TRUE; // XXX: remove hack
        if (!dx11 || strstr(Core.Params, "-r2") || strstr(Core.Params, "-r3"))
        {
            //modes.emplace_back(RENDERER_R2A_MODE, 1);
            modes.emplace_back(RENDERER_R2_MODE, 2);
            modes.emplace_back(RENDERER_R2_5_MODE, 3);
            modes.emplace_back(RENDERER_R3_MODE, 4); // order matters: R3 should be first, R4 should be second.
        }
        if (dx11)
            modes.emplace_back(RENDERER_R4_MODE, 5);
        return modes;
    }

    bool CheckGameRequirements() override
    {
        // Check if shaders are available
        if (!FS.exist("$game_shaders$", RImplementation.getShaderPath()))
        {
            Log("~ No shaders found for xrRender_R4");
            return false;
        }
        return true;
    }

    void SetupEnv(pcstr mode) override
    {
        ZoneScoped;

        ps_r2_sun_static = false;

        switch (strhash(mode))
        {
        case strhash(RENDERER_R2A_MODE):
            // vanilla shaders fail to compile with static sun enabled
            ps_r2_sun_static = true;
            [[fallthrough]];

        case strhash(RENDERER_R2_MODE):
            HW.DX10Only = true;
            ps_r2_advanced_pp = false;
            break;

        case strhash(RENDERER_R2_5_MODE):
        case strhash(RENDERER_R3_MODE):
            HW.DX10Only = true;
            [[fallthrough]];

        case strhash(RENDERER_R4_MODE):
            ps_r2_advanced_pp = true;
            break;
        }

        GEnv.Render = &RImplementation;
        GEnv.RenderFactory = &RenderFactoryImpl;
        GEnv.DU = &DUImpl;
        GEnv.UIRender = &UIRenderImpl;
#ifdef DEBUG
        GEnv.DRender = &DebugRenderImpl;
        rdebug_render->Register();
#endif
        xrRender_initconsole();
        da_directx_engine_register();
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
} static s_r4_module;

RendererModule* GetRendererModule()
{
    return &s_r4_module;
}
} // namespace xray::render::RENDER_NAMESPACE

