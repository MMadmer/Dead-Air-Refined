// File:        UI3tButton.cpp
// Description: Button with 3 texutres (for <enabled>, <disabled> and <touched> states)
// Created:     07.12.2004
// Author:      Serhiy 0. Vynnychenk0
// Mail:        narrator@gsc-game.kiev.ua
//
// copyright 2004 GSC Game World
//

#pragma once

#include "xrUICore/Buttons/UIButton.h"
#include "xrUICore/InteractiveBackground/UI_IB_Static.h"
#include "xrSound/Sound.h"

class XRUICORE_API CUI3tButton : public CUIButton
{
    using inherited = CUIButton;
    friend class CUIXmlInitBase;
    //.	using CUIButton::SetTextColor;
public:
    CUI3tButton();
    // appearance

    virtual void InitButton(Fvector2 pos, Fvector2 size);
    bool InitTexture(pcstr texture, bool fatal = true) override;
    virtual bool InitTexture(pcstr tex_enabled, pcstr tex_disabled, pcstr tex_touched, pcstr tex_highlighted, bool fatal = true);

    //.			void 	SetTextColor				(u32 color);
    void SetTextureOffset(float x, float y) override;
    void SetWidth(float width) override;
    void SetHeight(float height) override;
    void InitSoundH(LPCSTR sound_file);
    void InitSoundT(LPCSTR sound_file);

    void OnClick() override;
    void OnFocusReceive() override;

    void DrawTexture() override;
    void Update() override;
    void Draw() override;

    pcstr GetDebugType() override { return "CUI3tButton"; }

    void SetStateTextColor(u32 color, IBState state)
    {
        m_dwTextColor[state] = color;
        m_bUseTextColor[state] = true;
    }
    u32 m_dwTextColor[4];
    bool m_bUseTextColor[4]; // note: 0 index will be ignored

    bool m_frameline_mode;
    bool vertical;
    CUI_IB_Static* m_background;
    CUI_IB_FrameLineWnd* m_back_frameline;

private:
    void PlaySoundH();
    void PlaySoundT();

    ref_sound m_sound_h;
    ref_sound m_sound_t;

}; // class CUI3tButton
