// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// NVIDIA DLSS frame generation on Vulkan (docs/dead-air/VULKAN_RENDERER.md, 7) through Streamline (sl.dlss_g): the
// IFrameGen backend for r__framegen st_fg_dlss (2x) to st_fg_dlss_x6. While sl.dlss_g is loaded it takes the swap
// chain over inside Streamline's entry points, which the layer calls for every chain: the host renders into images
// of the plugin, and the plugin presents the rendered and the generated frames from a thread of its own. It
// generates at every present from the depth, the motion vectors and the hudless frame tagged here for the frame the
// present belongs to (the PC latency markers carry the same frame token). Reflex low latency runs with it: the
// plugin refuses to work without.
//
// The options and the tags are sent where the immediate context's commands are recorded: the present they have to
// come before is made there too.

#include "stdafx.h"

#include "da_framegen.h"
#include "da_streamline_sl.h"
#include "Layers/Vulkan/Core/gvk_commands.h"
#include "Layers/Vulkan/Core/gvk_interop.h"

#include <vulkan/vulkan.h>

namespace xray::render
{
namespace
{
// Streamline's swap chain with sl.dlss_g in it. A static object: the layer keeps it until the chain goes.
class dlssg_vk_swapchain_provider final : public gvk::SwapChainProvider
{
    VkDevice m_device{};
    PFN_vkCreateSwapchainKHR m_create{};
    PFN_vkDestroySwapchainKHR m_destroy{};
    PFN_vkGetSwapchainImagesKHR m_images{};
    PFN_vkAcquireNextImageKHR m_acquire{};
    PFN_vkQueuePresentKHR m_present{};

    bool Resolve()
    {
        gvk::NativeDeviceInfo device;
        if (!gvk::GetNativeDevice(HW.pDevice, device, nullptr))
            return false;
        m_device = static_cast<VkDevice>(device.device);
        // Streamline's entry points, behind the gate every present and chain of the process goes through.
        const auto gated = [](auto& function, pcstr name) {
            function = reinterpret_cast<std::remove_reference_t<decltype(function)>>(gvk::SwapChainGateFunction(HW.pDevice, name));
        };
        gated(m_create, "vkCreateSwapchainKHR");
        gated(m_destroy, "vkDestroySwapchainKHR");
        gated(m_images, "vkGetSwapchainImagesKHR");
        gated(m_present, "vkQueuePresentKHR");
        // An acquire waits for the plugin's presenter: nothing of the process is held meanwhile.
        m_acquire = reinterpret_cast<PFN_vkAcquireNextImageKHR>(da_streamline_vk_device_proc("vkAcquireNextImageKHR"));
        return m_create && m_destroy && m_images && m_present && m_acquire;
    }

public:
    int Create(const void* createInfo, void* swapchain) override
    {
        if (!Resolve() || !da_streamline_dlssg_load(true))
            return VK_ERROR_INITIALIZATION_FAILED;
        const VkResult result = m_create(m_device, static_cast<const VkSwapchainCreateInfoKHR*>(createInfo), nullptr,
            static_cast<VkSwapchainKHR*>(swapchain));
        if (result != VK_SUCCESS)
            da_streamline_dlssg_load(false);
        return result;
    }

    void Destroy(void* swapchain, bool last) override
    {
        if (swapchain)
        {
            m_destroy(m_device, static_cast<VkSwapchainKHR>(swapchain), nullptr);
            gvk::WaitForEveryQueue(HW.pDevice);
        }
        // Out of every later chain, which then presents straight to the display.
        if (last)
            da_streamline_dlssg_load(false);
    }

    int GetImages(void* swapchain, u32* count, void* images) override
    {
        return m_images(m_device, static_cast<VkSwapchainKHR>(swapchain), count, static_cast<VkImage*>(images));
    }

    int Acquire(void* swapchain, u64 timeout, void* semaphore, u32* index) override
    {
        return m_acquire(m_device, static_cast<VkSwapchainKHR>(swapchain), timeout, static_cast<VkSemaphore>(semaphore),
            VK_NULL_HANDLE, index);
    }

