// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The bindless arrays, which shaders index by themselves: descriptor set kBindlessSet ([[vk::binding(0, 7)]] 2D textures,
// [[vk::binding(1, 7)]] raw buffers), one index space for both. They need GetNativeCaps()->bindless.
#pragma once

#include "gvk.h"

namespace gvk::impl
{
constexpr u32 kBindlessSet = 7;
constexpr u32 kBindlessInvalid = ~0u;

// The device's bindless range: contiguous; kBindlessInvalid when full. Thread-safe. A slot the GPU
// may read this frame is never rewritten: allocate a new one and free the old.
u32 AllocateBindless(gvk::Device* device, u32 count);
void WriteBindless(gvk::Device* device, u32 index, gvk::ShaderResourceView* view); // a 2D texture; null = none
void WriteBindlessBuffer(gvk::Device* device, u32 index, gvk::Buffer* buffer);     // its bytes as a raw buffer
void FreeBindless(gvk::Device* device, u32 index, u32 count); // reusable after the frames in flight
} // namespace gvk::impl

namespace gvk
{
using impl::kBindlessSet;
using impl::kBindlessInvalid;
using impl::AllocateBindless;
using impl::WriteBindless;
using impl::WriteBindlessBuffer;
using impl::FreeBindless;
} // namespace gvk
