// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// NVIDIA DLSS Super Resolution and DLAA through Streamline (sl.dlss): the upscale slot's backend for
// r__dlss. The input is the scene's linear light at the frame's exposure; the common constants it sets are the frame's,
// DLSS-G reads them too.

#include "stdafx.h"

#include "da_upscaler.h"
#include "da_streamline_sl.h"
#include "Layers/Vulkan/Core/gvk_commands.h"
#include <atomic>
#include <mutex>

namespace xray::render
{
namespace
{
constexpr pcstr da_dlss_name = "DLSS (Streamline, Vulkan)";

// r__dlss: 1 DLAA, 2 quality, 3 balanced, 4 performance, 5 ultra performance.
sl::DLSSMode dlss_mode(int quality)
{
    switch (quality)
    {
    case 1: return sl::DLSSMode::eDLAA;
    case 2: return sl::DLSSMode::eMaxQuality;
    case 3: return sl::DLSSMode::eBalanced;
    case 4: return sl::DLSSMode::eMaxPerformance;
    case 5: return sl::DLSSMode::eUltraPerformance;
    default: return sl::DLSSMode::eOff;
    }
}

// The neural network of a mode (r__dlss_model: 0 auto, 1 K, 2 L, 3 M). Auto is NVIDIA's default for the mode, which
// follows the library's updates: today K, M in performance, L in ultra performance. The last two cost the GeForce RTX 20
// and 30 more than the lower resolution gives back (at 2560x1440 an RTX 3070 takes 2.4 ms for K, 5.1 for M, 6.5 for L),
// so there auto takes the next lighter one.
sl::DLSSPreset dlss_model(int quality)
{
    switch (ps_r__dlss_model)
    {
    case 1: return sl::DLSSPreset::ePresetK;
    case 2: return sl::DLSSPreset::ePresetL;
    case 3: return sl::DLSSPreset::ePresetM;
    default: break;
    }
    if (quality >= 4 && da_streamline_rtx_20_or_30())
        return quality == 4 ? sl::DLSSPreset::ePresetK : sl::DLSSPreset::ePresetM;
    return sl::DLSSPreset::eDefault;
}

sl::DLSSOptions dlss_options(int quality, sl::DLSSPreset model, u32 displayW, u32 displayH)
{
    sl::DLSSOptions options{};
    options.mode = dlss_mode(quality);
    options.outputWidth = displayW;
    options.outputHeight = displayH;
    options.dlaaPreset = options.qualityPreset = options.balancedPreset = options.performancePreset =
        options.ultraPerformancePreset = model;
    // The scene's linear light (CRenderTarget::kSceneFormat), exposed: DLSS' other mode expects a finished picture and
    // works in eight bits. Exposure 1 comes through the tagged exposure texture.
    options.colorBuffersHDR = sl::Boolean::eTrue;
    options.preExposure = 1.f;
    options.exposureScale = 1.f;
    options.useAutoExposure = sl::Boolean::eFalse;
    return options;
}

class dlss_upscaler final : public IUpscaler
{
    int m_quality{};
    sl::DLSSPreset m_model{ sl::DLSSPreset::eDefault }; // changes with the renderer's reset, like the quality
    u32 m_displayW{}, m_displayH{};
    bool m_ready{};
    // The evaluate runs where the immediate context's commands are recorded (gvk::RunNative), so the game thread
    // does not wait for that thread each frame. What it writes there the game thread reads only after a waiting
    // flush, or as these two flags:
    // The feature exists in Streamline only from the first evaluate on: freeing it before is refused.
    std::atomic<bool> m_evaluated{};
    // An evaluate failed: the next Dispatch says so, a frame late.
    std::atomic<bool> m_failed{};
    // 1x1 R32F holding 1.0: the input is exposed already. Without an exposure texture DLSS runs its own
    // auto-exposure, and one black first frame (a renderer reset) left it at NaN for good - the
    // output stayed black until the feature was created again.
    gvk::Texture2D* m_exposure{};

    // Last frame's camera, unjittered (the constants reproject through it).
    Fmatrix m_prevView{}, m_prevProject{};
    u32 m_prevFrame{};
    bool m_prevValid{};

    bool create_exposure()
    {
        if (m_exposure)
            return true;
        gvk::Texture2DDesc desc{};
        desc.Width = desc.Height = 1;
        desc.MipLevels = desc.ArraySize = 1;
        desc.Format = gvk::FORMAT_R32_FLOAT;
        desc.SampleDesc.Count = 1;
        desc.Usage = gvk::USAGE_DEFAULT;
        desc.BindFlags = gvk::BIND_SHADER_RESOURCE;
        static constexpr float one = 1.f;
        const gvk::SubresourceData data{ &one, sizeof(one), sizeof(one) };
        if (gvk::Failed(HW.pDevice->CreateTexture2D(&desc, &data, &m_exposure)))
        {
            m_exposure = nullptr;
            Msg("! [DLSS] the exposure texture could not be created");
            return false;
        }
        return true;
    }