    int Present(void* queue, const void* presentInfo) override
    {
        return m_present(static_cast<VkQueue>(queue), static_cast<const VkPresentInfoKHR*>(presentInfo));
    }

    // The plugin keeps the presenting queue until it has read the frame.
    bool PresentsUnderQueueLock() const override { return true; }
    // NVIDIA's guide (22.5) supports no VSync with frame generation here.
    bool TakesVsync() const override { return false; }
};
dlssg_vk_swapchain_provider g_dlssg_vk_swapchain;

class dlssg_vk_framegen final : public IFrameGen
{
    u32 m_generated{ 1 };
    bool m_initialised{};
    bool m_active{};

    // How often the runtime's state is read, in presents.
    static constexpr u32 kStatusInterval = 60;
    // Readings the report of what reaches the display is made of.
    static constexpr u32 kReportSamples = 10;

    // Touched on the recording thread alone from Init to Shutdown.
    struct recorded_state
    {
        bool applied{}, on{};
        u32 statusCountdown{ kStatusInterval };
        u32 lastStatus{};
        u32 samples{}, shown{};
    } m_recorded;

    static gvk::Context* Immediate() { return HW.get_context(CHW::IMM_CTX_ID); }

    // Options are sent only when they change. Recording thread.
    void Apply(bool on)
    {
        const StreamlineFunctions& fn = da_sl();
        if (!fn.dlssgSetOptions || (m_recorded.applied && m_recorded.on == on))
            return;
        sl::DLSSGOptions options{};
        options.mode = on ? sl::DLSSGMode::eOn : sl::DLSSGMode::eOff;
        options.numFramesToGenerate = m_generated;
        // Menus switch it off and on again: its resources stay meanwhile, coming back is smooth.
        options.flags = sl::DLSSGFlags::eRetainResourcesWhenOff;
        // Beside the next frame: on an RTX 3070 2x costs 4.5 ms of it, 6 ms when the presenting queue waits.
        options.queueParallelismMode = sl::DLSSGQueueParallelismMode::eBlockNoClientQueues;
        // The scene is generated without the interface, which is laid over it again (Interface tells where it is).
        options.enableUserInterfaceRecomposition = sl::Boolean::eTrue;
        const sl::Result result = fn.dlssgSetOptions(sl::ViewportHandle{ da_sl_viewport_id }, options);
        if (result != sl::Result::eOk)
            da_sl_report("slDLSSGSetOptions", result);
        m_recorded.applied = true;
        m_recorded.on = on;
    }

    // Nothing valid to generate from (menus, loading): the tags must not point at stale frames. Recording thread.
    static void ClearTags(const sl::FrameToken& token)
    {
        constexpr auto lifecycle = sl::ResourceLifecycle::eValidUntilPresent;
        const sl::ResourceTag tags[] = {
            { nullptr, sl::kBufferTypeDepth, lifecycle },
            { nullptr, sl::kBufferTypeMotionVectors, lifecycle },
            { nullptr, sl::kBufferTypeHUDLessColor, lifecycle },
            { nullptr, sl::kBufferTypeUIAlpha, lifecycle },
        };
        const sl::Result result = slSetTagForFrame(token, sl::ViewportHandle{ da_sl_viewport_id }, tags,
            u32(std::size(tags)), nullptr);
        if (result != sl::Result::eOk)
            da_sl_report("slSetTagForFrame(DLSS-G, none)", result);
    }

