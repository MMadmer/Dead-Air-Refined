#pragma once

#include "Include/xrRender/ThunderboltRender.h"

namespace xray::render
{
class dxThunderboltRender : public IThunderboltRender
{
public:
    dxThunderboltRender();

    void Copy(IThunderboltRender& _in) override;

    void Render(CEffect_Thunderbolt& owner) override;

private:
    ref_geom geom;
    ref_shader channel;
};
} // namespace xray::render
