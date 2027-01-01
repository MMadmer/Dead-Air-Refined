#include "stdafx.h"
#include "xrCore/Debug/CrashReport.h"
#include "xrCore/Hitches.h"
#include "xrCore/Platform/File.h"
#include "xrCore/Tuning.h"
#include "xrEngine/Platform/Window.h"
#include "xrEngine/renderer_required.h"

#include "HW.h"
#include "Settings.h"

#include "StateManager/SamplerStateCache.h"
#include "TextureUtils.h"

#include <SDL3/SDL_video.h>

#include "Layers/Vulkan/Core/gvk_interop.h"
#include "Layers/Vulkan/Core/gvk_present.h"
#include "Layers/Vulkan/Core/vk_api.h"
#include "Layers/Vulkan/Platform/da_xess_vk.h"
#include "Layers/Vulkan/Platform/da_streamline_vk.h"
#include "NativeCaps.h"
#include "da_dxc.h"

extern int g_pause_in_background;

namespace xray::render
{
namespace
{
// configs\engine\taskbar_picture.ltx
struct TaskbarPicture
{
    u32 every;

    void Read(const Tuning::Section& in) { in(every, "every"); }
};
const Tuning::Table<TaskbarPicture> g_taskbar_picture{"engine_taskbar_picture"};

// What the SDKs sharing the Vulkan device need of the instance: Streamline's, then XeSS's.
void da_vk_requirements(gvk::ExternalRequirements& out)
{
    da_streamline_vk_requirements(out);
    da_xess_vk_instance_extensions(out.instanceExtensions);
}
void da_vk_device_extensions(void* instance, void* physical_device, std::vector<const char*>& out)
{
    da_streamline_vk_device_extensions(instance, physical_device, out);
    da_xess_vk_device_extensions(instance, physical_device, out);
}
} // namespace

// The -vk_no_* switches as the layer's NativeFeature bits: every fallback can be tested on hardware
// that has everything.
u32 xrRender_vulkan_disabled_features()
{
    struct Switch
    {
        pcstr key;
        u32 bit;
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
        {"-vk_no_marks", gvk::NativeFeatureMarks},
        {"-vk_no_shared_memory", gvk::NativeFeatureSharedMemory},
    };
    u32 bits = 0;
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
    Msg("* GPU [vendor:%X]-[device:%X]: %s", Desc.VendorId, Desc.DeviceId, Desc.Description);

    Caps.id_vendor = Desc.VendorId;
    Caps.id_device = Desc.DeviceId;

    // NVIDIA Streamline (DLSS, Reflex) is initialised before the device exists; its Vulkan side hooks
    // the instance and device the layer creates (da_streamline.cpp).
    if (ThisInstanceIsGlobal())
        da_streamline_init(Desc);

    // The device and its immediate context come from the Vulkan layer (gvk).
    // -vkdebug: validation layer (needs the Vulkan SDK), -vksync: synchronization validation as well,
    // -vkstats: the layer's work counters, -vklabels: debug labels for capture tools.
    gvk::Result created;
    auto& pContext = device_contexts[CHW::IMM_CTX_ID];
    {
        // The driver's pipeline binaries persist next to the shader cache.
        string_path pipelineCache;
        FS.update_path(pipelineCache, "$app_data_root$", "shaders_cache_grizzly" DELIMITER "r6" DELIMITER "pipelines.bin");
        VerifyPath(pipelineCache);

        gvk::DeviceCreateInfo info;
        info.adapter = Desc.Id;
        info.validation = !!strstr(Core.Params, "-vkdebug");
        info.syncValidation = !!strstr(Core.Params, "-vksync");
        info.stats = !!strstr(Core.Params, "-vkstats");
        info.strictVsync = !!strstr(Core.Params, "-vsync_strict");
        info.labels = !!strstr(Core.Params, "-vklabels");
        if (ThisInstanceIsGlobal())
            info.pipelineCachePath = Platform::native_path(pipelineCache);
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
            info.instanceCreated = &da_streamline_vk_instance_created;
            info.deviceExtensions = &da_vk_device_extensions;
            info.deviceFeatures = &da_xess_vk_device_features;
            info.deviceCreated = &da_streamline_vk_device_created;
            info.deviceProc = &da_streamline_vk_device_proc;
            // AMD FSR frame generation presents and acquires on queues of its own.
            info.presentQueues = 2;
            // The loading screen's presenter draws its window with this device (gvk_loading.cpp).
            info.loadingQueue = true;
        }
        created = gvk::CreateDevice(info, &pDevice, &pContext, &FeatureLevel);
        if (ThisInstanceIsGlobal() && !ps_r__xess)
            da_xess_unload();
    }

