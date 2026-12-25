#pragma once

class CUIXml;

class CMMSound
{
public:
    CMMSound();
    ~CMMSound();
    void Init(CUIXml& xml_doc, LPCSTR path);
    void whell_Play();
    void whell_Stop();
    void whell_Click();
    void whell_UpdateMoving(float frequency);

    // For the menu: it ends with it (CMainMenu), not with its window, which is made anew.
    void music_Play();

    void all_Stop();

protected:
    IC bool check_file(LPCSTR fname);

    ref_sound m_whell;
    ref_sound m_whell_click;
    SoundMusicList m_music;
};
