#pragma once

#include "FluidData.h"
#include "Layers/Vulkan/Render/FBasicVisual.h"

namespace xray::render::RENDER_NAMESPACE
{
class CFluidVolume : public dxRender_Visual
{
public:
    CFluidVolume();
    virtual ~CFluidVolume();

    virtual void Load(LPCSTR N, IReader* data, u32 dwFlags);
    virtual void Render(CBackend& cmd_list, float LOD, bool use_fast_geo) override; // LOD - Level Of Detail  [0.0f - min, 1.0f - max], Ignored ?
    virtual void Copy(dxRender_Visual* pFrom);
    virtual void Release();

private:
    //	For debug purpose only
    ref_geom m_Geom;

    CFluidData m_FluidData;
};
} // namespace xray::render::RENDER_NAMESPACE
