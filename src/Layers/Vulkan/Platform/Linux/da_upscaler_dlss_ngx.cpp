// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// NVIDIA DLSS Super Resolution and DLAA through NGX (da_ngx.h): the upscale slot's backend for r__dlss on Linux, with the
// inputs, the modes and the models of the one through Streamline (Platform/Windows/da_upscaler_dlss.cpp).

#include "stdafx.h"

#include "Layers/Vulkan/Core/gvk_commands.h"
#include "Layers/Vulkan/Deferred/da_streamline.h"
#include "Layers/Vulkan/Deferred/da_upscaler.h"
#include "da_ngx.h"

#include <atomic>
#include <mutex>

namespace xray::render
{
namespace
{
constexpr pcstr da_dlss_name = "DLSS (NGX, Vulkan)";

// r__dlss: 1 DLAA, 2 quality, 3 balanced, 4 performance, 5 ultra performance.
NVSDK_NGX_PerfQuality_Value dlss_mode(const int quality)
{
    switch (quality)
    {
    case 1: return NVSDK_NGX_PerfQuality_Value_DLAA;
    case 3: return NVSDK_NGX_PerfQuality_Value_Balanced;
    case 4: return NVSDK_NGX_PerfQuality_Value_MaxPerf;
    case 5: return NVSDK_NGX_PerfQuality_Value_UltraPerformance;
    default: return NVSDK_NGX_PerfQuality_Value_MaxQuality;
    }
}

// The neural network of a mode (r__dlss_model: 0 auto, 1 K, 2 L, 3 M). Auto is NVIDIA's default for the mode, but on the
// GeForce RTX 20 and 30, where the two heaviest cost more than the lower resolution gives back.
NVSDK_NGX_DLSS_Hint_Render_Preset dlss_model(const int quality)
{
    switch (ps_r__dlss_model)
    {
    case 1: return NVSDK_NGX_DLSS_Hint_Render_Preset_K;
    case 2: return NVSDK_NGX_DLSS_Hint_Render_Preset_L;
    case 3: return NVSDK_NGX_DLSS_Hint_Render_Preset_M;
    default: break;
    }
    if (quality >= 4 && da_streamline_rtx_20_or_30())
        return quality == 4 ? NVSDK_NGX_DLSS_Hint_Render_Preset_K : NVSDK_NGX_DLSS_Hint_Render_Preset_M;
    return NVSDK_NGX_DLSS_Hint_Render_Preset_Default;
}

NVSDK_NGX_Resource_VK ngx_texture(const gvk::NativeImage& image, const bool written, const VkImageAspectFlags aspect)
{
    return NVSDK_NGX_Create_ImageView_Resource_VK(static_cast<VkImageView>(image.view), static_cast<VkImage>(image.image),
        { aspect, 0, 1, 0, 1 }, VkFormat(image.format), image.width, image.height, written);
}

class dlss_upscaler final : public IUpscaler
{
    NVSDK_NGX_PerfQuality_Value m_mode{};
    NVSDK_NGX_DLSS_Hint_Render_Preset m_model{};
    u32 m_renderW{}, m_renderH{}, m_displayW{}, m_displayH{};
    bool m_ready{};
    // Made, run and released where the immediate context's commands are recorded (gvk::RunNative) or after a waiting flush.
    NVSDK_NGX_Handle* m_feature{};
    // It could not be made or run: the next Dispatch says so, a frame late.
    std::atomic<bool> m_failed{};
    // 1x1 R32F holding 1.0: the input is exposed already, and DLSS measures no exposure of its own.
    gvk::Texture2D* m_exposure{};
    // The last frame it reconstructed: past a gap the history starts over.
    u32 m_last_frame{};
    bool m_last_valid{};

    bool create_exposure()
    {
        gvk::Texture2DDesc desc{};
        desc.Width = desc.Height = 1;
        desc.MipLevels = desc.ArraySize = 1;
        desc.Format = gvk::FORMAT_R32_FLOAT;
        desc.SampleDesc.Count = 1;
        desc.Usage = gvk::USAGE_DEFAULT;
        desc.BindFlags = gvk::BIND_SHADER_RESOURCE;
        static constexpr float one = 1.f;
        const gvk::SubresourceData data{ &one, sizeof(one), sizeof(one) };
        if (gvk::Succeeded(HW.pDevice->CreateTexture2D(&desc, &data, &m_exposure)))
            return true;
        m_exposure = nullptr;
        Msg("! [DLSS] the exposure texture could not be created");
        return false;
    }

