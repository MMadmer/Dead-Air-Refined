////////////////////////////////////////////////////////////////////////////
//	Created		: 29.07.2009
//	Author		: Armen Abroyan
//	Copyright (C) GSC Game World - 2009
////////////////////////////////////////////////////////////////////////////

#pragma once

#include <atomic>

namespace xray::render
{
enum enum_stats_buffer_type
{
    enum_stats_buffer_type_vertex,
    enum_stats_buffer_type_index,
    enum_stats_buffer_type_rtarget,
    enum_stats_buffer_type_COUNT
};

// What the owners of buffers and render targets hold: told as they make one and as they let go of it.
class stats_manager
{
public:
    void increment_stats_rtarget(gvk::Texture2D* target);
    void increment_stats_vb(gvk::Buffer* buffer);
    void increment_stats_ib(gvk::Buffer* buffer);

    void decrement_stats_rtarget(gvk::Texture2D* target);
    void decrement_stats_vb(gvk::Buffer* buffer);
    void decrement_stats_ib(gvk::Buffer* buffer);

    // Buffers are made on the loaders' threads too.
    std::atomic<u32> memory_usage_summary[enum_stats_buffer_type_COUNT][4]{};
}; // class stats_manager

u32 get_format_pixel_size(gvk::Format format);
} // namespace xray::render
