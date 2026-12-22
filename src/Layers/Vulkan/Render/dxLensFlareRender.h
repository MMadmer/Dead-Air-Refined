#pragma once

#include "Include/xrRender/LensFlareRender.h"

namespace xray::render::RENDER_NAMESPACE
{
class dxFlareRender : public IFlareRender
{
public:
    void Copy(IFlareRender& _in) override;

    void CreateShader(LPCSTR sh_name, LPCSTR tex_name) override;
    void DestroyShader() override;

    // private:
public:
    ref_shader hShader;
};

class dxLensFlareRender : public ILensFlareRender
{
public:
    void Copy(ILensFlareRender& _in) override;

    void Render(CLensFlare& owner, BOOL bSun, BOOL bFlares, BOOL bGradient) override;

    void OnDeviceCreate() override;
    void OnDeviceDestroy() override;

private:
    ref_geom hGeom;
};
} // namespace xray::render::RENDER_NAMESPACE
