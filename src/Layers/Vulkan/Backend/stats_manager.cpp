////////////////////////////////////////////////////////////////////////////
//	Created		: 29.07.2009
//	Author		: Armen Abroyan
//	Copyright (C) GSC Game World - 2009
////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "stats_manager.h"

namespace xray::render
{
void stats_manager::increment_stats(u32 size, enum_stats_buffer_type type, gvk::Pool location, void* buff_ptr)
{
    R_ASSERT(buff_ptr);
    R_ASSERT(type >= 0 && type < enum_stats_buffer_type_COUNT);
    R_ASSERT(location >= 0 && location <= gvk::POOL_SCRATCH);
    memory_usage_summary[type][location] += size;
}

void stats_manager::increment_stats_vb(gvk::Buffer* buff)
{
    if (!buff)
        return;

    gvk::BufferDesc desc;
    buff->GetDesc(&desc);
    increment_stats(desc.ByteWidth, enum_stats_buffer_type_vertex, gvk::POOL_MANAGED, buff);
}

void stats_manager::increment_stats_ib(gvk::Buffer* buff)
{
    if (!buff)
        return;

    gvk::BufferDesc desc;
    buff->GetDesc(&desc);
    increment_stats(desc.ByteWidth, enum_stats_buffer_type_index, gvk::POOL_MANAGED, buff);
}

void stats_manager::decrement_stats_rtarget(gvk::Texture2D* buff)
{
    if (!buff)
        return;

    buff->AddRef();
    int refcnt = 0;
    if ((refcnt = buff->Release()) > 1)
        return;

    gvk::Pool pool = gvk::POOL_DEFAULT;
    gvk::Texture2DDesc desc;
    buff->GetDesc(&desc);

    u32 size = desc.Height * desc.Width * get_format_pixel_size(desc.Format);
    decrement_stats(size, enum_stats_buffer_type_rtarget, pool, buff);
}

void stats_manager::decrement_stats_vb(gvk::Buffer* buff)
{
    if (!buff)
        return;

    buff->AddRef();
    int refcnt = 0;
    if ((refcnt = buff->Release()) > 1)
        return;

    gvk::BufferDesc desc;
    buff->GetDesc(&desc);
    decrement_stats(desc.ByteWidth, enum_stats_buffer_type_vertex, gvk::POOL_MANAGED, buff);
}

void stats_manager::decrement_stats_ib(gvk::Buffer* buff)
{
    if (!buff)
        return;

    buff->AddRef();
    int refcnt = 0;
    if ((refcnt = buff->Release()) > 1)
        return;

    gvk::BufferDesc desc;
    buff->GetDesc(&desc);
    decrement_stats(desc.ByteWidth, enum_stats_buffer_type_index, gvk::POOL_MANAGED, buff);
}

void stats_manager::decrement_stats(u32 size, enum_stats_buffer_type type, gvk::Pool location, void* buff_ptr)
{
    if (!buff_ptr)
        return;

    memory_usage_summary[type][location] -= size;
}

stats_manager::~stats_manager()
{
}

u32 get_format_pixel_size(gvk::Format format)
{
    if (format >= gvk::FORMAT_R32G32B32A32_TYPELESS && format <= gvk::FORMAT_R32G32B32A32_SINT)
        return 16;
    else if (format >= gvk::FORMAT_R32G32B32_TYPELESS && format <= gvk::FORMAT_R32G32B32_SINT)
        return 12;
    else if (format >= gvk::FORMAT_R16G16B16A16_TYPELESS && format <= gvk::FORMAT_X32_TYPELESS_G8X24_UINT)
        return 8;
    else if (format >= gvk::FORMAT_R10G10B10A2_TYPELESS && format <= gvk::FORMAT_X24_TYPELESS_G8_UINT)
        return 4;
    else if (format >= gvk::FORMAT_R8G8_TYPELESS && format <= gvk::FORMAT_R16_SINT)
        return 2;
    else if (format >= gvk::FORMAT_R8_TYPELESS && format <= gvk::FORMAT_A8_UNORM)
        return 1;
    else
        // Do not consider extraordinary formats.
        return 0;
}
} // namespace xray::render
