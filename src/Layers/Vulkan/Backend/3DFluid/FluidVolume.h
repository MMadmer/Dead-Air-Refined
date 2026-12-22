#pragma once

#include "FluidData.h"
#include "Layers/Vulkan/Render/FBasicVisual.h"

namespace xray::render::RENDER_NAMESPACE
{
class CFluidVolume : public dxRender_Visual
{
public:
    CFluidVolume();
    ~CFluidVolume() override;

    void Load(LPCSTR N, IReader* data, u32 dwFlags) override;
    void Render(CBackend& cmd_list, float LOD, bool use_fast_geo) override; // LOD - Level Of Detail  [0.0f - min, 1.0f - max], Ignored ?
    void Copy(dxRender_Visual* pFrom) override;
    void Release() override;

private:
    //	For debug purpose only
    ref_geom m_Geom;

    CFluidData m_FluidData;
};
} // namespace xray::render::RENDER_NAMESPACE
