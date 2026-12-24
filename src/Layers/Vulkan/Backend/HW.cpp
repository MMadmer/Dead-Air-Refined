#include "stdafx.h"
#include "xrCore/Debug/CrashReport.h"
#include "xrCore/Hitches.h"
#include "xrEngine/renderer_required.h"

#include "HW.h"

#include "StateManager/SamplerStateCache.h"
#include "TextureUtils.h"

#include <dwmapi.h>
#include <SDL3/SDL_video.h>

#include "Layers/Vulkan/Core/vk_api.h"
#include "Layers/Vulkan/Deferred/da_xess.h"
#include "Layers/Vulkan/Deferred/da_streamline.h"
#include "Layers/Vulkan/Deferred/da_native_caps.h"
#include "Layers/Vulkan/Deferred/da_dxc.h"

extern int g_pause_in_background;

namespace xray::render
{
namespace
{
// What the SDKs sharing the Vulkan device need of the instance: Streamline's, then XeSS's.
void da_vk_requirements(gvk::ExternalRequirements& out)
{
    da_streamline_vk_requirements(out);
    da_xess_vk_instance_extensions(out.instanceExtensions);
}
} // namespace

// The -vk_no_* switches as the layer's NativeFeature bits: every fallback can be tested on hardware
// that has everything.
UINT xrRender_vulkan_disabled_features()
{
    struct Switch
    {
        pcstr key;
        UINT bit;
    };
    static constexpr Switch switches[] = {
        {"-vk_no_async", gvk::NativeFeatureAsyncCompute},
        {"-vk_no_transfer", gvk::NativeFeatureTransferQueue},
        {"-vk_no_eds3", gvk::NativeFeatureDynamicState3},
        {"-vk_no_vertex_input", gvk::NativeFeatureVertexInput},
        {"-vk_no_rebar", gvk::NativeFeatureRebar},
        {"-vk_no_vrs", gvk::NativeFeatureShadingRate},
        {"-vk_no_gpl", gvk::NativeFeaturePipelineLibrary},
        {"-vk_no_multidraw", gvk::NativeFeatureMultiDraw},
        {"-vk_no_d24", gvk::NativeFeatureDepth24},
        {"-vk_no_rt", gvk::NativeFeatureRayQuery},
    };
    UINT bits = 0;
    for (const Switch& s : switches)
    {
        if (strstr(Core.Params, s.key))
            bits |= s.bit;
    }
    return bits;
}

CHW HW;

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////
void CHW::CreateDevice(SDL_Window* sdlWnd)
{
    presentTestState = PresentTestState::None;
    deviceRemovedReported = false;
    pipelineJournalSent = false;
    m_window = sdlWnd;

    const auto& adapters = gvk::Adapters();
    Valid = !adapters.empty();
    if (!Valid)
        return;
    m_adapter = adapters.front();

    // Display the name of video board
    const gvk::AdapterDesc& Desc = m_adapter;
    //  Warning: Desc.Description is wide string
    Msg("* GPU [vendor:%X]-[device:%X]: %S", Desc.VendorId, Desc.DeviceId, Desc.Description);

    Caps.id_vendor = Desc.VendorId;
    Caps.id_device = Desc.DeviceId;

    // NVIDIA Streamline (DLSS, Reflex) is initialised before the device exists; its Vulkan side hooks
    // the instance and device the layer creates (da_streamline.cpp).
    if (ThisInstanceIsGlobal())
        da_streamline_init(Desc);

    // The device and its immediate context come from the Vulkan layer (gvk).
    // -vkdebug: validation layer (needs the Vulkan SDK), -vksync: synchronization validation as well,
    // -vkstats: the layer's work counters, -vklabels: debug labels for capture tools.
    HRESULT R;
    auto& pContext = d3d_contexts_pool[CHW::IMM_CTX_ID];
    {
        // The driver's pipeline binaries persist next to the shader cache.
        string_path pipelineCache;
        FS.update_path(pipelineCache, "$app_data_root$", "shaders_cache_grizzly" DELIMITER "r6" DELIMITER "pipelines.bin");
        VerifyPath(pipelineCache);
        wchar_t pipelineCacheW[sizeof(string_path)]{};
        MultiByteToWideChar(CP_ACP, 0, pipelineCache, -1, pipelineCacheW, int(std::size(pipelineCacheW)));

        gvk::DeviceCreateInfo info;
        info.adapterLuid = Desc.AdapterLuid;
        info.validation = !!strstr(Core.Params, "-vkdebug");
        info.syncValidation = !!strstr(Core.Params, "-vksync");
        info.stats = !!strstr(Core.Params, "-vkstats");
        info.labels = !!strstr(Core.Params, "-vklabels");
        info.pipelineCachePath = ThisInstanceIsGlobal() ? pipelineCacheW : nullptr;
        info.log = [](const char* line) { Msg("%s", line); };
        static_assert(sizeof(Hitches::Scope) <= gvk::HoldUps::kPlace && sizeof(Hitches::Wait) <= gvk::HoldUps::kPlace);
        info.holdUps.begin = [](void* place, const char* pipeline) {
            if (pipeline)
                new (place) Hitches::Scope(Hitches::Work::Pipeline, pipeline);
            else
                new (place) Hitches::Wait(Hitches::For::Graphics);
        };
        info.holdUps.end = [](void* place, const char* pipeline) {
            if (pipeline)
                std::destroy_at(static_cast<Hitches::Scope*>(place));
            else
                std::destroy_at(static_cast<Hitches::Wait*>(place));
        };
        info.zones.begin = [](const char* name) {
            const bool on = Prof::recording();
            if (on)
                Prof::write(name);
            return on;
        };
        info.zones.end = [] { Prof::write(nullptr); };
        info.disabledFeatures = xrRender_vulkan_disabled_features();
        info.recordingThread = !strstr(Core.Params, "-vk_no_rthread");
        // DLSS through Streamline: its extensions and features go into the device, then it gets the device.
        if (ThisInstanceIsGlobal())
        {
            info.externalRequirements = &da_vk_requirements;
            info.deviceExtensions = &da_xess_vk_device_extensions;
            info.deviceFeatures = &da_xess_vk_device_features;
            info.deviceCreated = &da_streamline_vk_device_created;
            info.deviceProc = &da_streamline_vk_device_proc;
            // AMD FSR frame generation presents and acquires on queues of its own.
            info.presentQueues = 2;
            // The loading screen's presenter draws its window with this device (gvk_loading.cpp).
            info.loadingQueue = true;
        }
        R = gvk::CreateDevice(info, &pDevice, &pContext, &FeatureLevel);
        if (ThisInstanceIsGlobal() && !ps_r__xess)
            da_xess_unload();
    }

    if (SUCCEEDED(R))
    {
        gvk::FeatureDataOptions options;
        pDevice->CheckFeatureSupport(gvk::FEATURE_OPTIONS, &options, sizeof(options));

        gvk::FeatureDataDoubles doubles;
        pDevice->CheckFeatureSupport(gvk::FEATURE_DOUBLES, &doubles, sizeof(doubles));

        // Shader options of every compile: part of each shader's name, and so of the shader pack's keys.
        DoublePrecisionFloatShaderOps = doubles.DoublePrecisionFloatShaderOps;
        SAD4ShaderInstructions = options.SAD4ShaderInstructions;
        ExtendedDoublesShaderInstructions = options.ExtendedDoublesShaderInstructions;

        // The device's native capabilities, then the shader compiler that depends on them; the caps are
        // read again for the shader model the loaded compiler targets.
        if (ThisInstanceIsGlobal())
        {
            da_native_caps_on_device(pDevice);
            da_dxc_init(pDevice);
            da_native_caps_on_device(pDevice);
            // Every Vulkan shader is DXC's SPIR-V: without the compiler the device is of no use.
            if (!da_dxc_active())
            {
                _RELEASE(pContext);
                _RELEASE(pDevice);
                R = E_FAIL;
            }
        }
    }

    if (FAILED(R))
    {
        Valid = false;
        if (!ThisInstanceIsGlobal())
            return;
        // The adapter passed the probe and still failed.
        string128 details;
        xr_sprintf(details, "the Vulkan device could not be created (0x%08x)", u32(R));
        renderer_vulkan_required(details);
    }

    gvk::ReleaseAdapters();
    _SHOW_REF("* CREATE: DeviceREF:", pDevice);

    // Create deferred contexts
    if (ThisInstanceIsGlobal())
    {
        for (int id = 0; id < R__NUM_PARALLEL_CONTEXTS; ++id)
        {
            R = pDevice->CreateDeferredContext(0, &d3d_contexts_pool[id]);
            VERIFY(SUCCEEDED(R));
        }
    }

    const auto hwnd = static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(sdlWnd), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
    if (!hwnd)
    {
        Msg("! Failed to retrieve SDL window handle: %s", SDL_GetError());
        Valid = false;
        return;
    }

    InstallWindowProc(hwnd);

    if (!CreateSwapChain2(hwnd))
    {
        Valid = false;
        if (ThisInstanceIsGlobal())
            renderer_vulkan_required("the Vulkan swap chain could not be created");
    }

    // Select depth-stencil format
    constexpr gvk::Format formats[] =
    {
        //gvk::FORMAT_D32_FLOAT_S8X24_UINT,
        gvk::FORMAT_D24_UNORM_S8_UINT,
    };
    const gvk::Format selectedFormat = SelectFormat(gvk::FORMAT_SUPPORT_DEPTH_STENCIL, formats);
    if (selectedFormat == gvk::FORMAT_UNKNOWN)
    {
        Valid = false;
        if (!ThisInstanceIsGlobal())
            return;
        Log("Failed to initialize graphics hardware: "
            "failed to select depth-stencil format.\n"
            "Please try to restart the game.");
        xrDebug::DoExit("Failed to initialize graphics hardware.\nPlease try to restart the game.");
    }
    Caps.fDepth = TextureUtils::ConvertTextureFormat(selectedFormat);

    const auto memory = Desc.DedicatedVideoMemory;
    Msg("*   Texture memory: %d M", memory / (1024 * 1024));

    string256 adapterName{};
    WideCharToMultiByte(CP_ACP, 0, Desc.Description, -1, adapterName, std::size(adapterName), nullptr, nullptr);
    const LARGE_INTEGER driverVersion = Desc.DriverVersion;
    CrashReporter::SetGpuInfo(adapterName, Desc.VendorId, Desc.DeviceId,
        Desc.DedicatedVideoMemory, Desc.SharedSystemMemory, FeatureLevel, driverVersion.QuadPart);
}

bool CHW::UpdateChainDesc()
{
    if (!m_pSwapChain || FAILED(m_pSwapChain->GetDesc(&m_ChainDesc)))
        return false;

    if (ThisInstanceIsGlobal())
        Msg("* Swap chain: %ux%u", m_ChainDesc.BufferDesc.Width, m_ChainDesc.BufferDesc.Height);

    return true;
}

// The output the settings and the display allow; the chain is made for it next.
void CHW::ChooseOutput()
{
    const auto wanted = display_output::Kind(ps_r__hdr_output);
    m_display = display_output::Read(m_window);
    m_outputDue = false;
    m_output = display_output::Choose(wanted, m_display, ps_r__framegen >= 2);
    if (wanted == display_output::Kind::SDR || !ThisInstanceIsGlobal())
        return;
    if (!m_display.hdr)
        Msg("~ [hdr] %s is chosen and the display is not in its HDR mode: it is given sRGB", display_output::Name(wanted));
    else if (m_output != wanted)
        Msg("~ [hdr] DLSS frame generation takes no %s: the display is given %s", display_output::Name(wanted),
            display_output::Name(m_output));
}

HRESULT CHW::ResizeChain(u32 width, u32 height)
{
    return m_pSwapChain->ResizeBuffers(
        m_ChainDesc.BufferCount, width, height, display_output::ChainFormat(m_output), m_ChainDesc.Flags);
}

// The chain is made: a surface without the colours of an HDR output is given sRGB.
HRESULT CHW::SettleOutput()
{
    HRESULT hr = S_OK;
    if (!gvk::CarriesOutput(m_pSwapChain))
    {
        Msg("! [hdr] the window's surface takes no %s: it is given sRGB", display_output::Name(m_output));
        m_output = display_output::Kind::SDR;
        hr = ResizeChain(m_ChainDesc.BufferDesc.Width, m_ChainDesc.BufferDesc.Height);
    }
    else if (OutputIsHdr())
    {
        const display_output::Levels levels = OutputLevels();
        Msg("* [hdr] %s: white at %.0f nits, up to %.0f nits (the display states %.0f and %.0f)", display_output::Name(m_output),
            levels.paper_nits, levels.peak_nits, m_display.white_nits, m_display.peak_nits);
    }
    Caps.fTarget = TextureUtils::ConvertTextureFormat(display_output::ChainFormat(m_output));
    return hr;
}

display_output::Levels CHW::OutputLevels() const
{
    return display_output::ChooseLevels(ps_r__hdr_paper_white, ps_r__hdr_peak, m_display);
}

void CHW::OnDisplayChanged()
{
    const bool hdr = m_display.hdr;
    m_display = display_output::Read(m_window);
    if (m_display.hdr != hdr)
        m_outputDue =
            display_output::Choose(display_output::Kind(ps_r__hdr_output), m_display, ps_r__framegen >= 2) != m_output;
}

bool CHW::CreateSwapChain2(HWND hwnd)
{

    // Set up the presentation parameters
    gvk::SwapChainDesc1 desc{};

    // Back buffer
    desc.Width = Device.dwWidth;
    desc.Height = Device.dwHeight;
    ChooseOutput();
    desc.Format = display_output::ChainFormat(m_output);

    // Buffering. Only buffer 0 is ever rendered into; the flip model needs a second one to hand
    // to the display while the game draws, and the swap chain rotates them internally.
    BackBufferCount = 1;
    desc.BufferUsage = gvk::USAGE_RENDER_TARGET_OUTPUT;

    // Multisample
    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;

    desc.Scaling = gvk::SCALING_STRETCH;

    // Fullscreen belongs to SDL (CRenderDevice::UpdateWindowProps): the window takes the output in the chosen
    // display mode, which Windows presents by independent flip.
    // A VkSwapchainKHR of the window behind gvk::SwapChain: flip presentation drives the display directly, so
    // variable refresh works and a frame limit does not beat against the compositor's grid. Three images: with two,
    // a vsync'd frame slower than the refresh waits a whole refresh for the one the display still shows; the swap
    // chain paces the third itself (present_pacing.h). An uncapped frame may tear where the surface offers it.
    desc.SwapEffect = gvk::SWAP_EFFECT_FLIP_DISCARD;
    desc.BufferCount = 3;
    desc.Flags = gvk::SWAP_CHAIN_FLAG_ALLOW_TEARING;

    gvk::SwapChain* swapchain{};
    if (FAILED(gvk::CreateSwapChainForHwnd(pDevice, hwnd, &desc, &swapchain)))
        return false;
    m_pSwapChain = swapchain;

    if (!UpdateChainDesc() || FAILED(SettleOutput()))
    {
        _RELEASE(m_pSwapChain);
        return false;
    }
    return true;
}

bool CHW::ThisInstanceIsGlobal() const
{
    return this == &HW;
}

void CHW::DestroyDevice()
{
    RestoreWindowProc();
    ReleaseBackgroundPreviewResources();

    // Streamline goes before the swap chain and the device it was given.
    if (ThisInstanceIsGlobal())
    {
        da_dxc_log_stats();
        da_streamline_shutdown();
    }

    if (ThisInstanceIsGlobal()) // only if we are global HW
    {
        RSManager.ClearStateArray();
        DSSManager.ClearStateArray();
        BSManager.ClearStateArray();
        SSManager.ClearStateArray();
    }
    _SHOW_REF("refCount:m_pSwapChain", m_pSwapChain);
    _RELEASE(m_pSwapChain);

    for (int id = 0; id < R__NUM_CONTEXTS; ++id)
    {
        _SHOW_REF("refCount:pContext", d3d_contexts_pool[id]);
        _RELEASE(d3d_contexts_pool[id]);
    }

    _SHOW_REF("refCount:pDevice:", pDevice);
    _RELEASE(pDevice);
    m_adapter = {};
}

//////////////////////////////////////////////////////////////////////
// Resetting device
//////////////////////////////////////////////////////////////////////
void CHW::Reset()
{
    SetBackgroundPreviewEnabled(false);
    ReleaseBackgroundPreviewResources();

    gvk::ModeDesc& desc = m_ChainDesc.BufferDesc;
    desc.Width = Device.dwWidth;
    desc.Height = Device.dwHeight;

    CHK_DX(m_pSwapChain->ResizeTarget(&desc));
    ChooseOutput();
    CHK_DX(ResizeChain(desc.Width, desc.Height));
    CHK_DX(SettleOutput());

    UpdateChainDesc();
}

bool CHW::CheckFormatSupport(const gvk::Format format, const u32 feature) const
{
    u32 supports;

    if (SUCCEEDED(pDevice->CheckFormatSupport(format, &supports)))
    {
        if (supports & feature)
            return true;
    }

    return false;
}

gvk::Format CHW::SelectFormat(gvk::FormatSupport feature, const gvk::Format formats[], size_t count) const
{
    for (size_t i = 0; i < count; ++i)
        if (CheckFormatSupport(formats[i], feature))
            return formats[i];

    return gvk::FORMAT_UNKNOWN;
}

std::pair<u32, u32> CHW::GetSurfaceSize() const
{
    return
    {
        m_ChainDesc.BufferDesc.Width,
        m_ChainDesc.BufferDesc.Height
    };
}


void CHW::SavePipelines()
{
    if (pDevice)
    {
        gvk::SavePipelineCache(pDevice);
    }
}

void CHW::PrewarmPipelines()
{
    if (!pDevice)
        return;
    // The release's journal (the QA sweep's, tools/package/build_shader_pack.ps1): the first start's pipelines.
    constexpr pcstr shipped_name = "shaders_cache_pack" DELIMITER "r6" DELIMITER "pipelines.journal";
    // Once per device: the layer merges it with the first call.
    IReader* shipped = nullptr;
    if (!pipelineJournalSent)
    {
        string_path shipped_path;
        FS.update_path(shipped_path, "$game_data$", shipped_name);
        shipped = FS.exist(shipped_path) ? FS.r_open(shipped_path) : nullptr;
        pipelineJournalSent = true;
    }
    const void* data = shipped ? shipped->pointer() : nullptr;
    const size_t size = shipped ? size_t(shipped->length()) : 0;
    gvk::PrewarmPipelines(pDevice, data, size);
    if (shipped)
        FS.r_close(shipped);
}

void CHW::Present()
{
    // rs_vsync. Adaptive keeps vsync while frames keep up with the refresh and tears the late ones: Vulkan's
    // FIFO_RELAXED where the surface has it (else plain vsync: a mode switch there may recreate the chain).
    // Frame generation paces its own presents: adaptive is vsync there.
    bool bUseVSync = psDeviceFlags.test(rsVSync);
    const bool adaptive = bUseVSync && psVSyncMode == VSyncAdaptive;
    gvk::SetSubmitThread(pDevice, ps_r__submit_thread != 0);
    gvk::SetAdaptiveVsync(m_pSwapChain, adaptive);

    // Without vsync a flip chain still waits for the next refresh unless it is told tearing is acceptable,
    // which is what "vsync off" asks for.
    const UINT presentFlags = bUseVSync ? 0 : gvk::PRESENT_ALLOW_TEARING;

    switch (m_pSwapChain->Present(bUseVSync ? 1 : 0, presentFlags))
    {
    case gvk::STATUS_OCCLUDED:
        if (g_pause_in_background)
            presentTestState = PresentTestState::Occluded;
        break;

    case gvk::ERR_DEVICE_RESET:
        presentTestState = PresentTestState::DeviceReset;
        break;

    case gvk::ERR_DEVICE_REMOVED:
        presentTestState = PresentTestState::DeviceRemoved;
        break;
    }

    CurrentBackBuffer = (CurrentBackBuffer + 1) % BackBufferCount;

}

DeviceState CHW::GetDeviceState()
{
    if (presentTestState == PresentTestState::DeviceReset)
        return DeviceState::NeedReset;

    if (presentTestState == PresentTestState::DeviceRemoved)
    {
        // The frame loop keeps polling a lost device, and this state is never cleared, so the
        // report has to be latched: otherwise it repeats every frame and the diagnostic log
        // carries several identical fatals instead of the one that matters.
        if (deviceRemovedReported)
            return DeviceState::Lost;
        deviceRemovedReported = true;

        // Report what the device actually says: a driver update and a physical removal are only two of
        // the reasons, and the interesting ones (a hung or faulting GPU, an internal driver error,
        // running out of video memory) are indistinguishable without this.
        const HRESULT reason = pDevice ? pDevice->GetDeviceRemovedReason() : E_FAIL;
        FATAL_F("Rendering device lost: %s (reason 0x%08X).\n"
                "This also happens when the graphics driver is updated or the GPU is removed.\n"
                "Please, restart the game.",
            xrDebug::ErrorToString(reason), u32(reason));
        return DeviceState::Lost;
    }

    if (presentTestState == PresentTestState::Occluded)
    {
        if (!g_pause_in_background)
        {
            presentTestState = PresentTestState::None;
            return DeviceState::Normal;
        }

        switch (m_pSwapChain->Present(0, gvk::PRESENT_TEST))
        {
        case S_OK:
            presentTestState = PresentTestState::None;
            break;

        case gvk::STATUS_OCCLUDED:
            // Do not render until we become visible again
            return DeviceState::Lost;

        case gvk::ERR_DEVICE_RESET:
            presentTestState = PresentTestState::DeviceReset;
            return DeviceState::NeedReset;

        case gvk::ERR_DEVICE_REMOVED:
            // Reported by the latched path above on the next poll, which names the real
            // reason. Returning Normal here would have sent the frame loop on to render against
            // a device that is already gone.
            presentTestState = PresentTestState::DeviceRemoved;
            return DeviceState::Lost;
        }
    }

    // The targets, the last pass and the captures are made for one output.
    if (m_outputDue || !gvk::CarriesOutput(m_pSwapChain))
        return DeviceState::NeedReset;

    return DeviceState::Normal;
}

LRESULT CALLBACK CHW::WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    LRESULT result{};
    if (HW.outputWindow == hwnd)
        da_streamline_window_message(message);
    if (HW.outputWindow == hwnd && HW.HandleDwmMessage(message, lParam, result))
        return result;

