// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// NVIDIA Streamline core (da_streamline.h, da_streamline_sl.h). Manual hooking: the engine keeps its native
// instance and device and hands them over (slSetVulkanInfo); Streamline sees the swap chain through its own
// entry points, which the layer calls in place of the driver's (da_streamline_vk_device_proc). Resources are
// tagged per frame (frame tokens).

#include "stdafx.h"

#include "da_streamline_sl.h"
#include "da_upscaler.h"
#include "xrCore/ProductVersion.h"

#include <nvapi.h>
#include <sl_matrix_helpers.h>
#include <vulkan/vulkan.h>
#include <sl_helpers_vk.h>

// Defines functions and globals: exactly one translation unit per module may include it. Its
// secondary-signature check uses the Windows 8.1 WinTrust structures, above the engine's SDK level.
#pragma push_macro("NTDDI_VERSION")
#undef NTDDI_VERSION
#define NTDDI_VERSION NTDDI_WINBLUE
#include <sl_security.h>
#pragma pop_macro("NTDDI_VERSION")

namespace xray::render::RENDER_NAMESPACE
{
namespace
{
// Identifies the game to NVIDIA's services (OTA model updates, driver profiles). Never change it.
constexpr pcstr da_sl_project_id = "5b0c3f7e-8a21-4d6b-9e44-2f7d1c9a6e38";

constexpr u32 da_vendor_nvidia = 0x10DE;

struct streamline_state
{
    bool loaded{};      // the verified interposer is in the process: sl* calls bind to it
    bool initialised{}; // slInit succeeded
    bool device{};      // slSetVulkanInfo succeeded
    LUID luid{};
    bool hags{};

    bool dlss{}, dlssg{}, reflex{}, pcl{};
    u32 dlssgMax{};
    bool dlssgLoaded{}; // sl.dlss_g is loaded: it takes over every swap chain made meanwhile
    bool dlssgNextStart{}; // it can be unlocked for this GPU, which is done while the game starts
    char dlssgUnlock[128]{}; // the driver and the version of the game it is being unlocked with in this run
    StreamlineFunctions fn;

    sl::FrameToken* token{};
    bool constantsSet{};

    // Reflex: wanted and last applied options.
    bool lowLatency{};
    u32 limitUs{};
    u32 refreshRate{};  // of the display, while its vsync is replaced by a frame limit (0: it is not)
    bool reflexApplied{};
    bool appliedLowLatency{};
    u32 appliedLimitUs{};