    if (gvk::Succeeded(created))
    {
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
                created = gvk::Result::Failed;
            }
        }
    }

    if (gvk::Failed(created))
    {
        Valid = false;
        if (!ThisInstanceIsGlobal())
            return;
        // The adapter passed the probe and still failed.
        string128 details;
        xr_sprintf(details, "the Vulkan device could not be created: %s", gvk::Text(created));
        renderer_vulkan_required(details);
    }

    gvk::ReleaseAdapters();
    _SHOW_REF("* CREATE: DeviceREF:", pDevice);

    // Create deferred contexts
    if (ThisInstanceIsGlobal())
    {
        for (int id = 0; id < R__NUM_PARALLEL_CONTEXTS; ++id)
        {
            created = pDevice->CreateDeferredContext(0, &device_contexts[id]);
            VERIFY(gvk::Succeeded(created));
        }
    }

    void* const window = Platform::system_window(sdlWnd);
    if (!window)
    {
        Msg("! Failed to retrieve the window's handle: %s", SDL_GetError());
        Valid = false;
        return;
    }

    if (ThisInstanceIsGlobal())
        m_taskbar.attach(window, &da_streamline_window_message);

    if (!CreateSwapChain2(window))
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

    CrashReporter::SetGpuInfo(Desc.Description, Desc.VendorId, Desc.DeviceId,
        Desc.DedicatedVideoMemory, Desc.SharedSystemMemory, FeatureLevel, Desc.DriverVersion);
}

bool CHW::UpdateChainDesc()
{
    if (!m_pSwapChain || gvk::Failed(m_pSwapChain->GetDesc(&m_ChainDesc)))
        return false;

    if (ThisInstanceIsGlobal())
        Msg("* Swap chain: %ux%u", m_ChainDesc.BufferDesc.Width, m_ChainDesc.BufferDesc.Height);

    return true;
}

// What the window's display says now; the chain's presents follow its refresh rate.
void CHW::ReadDisplay()
{
    m_display = display_output::Read(m_window);
    if (m_pSwapChain)
        gvk::SetRefreshRate(m_pSwapChain, m_display.refresh_rate);
}

