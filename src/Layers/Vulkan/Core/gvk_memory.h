// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The memory of the device: what is taken and left of it, the textures that stream or share it by turns, and the bytes of
// a buffer given and read past the interface of gvk.h.
#pragma once

#include "gvk.h"

namespace gvk::impl
{
// Local video memory of the adapter (VK_EXT_memory_budget; the heap sizes without it).
bool QueryVideoMemory(gvk::Device* device, u64& budget, u64& usage);

// The calling thread's images go to blocks of their own (1): the chains the texture stream loads and lets go of, whose
// holes would otherwise stay in the blocks of the level's long-lived resources (da_texture_stream.cpp); a move (2) takes
// only the room those blocks have. 0: off.
void StreamedAllocations(u32 mode);
u32 StreamedAllocationsMode();

// The stream's blocks are emptied one at a time, and the empty block goes back to the driver. StreamedEvacuation: the
// block being emptied, nothing new placed in it, once per scan (0: none). StreamedEvacuationCandidate: the emptiest
// block worth emptying while the blocks hold `minSlack` bytes of holes (0: none). StartStreamedEvacuation: the candidate
// is emptied when `sizes` - its chains, all it holds - fit the other blocks' holes.
u64 StreamedEvacuation(gvk::Device* device);
u64 StreamedEvacuationCandidate(gvk::Device* device, u64 minSlack);
bool StartStreamedEvacuation(gvk::Device* device, u64 block, const u64* sizes, u32 count);

// The block a resource's memory lies in (0: memory of its own, or none).
u64 ResourceBlock(gvk::Resource* resource);

// Writes into the log what holds the video memory: the budget, the process's use, the allocator's blocks and every
// resource with memory of its own by kind, by folder or name and the largest ones; the memory targets share by turns.
void LogMemoryCensus(gvk::Device* device);

// The video memory a resource lies in (0 for none), its share of a TransientHeap too.
u64 ResourceBytes(gvk::Resource* resource);

// Memory that textures share by turns: the targets of a frame, each needed by a few passes only. Which texture lies where
// is the caller's plan: two that hold their contents at the same time never lie over one another. A texture takes its
// memory by being used while it does not hold it - in the order of the commands, wherever they are recorded - and begins
// undefined: its first use is a clear or a write of every pixel that is read later. From then to the first use of another
// one over it, it is a texture like any other; before and after that a shader reads zeros from it. A texture read after
// it lost its memory in the same frame is named in the log once.
// The plan counts by the passes of the frame, up to 32 of them: SetFramePass says which one the commands that follow on the
// immediate context belong to, and `passes` of a texture has a bit for each that the plan lets it be used in. A use in
// another pass, where the plan may have given its memory away, is named in the log once.
class TransientHeap;

struct TransientNeeds
{
    u64 size = 0, alignment = 1;
    u32 typeBits = 0;  // the kinds of memory it can lie in: textures of one heap have a kind in common
    bool alone = false; // it takes no memory but its own
};
bool QueryTransientNeeds(gvk::Device* device, const gvk::Texture2DDesc& desc, TransientNeeds& needs);
TransientHeap* CreateTransientHeap(gvk::Device* device, u64 size, u32 typeBits);
void ReleaseTransientHeap(TransientHeap* heap); // the memory stays until its last texture is gone and the card is done

gvk::Result CreateTransientTexture(TransientHeap* heap, u64 offset, u32 passes, const gvk::Texture2DDesc& desc,
    gvk::Texture2D** texture);

// The figures of all heaps kept for a crash report: NoteVideoMemory reads them (at most once a second; the swap chain's
// present calls it), NotedVideoMemory hands the last ones over - local budget and usage, non-local budget and usage -
// with no lock and no Vulkan call, false before the first reading or for another adapter's ids (0: any).
void NoteVideoMemory(gvk::Device* device);
bool NotedVideoMemory(u32 vendorId, u32 deviceId, u64 figures[4]);

// The persistently mapped bytes of a STAGING buffer with CPU_ACCESS_WRITE (an upload ring the caller fills
// without Map): writes are not synchronized, the caller never touches bytes the GPU may still copy from.
void* PersistentData(gvk::Buffer* buffer);

// Writes a part of a buffer created without data, before its first use: a large one is made and filled piece by piece,
// so its bytes never stand in memory all at once. Any thread; offsets and sizes are multiples of four.
void FillNewBuffer(gvk::Buffer* buffer, u64 offset, const void* data, u64 size);

// Calls `action(object)` once no command written so far can still read or write what `object` stands for: the recording
// thread has passed it and the device has completed it. Any thread may ask; the call comes on a thread of the layer's
// choosing and must neither wait nor draw.
void AfterUse(gvk::Device* device, void* object, void (*action)(void*));

// The device address of a buffer's bytes; 0 for dynamic buffers (their bytes move).
u64 BufferAddress(gvk::Buffer* buffer);

// Upload memory of the context's frame with its device address (shader reads, build inputs), valid until the
// frame's work completed.
struct UploadSpan
{
    void* cpu = nullptr;
    u64 address = 0;
};
UploadSpan AllocateUpload(gvk::Context* context, u64 size, u64 alignment);

// Grows whenever texture contents may have changed outside render targets (copies, updates, mips) and when
// textures are created or destroyed: bindless tables built from textures are refreshed when it moved.
u64 TextureWriteGeneration(gvk::Device* device);
} // namespace gvk::impl

namespace gvk
{
using impl::QueryVideoMemory;
using impl::StreamedAllocations;
using impl::StreamedAllocationsMode;
using impl::StreamedEvacuation;
using impl::StreamedEvacuationCandidate;
using impl::TransientHeap;
using impl::TransientNeeds;
using impl::QueryTransientNeeds;
using impl::CreateTransientHeap;
using impl::ReleaseTransientHeap;
using impl::CreateTransientTexture;
using impl::StartStreamedEvacuation;
using impl::ResourceBlock;
using impl::LogMemoryCensus;
using impl::ResourceBytes;
using impl::NoteVideoMemory;
using impl::NotedVideoMemory;
using impl::PersistentData;
using impl::FillNewBuffer;
using impl::AfterUse;
using impl::BufferAddress;
using impl::UploadSpan;
using impl::AllocateUpload;
using impl::TextureWriteGeneration;
} // namespace gvk
