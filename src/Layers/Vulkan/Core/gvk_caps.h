// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the device the layer runs on is and can do, and whether an adapter can be such a device at all.
#pragma once

#include "gvk.h"
#include "gvk_system.h"

namespace gvk::impl
{
// Whether the adapter can run the Vulkan renderer: a Vulkan 1.3 device with the features the layer needs.
// Creates and destroys a throw-away instance and device; `reason` gets a short text when it cannot.
bool ProbeAdapter(const AdapterId& adapter, char* reason, size_t reasonSize);

struct NativeCaps
{
    u32 apiVersion = 0;              // VK_MAKE_API_VERSION of the device
    u32 driverVersion = 0;
    u32 vendorId = 0;                // PCI vendor (0x10DE NVIDIA, 0x1002 AMD, 0x8086 Intel)
    u32 deviceId = 0;
    char deviceName[256]{};
    char driverName[256]{};
    char driverInfo[256]{};
    bool asyncCompute = false;        // a compute-only queue family is used
    bool transferQueue = false;       // a transfer-only queue family carries creation-time uploads
    bool rebar = false;               // dynamic data lives in CPU-visible video memory
    u64 rebarBytes = 0;            // size of the DEVICE_LOCAL | HOST_VISIBLE heap
    bool dynamicState3 = false;       // blend enable/equation/write mask, polygon mode, sample mask dynamic
    bool vertexInputDynamic = false;  // input layouts out of the pipeline key
    bool pipelineLibrary = false;     // VK_EXT_graphics_pipeline_library with fast linking
    bool multiDraw = false;           // VK_EXT_multi_draw
    bool pushDescriptors = false;     // VK_KHR_push_descriptor
    bool nullDescriptors = false;     // VK_EXT_robustness2 nullDescriptor
    bool shadingRate = false;         // VK_KHR_fragment_shading_rate: pipeline and attachment rates
    u32 shadingRateTexel = 0;        // attachment texel size (8 or 16)
    bool shadingRateLarge = false;    // 4x4 fragments (the additional rates)
    bool rayQuery = false;            // VK_KHR_ray_query + acceleration structures
    bool bindless = false;            // the bindless arrays below, in compute and pixel shaders
    bool presentWait = false;         // VK_KHR_present_wait
    bool antiLag = false;             // VK_AMD_anti_lag
    bool lowLatency = false;          // VK_NV_low_latency2, when ExternalRequirements::lowLatency asked for it
    bool memoryBudget = false;        // VK_EXT_memory_budget
    bool fragmentShaderInterlock = false; // rasterizer ordered views
    bool float16 = false, int16 = false, int64Atomics = false;
    u32 subgroupSize = 0;            // the default wave size of compute
    u32 subgroupSizeMin = 0, subgroupSizeMax = 0; // VK_EXT_subgroup_size_control range (Intel 8..32, AMD 32..64)
    bool subgroupArithmetic = false;  // wave reductions and prefix ops in every stage the engine uses
    float timestampPeriod = 0.f;      // nanoseconds per timestamp tick
};

// The device's capabilities, masked by DeviceCreateInfo::disabledFeatures. Null for other devices.
const NativeCaps* GetNativeCaps(gvk::Device* device);
} // namespace gvk::impl

namespace gvk
{
using impl::ProbeAdapter;
using impl::NativeCaps;
using impl::GetNativeCaps;
} // namespace gvk
