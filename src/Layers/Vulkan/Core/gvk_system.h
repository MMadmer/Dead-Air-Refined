// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The graphics adapters of the system: the Vulkan physical devices in the order of the loader, which follows the
// system's graphics preference, described with what the display driver states about itself.
#pragma once

#include <windows.h>

#include <vector>

namespace gvk
{
enum AdapterFlag : UINT
{
    ADAPTER_FLAG_NONE = 0,
    ADAPTER_FLAG_SOFTWARE = 2, // a device that runs on the processor
};

struct AdapterDesc
{
    WCHAR Description[128];
    UINT VendorId;
    UINT DeviceId;
    UINT SubSysId;
    UINT Revision;
    SIZE_T DedicatedVideoMemory;
    SIZE_T DedicatedSystemMemory;
    SIZE_T SharedSystemMemory;
    LUID AdapterLuid;
    UINT Flags; // AdapterFlag bits
    // The display driver's version, its four parts in 16 bits each (zero when the driver states none).
    LARGE_INTEGER DriverVersion;
};

// Every adapter with a Vulkan driver, once each; none when Vulkan is not available. Read once a run.
const std::vector<AdapterDesc>& Adapters();

// Reads them on a thread of its own (the driver's library takes tenths of a second to load); Adapters() waits for it.
void StartAdapters();

// The driver stays loaded from the reading until this: called once the renderer's device holds it.
void ReleaseAdapters();
} // namespace gvk