    void release()
    {
        // Every evaluate written before has run and finished past this point.
        if (m_ready)
            gvk::Flush(HW.get_context(CHW::IMM_CTX_ID), true);
        if (m_feature)
        {
            std::lock_guard lock(da_streamline_serial());
            const NVSDK_NGX_Result result = NVSDK_NGX_VULKAN_ReleaseFeature(std::exchange(m_feature, nullptr));
            if (NVSDK_NGX_FAILED(result))
                da_ngx_report("its release", result);
        }
        m_ready = false;
        m_failed = false;
        m_last_valid = false;
        _RELEASE(m_exposure);
    }

    bool create(const VkCommandBuffer command)
    {
        NVSDK_NGX_Parameter* parameters = da_ngx_parameters();
        for (pcstr mode : { NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_DLAA, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Quality,
                 NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Balanced, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Performance,
                 NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraPerformance })
            parameters->Set(mode, u32(m_model));

        NVSDK_NGX_DLSS_Create_Params what{};
        what.Feature = { m_renderW, m_renderH, m_displayW, m_displayH, m_mode };
        // The scene's linear light (CRenderTarget::kSceneFormat), exposed: DLSS' other mode expects a finished picture and
        // works in eight bits. The motion vectors have the size of the render.
        what.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_IsHDR | NVSDK_NGX_DLSS_Feature_Flags_MVLowRes;
        const NVSDK_NGX_Result result =
            NGX_VULKAN_CREATE_DLSS_EXT1(da_ngx_device(), command, 1, 1, &m_feature, parameters, &what);
        if (NVSDK_NGX_FAILED(result))
        {
            m_feature = nullptr;
            da_ngx_report("it could not be made", result);
            return false;
        }
        return true;
    }

    struct work
    {
        gvk::Resource *color, *depth, *velocity, *output, *exposure, *reactive;
        u32 renderW, renderH;
        float jitterX, jitterY, frameTimeMs;
        bool reset;
    };

    bool evaluate(gvk::Context* native, const work& frame)
    {
        gvk::NativeImage color, depth, velocity, output, exposure, reactive;
        if (!gvk::PrepareNativeImage(native, frame.color, false, color) ||
            !gvk::PrepareNativeImage(native, frame.depth, false, depth) ||
            !gvk::PrepareNativeImage(native, frame.velocity, false, velocity) ||
            !gvk::PrepareNativeImage(native, frame.output, true, output) ||
            !gvk::PrepareNativeImage(native, frame.exposure, false, exposure) ||
            (frame.reactive && !gvk::PrepareNativeImage(native, frame.reactive, false, reactive)))
            return false;
        const auto command = static_cast<VkCommandBuffer>(gvk::BeginNative(native));
        if (!command)
            return false;

        NVSDK_NGX_Resource_VK color_in = ngx_texture(color, false, VK_IMAGE_ASPECT_COLOR_BIT);
        NVSDK_NGX_Resource_VK depth_in = ngx_texture(depth, false, VK_IMAGE_ASPECT_DEPTH_BIT);
        NVSDK_NGX_Resource_VK velocity_in = ngx_texture(velocity, false, VK_IMAGE_ASPECT_COLOR_BIT);
        NVSDK_NGX_Resource_VK output_in = ngx_texture(output, true, VK_IMAGE_ASPECT_COLOR_BIT);
        NVSDK_NGX_Resource_VK exposure_in = ngx_texture(exposure, false, VK_IMAGE_ASPECT_COLOR_BIT);
        NVSDK_NGX_Resource_VK reactive_in = ngx_texture(reactive, false, VK_IMAGE_ASPECT_COLOR_BIT);

        NVSDK_NGX_VK_DLSS_Eval_Params d{};
        d.Feature.pInColor = &color_in;
        d.Feature.pInOutput = &output_in;
        d.pInDepth = &depth_in;
        d.pInMotionVectors = &velocity_in;
        d.pInExposureTexture = &exposure_in;
        // The reactive mask: the pixels whose history is worth little (lerp towards current).
        d.pInBiasCurrentColorMask = frame.reactive ? &reactive_in : nullptr;
        d.InPreExposure = 1.f;
        d.InExposureScale = 1.f;
        d.InJitterOffsetX = frame.jitterX;
        d.InJitterOffsetY = frame.jitterY;
        // The buffer holds NDC(current) - NDC(previous), y up; DLSS wants previous - current in render pixels, y down.
        d.InMVScaleX = -0.5f * float(frame.renderW);
        d.InMVScaleY = 0.5f * float(frame.renderH);
        d.InRenderSubrectDimensions = { frame.renderW, frame.renderH };
        d.InReset = frame.reset;
        d.InFrameTimeDeltaInMsec = frame.frameTimeMs;

        std::lock_guard serial(da_streamline_serial());
        NVSDK_NGX_Result result = NVSDK_NGX_Result_Fail;
        if (m_feature || create(command))
        {
            result = NGX_VULKAN_EVALUATE_DLSS_EXT(command, m_feature, da_ngx_parameters(), &d);
            if (NVSDK_NGX_FAILED(result))
                da_ngx_report("its frame", result);
        }
        gvk::EndNative(native);
        return NVSDK_NGX_SUCCEED(result);
    }

public:
    ~dlss_upscaler() override { release(); }

