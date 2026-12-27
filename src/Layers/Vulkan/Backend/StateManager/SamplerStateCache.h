#pragma once

namespace xray::render
{
class CSamplerStateCache
{
public:
    enum
    {
        hInvalidHandle = 0xFFFFFFFF
    };

    //	State handle
    using SHandle = u32;
    using HArray = xr_vector<SHandle>;

public:
    CSamplerStateCache();
    ~CSamplerStateCache();

    void ClearStateArray();

    SHandle GetState(gvk::SamplerDesc& desc);
    // The sampler the context's draws take for the handle; null for an invalid one.
    gvk::SamplerState* state(u32 contextId, SHandle handle) const;

    // A twin of the state that repeats the picture along u. Made beforehand, found by the sampler itself while drawing.
    void MakeRepeating(SHandle handle);
    gvk::SamplerState* repeating(u32 contextId, const gvk::SamplerState* of) const;

    void SetMaxAnisotropy(u32 uiMaxAniso);
    void SetMipLODBias(float uiMipLODBias);

    // The 3D scene's own sampler variant while an upscaler renders it below the display size: the
    // extra LOD bias on top of the global one, anisotropy at least minAniso. Every state gets a
    // twin once (not per frame - the layer must not see states churn), and a context uses
    // the twins while UseSceneBias is on for it. 0 and 0 drop the twins.
    void SetSceneMipBias(float extraBias, u32 minAniso);
    void UseSceneBias(u32 contextId, bool use);

private:
    using IDeviceState = gvk::SamplerState;
    using StateDecs = gvk::SamplerDesc;

    struct StateRecord
    {
        IDeviceState* m_pState;
        StateDecs m_desc;
        IDeviceState* m_pSceneState; // the scene variant (SetSceneMipBias), null without one
        SHandle m_repeating = SHandle(hInvalidHandle);
    };

private:
    void CreateState(StateDecs desc, IDeviceState** ppIState);
    void CreateSceneState(StateRecord& rec);

    //	Private data
private:
    //	This must be cleared on device destroy
    xr_vector<StateRecord> m_StateArray;

    u32 m_uiMaxAnisotropy;
    float m_uiMipLODBias;
    float m_fSceneMipBias{};
    u32 m_uiSceneMinAniso{};
    bool m_bSceneBias[R__NUM_CONTEXTS]{};
};

extern CSamplerStateCache SSManager;
} // namespace xray::render