    if (HW.previousWindowProc)
        return CallWindowProc(HW.previousWindowProc, hwnd, message, wParam, lParam);

    return DefWindowProc(hwnd, message, wParam, lParam);
}

bool CHW::HandleDwmMessage(const UINT message, const LPARAM lParam, LRESULT& result)
{
    if (!backgroundPreviewEnabled)
        return false;

    if (message != WM_DWMSENDICONICTHUMBNAIL && message != WM_DWMSENDICONICLIVEPREVIEWBITMAP)
        return false;

    backgroundPreviewRequestedUntil = GetTickCount64() + 250;
    if (!backgroundPreviewBitmap)
        return false;

    HRESULT status{};
    if (message == WM_DWMSENDICONICTHUMBNAIL)
    {
        const auto thumbnail = CreateScaledBackgroundPreview(HIWORD(lParam), LOWORD(lParam));
        if (!thumbnail)
            return false;

        status = DwmSetIconicThumbnail(outputWindow, thumbnail, 0);
        DeleteObject(thumbnail);
    }
    else
    {
        RECT clientRect{};
        if (!GetClientRect(outputWindow, &clientRect))
            return false;

        const u32 clientWidth = static_cast<u32>(std::max(clientRect.right - clientRect.left, 1L));
        const u32 clientHeight = static_cast<u32>(std::max(clientRect.bottom - clientRect.top, 1L));
        HBITMAP preview = backgroundPreviewBitmap;
        if (backgroundPreviewWidth > clientWidth || backgroundPreviewHeight > clientHeight)
            preview = CreateScaledBackgroundPreview(clientWidth, clientHeight);
        if (!preview)
            return false;

        status = DwmSetIconicLivePreviewBitmap(outputWindow, preview, nullptr, DWM_SIT_DISPLAYFRAME);
        if (preview != backgroundPreviewBitmap)
            DeleteObject(preview);
    }

    if (FAILED(status))
        return false;

    result = 0;
    return true;
}