    bool Init(u32 displayW, u32 displayH, int quality) override
    {
        release();
        if (!da_ngx_parameters() || !displayW || !displayH || !create_exposure())
            return false;
        m_mode = dlss_mode(quality);
        m_model = dlss_model(quality);
        m_renderW = Device.dwRenderWidth;
        m_renderH = Device.dwRenderHeight;
        m_displayW = displayW;
        m_displayH = displayH;
        m_ready = true;
        string16 model = "default";
        if (m_model != NVSDK_NGX_DLSS_Hint_Render_Preset_Default)
            xr_sprintf(model, "%c", 'A' + int(m_model) - 1);
        Msg("* [DLSS] ready: %ux%u -> %ux%u, model %s", m_renderW, m_renderH, displayW, displayH, model);
        return true;
    }

    void Shutdown() override { release(); }

    bool Dispatch(const UpscaleFrame& frame) override
    {
        if (!m_ready || !frame.color || !frame.depth || !frame.output || m_failed.exchange(false))
            return false;
        // The feature is made for one size, which only a reset of the renderer changes.
        if (frame.renderW > m_renderW || frame.renderH > m_renderH || frame.displayW != m_displayW ||
            frame.displayH != m_displayH)
            return false;
        // A frame drawn without motion vectors (the save screenshot under the pause menu) has nothing to reconstruct
        // from: it is stretched, and the history starts over on the next frame that has them.
        if (!frame.velocity)
        {
            frame_target()->phase_upscale_identity();
            m_last_valid = false;
            return true;
        }
        const bool contiguous = m_last_valid && m_last_frame + 1 == Device.dwFrame;
        m_last_frame = Device.dwFrame;
        m_last_valid = true;
        const work work{ frame.color, frame.depth, frame.velocity, frame.output, m_exposure, frame.reactive, frame.renderW,
            frame.renderH, frame.jitterX, frame.jitterY, frame.frameTimeMs, frame.reset || !contiguous };
        // The engine's cached state is invalidated by the caller (phase_upscale).
        return gvk::RunNative(HW.get_context(CHW::IMM_CTX_ID), [this, work](gvk::Context* native) {
            if (!evaluate(native, work))
                m_failed = true;
        });
    }

    void RenderSize(int quality, u32 displayW, u32 displayH, u32& renderW, u32& renderH) override
    {
        da_upscaler_default_render_size(UpscalerKind::DLSS, quality, displayW, displayH, renderW, renderH);
        NVSDK_NGX_Parameter* parameters = da_ngx_parameters();
        if (!parameters || quality < 1)
            return;
        u32 w = 0, h = 0, maxW = 0, maxH = 0, minW = 0, minH = 0;
        float sharpness = 0.f;
        std::lock_guard lock(da_streamline_serial());
        const NVSDK_NGX_Result result = NGX_DLSS_GET_OPTIMAL_SETTINGS(
            parameters, displayW, displayH, dlss_mode(quality), &w, &h, &maxW, &maxH, &minW, &minH, &sharpness);
        if (NVSDK_NGX_FAILED(result) || !w || !h)
            return;
        renderW = w;
        renderH = h;
    }

    pcstr Name() override { return da_dlss_name; }
};

IUpscaler* dlss_create() { return xr_new<dlss_upscaler>(); }

const da_upscaler_registrar s_dlss{ { UpscalerKind::DLSS, da_dlss_name, &dlss_create, &da_streamline_dlss } };
} // namespace
} // namespace xray::render
