//=============================================================================
//  Filename:   UIAnimatedStatic.cpp
//	Created by Roman E. Marchenko, vortex@gsc-game.kiev.ua
//	Copyright 2004. GSC Game World
//	---------------------------------------------------------------------------
//  A static that shows an animated picture
//=============================================================================

#include "pch.hpp"
#include "UIAnimatedStatic.h"

void CUIAnimatedStatic::SetFrames(const CUIFrames& frames)
{
    m_frames = frames;
    m_elapsed = 0;
    Show(0);
}

void CUIAnimatedStatic::Play()
{
    m_playing = true;
    StayAwake(true);
    m_updated = Device.dwTimeContinual;
}

void CUIAnimatedStatic::Update()
{
    inherited::Update();
    if (!m_playing)
    {
        StayAwake(false);
        return;
    }

    m_elapsed += Device.dwTimeContinual - m_updated;
    m_updated = Device.dwTimeContinual;
    if (m_elapsed > m_frames.duration)
    {
        m_elapsed = 0;
        m_playing = m_cyclic;
    }

    if (const u32 frame = m_frames.At(m_elapsed); frame != m_frame)
        Show(frame);
}

void CUIAnimatedStatic::Show(u32 frame)
{
    m_frame = frame;
    GetUIStaticItem().SetTextureRect(m_frames.Rect(frame));
}
