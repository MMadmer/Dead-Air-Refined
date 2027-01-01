// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "da_upscaler.h"
#include "Base/GatheredFrames.h"
#include "xrCore/Tuning.h"
#include "xrEngine/XR_IOConsole.h"
#include "xrEngine/xr_ioc_cmd.h"
#include "Layers/Vulkan/Render/da_temporal.h"
#include "Layers/Vulkan/Backend/StateManager/SamplerStateCache.h"

namespace xray::render
{
namespace
{
// Plain arrays: the SDK stage registers from static initialisers, before the engine's allocator
// is guaranteed to be up.
constexpr size_t da_max_upscaler_backends = 16;
UpscalerBackend g_da_backends[da_max_upscaler_backends];
size_t g_da_backend_count = 0;

constexpr size_t da_max_caps_hooks = 8;
UpscalerCapsHook g_da_caps_hooks[da_max_caps_hooks];
size_t g_da_caps_hook_count = 0;

struct upscaler_state
{
    IUpscaler* backend{}; // the one the targets are sized for (identity included)
    UpscalerKind kind{};
    int quality{};
    u32 model{};
    u32 display_w{}, display_h{}, render_w{}, render_h{};
    bool identity{}; // no SDK backend: the stretch fills the slot
    bool initialised{};
    bool failed{}; // it could not run: native path until r__fsr / r__dlss change
};
upscaler_state g_da_upscaler;

pcstr da_kind_name(UpscalerKind kind)
{
    switch (kind)
    {
    case UpscalerKind::FSR: return "FSR";
    case UpscalerKind::DLSS: return "DLSS";
    case UpscalerKind::XeSS: return "XeSS";
    default: return "none";
    }
}

// Until an SDK backend is registered the plumbing is proven with this: the render-size frame
// stretched to the display, nothing reconstructed - so no jitter either, it would only shake.
class identity_upscaler final : public IUpscaler
{
    UpscalerKind m_kind;

public:
    explicit identity_upscaler(UpscalerKind kind) : m_kind(kind) {}

    bool Init(u32, u32, int) override { return true; }
    void Shutdown() override {}

    bool Dispatch(const UpscaleFrame&) override
    {
        frame_target()->phase_upscale_identity();
        return true;
    }

    void RenderSize(int quality, u32 displayW, u32 displayH, u32& renderW, u32& renderH) override
    {
        da_upscaler_default_render_size(m_kind, quality, displayW, displayH, renderW, renderH);
    }

    pcstr Name() override { return "identity"; }
    bool Temporal() const override { return false; }
};

std::pair<UpscalerKind, int> da_chosen_upscaler()
{
    if (ps_r__dlss)
        return {UpscalerKind::DLSS, int(ps_r__dlss)};
    if (ps_r__fsr)
        return {UpscalerKind::FSR, int(ps_r__fsr)};
    if (ps_r__xess)
        return {UpscalerKind::XeSS, int(ps_r__xess)};
    return {UpscalerKind::None, 0};
}

// The running backend is what the settings and the display would have made again.
bool da_upscaler_fits()
{
    const upscaler_state& up = g_da_upscaler;
    return up.backend && up.initialised && !up.identity && std::pair(up.kind, up.quality) == da_chosen_upscaler() &&
        up.model == ps_r__dlss_model && up.display_w == Device.dwWidth && up.display_h == Device.dwHeight;
}

const UpscalerBackend* da_find_backend(UpscalerKind kind)
{
    for (size_t i = 0; i < g_da_backend_count; ++i)
    {
        if (g_da_backends[i].kind == kind)
            return &g_da_backends[i];
    }
    return nullptr;
}

void da_release_backend()
{
    if (!g_da_upscaler.backend)
        return;
    if (g_da_upscaler.initialised)
        g_da_upscaler.backend->Shutdown();
    xr_delete(g_da_upscaler.backend);
    g_da_upscaler.initialised = false;
    g_da_upscaler.identity = false;
    g_da_upscaler.kind = UpscalerKind::None;
    g_da_upscaler.quality = 0;
}

void da_render_size_native()
{
    Device.dwRenderWidth = Device.dwWidth;
    Device.dwRenderHeight = Device.dwHeight;
}
} // namespace

void da_upscaler_register(const UpscalerBackend& backend)
{
    R_ASSERT2(g_da_backend_count < da_max_upscaler_backends, "too many upscaler backends");
    g_da_backends[g_da_backend_count++] = backend;
}

void da_upscaler_register_caps_hook(UpscalerCapsHook hook)
{
    R_ASSERT2(g_da_caps_hook_count < da_max_caps_hooks, "too many upscaler caps hooks");
    g_da_caps_hooks[g_da_caps_hook_count++] = hook;
}

int da_upscaler_support(UpscalerKind kind)
{
    // Before the device exists nothing can be asked (user.ltx runs that early).
    if (!HW.pDevice)
        return -1;
    const UpscalerBackend* backend = da_find_backend(kind);
    if (!backend)
        return -1;
    return !backend->supported || backend->supported() ? 1 : 0;
}

UpscalerCaps da_upscaler_caps()
{
    UpscalerCaps caps;
    caps.fsr = true;
    caps.dlss = da_upscaler_support(UpscalerKind::DLSS) == 1;
    for (size_t i = 0; i < g_da_caps_hook_count; ++i)
        g_da_caps_hooks[i](caps);
    return caps;
}

namespace
{
// How many times the picture drawn is smaller than the display's. Index = the token value: off/native (or DLAA), quality,
// balanced, performance, ultra performance; XeSS has ultra quality plus and ultra quality before its quality (XeSS 1.3
// and later).
struct UpscaleRatios
{
    std::array<float, 6> fsr{}, dlss{};
    std::array<float, 8> xess{};

