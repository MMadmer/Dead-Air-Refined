#pragma once

#include "Include/xrRender/UIShader.h"

namespace xray::render::RENDER_NAMESPACE
{
class dxUIShader : public IUIShader
{
    friend class dxUIRender;
    friend class dxDebugRender;
    friend class dxWallMarkArray;
    friend class CRender;

public:
    void Copy(IUIShader& _in) override;
    void create(LPCSTR sh, LPCSTR tex = nullptr) override;
    bool inited() override { return hShader; }
    void destroy() override;

    bool operator==(const IUIShader& other) const override;

    CTexture* GetBaseTexture() const;
    bool GetBaseTextureResolution(Fvector2& res) override;
    xrImTextureData GetImGuiTextureId() override;

private:
    ref_shader hShader;
    shared_str baseTexture{ "s_base" };
};
} // namespace xray::render::RENDER_NAMESPACE
