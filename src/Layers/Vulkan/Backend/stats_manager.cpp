////////////////////////////////////////////////////////////////////////////
//	Created		: 29.07.2009
//	Author		: Armen Abroyan
//	Copyright (C) GSC Game World - 2009
////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "stats_manager.h"

namespace xray::render
{
namespace
{
u32 size_of(gvk::Buffer* buffer)
{
    gvk::BufferDesc desc;
    buffer->GetDesc(&desc);
    return desc.ByteWidth;
}

u32 size_of(gvk::Texture2D* texture)
{
    gvk::Texture2DDesc desc;
    texture->GetDesc(&desc);
    return desc.Height * desc.Width * get_format_pixel_size(desc.Format);
}
} // namespace

void stats_manager::increment_stats_rtarget(gvk::Texture2D* target)
{
    if (target)
        memory_usage_summary[enum_stats_buffer_type_rtarget][gvk::POOL_DEFAULT] += size_of(target);
}

void stats_manager::increment_stats_vb(gvk::Buffer* buffer)
{
    if (buffer)
        memory_usage_summary[enum_stats_buffer_type_vertex][gvk::POOL_MANAGED] += size_of(buffer);
}

void stats_manager::increment_stats_ib(gvk::Buffer* buffer)
{
    if (buffer)
        memory_usage_summary[enum_stats_buffer_type_index][gvk::POOL_MANAGED] += size_of(buffer);
}

void stats_manager::decrement_stats_rtarget(gvk::Texture2D* target)
{
    if (target)
        memory_usage_summary[enum_stats_buffer_type_rtarget][gvk::POOL_DEFAULT] -= size_of(target);
}

void stats_manager::decrement_stats_vb(gvk::Buffer* buffer)
{
    if (buffer)
        memory_usage_summary[enum_stats_buffer_type_vertex][gvk::POOL_MANAGED] -= size_of(buffer);
}

void stats_manager::decrement_stats_ib(gvk::Buffer* buffer)
{
    if (buffer)
        memory_usage_summary[enum_stats_buffer_type_index][gvk::POOL_MANAGED] -= size_of(buffer);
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