    void release()
    {
        const StreamlineFunctions& fn = da_sl();
        // Every evaluate written before has run past this point: none follows the options below or outlives this.
        if (m_ready)
            gvk::Flush(HW.get_context(CHW::IMM_CTX_ID), true);
        if (m_ready && da_streamline_dlss() && fn.dlssSetOptions)
        {
            sl::DLSSOptions off{};
            off.mode = sl::DLSSMode::eOff;
            {
                std::lock_guard lock(da_streamline_serial());
                fn.dlssSetOptions(sl::ViewportHandle{ da_sl_viewport_id }, off);
            }
            gvk::Flush(HW.get_context(CHW::IMM_CTX_ID), true);
            if (m_evaluated)
            {
                std::lock_guard lock(da_streamline_serial());
                const sl::Result result = slFreeResources(sl::kFeatureDLSS, sl::ViewportHandle{ da_sl_viewport_id });
                if (result != sl::Result::eOk)
                    da_sl_report("slFreeResources(DLSS)", result);
            }
        }
        m_ready = false;
        m_evaluated = false;
        m_failed = false;
        _RELEASE(m_exposure);
    }

public:
    ~dlss_upscaler() override { release(); }

    // While Streamline still starts, the options are set by the first frame that is reconstructed.
    bool Init(u32 displayW, u32 displayH, int quality) override
    {
        release();
        m_quality = quality;
        m_displayW = displayW;
        m_displayH = displayH;
        m_prevValid = false;
        if (!displayW || !displayH || !create_exposure())
            return false;
        return da_streamline_starting() || SetOptions();
    }

private:
    bool SetOptions()
    {
        const StreamlineFunctions& fn = da_sl();
        if (!da_streamline_dlss() || !fn.dlssSetOptions)
            return false;
        m_model = dlss_model(m_quality);
        sl::Result result;
        {
            std::lock_guard lock(da_streamline_serial());
            result = fn.dlssSetOptions(sl::ViewportHandle{ da_sl_viewport_id },
                dlss_options(m_quality, m_model, m_displayW, m_displayH));
        }
        if (result != sl::Result::eOk)
        {
            da_sl_report("slDLSSSetOptions", result);
            return false;
        }
        m_ready = true;
        string16 model = "default";
        if (m_model != sl::DLSSPreset::eDefault)
            xr_sprintf(model, "%c", 'A' + int(m_model) - 1);
        Msg("* [DLSS] ready: %ux%u -> %ux%u, model %s", Device.dwRenderWidth, Device.dwRenderHeight, m_displayW,
            m_displayH, model);
        return true;
    }

public:
    void Shutdown() override { release(); }