    UINT pingMessage{};
    std::atomic<bool> pingPending{};

};
streamline_state g_sl;

wchar_t g_sl_directory[MAX_PATH]{};
const wchar_t* g_sl_plugin_paths[] = { g_sl_directory };

// Streamline logs from its own threads too; identical lines in a row and a flood after the start
// are dropped (a per-frame warning would otherwise fill the log).
void sl_log(sl::LogType type, const char* message)
{
    static std::mutex lock;
    static size_t last_hash = 0;
    static u32 lines = 0;
    if (!message)
        return;

    std::string_view text = message;
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r'))
        text.remove_suffix(1);
    if (text.empty())
        return;

    const bool problem = type != sl::LogType::eInfo;
    {
        std::lock_guard guard(lock);
        const size_t hash = std::hash<std::string_view>{}(text);
        if (hash == last_hash)
            return;
        last_hash = hash;
        if (++lines > 400 && !problem)
            return;
        if (lines > 2000)
            return;
    }
    Msg("%s [Streamline] %.*s", problem ? "!" : "*", int(text.size()), text.data());
}

pcstr sl_result_text(sl::Result result) { return sl::getResultAsStr(result); }

// Why a feature does not run, in the player's terms.
pcstr sl_reason(sl::Result result)
{
    switch (result)
    {
    case sl::Result::eErrorOSDisabledHWS: return "hardware-accelerated GPU scheduling is off (Windows graphics settings)";
    case sl::Result::eErrorOSOutOfDate: return "Windows is too old";
    case sl::Result::eErrorDriverOutOfDate: return "the NVIDIA driver is too old";
    case sl::Result::eErrorNoSupportedAdapterFound:
    case sl::Result::eErrorAdapterNotSupported: return "the GPU does not support it";
    case sl::Result::eErrorFeatureMissing:
    case sl::Result::eErrorFeatureFailedToLoad: return "its plugin is missing or did not load";
    default: return sl_result_text(result);
    }
}

sl::AdapterInfo sl_adapter()
{
    sl::AdapterInfo info{};
    info.deviceLUID = reinterpret_cast<uint8_t*>(&g_sl.luid);
    info.deviceLUIDSizeInBytes = sizeof(LUID);
    return info;
}

sl::Result sl_supported(sl::Feature feature)
{
    const sl::AdapterInfo adapter = sl_adapter();
    return slIsFeatureSupported(feature, adapter);
}

// Hardware-accelerated GPU scheduling of the adapter, from the kernel thunks (any vendor):
// D3DKMT_WDDM_2_7_CAPS.HwSchEnabled. The structures are declared here; d3dkmthk.h needs the
// driver kit's NTSTATUS environment.
bool query_hags(const LUID& luid)
{
    struct open_from_luid
    {
        LUID AdapterLuid;
        UINT hAdapter;
    };
    struct query_adapter_info
    {
        UINT hAdapter;
        UINT Type;
        void* pPrivateDriverData;
        UINT PrivateDriverDataSize;
    };
    struct close_adapter
    {
        UINT hAdapter;
    };
    constexpr UINT kmt_wddm_2_7_caps = 70;     // KMTQAITYPE_WDDM_2_7_CAPS
    constexpr UINT kmt_hw_sch_enabled = 1u << 1; // D3DKMT_WDDM_2_7_CAPS::HwSchEnabled

    const HMODULE gdi = GetModuleHandleW(L"gdi32.dll");
    if (!gdi)
        return false;
    const auto open = reinterpret_cast<LONG(APIENTRY*)(open_from_luid*)>(GetProcAddress(gdi, "D3DKMTOpenAdapterFromLuid"));
    const auto query = reinterpret_cast<LONG(APIENTRY*)(const query_adapter_info*)>(GetProcAddress(gdi, "D3DKMTQueryAdapterInfo"));
    const auto close = reinterpret_cast<LONG(APIENTRY*)(const close_adapter*)>(GetProcAddress(gdi, "D3DKMTCloseAdapter"));
    if (!open || !query || !close)
        return false;

    open_from_luid adapter{ luid, 0 };
    if (open(&adapter) < 0)
        return false;
    UINT caps = 0;
    const query_adapter_info info{ adapter.hAdapter, kmt_wddm_2_7_caps, &caps, sizeof(caps) };
    const bool known = query(&info) >= 0;
    const close_adapter closing{ adapter.hAdapter };
    close(&closing);
    return known && (caps & kmt_hw_sch_enabled);
}

bool sl_load()
{
    if (g_sl.loaded)
        return true;

    wchar_t path[MAX_PATH]{};
    const DWORD length = GetModuleFileNameW(nullptr, path, DWORD(std::size(path)));
    wchar_t* slash = length && length < std::size(path) ? wcsrchr(path, L'\\') : nullptr;
    if (!slash)
        return false;
    slash[1] = 0;
    wcscpy_s(g_sl_directory, path);

    wchar_t interposer[MAX_PATH]{};
    swprintf_s(interposer, L"%ssl.interposer.dll", g_sl_directory);
    if (GetFileAttributesW(interposer) == INVALID_FILE_ATTRIBUTES)
    {
        Msg("* [Streamline] sl.interposer.dll is not installed: DLSS and Reflex are off");
        return false;
    }
    // Both signatures (Windows and NVIDIA's own) by absolute path, before anything of it runs.
    if (!sl::security::verifyEmbeddedSignature(interposer))
    {
        Msg("! [Streamline] sl.interposer.dll is not signed by NVIDIA: DLSS and Reflex are off");
        return false;
    }
    // The delay-load helper binds the sl* imports to this module by its name.
    if (!LoadLibraryExW(interposer, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH))
    {
        Msg("! [Streamline] sl.interposer.dll could not be loaded (%lu): DLSS and Reflex are off", GetLastError());
        return false;
    }
    g_sl.loaded = true;
    return true;
}

// The GeForce RTX cards older than DLSS frame generation (RTX 20 and 30): NVIDIA's runtime refuses them whatever the
// driver. Every later one runs it natively. `driver`: the version of NVIDIA's driver, 100 times.
bool rtx_without_frame_generation(const LUID& luid, u32& driver)
{
    driver = 0;
    if (NvAPI_Initialize() != NVAPI_OK)
        return false;
    NvPhysicalGpuHandle gpus[NVAPI_MAX_PHYSICAL_GPUS]{};
    NvU32 count = 0;
    bool found = false;
    if (NvAPI_EnumPhysicalGPUs(gpus, &count) == NVAPI_OK)
    {
        for (NvU32 i = 0; i < count && !found; ++i)
        {
            LUID id{};
            NvLogicalGpuHandle logical{};
            NV_LOGICAL_GPU_DATA gpu{};
            gpu.version = NV_LOGICAL_GPU_DATA_VER;
            gpu.pOSAdapterId = &id;
            NV_GPU_ARCH_INFO arch{};
            arch.version = NV_GPU_ARCH_INFO_VER;
            if (NvAPI_GetLogicalGPUFromPhysicalGPU(gpus[i], &logical) != NVAPI_OK ||
                NvAPI_GPU_GetLogicalGpuInfo(logical, &gpu) != NVAPI_OK || memcmp(&id, &luid, sizeof(id)) ||
                NvAPI_GPU_GetArchInfo(gpus[i], &arch) != NVAPI_OK)
                continue;
            // The GTX 16 are of the Turing architecture too, without the units DLSS runs on.
            const bool gtx16 = arch.implementation_id == NV_GPU_ARCH_IMPLEMENTATION_TU116 ||
                arch.implementation_id == NV_GPU_ARCH_IMPLEMENTATION_TU117;
            found = arch.architecture_id == NV_GPU_ARCHITECTURE_GA100 ||
                (arch.architecture_id == NV_GPU_ARCHITECTURE_TU100 && !gtx16);
        }
    }
    NvU32 version = 0;
    NvAPI_ShortString branch{};
    if (found && NvAPI_SYS_GetDriverAndBranchVersion(&version, branch) == NVAPI_OK)
        driver = version;
    NvAPI_Unload();
    return found;
}

// The settings file of MFGUnlocker.dll, beside the executable; the section [Grizzly] is the engine's own.
const wchar_t* sl_unlock_settings()
{
    static wchar_t path[MAX_PATH]{};
    if (!*path)
        swprintf_s(path, L"%sRTX40MFG-UI.ini", g_sl_directory);
    return path;
}

// An unlock that did not work is not offered again before the driver or the game changes. One that did not come to an
// answer (the game ended while it started) gets a second try.
constexpr u32 da_sl_unlock_tries = 2;

u32 sl_unlock_failures(pcstr with)
{
    wchar_t wide[128]{}, stored[128]{};
    MultiByteToWideChar(CP_UTF8, 0, with, -1, wide, int(std::size(wide)));
    GetPrivateProfileStringW(L"Grizzly", L"UnlockedWith", L"", stored, DWORD(std::size(stored)), sl_unlock_settings());
    return wcscmp(wide, stored) ? 0 : GetPrivateProfileIntW(L"Grizzly", L"Failures", 0, sl_unlock_settings());
}

bool sl_unlock_note(pcstr with, u32 failures)
{
    wchar_t wide[128]{}, count[16]{};
    MultiByteToWideChar(CP_UTF8, 0, with, -1, wide, int(std::size(wide)));
    swprintf_s(count, L"%u", failures);
    return WritePrivateProfileStringW(L"Grizzly", L"UnlockedWith", wide, sl_unlock_settings()) &&
        WritePrivateProfileStringW(L"Grizzly", L"Failures", count, sl_unlock_settings());
}

// Universal MFG Unlocker beside the engine: DLSS frame generation on the cards above. It changes the runtime in this
// process alone and has to be there before slInit asks what the card can do, which takes seconds: only for a player
// who chose DLSS frame generation, everybody else gets it with the start after the choice. A card that runs frame
// generation natively never loads it. The multiplier stays the engine's: the module's default is to follow the game.
void sl_unlock_dlssg(const LUID& luid)
{
    wchar_t module[MAX_PATH]{};
    swprintf_s(module, L"%sMFGUnlocker.dll", g_sl_directory);
    u32 driver = 0;
    if (GetFileAttributesW(module) == INVALID_FILE_ATTRIBUTES || !rtx_without_frame_generation(luid, driver))
        return;
    string128 with;
    xr_sprintf(with, "driver %u.%02u, game %s", driver / 100, driver % 100, DAR_VERSION_STRING);
    const u32 failures = sl_unlock_failures(with);
    if (failures >= da_sl_unlock_tries)
    {
        Msg("~ [Streamline] DLSS frame generation could not be unlocked with %s: not tried again", with);
        return;
    }
    // Its own window has no place in the game: not shown at the first start, and its key is one no keyboard has.
    const wchar_t* settings = sl_unlock_settings();
    if (!WritePrivateProfileStringW(L"Overlay", L"FirstLaunchMenuShown", L"1", settings) ||
        !WritePrivateProfileStringW(L"Overlay", L"ToggleKey", L"151", settings) ||
        !WritePrivateProfileStringW(L"Diagnostics", L"Logging", L"0", settings))
    {
        Msg("! [Streamline] the settings of MFGUnlocker.dll cannot be written (%lu): it is not used", GetLastError());
        return;
    }
    if (ps_r__framegen < 2)
    {
        // Without hardware-accelerated GPU scheduling it cannot run on any card: the menu says so.
        g_sl.dlssgNextStart = g_sl.hags;
        return;
    }
    // Counted as failed until sl_dlssg_ready has the answer.
    sl_unlock_note(with, failures + 1);
    xr_strcpy(g_sl.dlssgUnlock, with);
    if (LoadLibraryExW(module, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH))
        Msg("* [Streamline] DLSS frame generation is unlocked for this GPU (MFGUnlocker.dll)");
    else
        Msg("! [Streamline] MFGUnlocker.dll could not be loaded (%lu)", GetLastError());
}

template <typename Function>
void sl_resolve(sl::Feature feature, pcstr name, Function*& function)
{
    void* address = nullptr;
    function = slGetFeatureFunction(feature, name, address) == sl::Result::eOk ? reinterpret_cast<Function*>(address) : nullptr;
}

void sl_resolve_dlssg()
{
    sl_resolve(sl::kFeatureDLSS_G, "slDLSSGSetOptions", g_sl.fn.dlssgSetOptions);
    sl_resolve(sl::kFeatureDLSS_G, "slDLSSGGetState", g_sl.fn.dlssgGetState);
}

// DLSS frame generation: what it can do is read from its plugin, which is then taken out again. While it is loaded
// every present goes through a copy and a queue of its own (da_streamline_dlssg_load brings it back).
void sl_dlssg_ready()
{
    g_sl.dlssg = false;
    g_sl.dlssgMax = 0;
    g_sl.dlssgLoaded = false;
    const sl::Result result = sl_supported(sl::kFeatureDLSS_G);
    if (result != sl::Result::eOk)
    {
        Msg("~ [Streamline] DLSS frame generation is unavailable: %s", sl_reason(result));
        sl::FeatureRequirements requirements{};
        if (result == sl::Result::eErrorDriverOutOfDate &&
            slGetFeatureRequirements(sl::kFeatureDLSS_G, requirements) == sl::Result::eOk)
        {
            Msg("~ [Streamline] DLSS frame generation needs driver %u.%u, found %u.%u",
                requirements.driverVersionRequired.major, requirements.driverVersionRequired.minor,
                requirements.driverVersionDetected.major, requirements.driverVersionDetected.minor);
        }
    }
    else if (slIsFeatureLoaded(sl::kFeatureDLSS_G, g_sl.dlssgLoaded) == sl::Result::eOk && g_sl.dlssgLoaded)
    {
        sl_resolve_dlssg();
        g_sl.dlssg = g_sl.fn.dlssgSetOptions && g_sl.fn.dlssgGetState;
        sl::DLSSGState state{};
        if (g_sl.dlssg && g_sl.fn.dlssgGetState(sl::ViewportHandle{ da_sl_viewport_id }, state, nullptr) == sl::Result::eOk)
            g_sl.dlssgMax = state.numFramesToGenerateMax;
        // Every card that runs it generates one frame at least.
        g_sl.dlssgMax = std::clamp(g_sl.dlssgMax, 1u, da_sl_dlssg_most);
    }
    if (g_sl.dlssgLoaded)
        da_streamline_dlssg_load(false);
    // A scheduling setting that is off is the player's to turn on, not a failure.
    if (*g_sl.dlssgUnlock)
        sl_unlock_note(g_sl.dlssgUnlock, g_sl.dlssg || !g_sl.hags ? 0 : da_sl_unlock_tries);
}

// What the device runs, once it is known to Streamline: support can only shrink from here.
void sl_device_ready()
{
    const auto check = [](sl::Feature feature, pcstr name, bool& supported)
    {
        const sl::Result result = sl_supported(feature);
        supported = result == sl::Result::eOk;
        if (!supported)
            Msg("~ [Streamline] %s is unavailable: %s", name, sl_reason(result));
    };
    check(sl::kFeatureDLSS, "DLSS Super Resolution", g_sl.dlss);
    check(sl::kFeatureReflex, "Reflex", g_sl.reflex);
    check(sl::kFeaturePCL, "PC latency stats", g_sl.pcl);

    StreamlineFunctions& fn = g_sl.fn;
    fn = {};
    if (g_sl.dlss)
    {
        sl_resolve(sl::kFeatureDLSS, "slDLSSGetOptimalSettings", fn.dlssGetOptimalSettings);
        sl_resolve(sl::kFeatureDLSS, "slDLSSSetOptions", fn.dlssSetOptions);
        g_sl.dlss = fn.dlssGetOptimalSettings && fn.dlssSetOptions;
    }
    if (g_sl.reflex)
    {
        sl_resolve(sl::kFeatureReflex, "slReflexSleep", fn.reflexSleep);
        sl_resolve(sl::kFeatureReflex, "slReflexSetOptions", fn.reflexSetOptions);
        g_sl.reflex = fn.reflexSleep && fn.reflexSetOptions;
    }
    if (g_sl.pcl)
    {
        sl_resolve(sl::kFeaturePCL, "slPCLSetMarker", fn.pclSetMarker);
        sl_resolve(sl::kFeaturePCL, "slPCLGetState", fn.pclGetState);
        sl::PCLState state{};
        if (fn.pclGetState && fn.pclGetState(state) == sl::Result::eOk)
            g_sl.pingMessage = state.statsWindowMessage;
        g_sl.pcl = fn.pclSetMarker != nullptr;
    }

    sl_dlssg_ready();

    Msg("* [Streamline] DLSS %s, DLSS frame generation %s (up to %ux), Reflex %s, PC latency stats %s",
        g_sl.dlss ? "yes" : "no", g_sl.dlssg ? "yes" : "no", g_sl.dlssg ? g_sl.dlssgMax + 1 : 0,
        g_sl.reflex ? "yes" : "no", g_sl.pcl ? "yes" : "no");
}

// Reflex options change rarely: only a difference reaches the driver. They must be set once
// even while everything is off.
void sl_apply_reflex()
{
    if (!g_sl.reflex)
        return;
    if (g_sl.reflexApplied && g_sl.appliedLowLatency == g_sl.lowLatency && g_sl.appliedLimitUs == g_sl.limitUs)
        return;
    sl::ReflexOptions options{};
    options.mode = g_sl.lowLatency ? sl::ReflexMode::eLowLatency : sl::ReflexMode::eOff;
    options.frameLimitUs = g_sl.limitUs;
    sl::Result result;
    {
        std::lock_guard lock(da_streamline_serial());
        result = g_sl.fn.reflexSetOptions(options);
    }
    if (result != sl::Result::eOk)
        da_sl_report("slReflexSetOptions", result);
    // Also on a failure: a refused option is not retried every frame.
    g_sl.reflexApplied = true;
    g_sl.appliedLowLatency = g_sl.lowLatency;
    g_sl.appliedLimitUs = g_sl.limitUs;
}


void sl_marker(sl::PCLMarker marker)
{
    if (g_sl.pcl && g_sl.token)
        g_sl.fn.pclSetMarker(marker, *g_sl.token);
}

// The present markers belong to the real present, which may run on the layer's submit thread.
void sl_present_marker(void* token, bool end)
{
    if (g_sl.pcl)
        g_sl.fn.pclSetMarker(end ? sl::PCLMarker::ePresentEnd : sl::PCLMarker::ePresentStart, *static_cast<sl::FrameToken*>(token));
}

void sl_new_frame()
{
    sl::FrameToken* token = nullptr;
    if (slGetNewFrameToken(token, nullptr) == sl::Result::eOk)
        g_sl.token = token;
    g_sl.constantsSet = false;
}

sl::float4x4 sl_matrix(const Fmatrix& m)
{
    sl::float4x4 r;
    r.setRow(0, { m._11, m._12, m._13, m._14 });
    r.setRow(1, { m._21, m._22, m._23, m._24 });
    r.setRow(2, { m._31, m._32, m._33, m._34 });
    r.setRow(3, { m._41, m._42, m._43, m._44 });
    return r;
}

// r__caps: dlssg, dlssg_max, dlssg_next, hags (dlss comes from the upscaler registry).
void sl_caps(UpscalerCaps& caps)
{
    caps.dlssg_next = g_sl.dlssgNextStart;
    caps.dlssg = da_streamline_dlssg() || caps.dlssg_next;
    caps.dlssg_max = caps.dlssg_next ? da_sl_dlssg_most : da_streamline_dlssg_max();
    caps.hags = g_sl.hags;
}

const struct sl_caps_registrar
{
    sl_caps_registrar() { da_upscaler_register_caps_hook(&sl_caps); }
} s_sl_caps;
} // namespace

// ---- lifetime -------------------------------------------------------------------------------

void da_streamline_init(const gvk::AdapterDesc& desc)
{
    g_sl.luid = desc.AdapterLuid;
    g_sl.hags = query_hags(desc.AdapterLuid);
    if (g_sl.initialised)
        return;

    // Everything Streamline offers here needs an NVIDIA adapter; the 2-5 s of slInit are spared
    // everywhere else.
    if (desc.VendorId != da_vendor_nvidia || strstr(Core.Params, "-no_streamline") || !sl_load())
        return;
    sl_unlock_dlssg(desc.AdapterLuid);

    static const sl::Feature features[] =
    {
        sl::kFeatureDLSS,
        // On Vulkan the layer's swap chain calls go through Streamline's interposer, so its Reflex plugin sees
        // them: it puts the latency mode on the chain (VK_NV_low_latency2), the presents carry its frame ids.
        sl::kFeatureReflex,
        sl::kFeaturePCL,
        sl::kFeatureDLSS_G,
    };

    sl::Preferences prefs{};
    prefs.showConsole = false;
    prefs.logLevel = sl::LogLevel::eDefault;
    prefs.pathsToPlugins = g_sl_plugin_paths;
    prefs.numPathsToPlugins = u32(std::size(g_sl_plugin_paths));
    prefs.pathToLogsAndData = nullptr;
    prefs.logMessageCallback = &sl_log;
    // Defaults kept: the host restores command list state, over-the-air model updates. Plugins
    // downloaded into ProgramData are not loaded: ours are newer, and mapping both doubled the
    // plugin start-up (about two seconds of every start on NVIDIA).
    prefs.flags |= sl::PreferenceFlags::eUseManualHooking | sl::PreferenceFlags::eUseFrameBasedResourceTagging;
    prefs.flags &= ~sl::PreferenceFlags::eLoadDownloadedPlugins;
    prefs.featuresToLoad = features;
    prefs.numFeaturesToLoad = u32(std::size(features));
    prefs.engine = sl::EngineType::eCustom;
    prefs.engineVersion = DAR_VERSION_STRING;
    prefs.projectId = da_sl_project_id;
    prefs.renderAPI = sl::RenderAPI::eVulkan;

    const sl::Result result = slInit(prefs, sl::kSDKVersion);
    if (result != sl::Result::eOk)
    {
        Msg("! [Streamline] slInit failed (%s): DLSS and Reflex are off", sl_result_text(result));
        g_sl.dlssgNextStart = false;
        return;
    }
    g_sl.initialised = true;
    Msg("* [Streamline] %d.%d.%d ready", SL_VERSION_MAJOR, SL_VERSION_MINOR, SL_VERSION_PATCH);
}


void da_streamline_vk_requirements(gvk::ExternalRequirements& out)
{
    if (!g_sl.initialised)
        return;
    // The names stay valid while Streamline is loaded: the layer reads them while it creates the device. A name
    // two features ask for is asked once.
    const auto append = [](std::vector<const char*>& to, u32 count, const char** names)
    {
        for (u32 i = 0; i < count; ++i)
        {
            if (std::none_of(to.begin(), to.end(), [&](const char* n) { return !strcmp(n, names[i]); }))
                to.push_back(names[i]);
        }
    };
    const std::pair<sl::Feature, pcstr> features[] = {
        {sl::kFeatureDLSS, "DLSS"}, {sl::kFeatureReflex, "Reflex"}, {sl::kFeaturePCL, "PC latency stats"},
        {sl::kFeatureDLSS_G, "DLSS frame generation"}};
    for (const auto& [feature, name] : features)
    {
        // Frame generation asks for queues and extensions of its own: only where it runs.
        if (feature == sl::kFeatureDLSS_G && sl_supported(feature) != sl::Result::eOk)
            continue;
        sl::FeatureRequirements requirements{};
        const sl::Result result = slGetFeatureRequirements(feature, requirements);
        if (result != sl::Result::eOk)
        {
            string128 what;
            xr_sprintf(what, "slGetFeatureRequirements(%s)", name);
            da_sl_report(what, result);
            continue;
        }
        append(out.instanceExtensions, requirements.vkNumInstanceExtensions, requirements.vkInstanceExtensions);
        append(out.deviceExtensions, requirements.vkNumDeviceExtensions, requirements.vkDeviceExtensions);
        append(out.features12, requirements.vkNumFeatures12, requirements.vkFeatures12);
        append(out.features13, requirements.vkNumFeatures13, requirements.vkFeatures13);
        // Every feature counts its own queues, as Streamline's device creation does.
        out.graphicsQueues += requirements.vkNumGraphicsQueuesRequired;
        out.computeQueues += requirements.vkNumComputeQueuesRequired;
        out.opticalFlowQueues += requirements.vkNumOpticalFlowQueuesRequired;
    }
    if (out.graphicsQueues || out.computeQueues || out.opticalFlowQueues)
        Msg("* [Streamline] queues of its own: %u graphics, %u compute, %u optical flow", out.graphicsQueues,
            out.computeQueues, out.opticalFlowQueues);
}

void da_streamline_vk_device_created(const gvk::NativeDeviceInfo& device)
{
    if (!g_sl.initialised)
        return;
    sl::VulkanInfo info{};
    info.instance = static_cast<VkInstance>(device.instance);
    info.physicalDevice = static_cast<VkPhysicalDevice>(device.physicalDevice);
    info.device = static_cast<VkDevice>(device.device);
    info.graphicsQueueFamily = device.graphicsFamily;
    info.graphicsQueueIndex = device.graphicsQueueIndex;
    info.computeQueueFamily = device.computeFamily;
    info.computeQueueIndex = device.computeQueueIndex;
    // Without a queue of its family DLSS frame generation estimates the motion through another API's device.
    if (device.opticalFlowQueueCount)
    {
        info.useNativeOpticalFlowMode = true;
        info.opticalFlowQueueFamily = device.opticalFlowFamily;
        info.opticalFlowQueueIndex = 0;
    }
    const sl::Result result = slSetVulkanInfo(info);
    if (result != sl::Result::eOk)
    {
        Msg("! [Streamline] slSetVulkanInfo failed (%s): DLSS is off", sl_result_text(result));
        return;
    }
    g_sl.device = true;
    sl_device_ready();
}

void* da_streamline_vk_device_proc(const char* name)
{
    if (!g_sl.device)
        return nullptr;
    const HMODULE interposer = GetModuleHandleW(L"sl.interposer.dll");
    return interposer ? reinterpret_cast<void*>(GetProcAddress(interposer, name)) : nullptr;
}

bool da_streamline_dlssg_load(bool loaded)
{
    if (!g_sl.device)
        return !loaded;
    if (g_sl.dlssgLoaded == loaded)
        return true;
    std::lock_guard lock(da_streamline_serial());
    const sl::Result result = slSetFeatureLoaded(sl::kFeatureDLSS_G, loaded);
    if (result != sl::Result::eOk)
    {
        da_sl_report(loaded ? "slSetFeatureLoaded(DLSS-G, on)" : "slSetFeatureLoaded(DLSS-G, off)", result);
        return false;
    }
    g_sl.dlssgLoaded = loaded;
    if (loaded)
        sl_resolve_dlssg();
    else
        g_sl.fn.dlssgSetOptions = nullptr, g_sl.fn.dlssgGetState = nullptr;
    return true;
}

void da_streamline_shutdown()
{
    if (!g_sl.initialised)
        return;
    // A lost device: the process ends, and a chain of the plugin needs it there until it goes.
    if (g_sl.dlssgLoaded && HW.pDevice && FAILED(HW.pDevice->GetDeviceRemovedReason()))
        return;
    if (g_sl.device)
        gvk::Flush(HW.get_context(CHW::IMM_CTX_ID), true);
    // A chain of the frame generation plugin goes while the plugin is there to take it down.
    if (g_sl.dlssgLoaded && HW.m_pSwapChain)
        gvk::SetSwapChainProvider(HW.m_pSwapChain, nullptr);
    const sl::Result result = slShutdown();
    if (result != sl::Result::eOk)
        Msg("! [Streamline] slShutdown failed (%s)", sl_result_text(result));

    g_sl.initialised = false;
    g_sl.device = false;
    g_sl.dlss = g_sl.dlssg = g_sl.reflex = g_sl.pcl = false;
    g_sl.dlssgMax = 0;
    g_sl.dlssgLoaded = false;
    g_sl.dlssgNextStart = false;
    g_sl.fn = {};
    g_sl.token = nullptr;
    g_sl.constantsSet = false;
    g_sl.lowLatency = false;
    g_sl.limitUs = 0;
    g_sl.reflexApplied = false;
    g_sl.pingMessage = 0;
}

void da_streamline_device_released()
{
}

void da_streamline_window_message(UINT message)
{
    if (message && message == g_sl.pingMessage)
        g_sl.pingPending = true;
}

// ---- the frame loop ------------------------------------------------------------------------

void da_streamline_frame_marker(IRender::FrameMarker marker)
{
    if (!g_sl.device)
        return;

    using Marker = IRender::FrameMarker;
    switch (marker)
    {
    case Marker::FrameStart:
        sl_new_frame();
        sl_apply_reflex();
        // Always, also with Reflex off: the driver measures the frame from here.
        if (g_sl.reflex && g_sl.token)
            g_sl.fn.reflexSleep(*g_sl.token);
        break;
    case Marker::SimulationStart:
        if (!g_sl.token)
            sl_new_frame();
        sl_marker(sl::PCLMarker::eSimulationStart);
        // The ping of the PC latency stats counts from the input the frame picks up.
        if (g_sl.pingPending.exchange(false))
            sl_marker(sl::PCLMarker::ePCLatencyPing);
        break;
    case Marker::SimulationEnd: sl_marker(sl::PCLMarker::eSimulationEnd); break;
    case Marker::RenderSubmitStart: sl_marker(sl::PCLMarker::eRenderSubmitStart); break;
    case Marker::RenderSubmitEnd: sl_marker(sl::PCLMarker::eRenderSubmitEnd); break;
    case Marker::PresentStart:
        // The latency markers name the frame by its token: the present carries the same id.
        if (g_sl.reflex && g_sl.token && HW.m_pSwapChain)
            gvk::SetNextPresentId(HW.m_pSwapChain, u64(uint32_t(*g_sl.token)));
        if (g_sl.pcl && g_sl.token && HW.m_pSwapChain)
            gvk::SetPresentMarker(HW.m_pSwapChain, sl_present_marker, g_sl.token);
        break;
    case Marker::PresentEnd:
        break;
    }
}

bool da_streamline_frame_limit(u32 fpsLimit)
{
    if (!g_sl.device || !g_sl.reflex)
        return false;
    // DLSS frame generation takes no vsync on Vulkan: with it asked for, no more frames than the display shows.
    if (g_sl.refreshRate && psDeviceFlags.test(rsVSync))
        fpsLimit = fpsLimit ? std::min(fpsLimit, g_sl.refreshRate) : g_sl.refreshRate;
    // The limit counts frames on the screen; with frame generation the driver knows the
    // multiplier and paces the rendered frames for it.
    const bool owned = g_sl.lowLatency && fpsLimit > 0;
    g_sl.limitUs = owned ? u32(std::lround(1000000.0 / double(fpsLimit))) : 0;
    return owned;
}

// ---- capabilities ---------------------------------------------------------------------------

bool da_streamline_active() { return g_sl.device; }
std::mutex& da_streamline_serial()
{
    static std::mutex serial;
    return serial;
}
bool da_streamline_dlss() { return g_sl.device && g_sl.dlss; }
bool da_streamline_dlssg() { return g_sl.device && g_sl.dlssg; }
bool da_streamline_dlssg_next_start() { return g_sl.dlssgNextStart; }
u32 da_streamline_dlssg_max() { return da_streamline_dlssg() ? g_sl.dlssgMax : 0; }
bool da_streamline_hags() { return g_sl.hags; }

void da_streamline_low_latency(bool on, u32 refreshRate)
{
    g_sl.lowLatency = on && g_sl.reflex;
    g_sl.refreshRate = g_sl.lowLatency ? refreshRate : 0;
    if (!g_sl.lowLatency)
        g_sl.limitUs = 0;
    sl_apply_reflex();
}

// ---- the SDK side (da_streamline_sl.h) -----------------------------------------------------

const StreamlineFunctions& da_sl() { return g_sl.fn; }

const sl::FrameToken* da_sl_frame()
{
    if (!g_sl.device)
        return nullptr;
    if (!g_sl.token)
        sl_new_frame();
    return g_sl.token;
}

bool da_sl_constants(const StreamlineCamera& camera)
{
    const sl::FrameToken* frame = da_sl_frame();
    if (!frame)
        return false;
    // DLSS and DLSS-G read the same constants: a frame sets them once.
    if (g_sl.constantsSet)
        return true;

    sl::Constants constants{};
    constants.cameraViewToClip = sl_matrix(camera.project);
    sl::matrixFullInvert(constants.clipToCameraView, constants.cameraViewToClip);
    constants.clipToLensClip = sl_matrix(Fidentity);

    // Current clip -> previous clip through the camera motion, computed around the current camera
    // (large world positions would cost the fp32 precision otherwise).
    Fmatrix cameraToWorld, prevCameraToWorld;
    cameraToWorld.invert(camera.view);
    prevCameraToWorld.invert(camera.prevView);
    sl::float4x4 viewToPrevView, clipToPrevView;
    sl::calcCameraToPrevCamera(viewToPrevView, sl_matrix(cameraToWorld), sl_matrix(prevCameraToWorld));
    sl::matrixMul(clipToPrevView, constants.clipToCameraView, viewToPrevView);
    sl::matrixMul(constants.clipToPrevClip, clipToPrevView, sl_matrix(camera.prevProject));
    sl::matrixFullInvert(constants.prevClipToClip, constants.clipToPrevClip);

    constants.jitterOffset = { camera.jitterX, camera.jitterY };
    // The buffer holds NDC(current) - NDC(previous), y up; Streamline wants previous - current in
    // UV units (y down).
    constants.mvecScale = { -0.5f, 0.5f };
    constants.cameraPinholeOffset = { 0.f, 0.f };
    constants.cameraRight = { cameraToWorld._11, cameraToWorld._12, cameraToWorld._13 };
    constants.cameraUp = { cameraToWorld._21, cameraToWorld._22, cameraToWorld._23 };
    constants.cameraFwd = { cameraToWorld._31, cameraToWorld._32, cameraToWorld._33 };
    constants.cameraPos = { cameraToWorld._41, cameraToWorld._42, cameraToWorld._43 };
    constants.cameraNear = camera.nearZ;
    constants.cameraFar = camera.farZ;
    constants.cameraFOV = camera.fovY;
    constants.cameraAspectRatio = camera.renderH ? float(camera.renderW) / float(camera.renderH) : 1.f;
    constants.depthInverted = sl::Boolean::eFalse;
    constants.cameraMotionIncluded = sl::Boolean::eTrue;
    constants.motionVectors3D = sl::Boolean::eFalse;
    constants.reset = camera.reset ? sl::Boolean::eTrue : sl::Boolean::eFalse;
    constants.orthographicProjection = sl::Boolean::eFalse;
    constants.motionVectorsDilated = sl::Boolean::eFalse;
    constants.motionVectorsJittered = sl::Boolean::eFalse;

    const sl::Result result = slSetConstants(constants, *frame, sl::ViewportHandle{ da_sl_viewport_id });
    if (result != sl::Result::eOk)
    {
        da_sl_report("slSetConstants", result);
        return false;
    }
    g_sl.constantsSet = true;
    return true;
}

sl::Resource da_sl_texture(gvk::Resource* resource, u32 d3d12State)
{
    // Direct3D 11 resources carry no state: Streamline expects 0 (COMMON) for all of them.
    UNUSED(d3d12State);
    sl::Resource texture(sl::ResourceType::eTex2d, resource, 0u);
    // The constructor leaves the Vulkan flags uninitialised.
    texture.flags = 0;
    return texture;
}

sl::Resource da_sl_texture(const gvk::NativeImage& image)
{
    sl::Resource texture(sl::ResourceType::eTex2d, image.image, image.memory, image.view, image.layout);
    texture.width = image.width;
    texture.height = image.height;
    texture.nativeFormat = image.format;
    texture.mipLevels = image.mipLevels;
    texture.arrayLayers = image.arrayLayers;
    texture.flags = image.createFlags;
    texture.usage = image.usage;
    return texture;
}

void da_sl_report(pcstr what, sl::Result result)
{
    static std::mutex lock;
    static xr_vector<std::pair<xr_string, sl::Result>> reported;
    std::lock_guard guard(lock);
    for (const auto& [name, code] : reported)
    {
        if (code == result && name == what)
            return;
    }
    reported.emplace_back(what, result);
    Msg("! [Streamline] %s failed: %s", what, sl_result_text(result));
}
} // namespace xray::render::RENDER_NAMESPACE
