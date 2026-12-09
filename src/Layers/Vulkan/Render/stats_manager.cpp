////////////////////////////////////////////////////////////////////////////
//	Created		: 29.07.2009
//	Author		: Armen Abroyan
//	Copyright (C) GSC Game World - 2009
////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "stats_manager.h"

namespace xray::render::RENDER_NAMESPACE
{
void stats_manager::increment_stats(u32 size, enum_stats_buffer_type type, gvk::Pool location)
{
    if (GEnv.isDedicatedServer)
        return;

    R_ASSERT(type >= 0 && type < enum_stats_buffer_type_COUNT);
    R_ASSERT(location >= 0 && location <= gvk::POOL_SCRATCH);
    memory_usage_summary[type][location] += size;
}

void stats_manager::increment_stats(u32 size, enum_stats_buffer_type type, gvk::Pool location, void* buff_ptr)
{
    if (GEnv.isDedicatedServer)
        return;

    R_ASSERT(buff_ptr != NULL);
    R_ASSERT(type >= 0 && type < enum_stats_buffer_type_COUNT);
    R_ASSERT(location >= 0 && location <= gvk::POOL_SCRATCH);
    memory_usage_summary[type][location] += size;

#ifdef DEBUG
    stats_item new_item;
    new_item.buff_ptr = buff_ptr;
    new_item.location = location;
    new_item.type = type;
    new_item.size = size;

    m_buffers_list.push_back(new_item);
#endif
}

void stats_manager::increment_stats_rtarget(gvk::Texture2D* buff)
{
    if (buff == nullptr || GEnv.isDedicatedServer)
        return;

    gvk::Pool pool = gvk::POOL_DEFAULT;
    gvk::Texture2DDesc desc;
    buff->GetDesc(&desc);

    u32 size = desc.Height * desc.Width * get_format_pixel_size(desc.Format);
    increment_stats(size, enum_stats_buffer_type_rtarget, pool, buff);
}

void stats_manager::increment_stats_vb(gvk::Buffer* buff)
{
    if (buff == nullptr || GEnv.isDedicatedServer)
        return;

    gvk::BufferDesc desc;
    buff->GetDesc(&desc);
    increment_stats(desc.ByteWidth, enum_stats_buffer_type_vertex, gvk::POOL_MANAGED, buff);
}

void stats_manager::increment_stats_ib(gvk::Buffer* buff)
{
    if (buff == nullptr || GEnv.isDedicatedServer)
        return;

    gvk::BufferDesc desc;
    buff->GetDesc(&desc);
    increment_stats(desc.ByteWidth, enum_stats_buffer_type_index, gvk::POOL_MANAGED, buff);
}

void stats_manager::decrement_stats_rtarget(gvk::Texture2D* buff)
{
    if (buff == nullptr || GEnv.isDedicatedServer)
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
    if (buff == nullptr || GEnv.isDedicatedServer)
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
    if (buff == nullptr || GEnv.isDedicatedServer)
        return;

    buff->AddRef();
    int refcnt = 0;
    if ((refcnt = buff->Release()) > 1)
        return;

    gvk::BufferDesc desc;
    buff->GetDesc(&desc);
    decrement_stats(desc.ByteWidth, enum_stats_buffer_type_index, gvk::POOL_MANAGED, buff);
}

void stats_manager::decrement_stats(u32 size, enum_stats_buffer_type type, gvk::Pool location)
{
    if (GEnv.isDedicatedServer)
        return;

    R_ASSERT(type >= 0 && type < enum_stats_buffer_type_COUNT);
    R_ASSERT(location >= 0 && location <= gvk::POOL_SCRATCH);
    memory_usage_summary[type][location] -= size;
}

void stats_manager::decrement_stats(u32 size, enum_stats_buffer_type type, gvk::Pool location, void* buff_ptr)
{
    if (buff_ptr == nullptr || GEnv.isDedicatedServer)
        return;

#ifdef DEBUG
    xr_vector<stats_item>::iterator it = m_buffers_list.begin();
    xr_vector<stats_item>::const_iterator en = m_buffers_list.end();
    bool find = false;
    for (; it != en; ++it)
    {
        if (it->buff_ptr == buff_ptr)
        {
            // The pointers may coincide so this assertion may some times fail normally.
            // R_ASSERT ( it->type == type && it->location == location && it->size == size );
            m_buffers_list.erase(it);
            find = true;
            break;
        }
    }
    R_ASSERT(find); //  "Specified buffer not fount in the buffers list.
//	The buffer may not incremented to stats or it already was removed"
#endif // DEBUG

    memory_usage_summary[type][location] -= size;
}

stats_manager::~stats_manager()
{
#ifdef DEBUG
    Msg("m_buffers_list.size() = %d", m_buffers_list.size());
//	R_ASSERT( m_buffers_list.size() == 0);	//  Some buffers stats are not removed from the list.
#endif
}

u32 get_format_pixel_size(gvk::LegacyFormat format)
{
    switch (format)
    {
    case gvk::FMT_A32B32G32R32F: { return 16;
    }

    case gvk::FMT_A16B16G16R16:
    case gvk::FMT_A16B16G16R16F:
    case gvk::FMT_G32R32F: { return 8;
    }
    case gvk::FMT_A8R8G8B8:
    case gvk::FMT_X8R8G8B8:
    case gvk::FMT_A2B10G10R10:
    case gvk::FMT_A8B8G8R8:
    case gvk::FMT_X8B8G8R8:
    case gvk::FMT_G16R16:
    case gvk::FMT_A2R10G10B10:
    case gvk::FMT_D32:
    case gvk::FMT_D24S8:
    case gvk::FMT_D24X8:
    case gvk::FMT_D24X4S4:
    case gvk::FMT_G16R16F:
    case gvk::FMT_R32F: { return 4;
    }

    case gvk::FMT_R5G6B5:
    case gvk::FMT_X1R5G5B5:
    case gvk::FMT_A1R5G5B5:
    case gvk::FMT_D16_LOCKABLE:
    case gvk::FMT_D15S1:
    case gvk::FMT_D16:
    case gvk::FMT_R16F: { return 2;
    }

    default: return 0;
    }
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
} // namespace xray::render::RENDER_NAMESPACE