// The output the settings and the display allow; the chain is made for it next.
void CHW::ChooseOutput()
{
    const auto wanted = display_output::Kind(ps_r__hdr_output);
    ReadDisplay();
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

gvk::Result CHW::ResizeChain(u32 width, u32 height)
{
    return m_pSwapChain->ResizeBuffers(
        m_ChainDesc.BufferCount, width, height, display_output::ChainFormat(m_output), m_ChainDesc.Flags);
}

// The chain is made: a surface without the colours of an HDR output is given sRGB.
gvk::Result CHW::SettleOutput()
{
    gvk::Result settled = gvk::Result::Ok;
    if (!gvk::CarriesOutput(m_pSwapChain))
    {
        Msg("! [hdr] the window's surface takes no %s: it is given sRGB", display_output::Name(m_output));
        m_output = display_output::Kind::SDR;
        settled = ResizeChain(m_ChainDesc.BufferDesc.Width, m_ChainDesc.BufferDesc.Height);
    }
    else if (OutputIsHdr())
    {
        const display_output::Levels levels = OutputLevels();
        Msg("* [hdr] %s: white at %.0f nits, up to %.0f nits (the display states %.0f and %.0f)", display_output::Name(m_output),
            levels.paper_nits, levels.peak_nits, m_display.white_nits, m_display.peak_nits);
    }
    Caps.fTarget = TextureUtils::ConvertTextureFormat(display_output::ChainFormat(m_output));
    return settled;
}

display_output::Levels CHW::OutputLevels() const
{
    return display_output::ChooseLevels(ps_r__hdr_paper_white, ps_r__hdr_peak, m_display);
}

void CHW::OnDisplayChanged()
{
    const bool hdr = m_display.hdr;
    ReadDisplay();
    if (m_display.hdr != hdr)
        m_outputDue =
            display_output::Choose(display_output::Kind(ps_r__hdr_output), m_display, ps_r__framegen >= 2) != m_output;
}

bool CHW::CreateSwapChain2(void* window)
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
    if (gvk::Failed(gvk::CreateSwapChainForWindow(pDevice, window, &desc, &swapchain)))
        return false;
    m_pSwapChain = swapchain;
    gvk::SetRefreshRate(m_pSwapChain, m_display.refresh_rate);

    if (!UpdateChainDesc() || gvk::Failed(SettleOutput()))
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
    m_taskbar.detach();
    ReleaseBackgroundPreviewResources();

    // Streamline goes before the swap chain and the device it was given.
    if (ThisInstanceIsGlobal())
    {
        da_dxc_log_stats();
        da_streamline_shutdown();
    }

    if (ThisInstanceIsGlobal()) // only if we are global HW
        SSManager.ClearStateArray();
    _SHOW_REF("refCount:m_pSwapChain", m_pSwapChain);
    _RELEASE(m_pSwapChain);

    for (int id = 0; id < R__NUM_CONTEXTS; ++id)
    {
        _SHOW_REF("refCount:pContext", device_contexts[id]);
        _RELEASE(device_contexts[id]);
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
    m_taskbar.enable(false);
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

    if (gvk::Succeeded(pDevice->CheckFormatSupport(format, &supports)))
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
    const u32 presentFlags = bUseVSync ? 0 : gvk::PRESENT_ALLOW_TEARING;

    switch (m_pSwapChain->Present(bUseVSync ? 1 : 0, presentFlags))
    {
    case gvk::Result::Occluded:
        if (g_pause_in_background)
            presentTestState = PresentTestState::Occluded;
        break;

    case gvk::Result::DeviceLost:
        presentTestState = PresentTestState::DeviceRemoved;
        break;

    default: break;
    }

    CurrentBackBuffer = (CurrentBackBuffer + 1) % BackBufferCount;

}

DeviceState CHW::GetDeviceState()
{
    if (presentTestState == PresentTestState::DeviceRemoved)
    {
        // The frame loop keeps polling a lost device, and this state is never cleared, so the
        // report has to be latched: otherwise it repeats every frame and the diagnostic log
        // carries several identical fatals instead of the one that matters.
        if (deviceRemovedReported)
            return DeviceState::Lost;
        deviceRemovedReported = true;

        // The passes the card stood in and what the driver says of the fault are in the log already
        // (gvk::impl::Device::ReportLost).
        FATAL("Rendering device lost.\n"
              "This also happens when the graphics driver is updated or the GPU is removed.\n"
              "Please, restart the game.");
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
        case gvk::Result::Ok:
            presentTestState = PresentTestState::None;
            break;

        case gvk::Result::Occluded:
            // Do not render until we become visible again
            return DeviceState::Lost;

        case gvk::Result::DeviceLost:
            // Reported by the latched path above on the next poll, which names the real
            // reason. Returning Normal here would have sent the frame loop on to render against
            // a device that is already gone.
            presentTestState = PresentTestState::DeviceRemoved;
            return DeviceState::Lost;

        default: break;
        }
    }

    // The targets, the last pass and the captures are made for one output.
    if (m_outputDue || !gvk::CarriesOutput(m_pSwapChain))
        return DeviceState::NeedReset;

    return DeviceState::Normal;
}

bool CHW::BackgroundPreviewDue()
{
    const bool on = !g_pause_in_background && m_taskbar.minimized();
    m_taskbar.enable(on);
    if (!on)
    {
        ReleaseBackgroundPreviewResources();
        return false;
    }
    ReadBackgroundPreview();
    return !backgroundPreviewCopyPending && m_taskbar.wanted() &&
        CPU::Microseconds() / 1000 - backgroundPreviewLastCapture >= g_taskbar_picture->every;
}

