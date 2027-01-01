// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Intel XeSS Super Resolution (Externals/xess/README.md) in the upscale slot, through libxess.dll (any GPU with Shader
// Model 6.4 and DP4a; the Intel-optimised model on Arc and Iris Xe). The input is the same as FSR's: linear light at
// the frame's exposure, standard depth, motion vectors at render size without the jitter, the reactive mask as XeSS's responsive
// pixel mask. It records into the immediate context's native command list between the layer's Begin/EndNative, on the
// thread that records.

#include "stdafx.h"

#include "da_upscaler.h"
#include "da_xess.h"
#include "Layers/Vulkan/Core/gvk_commands.h"
#include "Layers/Vulkan/Core/gvk_interop.h"

#include <atomic>
#include <utility>

namespace xray::render
{
namespace
{
constexpr pcstr kXessName = "XeSS (Vulkan)";

void xess_message(const char* message, xess_logging_level_t level)
{
    Msg("%s [XeSS] %s", level >= XESS_LOGGING_LEVEL_ERROR ? "!" : "~", message);
}

// A context on this device, or null with the reason in the log.
xess_context_handle_t xess_create(const DaXess& xess, bool quiet)
{
    xess_context_handle_t context = nullptr;
    xess_result_t result = XESS_RESULT_ERROR_UNKNOWN;
    gvk::NativeDeviceInfo device;
    if (HW.pDevice && da_xess_vk_device_ready() && gvk::GetNativeDevice(HW.pDevice, device, nullptr))
    {
        result = xess.CreateContext(static_cast<VkInstance>(device.instance),
            static_cast<VkPhysicalDevice>(device.physicalDevice), static_cast<VkDevice>(device.device), &context);
    }
    if (result != XESS_RESULT_SUCCESS || !context)
    {
        if (!quiet)
            Msg("! [XeSS] context creation failed (%d)", int(result));
        if (context)
            xess.DestroyContext(context);
        return nullptr;
    }
    return context;
}

// Whether XeSS runs on this adapter: a context can be made. Asked once per device.
bool xess_supported()
{
    static const void* asked{};
    static bool answer{};
    if (!HW.pDevice)
        return false;
    if (asked == HW.pDevice)
        return answer;
    const DaXess* xess = da_xess();
    if (!xess)
        return false;
    asked = HW.pDevice;
    xess_context_handle_t context = xess_create(*xess, true);
    answer = context != nullptr;
    if (context)
        xess->DestroyContext(context);
    Msg("* [XeSS] %s on this adapter", answer ? "runs" : "does not run");
    if (!answer || !ps_r__xess)
        da_xess_unload();
    return answer;
}

class xess_upscaler final : public IUpscaler
{
    xess_context_handle_t m_context{};
    u32 m_displayW{}, m_displayH{};
    bool m_resetNext{};
    std::atomic<bool> m_failed{}; // set where it is recorded: the next frame falls back
    string64 m_name{};

public:
    xess_upscaler() { xr_strcpy(m_name, kXessName); }
    ~xess_upscaler() override { Shutdown(); }

    bool Init(u32 displayW, u32 displayH, int quality) override
    {
        Shutdown();
        const DaXess* xess = da_xess();
        if (!xess || !displayW || !displayH)
            return false;
        m_context = xess_create(*xess, false);
        if (!m_context)
            return false;
        xess->SetLoggingCallback(m_context, strstr(Core.Params, "-dxdebug") || strstr(Core.Params, "-vkdebug") ?
            XESS_LOGGING_LEVEL_WARNING : XESS_LOGGING_LEVEL_ERROR, &xess_message);

        // The exposed scene's linear light (CRenderTarget::kSceneFormat) with standard depth and motion
        // vectors at render size; the reactive mask is the responsive one.
        constexpr uint32_t flags = XESS_INIT_FLAG_RESPONSIVE_PIXEL_MASK;
        xess_vk_init_params_t init{};
        init.outputResolution = { displayW, displayH };
        init.qualitySetting = da_xess_quality(quality);
        init.initFlags = flags;
        const xess_result_t result = xess->Init(m_context, &init);
        if (result != XESS_RESULT_SUCCESS)
        {
            Msg("! [XeSS] initialisation failed (%d)", int(result));
            Shutdown();
            return false;
        }
        if (xess->IsOptimalDriver(m_context) == XESS_RESULT_WARNING_OLD_DRIVER)
            Msg("~ [XeSS] the graphics driver is older than XeSS recommends");
        m_displayW = displayW;
        m_displayH = displayH;
        m_resetNext = true;
        m_failed = false;
        xr_sprintf(m_name, "XeSS %u.%u.%u (Vulkan)", xess->version.major, xess->version.minor, xess->version.patch);
        Msg("* [XeSS] ready through [%s]: %ux%u -> %ux%u", m_name, Device.dwRenderWidth, Device.dwRenderHeight,
            displayW, displayH);
        return true;
    }

    void Shutdown() override
    {
        if (!m_context)
            return;
        // Recorded and in-flight work still references the context's resources.
        if (gvk::Context* imm = HW.get_context(CHW::IMM_CTX_ID))
        {
            gvk::Flush(imm, true);
        }
        if (const DaXess* xess = da_xess())
        {
            const xess_result_t result = xess->DestroyContext(m_context);
            if (result != XESS_RESULT_SUCCESS)
                Msg("! [XeSS] context destruction failed (%d)", int(result));
        }
        m_context = nullptr;
        xr_strcpy(m_name, kXessName);
    }

