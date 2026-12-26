// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a list of commands takes beyond the interface of gvk.h: draws whose count or ranges the card is given, the constants
// and the bindings of a compute section, the passes of a frame and the end of what was recorded.
#pragma once

#include "gvk.h"

namespace gvk::impl
{
// vkCmdDraw*IndirectCount over Direct3D 11-created argument buffers with a GPU count (null = maxCount records).
void DrawIndexedIndirectCount(gvk::Context* context, gvk::Buffer* args, u32 offset, u32 maxCount,
    gvk::Buffer* count, u32 countOffset);

void DrawInstancedIndirectCount(gvk::Context* context, gvk::Buffer* args, u32 offset, u32 maxCount,
    gvk::Buffer* count, u32 countOffset);

// Indexed draws that share every binding, in their order, as one call where the device has VK_EXT_multi_draw. A shader
// counts them by DrawIndex + BaseInstance.
constexpr u32 kMaxDrawRanges = 1024; // of a call: what every device takes
void DrawIndexedRanges(gvk::Context* context, const DrawRange* ranges, u32 count);

// Blocks until the GPU passed the End of `query` (recorded on `context`), at most `timeoutMs`: the engine's CPU/GPU
// throttle sleeps in the driver instead of polling GetData. False on a timeout or a query that has not ended.
bool WaitQuery(gvk::Context* context, gvk::Asynchronous* query, u32 timeoutMs);

// The commands that follow on the immediate context belong to this pass of the frame, which the memory shared by turns
// counts by (TransientHeap, gvk_memory.h). `name` lives as long as the program. Null: no pass, the time between two frames.
void SetFramePass(gvk::Context* context, u32 pass, const char* name);

constexpr u32 kRtPushConstantBytes = 64;
// The push constants of the following dispatches (context state, up to kRtPushConstantBytes).
void SetComputePushConstants(gvk::Context* context, const void* data, u32 size);

// Keeps the compute shader, the first `srvs` shader resources, the first `uavs` unordered access views, constant
// buffer 0 and samplers 0-3 of `context`; RestoreComputeSection binds them again.
// Sections nest. Neither call waits for the recording thread.
void SaveComputeSection(gvk::Context* context, u32 srvs, u32 uavs);
void RestoreComputeSection(gvk::Context* context);

// Textures (and GPU-written buffers, for vertex shaders too) into the state compute and pixel shaders read them in, for
// reads the layer cannot see (bindless slots, addresses). Outside a pass.
void RequireRead(gvk::Context* context, gvk::Resource* const* resources, u32 count);

// Submits the immediate context's recorded work; with `wait` also waits until the GPU is idle.
void Flush(gvk::Context* immediate, bool wait);

// Makes the pipeline of a compute shader, which its first dispatch would make otherwise. Any thread; blocks.
void MakePipeline(gvk::Device* device, gvk::ComputeShader* shader);
} // namespace gvk::impl

namespace gvk
{
using impl::DrawIndexedIndirectCount;
using impl::DrawInstancedIndirectCount;
using impl::kMaxDrawRanges;
using impl::DrawIndexedRanges;
using impl::WaitQuery;
using impl::SetFramePass;
using impl::kRtPushConstantBytes;
using impl::SetComputePushConstants;
using impl::SaveComputeSection;
using impl::RestoreComputeSection;
using impl::RequireRead;
using impl::Flush;
using impl::MakePipeline;
} // namespace gvk