// The picture taken last goes to the taskbar once the card is done with it: the render thread never waits for one.
void CHW::ReadBackgroundPreview()
{
    if (!backgroundPreviewCopyPending)
        return;
    gvk::Context* context = get_context(CHW::IMM_CTX_ID);
    const gvk::Result state = context->GetData(backgroundPreviewReady, nullptr, 0, gvk::ASYNC_GETDATA_DONOTFLUSH);
    if (state != gvk::Result::Ok && !gvk::Failed(state))
        return;
    backgroundPreviewCopyPending = false;

    const u32 width = backgroundPreviewDesc.Width, height = backgroundPreviewDesc.Height;
    u32* target = state == gvk::Result::Ok ? m_taskbar.picture({ width, height }) : nullptr;
    gvk::MappedSubresource mapped{};
    if (!target || gvk::Failed(context->Map(backgroundPreviewStaging, 0, gvk::MAP_READ, 0, &mapped)))
        return;
    const bool redFirst = backgroundPreviewDesc.Format == gvk::FORMAT_R8G8B8A8_UNORM || backgroundPreviewDesc.Format == gvk::FORMAT_R8G8B8A8_UNORM_SRGB;
    for (u32 row = 0; row < height; ++row, target += width)
    {
        const u32* source = reinterpret_cast<const u32*>(static_cast<const u8*>(mapped.pData) + size_t(row) * mapped.RowPitch);
        for (u32 column = 0; column < width; ++column)
        {
            const u32 pixel = source[column];
            target[column] = 0xff000000 | (redFirst ? (pixel & 0xff) << 16 | (pixel & 0xff00) | (pixel >> 16 & 0xff) : pixel);
        }
    }
    context->Unmap(backgroundPreviewStaging, 0);
    m_taskbar.show();
}

void CHW::TakeBackgroundPreview(gvk::Texture2D* picture)
{
    if (!EnsureBackgroundPreviewResources(picture))
        return;
    gvk::Context* context = get_context(CHW::IMM_CTX_ID);
    context->CopyResource(backgroundPreviewStaging, picture);
    context->End(backgroundPreviewReady);
    backgroundPreviewCopyPending = true;
    backgroundPreviewLastCapture = CPU::Microseconds() / 1000;
}

bool CHW::EnsureBackgroundPreviewResources(gvk::Texture2D* source)
{
    gvk::Texture2DDesc desc{};
    source->GetDesc(&desc);
    if (desc.Format != gvk::FORMAT_R8G8B8A8_UNORM && desc.Format != gvk::FORMAT_R8G8B8A8_UNORM_SRGB &&
        desc.Format != gvk::FORMAT_B8G8R8A8_UNORM && desc.Format != gvk::FORMAT_B8G8R8A8_UNORM_SRGB)
        return false;
    if (backgroundPreviewStaging && backgroundPreviewDesc.Width == desc.Width && backgroundPreviewDesc.Height == desc.Height &&
        backgroundPreviewDesc.Format == desc.Format)
        return true;

    ReleaseBackgroundPreviewResources();
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;
    desc.Usage = gvk::USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = gvk::CPU_ACCESS_READ;
    desc.MiscFlags = 0;
    const gvk::QueryDesc ready{ gvk::QUERY_EVENT, 0 };
    if (gvk::Failed(pDevice->CreateTexture2D(&desc, nullptr, &backgroundPreviewStaging)) ||
        gvk::Failed(pDevice->CreateQuery(&ready, &backgroundPreviewReady)))
    {
        ReleaseBackgroundPreviewResources();
        return false;
    }
    backgroundPreviewDesc = desc;
    return true;
}

void CHW::ReleaseBackgroundPreviewResources()
{
    backgroundPreviewCopyPending = false;
    _RELEASE(backgroundPreviewReady);
    _RELEASE(backgroundPreviewStaging);
    m_taskbar.drop_picture();
}
} // namespace xray::render