    bool Dispatch(const UpscaleFrame& frame) override
    {
        if (!m_ready && !SetOptions())
            return false;
        const StreamlineFunctions& fn = da_sl();
        const sl::FrameToken* token = da_sl_frame();
        if (!m_ready || !m_exposure || !token || !fn.dlssSetOptions || !frame.color || !frame.depth || !frame.output)
            return false;
        if (m_failed.exchange(false))
            return false;
        // A frame drawn without motion vectors (the save screenshot under the pause menu) has
        // nothing to reconstruct from: it is stretched, and the history starts over on the next
        // frame that has them. Not a failure - that would end DLSS for the session.
        if (!frame.velocity)
        {
            frame_target()->phase_upscale_identity();
            m_prevValid = false;
            return true;
        }

        // The camera of this frame and the last one, both unjittered (Device.mProject never is).
        const bool contiguous = m_prevValid && m_prevFrame + 1 == Device.dwFrame;
        StreamlineCamera camera;
        camera.view = Device.mView;
        camera.project = Device.mProject;
        camera.prevView = contiguous ? m_prevView : Device.mView;
        camera.prevProject = contiguous ? m_prevProject : Device.mProject;
        camera.nearZ = frame.nearZ;
        camera.farZ = frame.farZ;
        camera.fovY = frame.fovY;
        camera.renderW = frame.renderW;
        camera.renderH = frame.renderH;
        camera.jitterX = frame.jitterX;
        camera.jitterY = frame.jitterY;
        camera.reset = frame.reset || !contiguous;
        m_prevView = Device.mView;
        m_prevProject = Device.mProject;
        m_prevFrame = Device.dwFrame;
        m_prevValid = true;
        if (!da_sl_constants(camera))
            return false;

        // The layer puts the inputs into SHADER_READ_ONLY_OPTIMAL and the output into GENERAL for the
        // evaluate's compute work; Streamline gets each image with that layout.
        struct Work
        {
            gvk::Resource* sources[6];
            const sl::FrameToken* token;
            sl::DLSSOptions options;
            u32 renderW, renderH, displayW, displayH;
        };
        const Work work{ { frame.color, frame.depth, frame.velocity, frame.output, m_exposure, frame.reactive }, token,
            dlss_options(m_quality, m_model, frame.displayW, frame.displayH), frame.renderW, frame.renderH, frame.displayW,
            frame.displayH };
        // The engine's cached state is invalidated by the caller (phase_upscale).
        return gvk::RunNative(HW.get_context(CHW::IMM_CTX_ID), [this, work](gvk::Context* native) {
            if (!evaluate(native, work.sources, *work.token, work.options, work.renderW, work.renderH, work.displayW,
                    work.displayH))
                m_failed = true;
        });
    }

private:
    bool evaluate(gvk::Context* native, gvk::Resource* const sources[6], const sl::FrameToken& token,
        const sl::DLSSOptions& options, u32 renderW, u32 renderH, u32 displayW, u32 displayH)
    {
        const sl::ViewportHandle viewport{ da_sl_viewport_id };
        // (The options and the evaluate that reads them under one hold of Streamline's lock.)
        std::lock_guard serial(da_streamline_serial());
        {
            const sl::Result result = da_sl().dlssSetOptions(viewport, options);
            if (result != sl::Result::eOk)
            {
                da_sl_report("slDLSSSetOptions", result);
                return false;
            }
        }
        gvk::NativeImage images[6]{};
        for (u32 i = 0; i < 6; ++i)
        {
            if (sources[i] && !gvk::PrepareNativeImage(native, sources[i], i == 3, images[i]))
                return false;
        }
        sl::CommandBuffer* command = gvk::BeginNative(native);
        if (!command)
            return false;
        static bool formatsLogged = false;
        if (!formatsLogged)
        {
            formatsLogged = true;
            Msg("* [DLSS] Vulkan inputs: color %u, depth %u, motion %u, output %u, exposure %u, reactive %u (VkFormat)",
                images[0].format, images[1].format, images[2].format, images[3].format, images[4].format, images[5].format);
        }

        sl::Resource color = da_sl_texture(images[0]);
        sl::Resource depth = da_sl_texture(images[1]);
        sl::Resource motion = da_sl_texture(images[2]);
        sl::Resource output = da_sl_texture(images[3]);
        sl::Resource exposure = da_sl_texture(images[4]);
        sl::Resource reactive = da_sl_texture(images[5]);
        const sl::Extent renderExtent{ 0, 0, renderW, renderH };
        const sl::Extent displayExtent{ 0, 0, displayW, displayH };
        // Local tags: valid for this evaluate only, nothing is copied.
        constexpr auto lifecycle = sl::ResourceLifecycle::eValidUntilEvaluate;
        sl::ResourceTag tags[] = {
            { &color, sl::kBufferTypeScalingInputColor, lifecycle, &renderExtent },
            { &depth, sl::kBufferTypeDepth, lifecycle, &renderExtent },
            { &motion, sl::kBufferTypeMotionVectors, lifecycle, &renderExtent },
            { &output, sl::kBufferTypeScalingOutputColor, lifecycle, &displayExtent },
            { &exposure, sl::kBufferTypeExposure, lifecycle, nullptr },
            // The reactive mask: the pixels whose history is worth little (lerp towards current).
            { &reactive, sl::kBufferTypeBiasCurrentColorHint, lifecycle, &renderExtent },
        };
        const u32 tagCount = sources[5] ? u32(std::size(tags)) : u32(std::size(tags)) - 1;
        const sl::BaseStructure* inputs[std::size(tags) + 1] = { &viewport };
        u32 inputCount = 1;
        for (u32 i = 0; i < tagCount; ++i)
            inputs[inputCount++] = &tags[i];

        const sl::Result result = slEvaluateFeature(sl::kFeatureDLSS, token, inputs, inputCount, command);
        gvk::EndNative(native);
        if (result != sl::Result::eOk)
        {
            da_sl_report("slEvaluateFeature(DLSS)", result);
            return false;
        }
        m_evaluated = true;
        return true;
    }

public:
    void RenderSize(int quality, u32 displayW, u32 displayH, u32& renderW, u32& renderH) override
    {
        if (da_streamline_dlss_size(quality, displayW, displayH, renderW, renderH) || !da_streamline_dlss())
            return;
        const StreamlineFunctions& fn = da_sl();
        sl::DLSSOptimalSettings settings{};
        std::lock_guard lock(da_streamline_serial());
        if (fn.dlssGetOptimalSettings &&
            fn.dlssGetOptimalSettings(dlss_options(quality, dlss_model(quality), displayW, displayH), settings) == sl::Result::eOk &&
            settings.optimalRenderWidth && settings.optimalRenderHeight)
        {
            renderW = settings.optimalRenderWidth;
            renderH = settings.optimalRenderHeight;
            da_streamline_dlss_keep_size(quality, displayW, displayH, renderW, renderH);
            return;
        }
        da_upscaler_default_render_size(UpscalerKind::DLSS, quality, displayW, displayH, renderW, renderH);
    }

    pcstr Name() override { return da_dlss_name; }
};

IUpscaler* dlss_create() { return xr_new<dlss_upscaler>(); }

// A saved r__dlss is switched off where it is false.
bool dlss_supported() { return da_streamline_dlss_expected(); }

const da_upscaler_registrar s_dlss{ { UpscalerKind::DLSS, "DLSS (Streamline)", &dlss_create,
    &dlss_supported } };
} // namespace
} // namespace xray::render
