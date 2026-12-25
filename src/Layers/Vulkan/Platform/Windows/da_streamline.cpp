// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// NVIDIA Streamline core (da_streamline.h, da_streamline_sl.h). Manual hooking: the engine keeps its native
// instance and device and hands them over (slSetVulkanInfo); Streamline sees the swap chain through its own
// entry points, which the layer calls in place of the driver's (da_streamline_vk_device_proc). Resources are
// tagged per frame (frame tokens).

#include "xrCore/Platform/Windows/Headers.h"

#include "stdafx.h"

#include "da_streamline_sl.h"
#include "da_upscaler.h"
#include "xrCore/ProductVersion.h"
#include "xrCore/Threading/ThreadUtil.h"
#include "Layers/Vulkan/Core/gvk_commands.h"
#include "Layers/Vulkan/Core/gvk_interop.h"
#include "Layers/Vulkan/Core/gvk_present.h"

#include <nvapi.h>
#include <sl_matrix_helpers.h>
#include <vulkan/vulkan.h>
#include <sl_helpers_vk.h>

// Defines functions and globals: exactly one translation unit per module may include it.
#include <sl_security.h>

namespace xray::render
{
namespace
{
// Identifies the game to NVIDIA's services (OTA model updates, driver profiles). Never change it.
constexpr pcstr da_sl_project_id = "5b0c3f7e-8a21-4d6b-9e44-2f7d1c9a6e38";

constexpr u32 da_vendor_nvidia = 0x10DE;

struct streamline_state
{
    // slInit runs on a thread of its own; everything below is that thread's until sl_settle has waited for it.
    Threading::OwnThread start;
    std::atomic<bool> started{};
    std::atomic<bool> mayInit{}; // the game's instance exists, or nobody makes one until slInit is over
    gvk::NativeDeviceInfo native; // the device made meanwhile
    bool nativeKnown{};

    bool loaded{};      // the verified interposer is in the process: sl* calls bind to it
    bool initialised{}; // slInit succeeded
    bool device{};      // slSetVulkanInfo succeeded
    LUID luid{};
    bool hags{};
    bool rtx20or30{}; // the GPU is a GeForce RTX 20 or 30
    u32 driver{};     // the version of NVIDIA's driver, 100 times, where it is one of them

    bool dlss{}, dlssg{}, reflex{}, pcl{};
    u32 dlssgMax{};
    bool dlssgLoaded{}; // sl.dlss_g is loaded: it takes over every swap chain made meanwhile
    bool dlssgNextStart{}; // it can be unlocked for this GPU, which is done while the game starts
    char dlssgUnlock[128]{}; // the driver and the version of the game it is being unlocked with in this run
    StreamlineFunctions fn;

    sl::FrameToken* token{};
    bool constantsSet{};

    // Reflex: the player's mode (r__low_latency), what frame generation needs beside it, and what the driver has.
    sl::ReflexMode lowLatency{ sl::ReflexMode::eOff };
    bool dlssgPaced{};
    u32 refreshRate{};  // of the display, while a frame limit takes the place of vsync (0: it does not)
    bool reflexApplied{};
    sl::ReflexMode appliedMode{ sl::ReflexMode::eOff };
    u32 appliedChain{}; // the swap chain it was given for (gvk::SwapChainGeneration)

    u32 pingMessage{};
    std::atomic<bool> pingPending{};

};
streamline_state g_sl;

// What Streamline asked of the device and answered about DLSS in an earlier start with the same card, driver and
// game. The device is made and the picture's size chosen by it, so nothing of a start waits for slInit, which takes
// seconds; the answers of this start replace it (sl_settle).
struct streamline_facts
{
    static constexpr pcstr section = "streamline";
    enum List { InstanceExtensions, DeviceExtensions, Features12, Features13, ListCount };
    static constexpr pcstr list_names[ListCount] = {
        "instance_extensions", "device_extensions", "features_12", "features_13" };

    string256 key{};
    bool known{};
    bool dlss{};
    xr_vector<xr_string> lists[ListCount];
    u32 graphicsQueues{}, computeQueues{}, opticalFlowQueues{};
    // The last size DLSS chose: quality, display width and height, render width and height.
    std::array<u32, 5> size{};

