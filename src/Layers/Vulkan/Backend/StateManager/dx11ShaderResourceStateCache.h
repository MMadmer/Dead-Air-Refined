#pragma once

namespace xray::render::RENDER_NAMESPACE
{
class dx11ShaderResourceStateCache
{
public:
    dx11ShaderResourceStateCache();

    void ResetDeviceState();

    void Apply(u32 context_id);

    void SetPSResource(u32 uiSlot, gvk::ShaderResourceView* pRes);
    void SetGSResource(u32 uiSlot, gvk::ShaderResourceView* pRes);
    void SetVSResource(u32 uiSlot, gvk::ShaderResourceView* pRes);
    void SetDSResource(u32 uiSlot, gvk::ShaderResourceView* pRes);
    void SetHSResource(u32 uiSlot, gvk::ShaderResourceView* pRes);
    void SetCSResource(u32 uiSlot, gvk::ShaderResourceView* pRes);

private:
    gvk::ShaderResourceView* m_PSViews[CTexture::mtMaxPixelShaderTextures];
    gvk::ShaderResourceView* m_GSViews[CTexture::mtMaxGeometryShaderTextures];
    gvk::ShaderResourceView* m_VSViews[CTexture::mtMaxVertexShaderTextures];
    gvk::ShaderResourceView* m_HSViews[CTexture::mtMaxHullShaderTextures];
    gvk::ShaderResourceView* m_DSViews[CTexture::mtMaxDomainShaderTextures];
    gvk::ShaderResourceView* m_CSViews[CTexture::mtMaxComputeShaderTextures];

    u32 m_uiMinPSView;
    u32 m_uiMaxPSView;

    u32 m_uiMinGSView;
    u32 m_uiMaxGSView;

    u32 m_uiMinVSView;
    u32 m_uiMaxVSView;

    u32 m_uiMinHSView;
    u32 m_uiMaxHSView;

    u32 m_uiMinDSView;
    u32 m_uiMaxDSView;

    u32 m_uiMinCSView;
    u32 m_uiMaxCSView;

    bool m_bUpdatePSViews;
    bool m_bUpdateGSViews;
    bool m_bUpdateVSViews;
    bool m_bUpdateHSViews;
    bool m_bUpdateDSViews;
    bool m_bUpdateCSViews;
};
} // namespace xray::render::RENDER_NAMESPACE
