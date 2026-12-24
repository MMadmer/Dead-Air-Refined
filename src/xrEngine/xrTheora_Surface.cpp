#include "stdafx.h"
#include "xrTheora_Surface.h"
#include "xrTheora_Stream.h"
#include "VideoTexels.h"

CTheoraSurface::CTheoraSurface()
{
    ready = false;
    // streams
    m_rgb = nullptr;
    m_alpha = nullptr;
    // timing
    tm_play = 0;
    tm_total = 0;
    // controls
    playing = false;
    looped = false;
    bShaderYUV2RGB = true;
    prefetch = -2;
}

CTheoraSurface::~CTheoraSurface()
{
    xr_delete(m_rgb);
    xr_delete(m_alpha);
}

void CTheoraSurface::Reset()
{
    if (m_rgb)
        m_rgb->Reset();
    if (m_alpha)
        m_alpha->Reset();
    tm_play = 0;
}

bool CTheoraSurface::Valid() { return ready; }
void CTheoraSurface::Play(bool _looped, u32 _time)
{
    playing = true;
    looped = _looped;
    tm_start = _time;
    prefetch = -2;
}

bool CTheoraSurface::Update(u32 _time)
{
    VERIFY(Valid());
    bool redraw = false;

    if (prefetch < 0) // fake. first updated frame is data loading
    {
        ++prefetch;
        if (prefetch == 0)
            tm_start = _time;

        tm_play = 0;
    }
    else
    {
        if (playing)
            tm_play = _time - tm_start;
    }
    if (playing)
    {
        if (tm_play >= tm_total)
        {
            if (looped)
            {
                tm_start = tm_start + tm_total;
                Reset();
            }
            else
            {
                Stop();
                return false;
            }
        }
        if (m_rgb)
            redraw |= m_rgb->Decode(tm_play);
        if (m_alpha)
            redraw |= m_alpha->Decode(tm_play);
    }

    return redraw;
}

bool CTheoraSurface::Load(const char* fname)
{
    VERIFY(false == ready);
    m_rgb = xr_new<CTheoraStream>();
    bool res = m_rgb->Load(fname);
    if (res)
    {
        string_path alpha, ext;
        xr_strcpy(alpha, fname);
        pstr pext = strext(alpha);
        if (pext)
        {
            xr_strcpy(ext, pext);
            *pext = 0;
        }
        strconcat(sizeof(alpha), alpha, alpha, "#alpha", ext);
        if (FS.exist(alpha))
        {
            m_alpha = xr_new<CTheoraStream>();
            if (!m_alpha->Load(alpha))
                res = false;
        }
    }
    if (res)
    {
        tm_total = m_rgb->tm_total;
        if (m_alpha)
        {
            const theora_info &picture = m_rgb->t_info, &mask = m_alpha->t_info;
            if (picture.frame_width != mask.frame_width || picture.frame_height != mask.frame_height)
                Msg("! [video] %s is %ux%u, its alpha %ux%u", fname, picture.frame_width, picture.frame_height,
                    mask.frame_width, mask.frame_height);
            tm_total = std::min(tm_total, m_alpha->tm_total);
        }
        VERIFY(0 != tm_total);
        // reset playback
        Reset();
        ready = true;
    }
    else
    {
        xr_delete(m_rgb);
        xr_delete(m_alpha);
    }
    if (res)
    {
        bShaderYUV2RGB = true;
    }
    return res;
}

u32 CTheoraSurface::Width(bool bRealSize) const
{
    if (bRealSize)
        return m_rgb->t_info.frame_width;
    else
        return btwPow2_Ceil((u32)m_rgb->t_info.frame_width);
}

u32 CTheoraSurface::Height(bool bRealSize) const
{
    if (bRealSize)
        return m_rgb->t_info.frame_height;
    else
        return btwPow2_Ceil((u32)m_rgb->t_info.frame_height);
}

// The picture is the upper left corner of a decoded frame, whatever place in it the header names: the encoder of the
// game's own videos wrote that place wrong.
void CTheoraSurface::DecompressFrame(u32* to, u32 row) const
{
    const auto plane = [](const u8* samples, int width, int height, int stride)
    { return VideoTexels::Plane{samples, u32(width), u32(height), stride}; };
    const auto brightness = [&plane](const yuv_buffer& yuv) { return plane(yuv.y, yuv.y_width, yuv.y_height, yuv.y_stride); };

    const yuv_buffer& yuv = *m_rgb->CurrentFrame();
    const VideoTexels::Frame frame{brightness(yuv), plane(yuv.u, yuv.uv_width, yuv.uv_height, yuv.uv_stride),
        plane(yuv.v, yuv.uv_width, yuv.uv_height, yuv.uv_stride)};
    VideoTexels::Plane alpha;
    if (m_alpha)
        alpha = brightness(*m_alpha->CurrentFrame());

    VideoTexels::write(to, row, Width(true), Height(true), frame, m_alpha ? &alpha : nullptr,
        bShaderYUV2RGB ? VideoTexels::Kind::Yuv : VideoTexels::Kind::Colour);
}