    static pcstr path(string_path& name)
    {
        FS.update_path(name, "$app_data_root$",
            "shaders_cache_grizzly" DELIMITER "r6" DELIMITER "streamline.ltx");
        return name;
    }

    void read()
    {
        string_path name;
        if (known || !FS.exist(path(name)))
            return;
        const CInifile file(name, true, true, false);
        if (!file.section_exist(section) || xr_strcmp(READ_IF_EXISTS(&file, r_string, section, "of", ""), key))
            return;
        for (int i = 0; i < ListCount; ++i)
        {
            pcstr line = READ_IF_EXISTS(&file, r_string, section, list_names[i], "");
            string256 item;
            for (int k = 0, count = line ? _GetItemCount(line) : 0; k < count; ++k)
                lists[i].emplace_back(_GetItem(line, k, item));
        }
        dlss = READ_IF_EXISTS(&file, r_bool, section, "dlss", false);
        graphicsQueues = READ_IF_EXISTS(&file, r_u32, section, "graphics_queues", 0u);
        computeQueues = READ_IF_EXISTS(&file, r_u32, section, "compute_queues", 0u);
        opticalFlowQueues = READ_IF_EXISTS(&file, r_u32, section, "optical_flow_queues", 0u);
        pcstr numbers = READ_IF_EXISTS(&file, r_string, section, "size", "");
        if (!numbers || scan(numbers, size[0], ',', size[1], ',', size[2], ',', size[3], ',', size[4]) != 5)
            size = {};
        known = true;
    }

    void write() const
    {
        string_path name;
        CInifile file(path(name), false, false, true);
        file.w_string(section, "of", key);
        for (int i = 0; i < ListCount; ++i)
        {
            xr_string line;
            for (const xr_string& item : lists[i])
                line += (line.empty() ? "" : ",") + item;
            file.w_string(section, list_names[i], line.c_str());
        }
        file.w_bool(section, "dlss", dlss);
        file.w_u32(section, "graphics_queues", graphicsQueues);
        file.w_u32(section, "compute_queues", computeQueues);
        file.w_u32(section, "optical_flow_queues", opticalFlowQueues);
        string128 numbers;
        xr_sprintf(numbers, "%u,%u,%u,%u,%u", size[0], size[1], size[2], size[3], size[4]);
        file.w_string(section, "size", numbers);
    }
};
streamline_facts g_sl_facts;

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
        u32 hAdapter;
    };
    struct query_adapter_info
    {
        u32 hAdapter;
        u32 Type;
        void* pPrivateDriverData;
        u32 PrivateDriverDataSize;
    };
    struct close_adapter
    {
        u32 hAdapter;
    };
    constexpr u32 kmt_wddm_2_7_caps = 70;     // KMTQAITYPE_WDDM_2_7_CAPS
    constexpr u32 kmt_hw_sch_enabled = 1u << 1; // D3DKMT_WDDM_2_7_CAPS::HwSchEnabled

    const HMODULE gdi = GetModuleHandleW(L"gdi32.dll");
    if (!gdi)
        return false;
    const auto open = reinterpret_cast<s32(APIENTRY*)(open_from_luid*)>(GetProcAddress(gdi, "D3DKMTOpenAdapterFromLuid"));
    const auto query = reinterpret_cast<s32(APIENTRY*)(const query_adapter_info*)>(GetProcAddress(gdi, "D3DKMTQueryAdapterInfo"));
    const auto close = reinterpret_cast<s32(APIENTRY*)(const close_adapter*)>(GetProcAddress(gdi, "D3DKMTCloseAdapter"));
    if (!open || !query || !close)
        return false;