    void Read(const Tuning::Section& in)
    {
        in(fsr, "fsr", 1.f, 8.f);
        in(dlss, "dlss", 1.f, 8.f);
        in(xess, "xess", 1.f, 8.f);
    }
};
const Tuning::Table<UpscaleRatios> g_upscale_ratios{"engine_upscaling"};
} // namespace

void da_upscaler_default_render_size(UpscalerKind kind, int quality, u32 displayW, u32 displayH, u32& renderW,
    u32& renderH)
{
    const UpscaleRatios& ratios = *g_upscale_ratios;
    const float ratio = kind == UpscalerKind::XeSS ? ratios.xess[std::clamp(quality, 0, 7)] :
        kind == UpscalerKind::DLSS ? ratios.dlss[std::clamp(quality, 0, 5)] : ratios.fsr[std::clamp(quality, 0, 5)];

    // Even: the half-resolution passes (AO, clouds) halve it.
    const auto scaled = [ratio](u32 display)
    {
        const u32 size = u32(std::lround(float(display) / ratio)) & ~1u;
        return std::min(std::max(size, 64u), display);
    };
    renderW = scaled(displayW);
    renderH = scaled(displayH);
}

void da_update_render_size()
{
    if (da_upscaler_fits())
    {
        Device.dwRenderWidth = g_da_upscaler.render_w;
        Device.dwRenderHeight = g_da_upscaler.render_h;
        return;
    }
    da_release_backend();
    da_render_size_native();

    // A DLSS or XeSS choice on an adapter known not to run it is switched off, once, in the open.
    if (ps_r__dlss && da_upscaler_support(UpscalerKind::DLSS) == 0)
    {
        Msg("! [upscaler] DLSS is not supported by this adapter: r__dlss is switched off");
        ps_r__dlss = 0;
    }
    if (ps_r__xess && da_upscaler_support(UpscalerKind::XeSS) == 0)
    {
        Msg("! [upscaler] XeSS is not supported by this adapter and renderer: r__xess is switched off");
        ps_r__xess = 0;
    }

    const auto [kind, quality] = da_chosen_upscaler();
    if (kind == UpscalerKind::None || g_da_upscaler.failed)
        return;

    IUpscaler* backend = nullptr;
    bool identity = false;
    if (const UpscalerBackend* registered = da_find_backend(kind))
    {
        if (registered->supported && !registered->supported())
        {
            Msg("! [upscaler] %s: [%s] does not run on this adapter - native rendering", da_kind_name(kind),
                registered->name);
            g_da_upscaler.failed = true;
            return;
        }
        backend = registered->create();
    }
    if (!backend)
    {
        // A kind without a Vulkan backend renders at full size: the identity stretch would only blur the frame.
        Msg("~ [upscaler] %s has no Vulkan backend: native rendering", da_kind_name(kind));
        return;
    }

    const u32 dw = Device.dwWidth, dh = Device.dwHeight;
    u32 rw = dw, rh = dh;
    backend->RenderSize(quality, dw, dh, rw, rh);
    // Whatever the backend answered: even, at least 64, never above the display.
    rw = std::min(std::max(rw & ~1u, 64u), dw);
    rh = std::min(std::max(rh & ~1u, 64u), dh);

    g_da_upscaler.backend = backend;
    g_da_upscaler.kind = kind;
    g_da_upscaler.quality = quality;
    g_da_upscaler.model = ps_r__dlss_model;
    g_da_upscaler.display_w = dw;
    g_da_upscaler.display_h = dh;
    g_da_upscaler.render_w = rw;
    g_da_upscaler.render_h = rh;
    g_da_upscaler.identity = identity;
    Device.dwRenderWidth = rw;
    Device.dwRenderHeight = rh;
    Msg("* [upscaler] %s quality %d through [%s]: %ux%u -> %ux%u", da_kind_name(kind), quality, backend->Name(), rw,
        rh, dw, dh);
}

bool da_upscaler_create()
{
    upscaler_state& up = g_da_upscaler;
    if (!up.backend)
    {
        SSManager.SetSceneMipBias(0.f, 0);
        return true;
    }

    pcstr why = nullptr;
    if (!frame_target() || !frame_target()->upscale_ready())
        why = "its targets or shaders are missing (a content archive older than the binaries?)";
    else if ((up.kind == UpscalerKind::DLSS || up.kind == UpscalerKind::XeSS) && !up.identity &&
        !frame_target()->rt_Velocity)
        why = "DLSS and XeSS need motion vectors, whose target could not be made";
    else if (!up.initialised && !up.backend->Init(Device.dwWidth, Device.dwHeight, up.quality))
        why = "the backend did not initialise";

    if (why)
    {
        Msg("! [upscaler] %s through [%s] cannot run: %s - native rendering until the setting changes",
            da_kind_name(up.kind), up.backend->Name(), why);
        da_release_backend();
        up.failed = true;
        da_render_size_native();
        SSManager.SetSceneMipBias(0.f, 0);
        return false;
    }

    up.initialised = true;
    // The scene is sampled at the render size and resolved at the display size: textures take
    // the mip the display would pick (AMD's log2(render/display) - 1). A negative bias shimmers
    // on the ground without anisotropy, so the scene samplers get more of it while it runs.
    const float bias = da_upscaler_mip_bias();
    SSManager.SetSceneMipBias(bias, bias < 0.f ? g_gathered_frames->anisotropy : 0u);
    da_history_request_reset("upscaler started");
    return true;
}

void da_upscaler_reset()
{
    if (!da_upscaler_fits())
        da_upscaler_destroy();
}

void da_upscaler_destroy()
{
    da_release_backend();
    SSManager.SetSceneMipBias(0.f, 0);
}

IUpscaler* da_upscaler_current() { return g_da_upscaler.backend; }

bool da_upscaler_active() { return g_da_upscaler.backend != nullptr; }

void da_upscaler_fail(pcstr why)
{
    upscaler_state& up = g_da_upscaler;
    if (!up.backend || up.identity)
        return;

    Msg("! [upscaler] %s through [%s]: %s - stretched without reconstruction until the renderer resets",
        da_kind_name(up.kind), up.backend->Name(), why);
    const UpscalerKind kind = up.kind;
    const int quality = up.quality;
    da_release_backend();
    // The targets stay split until the next reset; the stretch fills the slot meanwhile, and the
    // reset itself brings the native path (failed).
    up.backend = xr_new<identity_upscaler>(kind);
    up.kind = kind;
    up.quality = quality;
    up.identity = true;
    up.initialised = true;
    up.failed = true;
    SSManager.SetSceneMipBias(0.f, 0);
}

void da_upscaler_settings_changed()
{
    g_da_upscaler.failed = false;
    da_history_request_reset("upscaler changed");
}

float da_upscaler_mip_bias()
{
    const upscaler_state& up = g_da_upscaler;
    if (!up.backend || up.identity || !Device.dwWidth)
        return 0.f;
    // XeSS asks for log2(render / display) itself; AMD and NVIDIA for one step more.
    const float scale = std::log2(float(Device.dwRenderWidth) / float(Device.dwWidth));
    return up.kind == UpscalerKind::XeSS ? scale : scale - 1.f;
}
} // namespace xray::render