void CHW::InstallWindowProc(const HWND hwnd)
{
    if (!ThisInstanceIsGlobal() || outputWindow)
        return;

    SetLastError(ERROR_SUCCESS);
    const LONG_PTR previous = SetWindowLongPtr(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&WindowProc));
    if (!previous && GetLastError() != ERROR_SUCCESS)
    {
        Msg("! Failed to install the background preview window procedure: %lu", GetLastError());
        return;
    }

    outputWindow = hwnd;
    previousWindowProc = reinterpret_cast<WNDPROC>(previous);
}

void CHW::RestoreWindowProc()
{
    SetBackgroundPreviewEnabled(false);
    if (outputWindow && previousWindowProc)
        SetWindowLongPtr(outputWindow, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(previousWindowProc));

    outputWindow = nullptr;
    previousWindowProc = nullptr;
}

bool CHW::BackgroundPreviewDue()
{
    if (!outputWindow)
        return false;

    const bool enabled = !g_pause_in_background && IsIconic(outputWindow);
    SetBackgroundPreviewEnabled(enabled);
    if (!enabled)
        return false;

    gvk::Context* context = get_context(CHW::IMM_CTX_ID);
    if (backgroundPreviewCopyPending)
    {
        // Never stall the render thread for a taskbar preview readback.
        const HRESULT copyState = context->GetData(
            backgroundPreviewReady, nullptr, 0, gvk::ASYNC_GETDATA_DONOTFLUSH);
        if (copyState == S_OK)
        {
            gvk::MappedSubresource mapped{};
            if (SUCCEEDED(context->Map(backgroundPreviewStaging, 0, gvk::MAP_READ, 0, &mapped)))
            {
                auto* destination = static_cast<u8*>(backgroundPreviewBits);
                for (u32 row = 0; row < backgroundPreviewHeight; ++row)
                {
                    const auto* source = static_cast<const u8*>(mapped.pData) + row * mapped.RowPitch;
                    auto* target = destination + row * backgroundPreviewWidth * 4;
                    for (u32 column = 0; column < backgroundPreviewWidth; ++column)
                    {
                        if (backgroundPreviewFormat == gvk::FORMAT_R8G8B8A8_UNORM ||
                            backgroundPreviewFormat == gvk::FORMAT_R8G8B8A8_UNORM_SRGB)
                        {
                            target[0] = source[2];
                            target[1] = source[1];
                            target[2] = source[0];
                        }
                        else
                        {
                            target[0] = source[0];
                            target[1] = source[1];
                            target[2] = source[2];
                        }
                        target[3] = 255;
                        source += 4;
                        target += 4;
                    }
                }
                context->Unmap(backgroundPreviewStaging, 0);
                DwmInvalidateIconicBitmaps(outputWindow);
            }
            backgroundPreviewCopyPending = false;
        }
        else if (FAILED(copyState))
            backgroundPreviewCopyPending = false;
    }

    const u64 now = GetTickCount64();
    return !backgroundPreviewCopyPending && now <= backgroundPreviewRequestedUntil && now - backgroundPreviewLastCapture >= 33;
}

