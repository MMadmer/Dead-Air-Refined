// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Memory that several images share by turns (vk_api.h, "textures share by turns"; vk_layer.h, TransientHeap).
#include "vk_layer.h"

#include <algorithm>

namespace gvk::impl
{
TransientHeap::TransientHeap(Device* device, const Allocation& memory) : m_device(device), m_memory(memory)
{
    std::lock_guard lock(device->censusLock);
    device->transientHeaps.push_back(this);
}

TransientHeap::~TransientHeap()
{
    {
        std::lock_guard lock(m_device->censusLock);
        std::erase(m_device->transientHeaps, this);
    }
    m_device->memory.Free(m_memory);
}

TransientHeap* TransientHeap::Create(Device* device, VkDeviceSize size, u32 typeBits)
{
    Allocation memory;
    if (!size || !device->memory.AllocateShared(size, typeBits, memory))
        return nullptr;
    return new TransientHeap(device, memory);
}

void TransientHeap::Release()
{
    // The last one is the creator without images left, or an image the card is done with: nothing uses the memory.
    if (m_refs.fetch_sub(1, std::memory_order_acq_rel) == 1)
        delete this;
}

bool TransientHeap::Place(Resource& image, const VkMemoryRequirements& needs, VkDeviceSize offset)
{
    if (!(needs.memoryTypeBits >> m_memory.type & 1u) || offset % needs.alignment || offset > m_memory.size ||
        needs.size > m_memory.size - offset)
    {
        using Number = unsigned long long;
        Log("! [vulkan] an image of %llu bytes does not fit at %llu of a shared memory of %llu", Number(needs.size),
            Number(offset), Number(m_memory.size));
        return false;
    }
    image.memory.memory = m_memory.memory;
    image.memory.offset = offset;
    image.memory.size = needs.size;
    image.memory.type = m_memory.type;
    image.heap = this;
    m_refs.fetch_add(1, std::memory_order_relaxed);
    std::lock_guard lock(m_lock);
    // Two ends an image: Take never allocates.
    m_spans.reserve(2 * ++m_placed + 2);
    ++m_images;
    m_together += needs.size;
    return true;
}

void TransientHeap::Vacate(Span& span)
{
    Resource& image = *span.image;
    for (const ImageState& s : image.states)
    {
        span.stages |= s.writeStages | s.readStages;
        span.writes |= s.writeAccess;
    }
    image.states.assign(1, ImageState{});
    image.uniform = true;
    image.held = false;
    span.image = nullptr;
}

void TransientHeap::Take(Resource& image)
{
    std::lock_guard lock(m_lock);
    const VkDeviceSize begin = image.memory.offset, end = begin + image.memory.size;
    VkPipelineStageFlags2 stages = VK_PIPELINE_STAGE_2_NONE;
    VkAccessFlags2 writes = VK_ACCESS_2_NONE;
    // What is left of the spans that reach over the ends of the taken bytes.
    Span rest[2];
    u32 rests = 0;
    size_t kept = 0;
    for (size_t i = 0; i < m_spans.size(); ++i)
    {
        Span span = m_spans[i];
        if (span.end <= begin || span.begin >= end)
        {
            m_spans[kept++] = span;
            continue;
        }
        if (span.image)
            Vacate(span);
        stages |= span.stages;
        writes |= span.writes;
        if (span.begin < begin)
        {
            rest[rests] = span;
            rest[rests++].end = begin;
        }
        if (span.end > end)
        {
            rest[rests] = span;
            rest[rests++].begin = end;
        }
    }
    m_spans.resize(kept);
    m_spans.insert(m_spans.end(), rest, rest + rests);
    m_spans.push_back(Span{begin, end, &image});
    // From no layout, after the last work on the bytes.
    image.states.assign(1, ImageState{VK_IMAGE_LAYOUT_UNDEFINED, stages, writes, VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE});
    image.uniform = true;
    image.held = true;
}

void TransientHeap::Leave(Resource& image)
{
    std::lock_guard lock(m_lock);
    const auto span = std::ranges::find(m_spans, &image, &Span::image);
    if (span != m_spans.end())
        Vacate(*span);
    --m_images;
    m_together -= image.memory.size;
}

void TransientHeap::Census(u64& size, u32& images, u64& together)
{
    std::lock_guard lock(m_lock);
    size = m_memory.size;
    images = m_images;
    together = m_together;
}

bool QueryTransientNeeds(gvk::Device* device, const gvk::Texture2DDesc& desc, TransientNeeds& needs)
{
    needs = {};
    VkMemoryRequirements asked{};
    if (!IsLayerDevice(device) || !NeedsOf(Device::From(device), desc, asked, needs.alone))
        return false;
    needs.size = asked.size;
    needs.alignment = asked.alignment;
    needs.typeBits = asked.memoryTypeBits;
    if (Device::From(device)->disabledFeatures & NativeFeatureSharedMemory)
        needs.alone = true;
    return true;
}

TransientHeap* CreateTransientHeap(gvk::Device* device, u64 size, u32 typeBits)
{
    return IsLayerDevice(device) ? TransientHeap::Create(Device::From(device), size, typeBits) : nullptr;
}

void ReleaseTransientHeap(TransientHeap* heap)
{
    if (heap)
        heap->Release();
}

gvk::Result CreateTransientTexture(TransientHeap* heap, u64 offset, u32 passes, const gvk::Texture2DDesc& desc,
    gvk::Texture2D** texture)
{
    if (!texture)
        return gvk::Result::InvalidArgument;
    *texture = nullptr;
    if (!heap || desc.Usage != gvk::USAGE_DEFAULT)
        return gvk::Result::InvalidArgument;
    Texture2D* made = nullptr;
    const gvk::Result result = Texture2D::Create(heap->Owner(), desc, nullptr, &made, heap, offset);
    if (made)
        made->passes = passes;
    *texture = made;
    return result;
}
} // namespace gvk::impl