    // What the runtime made of the last presents: a failure goes to the log once per change, and one line shows that
    // the generated frames reached the display. Recording thread.
    void CheckStatus()
    {
        if (--m_recorded.statusCountdown)
            return;
        m_recorded.statusCountdown = kStatusInterval;
        const StreamlineFunctions& fn = da_sl();
        sl::DLSSGState state{};
        if (!fn.dlssgGetState ||
            fn.dlssgGetState(sl::ViewportHandle{ da_sl_viewport_id }, state, nullptr) != sl::Result::eOk)
            return;
        // Frames shown for the last present, the rendered one among them.
        m_recorded.shown += state.numFramesActuallyPresented;
        if (++m_recorded.samples == kReportSamples)
            Msg("* [DLSS-G] %.1f frames shown for a rendered one", float(m_recorded.shown) / kReportSamples);
        const u32 status = u32(state.status);
        if (status == m_recorded.lastStatus)
            return;
        m_recorded.lastStatus = status;
        if (!status)
        {
            Msg("* [DLSS-G] runtime status ok");
            return;
        }
        Msg("! [DLSS-G] runtime status 0x%x:%s%s%s%s", status,
            status & u32(sl::DLSSGStatus::eFailResolutionTooLow) ? " resolution too low" : "",
            status & u32(sl::DLSSGStatus::eFailReflexNotDetectedAtRuntime) ? " Reflex not detected" : "",
            status & u32(sl::DLSSGStatus::eFailHDRFormatNotSupported) ? " back buffer format" : "",
            status & u32(sl::DLSSGStatus::eFailCommonConstantsInvalid) ? " constants" : "");
    }

public:
    ~dlssg_vk_framegen() override { Shutdown(); }

    pcstr Name() const override { return "NVIDIA DLSS frame generation (Vulkan)"; }

    gvk::SwapChainProvider* Provider() override { return &g_dlssg_vk_swapchain; }

    bool Init(u32 displayW, u32 displayH, u32 generated) override
    {
        Shutdown();
        // The plugin came in with the swap chain.
        if (!da_streamline_dlssg() || !da_sl().dlssgSetOptions)
            return false;
        m_generated = std::clamp(generated, 1u, da_streamline_dlssg_max());
        m_recorded = {};
        m_active = false;
        m_initialised = true;
        const u32 refreshRate = CRenderDevice::WholeRate(HW.WindowDisplay().refresh_rate); // 0: unknown
        da_streamline_dlssg_pacing(true, refreshRate);
        gvk::RunNative(Immediate(), [this](gvk::Context*) {
            std::lock_guard serial(da_streamline_serial());
            Apply(false);
        });
        Msg("* [DLSS-G] ready: %ux%u, %ux, display %u Hz", displayW, displayH, m_generated + 1, refreshRate);
        return true;
    }

    void Shutdown() override
    {
        if (!m_initialised)
            return;
        SetActive(false);
        // Past every present that still generates and every command that names this object.
        gvk::Flush(Immediate(), true);
        // The plugin generates on queues of its own, beside our frames.
        gvk::WaitForEveryQueue(HW.pDevice);
        {
            std::lock_guard serial(da_streamline_serial());
            const sl::Result result = slFreeResources(sl::kFeatureDLSS_G, sl::ViewportHandle{ da_sl_viewport_id });
            if (result != sl::Result::eOk)
                da_sl_report("slFreeResources(DLSS-G)", result);
        }
        da_streamline_dlssg_pacing(false);
        m_initialised = false;
    }

