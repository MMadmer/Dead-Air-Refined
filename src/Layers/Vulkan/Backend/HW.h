#pragma once

#include "Layers/Vulkan/Core/gvk.h"
#include "Layers/Vulkan/Core/gvk_system.h"

namespace xray::render::RENDER_NAMESPACE
{
class CRenderState;

struct RenderViewport : gvk::Viewport
{
    using gvk::Viewport::Viewport;

    // Needed to suppress warnings
    template <typename TopLeftCoords, typename Dimensions>
    RenderViewport(TopLeftCoords x, TopLeftCoords y, Dimensions w, Dimensions h, float minZ, float maxZ)
        : gvk::Viewport{
            static_cast<float>(x), static_cast<float>(y),
            static_cast<float>(w), static_cast<float>(h),
            minZ, maxZ
        }
    {}
};

using VertexBufferHandle    = gvk::Buffer*;
using IndexBufferHandle     = gvk::Buffer*;
using ConstantBufferHandle  = gvk::Buffer*;
using HostBufferHandle      = void*;

using VertexElement         = gvk::VertexElement;
using InputElementDesc      = gvk::InputElementDesc;
} // namespace xray::render::RENDER_NAMESPACE
#include "xrCore/ModuleLookup.hpp"

#include "Layers/Vulkan/Render/HWCaps.h"
#include "Layers/Vulkan/Render/stats_manager.h"
#include "Layers/xrRender/present_pacing.h"

#include <SDL.h>

