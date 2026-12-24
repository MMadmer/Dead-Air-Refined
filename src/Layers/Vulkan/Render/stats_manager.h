////////////////////////////////////////////////////////////////////////////
//	Created		: 29.07.2009
//	Author		: Armen Abroyan
//	Copyright (C) GSC Game World - 2009
////////////////////////////////////////////////////////////////////////////

#pragma once

#include <atomic>
#ifdef DEBUG
#include <mutex>
#endif

namespace xray::render
{
enum enum_stats_buffer_type
{
    enum_stats_buffer_type_vertex,
    enum_stats_buffer_type_index,
    enum_stats_buffer_type_rtarget,
    enum_stats_buffer_type_COUNT
};

class stats_manager
{
public:
    ~stats_manager();
    void increment_stats(u32 size, enum_stats_buffer_type type, gvk::Pool location);
    void decrement_stats(u32 size, enum_stats_buffer_type type, gvk::Pool location);

    void increment_stats_rtarget(gvk::Texture2D* buff);
    void increment_stats_vb(gvk::Buffer* buff);
    void increment_stats_ib(gvk::Buffer* buff);

    void decrement_stats_rtarget(gvk::Texture2D* buff);
    void decrement_stats_vb(gvk::Buffer* buff);
    void decrement_stats_ib(gvk::Buffer* buff);

    // Buffers are made on the loaders' threads too.
    std::atomic<u32> memory_usage_summary[enum_stats_buffer_type_COUNT][4];

private:
    void increment_stats(u32 size, enum_stats_buffer_type type, gvk::Pool location, void* buff_ptr);
    void decrement_stats(u32 size, enum_stats_buffer_type type, gvk::Pool location, void* buff_ptr);

#ifdef DEBUG
    struct stats_item
    {
        void* buff_ptr;
        u32 size;
        enum_stats_buffer_type type;
        gvk::Pool location;
    }; // stats_item

    std::mutex m_buffers_lock;
    xr_vector<stats_item> m_buffers_list;
#endif
}; // class stats_manager

u32 get_format_pixel_size(gvk::LegacyFormat format);

u32 get_format_pixel_size(gvk::Format format);
} // namespace xray::render
