// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Geometry in shared buffers (docs/dead-air/VULKAN_RENDERER.md, "The GPU scene"). The vertices of one size, whoever owns
// them, stand in one page, and so do the indices: visuals of one vertex format draw from one pair of buffers, so their
// draws follow each other without a bind and go out as one call.
#pragma once

#include <mutex>

#include "xrCore/xrCore.h"

namespace xray::render
{
class GeometryPool
{
public:
    struct Page;
    // A place among a page's elements: vertices of the page's size, or 16-bit indices.
    struct Place
    {
        Page* page{};
        u32 first{}, count{};
        u32 serial{}; // no two places of a run share one: what was made of the bytes is known by it, not by the place
    };

    GeometryPool() = default;
    ~GeometryPool() = default;
    GeometryPool(const GeometryPool&) = delete;
    GeometryPool& operator=(const GeometryPool&) = delete;

    // A buffer that is about to be asked for: the pages of what is announced together are made to its measure.
    void expect_vertices(u32 stride, u64 count) { expect(stride, count); }
    void expect_indices(u32 count) { expect(index_stride, u64(count) + (count & 1)); }

    // The elements on the device: ready for the next submission. Any thread.
    Place take_vertices(const void* data, u32 count, u32 stride) { return take(data, count, stride); }
    Place take_indices(const u16* data, u32 count) { return take(data, count, index_stride); }
    // Gives a place back: others take it once the frames that may draw from it are over. Any thread.
    static void give(Place& place);
    static gvk::Buffer* buffer(const Place& place);

    // Its pages, what they hold and what of it is free, in the log.
    void log_stats(pcstr name);

private:
    static constexpr u32 index_stride = sizeof(u16);
    struct Expected
    {
        u32 stride;
        u64 count;
    };

    xr_vector<Page*> m_pages;
    xr_vector<Expected> m_expected;
    xr_vector<u32> m_opening; // the sizes of element a page is being made for

    void expect(u32 stride, u64 count);
    Place take(const void* data, u32 count, u32 stride);
    u32 measure(u32 stride, u32 count) const;
    static gvk::Buffer* create_buffer(u32 stride, u32 count);
    Page* open(gvk::Buffer* buffer, u32 stride, u32 count);
    static void returned(void* waiting);
};
} // namespace xray::render
