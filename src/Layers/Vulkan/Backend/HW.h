#pragma once

#include "Layers/Vulkan/Backend/ResultCheck.h"
#include "Layers/Vulkan/Core/gvk.h"
#include "Layers/Vulkan/Core/gvk_system.h"

namespace xray::render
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
using HostBufferHandle      = void*;

using VertexElement         = gvk::VertexElement;
using InputElementDesc      = gvk::InputElementDesc;
} // namespace xray::render

#include "DisplayOutput.h"
#include "Layers/Vulkan/Render/HWCaps.h"
#include "Layers/Vulkan/Render/stats_manager.h"

#include <SDL3/SDL.h>

namespace xray::render
{
// The device's capabilities beyond the base feature set, filled by da_native_caps_on_device once the device
// exists, masked by the -vk_no_* switches.
struct CHWNativeCaps
{
    u32 raytracingTier{}; // gvk::RaytracingTier: 0, 10, 11, 12
    u32 vrsTier{}; // 0, 1, 2
    u32 vrsTileSize{}; // tier 2: 8, 16 or 32
    bool vrsAdditionalRates{};
    u32 shaderModel{}; // the device's highest gvk::ShaderModel (0x60..0x69), 0 = none of SM 6
    u32 dxcShaderModel{}; // what the loaded DXC targets, 0 = no DXC
    bool waveOps{};
    u32 waveLanesMin{};
    u32 waveLanesMax{};
    bool native16Bit{};
    bool asyncCompute{}; // jobs run on the compute queue
    bool antiLag{}; // VK_AMD_anti_lag
};

class CHW
{
public:

    void CreateDevice(SDL_Window* sdlWnd);
    void DestroyDevice();

    void Reset();


    std::pair<u32, u32> GetSurfaceSize() const;

    bool CheckFormatSupport(gvk::Format format, u32 feature) const;
    gvk::Format SelectFormat(gvk::FormatSupport feature, const gvk::Format formats[], size_t count) const;
    template <size_t count>
    inline gvk::Format SelectFormat(gvk::FormatSupport feature, const gvk::Format (&formats)[count]) const
    {
        return SelectFormat(feature, formats, count);
    }
    DeviceState GetDeviceState();

    // What the display is given now, and the brightness of it (DisplayOutput.h).
    display_output::Kind Output() const { return m_output; }
    bool OutputIsHdr() const { return m_output != display_output::Kind::SDR; }
    display_output::Levels OutputLevels() const;
    const display_output::Display& WindowDisplay() const { return m_display; }
    // The window is on another display, or its display is in another mode, in its HDR mode or out of it, or shows its
    // white at another brightness.
    void OnDisplayChanged();

    // The taskbar's preview of a minimized window wants a picture now; TakeBackgroundPreview copies it, 8 bits a channel.
    bool BackgroundPreviewDue();
    void TakeBackgroundPreview(gvk::Texture2D* picture);

public:
    void Present();
    // The layer's pipelines to disk now (a level's precache is over), not only at shutdown:
    // a crash or a killed process kept none of the session's.
    void SavePipelines();
    // The layer builds in the background the pipelines its journal knows whose shaders
    // exist now (a level's shaders were created, its precache is over).
    void PrewarmPipelines();

private:
    bool CreateSwapChain2(HWND hwnd);
    bool UpdateChainDesc();
    void ReadDisplay();
    void ChooseOutput();
    gvk::Result ResizeChain(u32 width, u32 height);
    gvk::Result SettleOutput();

    bool ThisInstanceIsGlobal() const;

    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    bool HandleDwmMessage(UINT message, LPARAM lParam, LRESULT& result);
    void InstallWindowProc(HWND hwnd);
    void RestoreWindowProc();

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


    // Adapter 0 of gvk::Adapters, the one the device is made on; zeros before the device and after it.
    gvk::AdapterDesc m_adapter{};
    gvk::SwapChain* m_pSwapChain = nullptr;
    gvk::FeatureLevel FeatureLevel;
    bool Valid = true;
    bool DoublePrecisionFloatShaderOps{};
    bool SAD4ShaderInstructions{};
    bool ExtendedDoublesShaderInstructions{};

    gvk::Context* d3d_contexts_pool[R__NUM_CONTEXTS]{};

    stats_manager stats_manager;
private:
    enum class PresentTestState : u8
    {
        None,
        Occluded,
        DeviceRemoved
    };

    gvk::SwapChainDesc m_ChainDesc; // DevPP equivalent
    PresentTestState presentTestState{};
    bool deviceRemovedReported{}; // a lost device is polled every frame, report it once

    SDL_Window* m_window{};
    display_output::Display m_display;
    display_output::Kind m_output{};
    bool m_outputDue{}; // another output fits the display: the renderer is to be reset for it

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

extern CHW HW;
} // namespace xray::render
