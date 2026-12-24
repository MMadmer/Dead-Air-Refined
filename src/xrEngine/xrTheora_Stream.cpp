#include "stdafx.h"
#include "xrTheora_Stream.h"
#include "VideoTexels.h"

CTheoraStream::CTheoraStream()
{
    // clear self
    source = nullptr;
    fpms = 0.f;
    d_frame = -1;
    tm_total = 0;
    // start up Ogg stream synchronization layer
    ogg_sync_init(&o_sync_state);
    // init supporting Theora structures needed in header parsing
    theora_comment_init(&t_comment);
    theora_info_init(&t_info);
    // clear struct
    memset(&o_stream_state, 0, sizeof(o_stream_state));
    memset(&o_page, 0, sizeof(o_page));
    memset(&t_state, 0, sizeof(t_state));
    memset(&t_yuv_buffer, 0, sizeof(t_yuv_buffer));
}

CTheoraStream::~CTheoraStream()
{
    ogg_sync_clear(&o_sync_state);
    ogg_stream_clear(&o_stream_state);
    theora_clear(&t_state);
    theora_comment_clear(&t_comment);
    theora_info_clear(&t_info);
    FS.r_close(source);
}

void CTheoraStream::Reset()
{
    source->seek(0);
    ogg_stream_reset(&o_stream_state);
    ogg_sync_reset(&o_sync_state);
    t_state.granulepos = -1;
    d_frame = -1;
}

int CTheoraStream::ReadData()
{
    char* buffer = ogg_sync_buffer(&o_sync_state, 4096);
    const int bytes = int(std::min<intptr_t>(source->elapsed(), 4096));
    source->r(buffer, bytes);
    ogg_sync_wrote(&o_sync_state, bytes);
    return bytes;
}

// One page more for the film; false at the end of the file. Bytes that belong to no page are passed by.
bool CTheoraStream::NextPage()
{
    while (true)
    {
        const int got = ogg_sync_pageout(&o_sync_state, &o_page);
        if (got > 0)
        {
            ogg_stream_pagein(&o_stream_state, &o_page);
            return true;
        }
        if (got == 0 && !ReadData())
            return false;
    }
}

// The packet of the next frame; false when there are no more of them. A gap in the film is passed by.
bool CTheoraStream::NextFrame(ogg_packet& packet)
{
    do
    {
        while (const int got = ogg_stream_packetout(&o_stream_state, &packet))
        {
            if (got > 0 && !theora_packet_isheader(&packet))
                return true;
        }
    } while (NextPage());
    return false;
}

bool CTheoraStream::ParseHeaders()
{
    ogg_packet o_packet;
    int header_count = 0;
    bool stateflag = false;

    // find Theora stream
    while (!stateflag)
    {
        int ret = ReadData();
        if (ret == 0)
            break;
        while (ogg_sync_pageout(&o_sync_state, &o_page) > 0)
        {
            ogg_stream_state test;

            // is this a mandated initial header? If not, stop parsing
            if (!ogg_page_bos(&o_page))
            {
                // don't leak the page; get it into the appropriate stream
                ogg_stream_pagein(&o_stream_state, &o_page);
                stateflag = true;
                break;
            }

            ogg_stream_init(&test, ogg_page_serialno(&o_page));
            ogg_stream_pagein(&test, &o_page);

            // identify the codec: try theora
            if (!header_count && ogg_stream_packetout(&test, &o_packet) > 0 &&
                theora_decode_header(&t_info, &t_comment, &o_packet) >= 0)
            {
                // it is theora
                memcpy(&o_stream_state, &test, sizeof(test));
                header_count = 1;
            }
            else
            {
                // whatever it is, we don't care about it
                ogg_stream_clear(&test);
            }
        }
        // fall through to non-bos page parsing
    }

    // fail if theora stream not found in source
    if (0 == header_count)
        return false;

    // The other two headers come before anything else of the film.
    while (header_count < 3)
    {
        const int got = ogg_stream_packetout(&o_stream_state, &o_packet);
        if (got < 0 || (got > 0 && theora_decode_header(&t_info, &t_comment, &o_packet)))
            return false;
        if (got > 0)
            ++header_count;
        else if (!NextPage())
            return false;
    }

    const auto drawable = [](u32 side) { return side && side <= VideoTexels::LARGEST; };
    if (!drawable(t_info.width) || !drawable(t_info.height) || !drawable(t_info.frame_width) ||
        !drawable(t_info.frame_height) || !t_info.fps_numerator || !t_info.fps_denominator)
        return false;

    // init decode
    if (theora_decode_init(&t_state, &t_info))
        return false;
    // calculate frame per ms
    fpms = ((float)t_info.fps_numerator / (float)t_info.fps_denominator) / 1000.f;

    //. XXX hack (maybe slow)
    // calculate frame count & total length in ms, find the key frames
    u32 frame_count = 0;
    for (; NextFrame(o_packet); ++frame_count)
    {
        if (theora_packet_iskeyframe(&o_packet) > 0)
            key_frames.push_back(frame_count);
    }
    // The clock of a film goes no further, whatever rate the header names.
    constexpr float longest = 2147483648.f;
    tm_total = u32(std::min(float(frame_count) / fpms, longest));

    // seek to 0
    Reset();

    return tm_total != 0;
}

bool CTheoraStream::Decode(u32 in_tm_play)
{
    VERIFY(in_tm_play < tm_total);
    const ogg_int64_t t_frame = iFloor(in_tm_play * fpms);
    if (d_frame >= t_frame)
        return false;
    // What lies before the last key frame is passed by.
    const auto after = std::ranges::upper_bound(key_frames, u32(t_frame));
    const ogg_int64_t k_frame = after == key_frames.begin() ? 0 : *std::prev(after);

    bool decoded = false;
    ogg_packet o_packet;
    while (d_frame < t_frame && NextFrame(o_packet))
    {
        ++d_frame;
        // A frame that is damaged leaves the one before it.
        if (d_frame >= k_frame && theora_decode_packetin(&t_state, &o_packet) >= 0)
            decoded = true;
    }
    if (decoded)
        theora_decode_YUVout(&t_state, &t_yuv_buffer);
    return decoded;
}

bool CTheoraStream::Load(const char* fname)
{
    VERIFY(!source);
    source = FS.r_open(fname);

    // parse headers; the film stands at its start afterwards
    const bool res = source && ParseHeaders();
    if (!res)
        Msg("! [video] %s is damaged, or it is no Theora film", fname);
    return res;
}
