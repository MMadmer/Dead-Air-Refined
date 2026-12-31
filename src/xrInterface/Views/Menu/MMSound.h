#pragma once

#include "xrSound/Sound.h"

class CUIXml;

// The sounds of the menu's lines and its music.
class CMMSound
{
public:
    ~CMMSound();

    // The wheel's sounds, and the music is asked for: what the layout names or the modules play in its place. It ends with
    // the menu, not with its window, which is made anew.
    void Init(CUIXml& xml_doc, pcstr path);
    void whell_Play();
    void whell_Stop();
    void whell_Click();

private:
    ref_sound m_whell;
    ref_sound m_whell_click;
};