    bool Dispatch(const UpscaleFrame& frame) override
    {
        const DaXess* xess = da_xess();
        if (!m_context || !xess || !frame.color || !frame.depth || !frame.output || m_failed.exchange(false))
            return false;
        if (frame.renderW > m_displayW || frame.renderH > m_displayH || frame.displayW > m_displayW ||
            frame.displayH > m_displayH)
        {
            Msg("! [XeSS] frame %ux%u -> %ux%u exceeds the context (%ux%u)", frame.renderW, frame.renderH,
                frame.displayW, frame.displayH, m_displayW, m_displayH);
            return false;
        }
        // A frame drawn without motion vectors (the save screenshot under the pause menu) has nothing XeSS can
        // reconstruct from (they are required): it is stretched, and the history starts over on the next frame that
        // has them. Not a failure - that would end XeSS for the session.
        if (!frame.velocity)
        {
            frame_target()->phase_upscale_identity();
            m_resetNext = true;
            return true;
        }
        UpscaleFrame recorded = frame;
        recorded.reset |= std::exchange(m_resetNext, false);
        // (On the thread that records: this one would stop for everything recorded before it.)
        return gvk::RunNative(HW.get_context(CHW::IMM_CTX_ID), [this, xess, recorded](gvk::Context* native) {
            if (!Record(native, *xess, recorded))
                m_failed = true;
        });
    }

private:
    bool Record(gvk::Context* imm, const DaXess& xess, const UpscaleFrame& frame)
    {
        // Stored NDC(cur) - NDC(prev), y up; XeSS wants prev - cur in render pixels, y down. The jitter is AMD's
        // convention too: render pixels, y down, the offset the projection carried.
        xess.SetVelocityScale(m_context, -0.5f * float(frame.renderW), 0.5f * float(frame.renderH));

        // The inputs in SHADER_READ_ONLY_OPTIMAL, the output in GENERAL, as XeSS expects them.
        gvk::NativeImage color, depth, velocity, reactive, output;
        if (!gvk::PrepareNativeImage(imm, frame.color, false, color) ||
            !gvk::PrepareNativeImage(imm, frame.depth, false, depth) ||
            !gvk::PrepareNativeImage(imm, frame.output, true, output) ||
            !gvk::PrepareNativeImage(imm, frame.velocity, false, velocity))
            return false;
        if (frame.reactive && !gvk::PrepareNativeImage(imm, frame.reactive, false, reactive))
            return false;
        if (!(output.usage & VK_IMAGE_USAGE_STORAGE_BIT))
        {
            Msg("! [XeSS] the output target has no storage usage");
            return false;
        }
        const auto view = [](const gvk::NativeImage& image, VkImageAspectFlags aspect) {
            xess_vk_image_view_info info{};
            if (!image.image)
                return info;
            info.imageView = static_cast<VkImageView>(image.view);
            info.image = static_cast<VkImage>(image.image);
            info.subresourceRange = { aspect, 0, 1, 0, 1 };
            info.format = VkFormat(image.format);
            info.width = image.width;
            info.height = image.height;
            return info;
        };
        void* command = gvk::BeginNative(imm);
        if (!command)
            return false;
        xess_vk_execute_params_t p{};
        p.colorTexture = view(color, VK_IMAGE_ASPECT_COLOR_BIT);
        p.depthTexture = view(depth, VK_IMAGE_ASPECT_DEPTH_BIT);
        p.velocityTexture = view(velocity, VK_IMAGE_ASPECT_COLOR_BIT);
        p.responsivePixelMaskTexture = view(reactive, VK_IMAGE_ASPECT_COLOR_BIT);
        p.outputTexture = view(output, VK_IMAGE_ASPECT_COLOR_BIT);
        p.jitterOffsetX = frame.jitterX;
        p.jitterOffsetY = frame.jitterY;
        p.exposureScale = 1.f;
        p.resetHistory = frame.reset ? 1u : 0u;
        p.inputWidth = frame.renderW;
        p.inputHeight = frame.renderH;
        const xess_result_t result = xess.Execute(m_context, static_cast<VkCommandBuffer>(command), &p);
        // XeSS bound its own pipelines and descriptor sets: the layer applies the engine's again.
        gvk::EndNative(imm);
        if (result != XESS_RESULT_SUCCESS)
        {
            Msg("! [XeSS] execution failed (%d)", int(result));
            return false;
        }
        return true;
    }

public:
    void RenderSize(int quality, u32 displayW, u32 displayH, u32& renderW, u32& renderH) override
    {
        da_upscaler_default_render_size(UpscalerKind::XeSS, quality, displayW, displayH, renderW, renderH);
    }

    pcstr Name() override { return m_name; }
};

IUpscaler* xess_create_upscaler() { return xr_new<xess_upscaler>(); }

void xess_caps(UpscalerCaps& caps)
{
    if (HW.pDevice)
        caps.xess = xess_supported();
}

const da_upscaler_registrar s_xess{ { UpscalerKind::XeSS, kXessName, &xess_create_upscaler, &xess_supported } };

const struct xess_caps_registrar
{
    xess_caps_registrar() { da_upscaler_register_caps_hook(&xess_caps); }
} s_xess_caps;
} // namespace
} // namespace xray::render
