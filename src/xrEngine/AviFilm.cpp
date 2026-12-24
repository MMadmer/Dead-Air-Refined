// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "AviFilm.h"

bool AviFilm::Load(pcstr path)
{
    IReader* file = FS.r_open(path);
    if (!file)
        return false;
    const auto* const data = static_cast<const u8*>(file->pointer());
    if (!m_frames.open({ { data, size_t(file->length()) }, { data, [file](const u8*) mutable { FS.r_close(file); } } }))
        return false;
    m_start = Device.dwTimeContinual;

    string_path alpha;
    strconcat(sizeof(alpha), alpha, path, "_alpha");
    if (FS.exist(alpha))
    {
        m_alpha = std::make_unique<AviFilm>();
        if (!m_alpha->Load(alpha) || m_alpha->Width() != Width() || m_alpha->Height() != Height())
        {
            Msg("! [media] %s: its alpha cannot be played or is not of its size, it is played without it", path);
            m_alpha.reset();
        }
    }
    return true;
}

u32 AviFilm::CalcFrame() const
{
    return u32(u64((Device.dwTimeContinual - m_start) * m_frames.rate() / 1000.) % m_frames.count());
}

const u32* AviFilm::Frame()
{
    u32* const pixels = m_frames.pixels();
    const u32 frame = CalcFrame();
    if (frame == m_shown)
        return pixels;
    m_shown = frame;
    m_frames.show(frame);
    if (m_alpha)
    {
        const u32* const alpha = m_alpha->Frame();
        for (size_t i = 0; i < size_t(Width()) * Height(); ++i)
            pixels[i] = subst_alpha(pixels[i], (color_get_R(alpha[i]) + color_get_G(alpha[i]) + color_get_B(alpha[i])) / 3);
    }
    return pixels;
}
