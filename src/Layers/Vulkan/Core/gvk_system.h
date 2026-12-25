// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The graphics adapters of the system: the Vulkan physical devices in the order of the loader, which follows the
// system's graphics preference, described with what the display driver states about itself.
#pragma once

#include "xrCore/xr_types.h"

#include <array>
#include <string>
#include <vector>

namespace gvk
{
enum AdapterFlag : u32
{
    ADAPTER_FLAG_NONE = 0,
    ADAPTER_FLAG_SOFTWARE = 2, // a device that runs on the processor
    ADAPTER_FLAG_RTX_20_30 = 4, // NVIDIA's RTX of the first two generations: the GeForce RTX 20 and 30 and their kin
};

// Which adapter: the number the system gave it at this boot, where it gives one, and the one its driver keeps for good.
struct AdapterId
{
    u64 luid; // zero without
    std::array<u8, 16> uuid;
};

struct AdapterDesc
{
    char Description[128]; // in the game's code page
    u32 VendorId;
    u32 DeviceId;
    u32 SubSysId;
    u32 Revision;
    size_t DedicatedVideoMemory;
    size_t DedicatedSystemMemory;
    size_t SharedSystemMemory;
    AdapterId Id;
    u32 Flags; // AdapterFlag bits
    // The display driver's version, its four parts in 16 bits each (zero when the driver states none).
    u64 DriverVersion;
};

// Every adapter with a Vulkan driver, once each; none when Vulkan is not available. Read once a run.
const std::vector<AdapterDesc>& Adapters();

// Reads them on a thread of its own (the driver's library takes tenths of a second to load); Adapters() waits for it.
void StartAdapters();

// The driver stays loaded from the reading until this: called once the renderer's device holds it.
void ReleaseAdapters();

// The file of Vulkan's own library; empty when there is none.
std::string LoaderFile();
} // namespace gvk
