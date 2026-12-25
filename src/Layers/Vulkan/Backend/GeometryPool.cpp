// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "GeometryPool.h"
#include "RangeList.h"
#include "Layers/Vulkan/Core/gvk_memory.h"
#include <condition_variable>

namespace xray::render
{
struct GeometryPool::Page
{
    GeometryPool* pool; // null once the page is closed
    gvk::Buffer* buffer;
    u32 stride, count;
    u32 held; // elements given out
    u32 waiting; // places given back that a frame may still draw from
    RangeList free;
};

namespace
{
// A page nobody announced the measure of; the largest one a storage buffer of any device may be read as whole.
constexpr u32 kPageBytes = 4u << 20;
constexpr u32 kPageBytesMax = 128u << 20;

// Models load on many threads and leave on any; a page outlives its pool while places of it wait.
// The device is asked for a buffer outside the lock: that may take a while, and the game's thread comes here too.
std::mutex g_geometry_lock;
std::condition_variable g_geometry_opened;
u32 g_geometry_serial{};

struct WaitingPlace
{
    GeometryPool::Page* page;
    u32 first, count;
};
} // namespace

void GeometryPool::expect(u32 stride, u64 count)
{
    const std::lock_guard lock(g_geometry_lock);
    const auto it = std::find_if(m_expected.begin(), m_expected.end(), [&](const Expected& e) { return e.stride == stride; });
    if (it == m_expected.end())
        m_expected.push_back({stride, count});
    else
        it->count += count;
}

u32 GeometryPool::measure(u32 stride, u32 count) const
{
    u64 room = kPageBytes / stride;
    for (const Expected& e : m_expected)
        if (e.stride == stride && e.count)
            room = std::min<u64>(e.count, kPageBytesMax / stride);
    room = std::max<u64>(room, count);
    // (The indices of a page are written four bytes at a time.)
    return u32(room + (room & 1));
}

gvk::Buffer* GeometryPool::create_buffer(u32 stride, u32 count)
{
    gvk::BufferDesc desc{};
    desc.ByteWidth = count * stride;
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.BindFlags = stride == index_stride ? gvk::BIND_INDEX_BUFFER : gvk::BIND_VERTEX_BUFFER;
    gvk::Buffer* buffer = nullptr;
    R_CHK(HW.pDevice->CreateBuffer(&desc, nullptr, &buffer));
    if (stride == index_stride)
        HW.stats_manager.increment_stats_ib(buffer);
    else
        HW.stats_manager.increment_stats_vb(buffer);
    return buffer;
}

GeometryPool::Page* GeometryPool::open(gvk::Buffer* buffer, u32 stride, u32 count)
{
    Page* page = m_pages.emplace_back(xr_new<Page>());
    page->pool = this;
    page->buffer = buffer;
    page->stride = stride;
    page->count = count;
    page->free.give(0, count);
    return page;
}

GeometryPool::Place GeometryPool::take(const void* data, u32 count, u32 stride)
{
    VERIFY(data && count && stride && (stride == index_stride || stride % 4 == 0));
    const u32 room = stride == index_stride ? count + (count & 1) : count;
    Place place;
    gvk::Buffer* buffer;
    {
        std::unique_lock lock(g_geometry_lock);
        const auto find = [&]
        {
            for (Page* page : m_pages)
                if (page->stride == stride)
                    if (const u32 at = page->free.take(room); at != RangeList::none)
                    {
                        place = {page, at, room, 0};
                        return true;
                    }
            return false;
        };
        while (!find())
        {
            // One thread makes the page and the others that need it wait for it: it is made to the measure of them all.
            if (std::ranges::contains(m_opening, stride))
            {
                g_geometry_opened.wait(lock);
                continue;
            }
            m_opening.push_back(stride);
            const u32 count_of_page = measure(stride, room);
            lock.unlock();
            gvk::Buffer* made = create_buffer(stride, count_of_page);
            lock.lock();
            open(made, stride, count_of_page);
            std::erase(m_opening, stride);
            g_geometry_opened.notify_all();
        }
        place.page->held += room;
        place.serial = ++g_geometry_serial;
        for (Expected& e : m_expected)
            if (e.stride == stride)
                e.count -= std::min<u64>(e.count, room);
        buffer = place.page->buffer;
    }
    const u64 at = u64(place.first) * stride, bytes = u64(count) * stride;
    gvk::FillNewBuffer(buffer, at, data, bytes & ~u64(3));
    if (bytes & 3)
    {
        const u16 last[2] = {static_cast<const u16*>(data)[count - 1], 0};
        gvk::FillNewBuffer(buffer, at + (bytes & ~u64(3)), last, sizeof(last));
    }
    return place;
}

void GeometryPool::give(Place& place)
{
    Page* page = place.page;
    if (!page)
        return;
    const WaitingPlace waiting{page, place.first, place.count};
    place = {};
    gvk::Buffer* left = nullptr;
    {
        const std::lock_guard lock(g_geometry_lock);
        page->held -= waiting.count;
        if (page->held)
            ++page->waiting;
        else
        {
            // Nothing is left in it: the device keeps the buffer for as long as a frame draws from it.
            std::erase(page->pool->m_pages, page);
            page->pool = nullptr;
            if (page->stride == index_stride)
                HW.stats_manager.decrement_stats_ib(page->buffer);
            else
                HW.stats_manager.decrement_stats_vb(page->buffer);
            left = std::exchange(page->buffer, nullptr);
            if (!page->waiting)
                xr_delete(page);
        }
    }
    if (left)
    {
        _RELEASE(left);
        return;
    }
    gvk::AfterUse(HW.pDevice, xr_new<WaitingPlace>(waiting), &returned);
}

void GeometryPool::returned(void* object)
{
    auto* waiting = static_cast<WaitingPlace*>(object);
    {
        const std::lock_guard lock(g_geometry_lock);
        Page* page = waiting->page;
        --page->waiting;
        if (page->pool)
            page->free.give(waiting->first, waiting->count);
        else if (!page->waiting)
            xr_delete(page);
    }
    xr_delete(waiting);
}

gvk::Buffer* GeometryPool::buffer(const Place& place) { return place.page ? place.page->buffer : nullptr; }

void GeometryPool::log_stats(pcstr name)
{
    const std::lock_guard lock(g_geometry_lock);
    u64 bytes = 0, held = 0;
    u32 parts = 0;
    for (const Page* page : m_pages)
    {
        bytes += u64(page->count) * page->stride;
        held += u64(page->held) * page->stride;
        parts += page->free.parts();
    }
    Msg("* [geometry] %s: %u page(s), %.1f MB, %.1f MB held, %u free part(s)", name, u32(m_pages.size()),
        double(bytes) / (1024.0 * 1024.0), double(held) / (1024.0 * 1024.0), parts);
}
} // namespace xray::render
