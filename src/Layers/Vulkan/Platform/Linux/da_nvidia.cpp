// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// NVIDIA's side of the renderer (da_streamline.h) on Linux, where NVIDIA has no Streamline: DLSS through NGX, the library
// of NVIDIA's own driver, and Reflex through the driver's extension VK_NV_low_latency2, which the layer drives. Without
// that driver, or when it refuses, nothing is offered and the log says why.

#include "stdafx.h"

#include "Layers/Vulkan/Core/gvk_caps.h"
#include "Layers/Vulkan/Core/gvk_present.h"
#include "Layers/Vulkan/Deferred/da_streamline.h"
#include "da_ngx.h"
#include "xrCore/Platform/Library.h"
#include "xrCore/Platform/Program.h"
#include "xrCore/Platform/WideText.h"
#include "xrCore/ProductVersion.h"

namespace xray::render
{
namespace
{
constexpr u32 nvidia_vendor = 0x10DE;

struct nvidia_state
{
    bool card{};
    // DLSS
    bool asked{};        // NGX said what it needs of the instance and the device
    bool rtx_20_or_30{}; // means something once `parameters` is there
    NVSDK_NGX_Parameter* parameters{};
    VkDevice device{};
    std::vector<std::string> names; // of extensions, for as long as the device is made
    // Reflex
    u64 frame{};
    bool open{}; // the present of `frame` is still to come
    bool low_latency{}, boost{};
    bool given{}, given_boost{}; // what the chain of `generation` was told
    u32 generation{};
} g_nvidia;

std::string ngx_text(const NVSDK_NGX_Result result) { return Platform::Narrow(GetNGXResultAsString(result)); }

void ngx_log(const char* message, NVSDK_NGX_Logging_Level, NVSDK_NGX_Feature)
{
    std::string_view line = message;
    while (line.ends_with('\n') || line.ends_with('\r'))
        line.remove_suffix(1);
    Msg("~ [NGX] %.*s", int(line.size()), line.data());
}

// Who asks, and where the library of DLSS lies.
struct ngx_request
{
    std::wstring program = Platform::Widen(Platform::program_folder().string());
    std::wstring data;
    const wchar_t* folders[1]{ program.c_str() };
    NVSDK_NGX_FeatureCommonInfo common{};
    NVSDK_NGX_FeatureDiscoveryInfo discovery{};

