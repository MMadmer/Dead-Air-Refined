#pragma once

#include "Include/xrRender/ThunderboltRender.h"

namespace xray::render::RENDER_NAMESPACE
{
class dxThunderboltRender : public IThunderboltRender
{
public:
    dxThunderboltRender();
    ~dxThunderboltRender() override;

    void Copy(IThunderboltRender& _in) override;

    void Render(CEffect_Thunderbolt& owner) override;

private:
    ref_geom hGeom_model;
    ref_geom hGeom_gradient;
};
} // namespace xray::render::RENDER_NAMESPACE
