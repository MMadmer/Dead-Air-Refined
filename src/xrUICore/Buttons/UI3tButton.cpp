#include "pch.hpp"
#include "UI3tButton.h"
#include "Hint/UIHint.h"
#include "TunedColor.h"

namespace
{
struct ButtonWords
{
    u32 off;

    void Read(const Tuning::Section& in) { ui::tuned::Color(in, off, "off"); }
};
const Tuning::Table<ButtonWords> g_button_words{"engine_button"};
} // namespace

CUI3tButton::CUI3tButton()
{
    m_bTextureEnable = false;
    m_bUseTextColor[S_Disabled] = true;
    m_bUseTextColor[S_Highlighted] = false;
    m_bUseTextColor[S_Touched] = false;

    m_dwTextColor[S_Enabled] = 0xFFFFFFFF;
    m_dwTextColor[S_Disabled] = g_button_words->off;
    m_dwTextColor[S_Highlighted] = 0xFFFFFFFF;
    m_dwTextColor[S_Touched] = 0xFFFFFFFF;

    m_background = nullptr;
    m_back_frameline = nullptr;
    m_frameline_mode = false;
}

void CUI3tButton::OnClick()
{
    CUIButton::OnClick();
    PlaySoundT();
}

void CUI3tButton::OnFocusReceive()
{
    inherited::OnFocusReceive();
    PlaySoundH();
}

void CUI3tButton::InitSoundH(LPCSTR sound_file) { m_sound_h.create(sound_file, st_Effect, sg_SourceType); }
void CUI3tButton::InitSoundT(LPCSTR sound_file) { m_sound_t.create(sound_file, st_Effect, sg_SourceType); }
void CUI3tButton::PlaySoundT()
{
    if (m_sound_t._handle())
        m_sound_t.play(nullptr, sm_2D);
}

void CUI3tButton::PlaySoundH()
{
    if (m_sound_h._handle())
        m_sound_h.play(nullptr, sm_2D);
}
void CUI3tButton::InitButton(Fvector2 pos, Fvector2 size)
{
    if (m_frameline_mode)
    {
        if (!m_back_frameline)
        {
            m_back_frameline = xr_new<CUI_IB_FrameLineWnd>();
            m_back_frameline->SetAutoDelete(true);
            AttachChild(m_back_frameline);
        }
        m_back_frameline->SetWndPos(Fvector2().set(0, 0));
        m_back_frameline->SetWndSize(size);
    }
    else
    {
        if (!m_background)
        {
            m_background = xr_new<CUI_IB_Static>();
            m_background->SetAutoDelete(true);
            AttachChild(m_background);
        }
        m_background->SetWndPos(Fvector2().set(0, 0));
        m_background->SetWndSize(size);
    }
    CUIButton::SetWndPos(pos);
    CUIButton::SetWndSize(size);
}

void CUI3tButton::SetWidth(float width)
{
    CUIButton::SetWidth(width);
    if (m_background)
    {
        m_background->SetWidth(width);
    }
    else if (m_back_frameline)
    {
        m_back_frameline->SetWidth(width);
    }
}

void CUI3tButton::SetHeight(float height)
{
    CUIButton::SetHeight(height);
    if (m_background)
    {
        m_background->SetHeight(height);
    }
    else if (m_back_frameline)
    {
        m_back_frameline->SetHeight(height);
    }
}

bool CUI3tButton::InitTexture(pcstr tex_name, bool fatal /*= true*/)
{
    string_path tex_enabled;
    string_path tex_disabled;
    string_path tex_touched;
    string_path tex_highlighted;

    // enabled state texture
    xr_strcpy(tex_enabled, tex_name);
    xr_strcat(tex_enabled, "_e");

    // pressed state texture
    xr_strcpy(tex_disabled, tex_name);
    xr_strcat(tex_disabled, "_d");

    // touched state texture
    xr_strcpy(tex_touched, tex_name);
    xr_strcat(tex_touched, "_t");

    // touched state texture
    xr_strcpy(tex_highlighted, tex_name);
    xr_strcat(tex_highlighted, "_h");

    TakeLookOf(tex_enabled);
    return InitTexture(tex_enabled, tex_disabled, tex_touched, tex_highlighted, fatal);
}

bool CUI3tButton::InitTexture(pcstr tex_enabled, pcstr tex_disabled, pcstr tex_touched, pcstr tex_highlighted, bool fatal /*= true*/)
{
    bool failed = false;
    if (m_background)
    {
        failed |= !m_background->InitState(S_Enabled, tex_enabled, fatal);
        failed |= !m_background->InitState(S_Disabled, tex_disabled, fatal);
        failed |= !m_background->InitState(S_Touched, tex_touched, fatal);
        failed |= !m_background->InitState(S_Highlighted, tex_highlighted, fatal);
    }
    else if (m_back_frameline)
    {
        failed |= !m_back_frameline->InitState(S_Enabled, tex_enabled, fatal);
        failed |= !m_back_frameline->InitState(S_Disabled, tex_disabled, fatal);
        failed |= !m_back_frameline->InitState(S_Touched, tex_touched, fatal);
        failed |= !m_back_frameline->InitState(S_Highlighted, tex_highlighted, fatal);
    }

    m_bTextureEnable = true;
    return !failed;
}

void CUI3tButton::SetTextureOffset(float x, float y)
{
    if (m_background)
    {
        this->m_background->SetTextureOffset(x, y);
    }
}

void CUI3tButton::DrawTexture()
{
    // m_bTextureEnable only says the button has textures (InitTexture); a skin stands in for them
    if (DrawShapeSkin())
        return;

    if (m_bTextureEnable)
    {
        if (m_background)
        {
            m_background->SetStretchTexture(true);
            m_background->Paint();
        }
        else if (m_back_frameline)
            m_back_frameline->Paint();
    }
}

void CUI3tButton::Restate()
{
    const IBState state = !m_bIsEnabled ? S_Disabled :
        GetButtonState() == BUTTON_PUSHED ? S_Touched : m_bCursorOverWindow ? S_Highlighted : S_Enabled;

    // The pictures of the states are children, and would be painted over a look that stands for them all.
    const bool look = GetShapeSkin() != nullptr;
    if (m_background)
        m_background->SetCustomDraw(look);
    if (m_back_frameline)
        m_back_frameline->SetCustomDraw(look);

    if (m_bTextureEnable)
    {
        if (m_background)
            m_background->SetCurrentState(state);
        else if (m_back_frameline)
            m_back_frameline->SetCurrentState(state);
    }
    const bool own = state != S_Enabled && m_bUseTextColor[state];
    TextItemControl()->SetTextColor(m_dwTextColor[own ? state : S_Enabled]);
    ApplySkinTextColor(false);
}