    void Prepare(const FrameGenFrame& frame) override
    {
        const sl::FrameToken* token = da_sl_frame();
        if (!m_initialised || !m_active || !token || !frame.depth || !frame.velocity || !frame.hudless)
            return;

        // The constants of the frame: DLSS Super Resolution may have set them already (the same).
        StreamlineCamera camera;
        camera.view = frame.view;
        camera.project = frame.project;
        camera.prevView = frame.prevView;
        camera.prevProject = frame.prevProject;
        camera.nearZ = frame.nearZ;
        camera.farZ = frame.farZ;
        camera.fovY = frame.fovY;
        camera.renderW = frame.renderW;
        camera.renderH = frame.renderH;
        camera.jitterX = frame.jitterX;
        camera.jitterY = frame.jitterY;
        camera.reset = frame.reset;
        if (!da_sl_constants(camera))
            return;

        struct
        {
            gvk::Resource *depth, *velocity, *hudless;
            const sl::FrameToken* token;
            sl::Extent render, display;
        } const work{ frame.depth, frame.velocity, frame.hudless, token, { 0, 0, frame.renderW, frame.renderH },
            { 0, 0, frame.displayW, frame.displayH } };
        gvk::RunNative(Immediate(), [this, work](gvk::Context* native) {
            std::lock_guard serial(da_streamline_serial());
            gvk::NativeImage depth, velocity, hudless;
            if (!gvk::PrepareNativeImage(native, work.depth, false, depth) ||
                !gvk::PrepareNativeImage(native, work.velocity, false, velocity) ||
                !gvk::PrepareNativeImage(native, work.hudless, false, hudless))
            {
                Apply(false);
                return;
            }
            sl::CommandBuffer* command = gvk::BeginNative(native);
            if (!command)
            {
                Apply(false);
                return;
            }
            sl::Resource resources[] = { da_sl_texture(depth), da_sl_texture(velocity), da_sl_texture(hudless) };
            // The plugin takes copies: it reads them beside the next frame, which writes all three again.
            constexpr auto lifecycle = sl::ResourceLifecycle::eOnlyValidNow;
            const sl::ResourceTag tags[] = {
                { &resources[0], sl::kBufferTypeDepth, lifecycle, &work.render },
                { &resources[1], sl::kBufferTypeMotionVectors, lifecycle, &work.render },
                { &resources[2], sl::kBufferTypeHUDLessColor, lifecycle, &work.display },
            };
            const sl::Result result = slSetTagForFrame(*work.token, sl::ViewportHandle{ da_sl_viewport_id }, tags,
                u32(std::size(tags)), command);
            gvk::EndNative(native);
            if (result != sl::Result::eOk)
                da_sl_report("slSetTagForFrame(DLSS-G)", result);
            Apply(result == sl::Result::eOk);
            CheckStatus();
        });
    }

    // By the hudless frame alone the plugin takes what is small or pale for a part of the scene: the dot of the sight
    // went along with the turning view and was seen twice.
    bool WantsInterface() const override { return true; }

    void Interface(gvk::Resource* alpha, u32 displayW, u32 displayH) override
    {
        const sl::FrameToken* token = da_sl_frame();
        if (!m_initialised || !m_active || !token || !alpha)
            return;
        gvk::RunNative(Immediate(), [alpha, token, extent = sl::Extent{ 0, 0, displayW, displayH }](gvk::Context* native) {
            std::lock_guard serial(da_streamline_serial());
            gvk::NativeImage image;
            if (!gvk::PrepareNativeImage(native, alpha, false, image))
                return;
            sl::CommandBuffer* command = gvk::BeginNative(native);
            if (!command)
                return;
            sl::Resource resource = da_sl_texture(image);
            const sl::ResourceTag tag{ &resource, sl::kBufferTypeUIAlpha, sl::ResourceLifecycle::eOnlyValidNow, &extent };
            const sl::Result result = slSetTagForFrame(*token, sl::ViewportHandle{ da_sl_viewport_id }, &tag, 1, command);
            gvk::EndNative(native);
            if (result != sl::Result::eOk)
                da_sl_report("slSetTagForFrame(DLSS-G, the interface)", result);
        });
    }

    void SetActive(bool active) override
    {
        // On waits for Prepare, off goes before the next present, which then shows the rendered frame alone.
        if (m_active && !active)
        {
            if (const sl::FrameToken* token = da_sl_frame())
            {
                gvk::RunNative(Immediate(), [this, token](gvk::Context*) {
                    std::lock_guard serial(da_streamline_serial());
                    ClearTags(*token);
                    Apply(false);
                });
            }
        }
        m_active = active;
    }
};

IFrameGen* dlssg_vk_create() { return xr_new<dlssg_vk_framegen>(); }

const da_framegen_registrar s_dlssg_vk{ { 2, "NVIDIA DLSS frame generation", &dlssg_vk_create, &da_streamline_dlssg,
    &da_streamline_dlssg_max } };
} // namespace
} // namespace xray::render