namespace xray::render::RENDER_NAMESPACE
{
// DirectX 12 capabilities beyond the Direct3D 11 feature set (docs/dead-air/dx12-features/infra.md 3.1),
// filled by da_native_caps_on_device once the device exists: from the Direct3D 12 device on R5, from the
// Direct3D 12 probe's cache on R4 (the adapter's tiers only), masked by the -dx12_no_* switches.
struct CHWNativeCaps
{
    u32 raytracingTier{}; // gvk::RaytracingTier: 0, 10, 11, 12
    u32 vrsTier{}; // 0, 1, 2
    u32 vrsTileSize{}; // tier 2: 8, 16 or 32
    bool vrsAdditionalRates{};
    u32 meshShaderTier{}; // 0 or 10
    u32 shaderModel{}; // the device's highest gvk::ShaderModel (0x60..0x69), 0 = none of SM 6
    u32 dxcShaderModel{}; // what the loaded DXC targets, 0 = no DXC
    bool waveOps{};
    u32 waveLanesMin{};
    u32 waveLanesMax{};
    bool native16Bit{};
    bool heapIndexing{};
    bool enhancedBarriers{}; // reported only
    u32 executeIndirectTier{};
    bool asyncCompute{}; // jobs run on the compute queue
};

class CHW
    : public pureAppActivate,
      public pureAppDeactivate
{
public:
    CHW();
    ~CHW();

    void CreateD3D();
    void DestroyD3D();

    void CreateDevice(SDL_Window* sdlWnd);
    void DestroyDevice();

    void Reset();

    void SetPrimaryAttributes(u32& windowFlags);

    std::pair<u32, u32> GetSurfaceSize() const;

    bool CheckFormatSupport(gvk::Format format, u32 feature) const;
    gvk::Format SelectFormat(gvk::FormatSupport feature, const gvk::Format formats[], size_t count) const;
    template <size_t count>
    inline gvk::Format SelectFormat(gvk::FormatSupport feature, const gvk::Format (&formats)[count]) const
    {
        return SelectFormat(feature, formats, count);
    }
    bool UsingFlipPresentationModel() const;
    DeviceState GetDeviceState();

public:
    void BeginScene();
    void EndScene();
    void Present();
    // The DirectX 12 and Vulkan layers' pipelines to disk now (a level's precache is over), not only at shutdown:
    // a crash or a killed process kept none of the session's.
    void SavePipelines();
    // The DirectX 12 and Vulkan layers build in the background the pipelines their journals know whose shaders
    // exist now (a level's shaders were created, its precache is over).
    void PrewarmPipelines();

public:
    void OnAppActivate() override;
    void OnAppDeactivate() override;

private:
    bool CreateSwapChain2(HWND hwnd);
    bool UpdateChainDesc();

    // Set when the swap chain was created with gvk::SWAP_CHAIN_FLAG_ALLOW_TEARING, which every
    // windowed present without vsync then has to repeat.
    bool m_tearingSupported{};
    // Vsync pacing of the flip chain on its frame latency object (present_pacing.h). Direct3D 11 only: the
    // Direct3D 12 and Vulkan layers pace their own chains.
    xrpacing::PresentPacer m_pacer;
    // Adaptive vsync where the swap chain cannot tear late frames by itself: decided from the present rate.
    xrpacing::PresentClock m_adaptiveClock;

    bool ThisInstanceIsGlobal() const;

    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    bool HandleDwmMessage(UINT message, LPARAM lParam, LRESULT& result);
    void InstallWindowProc(HWND hwnd);
    void RestoreWindowProc();

    void UpdateBackgroundPreview();
    void SetBackgroundPreviewEnabled(bool enabled);
    bool EnsureBackgroundPreviewResources(gvk::Texture2D* source);
    void ReleaseBackgroundPreviewResources();
    HBITMAP CreateScaledBackgroundPreview(u32 maxWidth, u32 maxHeight) const;

public:
    ICF gvk::Context* get_context(u32 context_id)
    {
        VERIFY(context_id < R__NUM_CONTEXTS);
        return d3d_contexts_pool[context_id];
    }

public:
    static constexpr auto IMM_CTX_ID = R__NUM_PARALLEL_CONTEXTS;

    CHWCaps Caps;
    CHWNativeCaps native{};

    u32 BackBufferCount{};
    u32 CurrentBackBuffer{};

    gvk::Device* pDevice = nullptr; // render device
    bool pipelineJournalSent = false; // the release's pipeline journal went to this device's layer

    gvk::DriverType m_DriverType;

    // Adapter 0 of gvk::EnumerateAdapters, the one the device is made on; m_adapterFound when there is one.
    gvk::AdapterDesc m_adapter{};
    bool m_adapterFound = false;
    gvk::SwapChain* m_pSwapChain = nullptr;
    gvk::FeatureLevel FeatureLevel;
    bool Valid = true;
    bool ComputeShadersSupported{};
    bool DoublePrecisionFloatShaderOps{};
    bool SAD4ShaderInstructions{};
    bool ExtendedDoublesShaderInstructions{};

    gvk::Context* d3d_contexts_pool[R__NUM_CONTEXTS]{};

    bool DX10Only = false;

#if !defined(_MAYA_EXPORT)
    stats_manager stats_manager;
#endif
private:
    enum class PresentTestState : u8
    {
        None,
        Occluded,
        DeviceReset,
        DeviceRemoved
    };

    gvk::SwapChainDesc m_ChainDesc; // DevPP equivalent
    PresentTestState presentTestState{};
    bool deviceRemovedReported{}; // a lost device is polled every frame, report it once

    HWND outputWindow{};
    WNDPROC previousWindowProc{};
    bool backgroundPreviewEnabled{};
    gvk::Texture2D* backgroundPreviewStaging{};
    gvk::Query* backgroundPreviewReady{};
    HBITMAP backgroundPreviewBitmap{};
    void* backgroundPreviewBits{};
    gvk::Format backgroundPreviewFormat{gvk::FORMAT_UNKNOWN};
    u32 backgroundPreviewWidth{};
    u32 backgroundPreviewHeight{};
    bool backgroundPreviewCopyPending{};
    u64 backgroundPreviewLastCapture{};
    u64 backgroundPreviewRequestedUntil{};

};

extern ECORE_API CHW HW;
} // namespace xray::render::RENDER_NAMESPACE