void CHW::TakeBackgroundPreview(gvk::Texture2D* picture)
{
    if (!EnsureBackgroundPreviewResources(picture))
        return;
    gvk::Context* context = get_context(CHW::IMM_CTX_ID);
    context->CopyResource(backgroundPreviewStaging, picture);
    context->End(backgroundPreviewReady);
    backgroundPreviewCopyPending = true;
    backgroundPreviewLastCapture = GetTickCount64();
}

void CHW::SetBackgroundPreviewEnabled(const bool enabled)
{
    if (backgroundPreviewEnabled == enabled)
        return;

    backgroundPreviewEnabled = enabled;
    const BOOL value = enabled ? TRUE : FALSE;
    // DWM requests fresh bitmaps only while the minimized preview is active.
    DwmSetWindowAttribute(outputWindow, DWMWA_FORCE_ICONIC_REPRESENTATION, &value, sizeof(value));
    DwmSetWindowAttribute(outputWindow, DWMWA_HAS_ICONIC_BITMAP, &value, sizeof(value));

    if (enabled)
    {
        backgroundPreviewRequestedUntil = GetTickCount64() + 250;
        DwmInvalidateIconicBitmaps(outputWindow);
    }
    else
        ReleaseBackgroundPreviewResources();
}

bool CHW::EnsureBackgroundPreviewResources(gvk::Texture2D* source)
{
    gvk::Texture2DDesc sourceDescription{};
    source->GetDesc(&sourceDescription);
    const bool supportedFormat = sourceDescription.Format == gvk::FORMAT_R8G8B8A8_UNORM ||
        sourceDescription.Format == gvk::FORMAT_R8G8B8A8_UNORM_SRGB ||
        sourceDescription.Format == gvk::FORMAT_B8G8R8A8_UNORM ||
        sourceDescription.Format == gvk::FORMAT_B8G8R8A8_UNORM_SRGB;
    if (!supportedFormat)
        return false;

    if (backgroundPreviewStaging && backgroundPreviewWidth == sourceDescription.Width &&
        backgroundPreviewHeight == sourceDescription.Height &&
        backgroundPreviewFormat == sourceDescription.Format)
        return true;

    ReleaseBackgroundPreviewResources();

    gvk::Texture2DDesc stagingDescription = sourceDescription;
    stagingDescription.MipLevels = 1;
    stagingDescription.ArraySize = 1;
    stagingDescription.SampleDesc.Count = 1;
    stagingDescription.SampleDesc.Quality = 0;
    stagingDescription.Usage = gvk::USAGE_STAGING;
    stagingDescription.BindFlags = 0;
    stagingDescription.CPUAccessFlags = gvk::CPU_ACCESS_READ;
    stagingDescription.MiscFlags = 0;
    if (FAILED(pDevice->CreateTexture2D(&stagingDescription, nullptr, &backgroundPreviewStaging)))
        return false;

    gvk::QueryDesc queryDescription{gvk::QUERY_EVENT, 0};
    if (FAILED(pDevice->CreateQuery(&queryDescription, &backgroundPreviewReady)))
    {
        ReleaseBackgroundPreviewResources();
        return false;
    }

    BITMAPINFO bitmapInfo{};
    bitmapInfo.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bitmapInfo.bmiHeader.biWidth = static_cast<LONG>(sourceDescription.Width);
    bitmapInfo.bmiHeader.biHeight = -static_cast<LONG>(sourceDescription.Height);
    bitmapInfo.bmiHeader.biPlanes = 1;
    bitmapInfo.bmiHeader.biBitCount = 32;
    bitmapInfo.bmiHeader.biCompression = BI_RGB;
    backgroundPreviewBitmap = CreateDIBSection(
        nullptr, &bitmapInfo, DIB_RGB_COLORS, &backgroundPreviewBits, nullptr, 0);
    if (!backgroundPreviewBitmap)
    {
        ReleaseBackgroundPreviewResources();
        return false;
    }

    backgroundPreviewFormat = sourceDescription.Format;
    backgroundPreviewWidth = sourceDescription.Width;
    backgroundPreviewHeight = sourceDescription.Height;
    return true;
}