    open_from_luid adapter{ luid, 0 };
    if (open(&adapter) < 0)
        return false;
    u32 caps = 0;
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
    const u32 length = GetModuleFileNameW(nullptr, path, u32(std::size(path)));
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

// The GeForce RTX 20 and 30: NVIDIA's runtime refuses them DLSS frame generation whatever the driver, which every later
// card runs natively, and the newer DLSS models cost them twice the time. `driver`: the version of NVIDIA's driver,
// 100 times.
bool query_rtx_20_or_30(const LUID& luid, u32& driver)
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

// The settings file of MFGUnlocker.dll, in the module's own folder beside the executable; the section [Grizzly] is the
// engine's own.
const wchar_t* sl_unlock_settings()
{
    static wchar_t path[MAX_PATH]{};
    if (!*path)
    {
        swprintf_s(path, L"%sMFG-Unlocker", g_sl_directory);
        CreateDirectoryW(path, nullptr);
        wcscat_s(path, L"\\RTX40MFG-UI.ini");
    }
    return path;
}

// An unlock that did not work is not offered again before the driver or the game changes. One that did not come to an
// answer (the game ended while it started) gets a second try.
constexpr u32 da_sl_unlock_tries = 2;

u32 sl_unlock_failures(pcstr with)
{
    wchar_t wide[128]{}, stored[128]{};
    MultiByteToWideChar(CP_UTF8, 0, with, -1, wide, int(std::size(wide)));
    GetPrivateProfileStringW(L"Grizzly", L"UnlockedWith", L"", stored, u32(std::size(stored)), sl_unlock_settings());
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
void sl_unlock_dlssg()
{
    wchar_t module[MAX_PATH]{};
    swprintf_s(module, L"%sMFGUnlocker.dll", g_sl_directory);
    if (!g_sl.rtx20or30 || GetFileAttributesW(module) == INVALID_FILE_ATTRIBUTES)
        return;
    string128 with;
    xr_sprintf(with, "driver %u.%02u, game %s", g_sl.driver / 100, g_sl.driver % 100, DAR_VERSION_STRING);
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

// Reflex options change rarely: only a difference, or a new swap chain (the driver keeps the mode with the chain),
// reaches the driver. They must be set once even while everything is off.
void sl_apply_reflex()
{
    if (!g_sl.reflex)
        return;
    // DLSS frame generation does not run without the low latency mode.
    const sl::ReflexMode mode =
        g_sl.dlssgPaced && g_sl.lowLatency == sl::ReflexMode::eOff ? sl::ReflexMode::eLowLatency : g_sl.lowLatency;
    const u32 chain = gvk::SwapChainGeneration(HW.m_pSwapChain);
    if (g_sl.reflexApplied && g_sl.appliedMode == mode && g_sl.appliedChain == chain)
        return;
    if (!g_sl.reflexApplied || g_sl.appliedMode != mode)
        Msg("* [Reflex] low latency mode: %s", mode == sl::ReflexMode::eOff ? "off" :
            mode == sl::ReflexMode::eLowLatency ? "on" : "on + boost");
    sl::ReflexOptions options{};
    options.mode = mode;
    sl::Result result;
    {
        std::lock_guard lock(da_streamline_serial());
        result = g_sl.fn.reflexSetOptions(options);
    }
    if (result != sl::Result::eOk)
        da_sl_report("slReflexSetOptions", result);
    // Also on a failure: a refused option is not retried every frame.
    g_sl.reflexApplied = true;
    g_sl.appliedMode = mode;
    g_sl.appliedChain = chain;
}

void sl_marker(sl::PCLMarker marker)
{
    if (g_sl.pcl && g_sl.token)
        g_sl.fn.pclSetMarker(marker, *g_sl.token);
}

// The render markers belong to the thread that records and submits the frame, at their places among its commands.
void sl_render_marker(sl::PCLMarker marker)
{
    if (!g_sl.pcl || !g_sl.token)
        return;
    gvk::RunNative(HW.get_context(CHW::IMM_CTX_ID),
        [marker, token = g_sl.token](gvk::Context*) { g_sl.fn.pclSetMarker(marker, *token); });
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
    r.setRow(0, { m.i.x, m.i.y, m.i.z, m._14_ });
    r.setRow(1, { m.j.x, m.j.y, m.j.z, m._24_ });
    r.setRow(2, { m.k.x, m.k.y, m.k.z, m._34_ });
    r.setRow(3, { m.c.x, m.c.y, m.c.z, m._44_ });
    return r;
}

// r__caps: dlssg, dlssg_max, dlssg_next, hags (dlss comes from the upscaler registry).
void sl_caps(UpscalerCaps& caps)
{
    caps.dlssg_next = da_streamline_dlssg_next_start();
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

namespace
{
void sl_append(xr_vector<xr_string>& to, u32 count, const char** names)
{
    // A name two features ask for is asked once.
    for (u32 i = 0; i < count; ++i)
    {
        if (std::find(to.begin(), to.end(), names[i]) == to.end())
            to.emplace_back(names[i]);
    }
}

// What the instance and the device need for the features this card runs.
streamline_facts sl_requirements()
{
    streamline_facts facts;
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
        using Facts = streamline_facts;
        sl_append(facts.lists[Facts::InstanceExtensions], requirements.vkNumInstanceExtensions,
            requirements.vkInstanceExtensions);
        sl_append(facts.lists[Facts::DeviceExtensions], requirements.vkNumDeviceExtensions,
            requirements.vkDeviceExtensions);
        sl_append(facts.lists[Facts::Features12], requirements.vkNumFeatures12, requirements.vkFeatures12);
        sl_append(facts.lists[Facts::Features13], requirements.vkNumFeatures13, requirements.vkFeatures13);
        // Every feature counts its own queues, as Streamline's device creation does.
        facts.graphicsQueues += requirements.vkNumGraphicsQueuesRequired;
        facts.computeQueues += requirements.vkNumComputeQueuesRequired;
        facts.opticalFlowQueues += requirements.vkNumOpticalFlowQueuesRequired;
    }
    if (facts.graphicsQueues || facts.computeQueues || facts.opticalFlowQueues)
        Msg("* [Streamline] queues of its own: %u graphics, %u compute, %u optical flow", facts.graphicsQueues,
            facts.computeQueues, facts.opticalFlowQueues);
    return facts;
}

streamline_facts g_sl_answers; // of this start, from its thread

// The instances slInit makes to ask about the adapters get no overlay (RTSS, OBS, Steam): such a layer locks itself
// and calls the loader while a swap chain is made, the loader locks itself and calls the layer while an instance is
// made, and the two threads would wait for each other for ever. The game's own instance keeps every layer.
class plain_instances
{
    struct variable
    {
        pcstr name;
        std::optional<xr_string> before;

        variable(pcstr name, pcstr value) : name(name)
        {
            char text[2048];
            if (const DWORD length = GetEnvironmentVariableA(name, text, DWORD(std::size(text)));
                length && length < std::size(text))
                before = text;
            SetEnvironmentVariableA(name, before ? (*before + "," + value).c_str() : value);
        }
        ~variable() { SetEnvironmentVariableA(name, before ? before->c_str() : nullptr); }
    };
    variable without{ "VK_LOADER_LAYERS_DISABLE", "~implicit~" };
    variable but{ "VK_LOADER_LAYERS_ALLOW", "VK_LAYER_NV_*" };
};

void sl_start()
{
    if (!sl_load())
        return;
    g_sl.rtx20or30 = query_rtx_20_or_30(g_sl.luid, g_sl.driver);
    sl_unlock_dlssg();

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

    sl::Result result;
    {
        g_sl.mayInit.wait(false);
        const plain_instances plain;
        result = slInit(prefs, sl::kSDKVersion);
    }
    if (result != sl::Result::eOk)
    {
        Msg("! [Streamline] slInit failed (%s): DLSS and Reflex are off", sl_result_text(result));
        g_sl.dlssgNextStart = false;
        return;
    }
    g_sl_answers = sl_requirements();
    g_sl.initialised = true;
    Msg("* [Streamline] %d.%d.%d ready", SL_VERSION_MAJOR, SL_VERSION_MINOR, SL_VERSION_PATCH);
}

// The device made meanwhile, given to Streamline.
void sl_hand_over()
{
    const gvk::NativeDeviceInfo& device = g_sl.native;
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

// Waits for the thread of slInit. False: there is nothing to wait for any more.
bool sl_wait()
{
    if (!g_sl.start.joinable())
        return false;
    CTimer waited;
    waited.Start();
    da_streamline_vk_instance_created();
    g_sl.start.join();
    if (const u64 ms = waited.GetElapsed_ms())
        Msg("* [Streamline] waited %llu ms for its start", ms);
    return true;
}

// The answers of this start are the next one's facts.
void sl_keep_answers()
{
    streamline_facts& now = g_sl_answers;
    if (!g_sl.initialised)
        return;
    xr_strcpy(now.key, g_sl_facts.key);
    now.known = true;
    now.dlss = g_sl.dlss;
    now.size = g_sl_facts.size;
    const auto same = [](const streamline_facts& a, const streamline_facts& b)
    {
        return a.dlss == b.dlss && std::equal(std::begin(a.lists), std::end(a.lists), std::begin(b.lists)) &&
            a.graphicsQueues == b.graphicsQueues && a.computeQueues == b.computeQueues &&
            a.opticalFlowQueues == b.opticalFlowQueues;
    };
    if (g_sl_facts.known && same(now, g_sl_facts))
        return;
    g_sl_facts = std::move(now);
    g_sl_facts.write();
}

// Whoever needs Streamline itself comes here first: the device goes to it, the swap chain is made again through it.
// The game thread's; no buffer of the chain is held between frames nor while the targets are made.
void sl_settle()
{
    if (!sl_wait() || !g_sl.nativeKnown)
        return;
    if (g_sl.initialised)
    {
        if (HW.m_pSwapChain)
            gvk::AdoptSdk(HW.m_pSwapChain, &sl_hand_over, &da_streamline_vk_device_proc);
        else
            sl_hand_over();
    }
    sl_keep_answers();
}
} // namespace

void da_streamline_init(const gvk::AdapterDesc& desc)
{
    g_sl.luid = std::bit_cast<LUID>(desc.Id.luid);
    g_sl.hags = query_hags(g_sl.luid);
    if (g_sl.initialised || g_sl.start.joinable())
        return;
    // Everything Streamline offers here needs an NVIDIA adapter.
    if (desc.VendorId != da_vendor_nvidia || strstr(Core.Params, "-no_streamline"))
        return;
    xr_sprintf(g_sl_facts.key, "%04X-%08X-%llX-%d.%d.%d-%s-%d-%d", desc.DeviceId, desc.SubSysId,
        desc.DriverVersion, SL_VERSION_MAJOR, SL_VERSION_MINOR, SL_VERSION_PATCH, DAR_VERSION_STRING,
        int(g_sl.hags), int(ps_r__framegen >= 2));
    g_sl_facts.read();
    g_sl.started = false;
    g_sl.mayInit = false;
    g_sl.start = Threading::RunThread("Streamline start", []
    {
        sl_start();
        g_sl.started = true;
    });
}

void da_streamline_vk_requirements(gvk::ExternalRequirements& out)
{
    if (!g_sl.start.joinable())
        return;
    if (!g_sl_facts.known)
    {
        // The first start with this driver: what the device needs is not known yet.
        sl_wait();
        if (!g_sl.initialised)
            return;
    }
    // The layer reads the names while it creates the device: they stay where they are until the next start.
    const streamline_facts& facts = g_sl_facts.known ? g_sl_facts : g_sl_answers;
    const auto names = [](std::vector<const char*>& to, const xr_vector<xr_string>& from)
    {
        for (const xr_string& name : from)
            to.push_back(name.c_str());
    };
    names(out.instanceExtensions, facts.lists[streamline_facts::InstanceExtensions]);
    names(out.deviceExtensions, facts.lists[streamline_facts::DeviceExtensions]);
    names(out.features12, facts.lists[streamline_facts::Features12]);
    names(out.features13, facts.lists[streamline_facts::Features13]);
    out.graphicsQueues += facts.graphicsQueues;
    out.computeQueues += facts.computeQueues;
    out.opticalFlowQueues += facts.opticalFlowQueues;
}

void da_streamline_vk_instance_created()
{
    g_sl.mayInit = true;
    g_sl.mayInit.notify_all();
}

void da_streamline_vk_device_created(const gvk::NativeDeviceInfo& device)
{
    g_sl.native = device;
    g_sl.nativeKnown = true;
    if (g_sl.start.joinable() || !g_sl.initialised)
        return;
    sl_hand_over();
    sl_keep_answers();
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
    sl_wait();
    g_sl.nativeKnown = false;
    if (!g_sl.initialised)
        return;
    // A lost device: the process ends, and a chain of the plugin needs it there until it goes.
    if (g_sl.dlssgLoaded && HW.pDevice && gvk::Failed(HW.pDevice->GetDeviceRemovedReason()))
        return;
    if (g_sl.device)
        gvk::Flush(HW.get_context(CHW::IMM_CTX_ID), true);
    // A chain of the frame generation plugin goes while the plugin is there to take it down.
    if (g_sl.dlssgLoaded && HW.m_pSwapChain)
        gvk::EndSwapChain(HW.m_pSwapChain);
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
    g_sl.lowLatency = sl::ReflexMode::eOff;
    g_sl.dlssgPaced = false;
    g_sl.refreshRate = 0;
    g_sl.reflexApplied = false;
    g_sl.pingMessage = 0;
}

void da_streamline_window_message(u32 message)
{
    if (message && message == g_sl.pingMessage)
        g_sl.pingPending = true;
}

// ---- the frame loop ------------------------------------------------------------------------

void da_streamline_frame_marker(IRender::FrameMarker marker)
{
    using Marker = IRender::FrameMarker;
    if (marker == Marker::FrameStart && g_sl.started.exchange(false))
        sl_settle();
    if (!g_sl.device)
        return;

    switch (marker)
    {
    case Marker::FrameStart:
        sl_new_frame();
        sl_apply_reflex();
        // Always, also with the low latency mode off: the driver measures the frame from here.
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
    case Marker::RenderSubmitStart: sl_render_marker(sl::PCLMarker::eRenderSubmitStart); break;
    case Marker::RenderSubmitEnd: sl_render_marker(sl::PCLMarker::eRenderSubmitEnd); break;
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

// DLSS frame generation takes no vsync on Vulkan: the engine's limiter holds what is shown at the refresh rate.
u32 da_streamline_vsync_limit() { return psDeviceFlags.test(rsVSync) ? g_sl.refreshRate : 0; }

// ---- capabilities ---------------------------------------------------------------------------

bool da_streamline_active() { return g_sl.device; }
std::mutex& da_streamline_serial()
{
    static std::mutex serial;
    return serial;
}
bool da_streamline_dlss()
{
    sl_settle();
    return g_sl.device && g_sl.dlss;
}
bool da_streamline_rtx_20_or_30()
{
    sl_settle();
    return g_sl.rtx20or30;
}
bool da_streamline_dlss_expected()
{
    return g_sl.start.joinable() && g_sl_facts.known ? g_sl_facts.dlss : da_streamline_dlss();
}
bool da_streamline_dlss_size(int quality, u32 displayW, u32 displayH, u32& renderW, u32& renderH)
{
    const auto& size = g_sl_facts.size;
    if (!g_sl.start.joinable() || size[0] != u32(quality) || size[1] != displayW || size[2] != displayH)
        return false;
    renderW = size[3];
    renderH = size[4];
    return true;
}
void da_streamline_dlss_keep_size(int quality, u32 displayW, u32 displayH, u32 renderW, u32 renderH)
{
    const std::array<u32, 5> size{ u32(quality), displayW, displayH, renderW, renderH };
    if (!g_sl_facts.known || g_sl_facts.size == size)
        return;
    g_sl_facts.size = size;
    g_sl_facts.write();
}
bool da_streamline_starting() { return g_sl.start.joinable(); }
bool da_streamline_dlssg()
{
    sl_settle();
    return g_sl.device && g_sl.dlssg;
}
bool da_streamline_dlssg_next_start()
{
    sl_settle();
    return g_sl.dlssgNextStart;
}
u32 da_streamline_dlssg_max() { return da_streamline_dlssg() ? g_sl.dlssgMax : 0; }
bool da_streamline_hags() { return g_sl.hags; }

bool da_streamline_reflex()
{
    sl_settle();
    return g_sl.device && g_sl.reflex;
}

void da_streamline_low_latency(bool on, bool boost)
{
    using Mode = sl::ReflexMode;
    g_sl.lowLatency = !on ? Mode::eOff : boost ? Mode::eLowLatencyWithBoost : Mode::eLowLatency;
}

void da_streamline_dlssg_pacing(bool on, u32 refreshRate)
{
    g_sl.dlssgPaced = on && g_sl.reflex;
    g_sl.refreshRate = g_sl.dlssgPaced ? refreshRate : 0;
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
    constants.cameraRight = { cameraToWorld.i.x, cameraToWorld.i.y, cameraToWorld.i.z };
    constants.cameraUp = { cameraToWorld.j.x, cameraToWorld.j.y, cameraToWorld.j.z };
    constants.cameraFwd = { cameraToWorld.k.x, cameraToWorld.k.y, cameraToWorld.k.z };
    constants.cameraPos = { cameraToWorld.c.x, cameraToWorld.c.y, cameraToWorld.c.z };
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
} // namespace xray::render
