// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Ray tracing: the renderer's RT lane (da_rt_*.cpp, docs/dead-air/VULKAN_RENDERER.md). The lane's compute shaders bind like
// any other, with the bindless arrays (gvk_bindless.h), a block of push constants (gvk_commands.h) and the scene as an SRV
// of an acceleration structure. Everything here needs GetNativeCaps()->rayQuery.
#pragma once

#include "gvk.h"

namespace gvk::impl
{
// A device-local buffer of the lane: device address, build input, 256-byte aligned, readable and writable by
// shaders through its address or a bindless slot; `data` fills it before the next submission (null: zeros).
gvk::Result CreateRtBuffer(gvk::Device* device, u64 size, const void* data, const char* name, gvk::Buffer** out);

// Acceleration structures (VK_KHR_acceleration_structure), each in a buffer of its own.
struct AccelTriangles
{
    u64 vertexAddress = 0; // float3 positions, or four snorm16 (xyz used)
    u32 vertexStride = 0, vertexCount = 0;
    u64 indexAddress = 0;
    u32 indexCount = 0;
    bool index32 = false; // 32-bit indices, else 16-bit ones
    bool opaque = true;       // false: any-hit candidates reach the shader's query loop, each once
    bool snorm16 = false;
};

// The build flags, with Vulkan's values.
enum AccelFlags : u32
{
    AccelAllowUpdate = 0x1,
    AccelCompaction = 0x2,
    AccelFastTrace = 0x4,
    AccelFastBuild = 0x8,
};

struct AccelSizes
{
    u64 result = 0, build = 0, update = 0;
};

// A bottom level over `count` meshes, or (geometry null) a top level of `count` instances.
bool AccelBuildSizes(gvk::Device* device, const AccelTriangles* geometry, u32 count, u32 flags, AccelSizes& out);
class Accel;
Accel* CreateAccel(gvk::Device* device, bool top, u64 size, const char* name);
void ReleaseAccel(Accel* accel); // once the GPU finished the work recorded so far
u64 AccelAddress(const Accel* accel);

// The scene as a pass binds it (an SRV slot). The view holds the structure's storage, not the structure: release the
// view before the structure.
gvk::Result CreateAccelView(Accel* accel, gvk::ShaderResourceView** view);

// Records one build on the immediate context (no rendering open); nothing orders it after earlier work or before
// later work but AccelBarrier. `instances`: VkAccelerationStructureInstanceKHR records (gvk::RaytracingInstanceDesc's
// layout), 16-byte aligned.
struct AccelBuild
{
    Accel* dst = nullptr;
    Accel* src = nullptr; // the structure an update refits (`update`)
    const AccelTriangles* geometry = nullptr;
    u32 count = 0;       // meshes, or instances of a top level
    u64 instances = 0;
    u32 flags = 0;
    bool update = false;
    u64 scratch = 0;   // aligned to 256
};
void BuildAccel(gvk::Context* context, const AccelBuild& build);

// Every build in one command: none of them may read what another writes (their scratch ranges apart).
void BuildAccels(gvk::Context* context, const AccelBuild* builds, u32 count);
void CopyAccelCompact(gvk::Context* context, Accel* dst, Accel* src);

// Every write so far (shaders, copies, builds) before every access that follows, builds included.
void AccelBarrier(gvk::Context* context);

// Compacted sizes of built structures (AccelCompaction), recorded after an AccelBarrier and read once the work
// completed (Flush with wait).
class AccelSizeQuery;
AccelSizeQuery* CreateAccelSizeQuery(gvk::Device* device, u32 count);
void WriteCompactedSizes(gvk::Context* context, AccelSizeQuery* query, Accel* const* accels, u32 first, u32 count);
bool ReadCompactedSizes(AccelSizeQuery* query, u64* sizes, u32 count);
void ReleaseAccelSizeQuery(AccelSizeQuery* query);
} // namespace gvk::impl

namespace gvk
{
using impl::CreateRtBuffer;
using impl::AccelTriangles;
using impl::AccelFlags;
using impl::AccelAllowUpdate;
using impl::AccelCompaction;
using impl::AccelFastTrace;
using impl::AccelFastBuild;
using impl::AccelSizes;
using impl::AccelBuildSizes;
using impl::Accel;
using impl::CreateAccel;
using impl::ReleaseAccel;
using impl::AccelAddress;
using impl::CreateAccelView;
using impl::AccelBuild;
using impl::BuildAccel;
using impl::BuildAccels;
using impl::CopyAccelCompact;
using impl::AccelBarrier;
using impl::AccelSizeQuery;
using impl::CreateAccelSizeQuery;
using impl::WriteCompactedSizes;
using impl::ReadCompactedSizes;
using impl::ReleaseAccelSizeQuery;
} // namespace gvk
