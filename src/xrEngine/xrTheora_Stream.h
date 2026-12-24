#ifndef xrTheora_StreamH
#define xrTheora_StreamH
#pragma once

#include <theora/theora.h>

class CTheoraStream
{
    friend class CTheoraSurface;

    ogg_sync_state o_sync_state;
    ogg_page o_page;
    ogg_stream_state o_stream_state;
    theora_info t_info;
    theora_comment t_comment;
    theora_state t_state;

    IReader* source;
    yuv_buffer t_yuv_buffer;

    ogg_int64_t d_frame;
    u32 tm_total;
    xr_vector<u32> key_frames; // from the first to the last
    float fpms;

protected:
    int ReadData();
    bool NextPage();
    bool NextFrame(ogg_packet& packet);
    bool ParseHeaders();

public:
    CTheoraStream();
    virtual ~CTheoraStream();

    bool Load(const char* fname);

    void Reset();

    bool Decode(u32 tm_play);

    yuv_buffer* CurrentFrame() { return &t_yuv_buffer; }
};

#endif // xrTheora_StreamH