    ngx_request()
    {
        string_path logs;
        FS.update_path(logs, "$logs$", "");
        data = Platform::Widen(Platform::native_path(logs).string());
        common.PathListInfo = { folders, u32(std::size(folders)) };
        const bool verbose = strstr(Core.Params, "-vkdebug");
        common.LoggingInfo = { &ngx_log, verbose ? NVSDK_NGX_LOGGING_LEVEL_VERBOSE : NVSDK_NGX_LOGGING_LEVEL_OFF, true };
        discovery.SDKVersion = NVSDK_NGX_Version_API;
        discovery.FeatureID = NVSDK_NGX_Feature_SuperSampling;
        discovery.Identifier.IdentifierType = NVSDK_NGX_Application_Identifier_Type_Project_Id;
        discovery.Identifier.v.ProjectDesc = { da_nvidia_project_id, NVSDK_NGX_ENGINE_TYPE_CUSTOM, DAR_VERSION_STRING };
        discovery.ApplicationDataPath = data.c_str();
        discovery.FeatureInfo = &common;
    }
    ngx_request(const ngx_request&) = delete;
    ngx_request& operator=(const ngx_request&) = delete;
};
// NGX is not known to copy what it is given: it stays.
const ngx_request& request()
{
    static const ngx_request request;
    return request;
}

void keep_names(const VkExtensionProperties* extensions, const u32 count, std::vector<const char*>& out)
{
    // VK_EXT_buffer_device_address may not be enabled with the feature of Vulkan 1.2, which the layer has on and which
    // serves the same.
    const size_t first = g_nvidia.names.size();
    for (u32 i = 0; i < count; ++i)
    {
        if (strcmp(extensions[i].extensionName, VK_EXT_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME))
            g_nvidia.names.emplace_back(extensions[i].extensionName);
    }
    for (size_t i = first; i < g_nvidia.names.size(); ++i)
        out.push_back(g_nvidia.names[i].c_str());
}

// The cards that reorder the rays of a shader begin with the GeForce RTX 40; DLSS runs from the RTX 20 on.
bool reorders_rays(const PFN_vkGetInstanceProcAddr instance_proc, const gvk::NativeDeviceInfo& device)
{
    const auto get_properties = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties2>(
        instance_proc(static_cast<VkInstance>(device.instance), "vkGetPhysicalDeviceProperties2"));
    VkPhysicalDeviceRayTracingInvocationReorderPropertiesNV reorder{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_INVOCATION_REORDER_PROPERTIES_NV };
    VkPhysicalDeviceProperties2 properties{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &reorder };
    get_properties(static_cast<VkPhysicalDevice>(device.physicalDevice), &properties);
    return reorder.rayTracingInvocationReorderReorderingHint == VK_RAY_TRACING_INVOCATION_REORDER_MODE_REORDER_NV;
}

void present_marker(void* token, const bool end)
{
    gvk::MarkLatency(HW.m_pSwapChain, end ? gvk::LatencyMarker::PresentEnd : gvk::LatencyMarker::PresentStart,
        reinterpret_cast<uintptr_t>(token));
}

void mark(const gvk::LatencyMarker marker) { gvk::MarkLatency(HW.m_pSwapChain, marker, g_nvidia.frame); }

// The render markers belong to the thread that records and submits the frame, at their places among its commands.
void mark_recorded(const gvk::LatencyMarker marker)
{
    gvk::RunNative(HW.get_context(CHW::IMM_CTX_ID),
        [marker, frame = g_nvidia.frame](gvk::Context*) { gvk::MarkLatency(HW.m_pSwapChain, marker, frame); });
}

void start_frame()
{
    nvidia_state& nv = g_nvidia;
    ++nv.frame;
    nv.open = true;
    const u32 generation = gvk::SwapChainGeneration(HW.m_pSwapChain);
    if (nv.given != nv.low_latency || nv.given_boost != nv.boost || nv.generation != generation)
    {
        if (nv.given != nv.low_latency || nv.given_boost != nv.boost)
            Msg("* [Reflex] low latency mode: %s", !nv.low_latency ? "off" : nv.boost ? "on with boost" : "on");
        gvk::SetLatencyMode(HW.m_pSwapChain, nv.low_latency, nv.boost);
        nv.given = nv.low_latency;
        nv.given_boost = nv.boost;
        nv.generation = generation;
    }
    if (nv.low_latency)
        gvk::LatencySleep(HW.m_pSwapChain);
}
} // namespace

NVSDK_NGX_Parameter* da_ngx_parameters() { return g_nvidia.parameters; }
VkDevice da_ngx_device() { return g_nvidia.device; }
void da_ngx_report(pcstr what, const NVSDK_NGX_Result result)
{
    Msg("! [DLSS] %s: %s (0x%08x)", what, ngx_text(result).c_str(), u32(result));
}

// ---- the device ----------------------------------------------------------------------------

void da_streamline_init(const gvk::AdapterDesc& desc)
{
    g_nvidia.card = desc.VendorId == nvidia_vendor && !strstr(Core.Params, "-no_streamline");
}

void da_streamline_vk_requirements(gvk::ExternalRequirements& out)
{
    if (!g_nvidia.card)
        return;
    out.lowLatency = true;

    u32 count = 0;
    VkExtensionProperties* extensions = nullptr;
    std::lock_guard lock(da_streamline_serial());
    const NVSDK_NGX_Result result =
        NVSDK_NGX_VULKAN_GetFeatureInstanceExtensionRequirements(&request().discovery, &count, &extensions);
    if (NVSDK_NGX_FAILED(result))
        return da_ngx_report("it is not offered, the driver has no NGX for it", result);
    g_nvidia.asked = true;
    g_nvidia.names.reserve(64); // the names stay where they are
    keep_names(extensions, count, out.instanceExtensions);
}

void da_streamline_vk_device_extensions(void* instance, void* physical_device, std::vector<const char*>& out)
{
    if (!g_nvidia.asked)
        return;
    u32 count = 0;
    VkExtensionProperties* extensions = nullptr;
    std::lock_guard lock(da_streamline_serial());
    const NVSDK_NGX_Result result = NVSDK_NGX_VULKAN_GetFeatureDeviceExtensionRequirements(static_cast<VkInstance>(instance),
        static_cast<VkPhysicalDevice>(physical_device), &request().discovery, &count, &extensions);
    if (NVSDK_NGX_FAILED(result))
    {
        g_nvidia.asked = false;
        return da_ngx_report("it is not offered, this card does not run it", result);
    }
    keep_names(extensions, count, out);
}

void da_streamline_vk_instance_created() {}

void da_streamline_vk_device_created(const gvk::NativeDeviceInfo& device)
{
    if (!g_nvidia.asked)
        return;
    const Platform::Library vulkan(Platform::vulkan_library());
    const auto instance_proc = vulkan.find<PFN_vkGetInstanceProcAddr>("vkGetInstanceProcAddr");
    if (!instance_proc)
        return;
    const auto device_proc = reinterpret_cast<PFN_vkGetDeviceProcAddr>(
        instance_proc(static_cast<VkInstance>(device.instance), "vkGetDeviceProcAddr"));

    const NVSDK_NGX_ProjectIdDescription& project = request().discovery.Identifier.v.ProjectDesc;
    const auto vk = static_cast<VkDevice>(device.device);
    std::lock_guard lock(da_streamline_serial());
    NVSDK_NGX_Result result = NVSDK_NGX_VULKAN_Init_with_ProjectID(project.ProjectId, project.EngineType, project.EngineVersion,
        request().data.c_str(), static_cast<VkInstance>(device.instance), static_cast<VkPhysicalDevice>(device.physicalDevice), vk,
        instance_proc, device_proc, &request().common);
    if (NVSDK_NGX_FAILED(result))
        return da_ngx_report("it is not offered, NGX did not start", result);
    g_nvidia.device = vk;

    NVSDK_NGX_Parameter* parameters = nullptr;
    result = NVSDK_NGX_VULKAN_GetCapabilityParameters(&parameters);
    if (NVSDK_NGX_FAILED(result))
        return da_ngx_report("it is not offered, NGX does not say what the card runs", result);
    int available = 0;
    parameters->Get(NVSDK_NGX_Parameter_SuperSampling_Available, &available);
    if (!available)
    {
        int reason = NVSDK_NGX_Result_Fail;
        parameters->Get(NVSDK_NGX_Parameter_SuperSampling_FeatureInitResult, &reason);
        NVSDK_NGX_VULKAN_DestroyParameters(parameters);
        return da_ngx_report("it is not offered, its library did not start", NVSDK_NGX_Result(reason));
    }
    g_nvidia.rtx_20_or_30 = !reorders_rays(instance_proc, device);
    g_nvidia.parameters = parameters;
    Msg("* [DLSS] ready through NGX");
}

void* da_streamline_vk_device_proc(const char*) { return nullptr; }

void da_streamline_shutdown()
{
    std::lock_guard lock(da_streamline_serial());
    if (g_nvidia.parameters)
        NVSDK_NGX_VULKAN_DestroyParameters(std::exchange(g_nvidia.parameters, nullptr));
    if (g_nvidia.device)
        NVSDK_NGX_VULKAN_Shutdown1(std::exchange(g_nvidia.device, nullptr));
}

void da_streamline_window_message(u32) {}

// ---- the frame loop ------------------------------------------------------------------------

void da_streamline_frame_marker(const IRender::FrameMarker marker)
{
    using Marker = IRender::FrameMarker;
    if (!HW.m_pSwapChain || !da_streamline_reflex())
        return;
    switch (marker)
    {
    case Marker::FrameStart: start_frame(); break;
    case Marker::SimulationStart: mark(gvk::LatencyMarker::SimulationStart); break;
    case Marker::SimulationEnd: mark(gvk::LatencyMarker::SimulationEnd); break;
    case Marker::RenderSubmitStart: mark_recorded(gvk::LatencyMarker::RenderSubmitStart); break;
    case Marker::RenderSubmitEnd: mark_recorded(gvk::LatencyMarker::RenderSubmitEnd); break;
    case Marker::PresentStart:
        // A present outside the frame loop counts as a frame too: the ids of the layer grow with every one.
        if (!std::exchange(g_nvidia.open, false))
            ++g_nvidia.frame;
        gvk::SetNextPresentId(HW.m_pSwapChain, g_nvidia.frame);
        gvk::SetPresentMarker(HW.m_pSwapChain, present_marker, reinterpret_cast<void*>(uintptr_t(g_nvidia.frame)));
        break;
    case Marker::PresentEnd: break;
    }
}

u32 da_streamline_vsync_limit() { return 0; }

// ---- capabilities ---------------------------------------------------------------------------

bool da_streamline_active() { return g_nvidia.parameters; }
std::mutex& da_streamline_serial()
{
    static std::mutex serial;
    return serial;
}
bool da_streamline_starting() { return false; }
bool da_streamline_dlss() { return g_nvidia.parameters; }
bool da_streamline_rtx_20_or_30() { return g_nvidia.rtx_20_or_30; }
bool da_streamline_dlss_expected() { return da_streamline_dlss(); }
bool da_streamline_dlss_size(int, u32, u32, u32&, u32&) { return false; }
void da_streamline_dlss_keep_size(int, u32, u32, u32, u32) {}
bool da_streamline_hags() { return false; }
bool da_streamline_reflex()
{
    const gvk::NativeCaps* caps = HW.pDevice ? gvk::GetNativeCaps(HW.pDevice) : nullptr;
    return caps && caps->lowLatency;
}

void da_streamline_low_latency(const bool on, const bool boost)
{
    g_nvidia.low_latency = on;
    g_nvidia.boost = on && boost;
}

// ---- frame generation -------------------------------------------------------------------------

// Not without Streamline (docs/dead-air/LINUX.md).
bool da_streamline_dlssg() { return false; }
bool da_streamline_dlssg_next_start() { return false; }
u32 da_streamline_dlssg_max() { return 0; }
bool da_streamline_dlssg_load(const bool loaded) { return !loaded; }
void da_streamline_dlssg_pacing(bool, u32) {}
} // namespace xray::render