void CHW::ReleaseBackgroundPreviewResources()
{
    backgroundPreviewCopyPending = false;
    _RELEASE(backgroundPreviewReady);
    _RELEASE(backgroundPreviewStaging);
    if (backgroundPreviewBitmap)
        DeleteObject(backgroundPreviewBitmap);
    backgroundPreviewBitmap = nullptr;
    backgroundPreviewBits = nullptr;
    backgroundPreviewFormat = gvk::FORMAT_UNKNOWN;
    backgroundPreviewWidth = 0;
    backgroundPreviewHeight = 0;
    backgroundPreviewLastCapture = 0;
    backgroundPreviewRequestedUntil = 0;
}

HBITMAP CHW::CreateScaledBackgroundPreview(const u32 maxWidth, const u32 maxHeight) const
{
    if (!backgroundPreviewBits || !maxWidth || !maxHeight)
        return nullptr;

    u32 width = maxWidth;
    u32 height = static_cast<u32>(
        static_cast<u64>(backgroundPreviewHeight) * maxWidth / backgroundPreviewWidth);
    if (height > maxHeight)
    {
        height = maxHeight;
        width = static_cast<u32>(
            static_cast<u64>(backgroundPreviewWidth) * maxHeight / backgroundPreviewHeight);
    }
    width = std::max(width, 1u);
    height = std::max(height, 1u);

    BITMAPINFO destinationInfo{};
    destinationInfo.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    destinationInfo.bmiHeader.biWidth = static_cast<LONG>(width);
    destinationInfo.bmiHeader.biHeight = -static_cast<LONG>(height);
    destinationInfo.bmiHeader.biPlanes = 1;
    destinationInfo.bmiHeader.biBitCount = 32;
    destinationInfo.bmiHeader.biCompression = BI_RGB;

    void* destinationBits{};
    const HBITMAP bitmap = CreateDIBSection(
        nullptr, &destinationInfo, DIB_RGB_COLORS, &destinationBits, nullptr, 0);
    if (!bitmap)
        return nullptr;

    BITMAPINFO sourceInfo{};
    sourceInfo.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    sourceInfo.bmiHeader.biWidth = static_cast<LONG>(backgroundPreviewWidth);
    sourceInfo.bmiHeader.biHeight = -static_cast<LONG>(backgroundPreviewHeight);
    sourceInfo.bmiHeader.biPlanes = 1;
    sourceInfo.bmiHeader.biBitCount = 32;
    sourceInfo.bmiHeader.biCompression = BI_RGB;

    const HDC deviceContext = CreateCompatibleDC(nullptr);
    const HGDIOBJ previousBitmap = SelectObject(deviceContext, bitmap);
    SetStretchBltMode(deviceContext, HALFTONE);
    SetBrushOrgEx(deviceContext, 0, 0, nullptr);
    const int copied = StretchDIBits(deviceContext, 0, 0, width, height, 0, 0,
        backgroundPreviewWidth, backgroundPreviewHeight, backgroundPreviewBits,
        &sourceInfo, DIB_RGB_COLORS, SRCCOPY);
    SelectObject(deviceContext, previousBitmap);
    DeleteDC(deviceContext);

    if (copied == GDI_ERROR)
    {
        DeleteObject(bitmap);
        return nullptr;
    }
    return bitmap;
}
} // namespace xray::render
