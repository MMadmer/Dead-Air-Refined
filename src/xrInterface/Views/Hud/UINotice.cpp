// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Hud/UINotice.h"

#include "xrCore/Tuning.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Lines/UILines.h"

int g_ui_captions_large = 0;
int g_ui_captions_back = 0;

namespace
{
struct CaptionLook
{
    float gap;
    std::array<u32, 3> opacity; // of the last one said, of the one before it, of the rest
    void Read(const Tuning::Section& in)
    {
        in(gap, "gap");
        in(opacity, "opacity", 0, 255);
    }
};
const Tuning::Table<CaptionLook> g_caption_look{"engine_hud_look_captions"};

xr_vector<CUINotice*> s_captions; // on the screen
u32 s_captions_said = 0;
float s_captions_down = 0.f;

CUIStatic* piece_of(CUIXml& xml, pcstr node, pcstr name, CUIWindow* owner, Frect& at)
{
    string256 path;
    strconcat(path, node, ":", name);
    CUIStatic* const piece = UIHelper::CreateStatic(xml, path, owner, false);
    if (piece)
        at = piece->GetWndRect();
    return piece;
}
} // namespace

CUIStatic* CUINotice::Create(CUIXml& xml, pcstr node)
{
    const bool caption = xml.ReadAttribInt(node, 0, "caption") != 0;
    const float lowers = xml.ReadAttribFlt(node, 0, "captions_down");
    if (!caption && fis_zero(lowers) && !xml.ReadAttribInt(node, 0, "notice"))
    {
        CUIStatic* const plain = xr_new<CUIStatic>(node);
        CUIXmlInit::InitStatic(xml, node, 0, plain);
        return plain;
    }

    CUINotice* const notice = xr_new<CUINotice>(node, caption, lowers);
    CUIXmlInit::InitStatic(xml, node, 0, notice);

    string256 path;
    if (caption && g_ui_captions_large && xml.NavigateToNode(strconcat(path, node, g_ui_captions_large > 1 ? ":huge" : ":large")))
    {
        u32 color;
        CGameFont* font = nullptr;
        CUIXmlInit::InitFont(xml, path, 0, color, font);
        if (font)
            notice->SetFont(font);
    }
    if (caption && g_ui_captions_back)
        notice->m_shade = piece_of(xml, node, "back", notice, notice->m_shade_at);
    if (!notice->m_shade)
        notice->m_shade = piece_of(xml, node, "shade", notice, notice->m_shade_at);
    notice->m_sign = piece_of(xml, node, "sign", notice, notice->m_sign_at);
    notice->m_sign_as_words = notice->m_sign && xml.ReadAttribInt(strconcat(path, node, ":sign"), 0, "as_words") != 0;
    return notice;
}

CUINotice::CUINotice(pcstr name, bool caption, float lowers) : CUIStatic(name), m_caption(caption), m_lowers(lowers)
{
    if (m_caption)
        s_captions.push_back(this);
    if (!fis_zero(m_lowers))
        s_captions_down = m_lowers;
}

CUINotice::~CUINotice()
{
    if (m_caption)
        std::erase(s_captions, this);
    if (!fis_zero(m_lowers))
        s_captions_down = 0.f;
}

void CUINotice::Hear()
{
    CUILines& words = *TextItemControl();
    if (const shared_str now = words.GetText(); now != m_words)
    {
        m_words = now;
        m_said = ++s_captions_said;
    }
    if (!m_words.size() || !words.GetFont())
    {
        m_place = {};
        return;
    }
    if (!fsimilar(words.m_wndSize.x, GetWidth()) || !fsimilar(words.m_wndSize.y, GetHeight()))
    {
        words.m_wndSize = GetWndSize();
        words.ParseText(true);
    }

    const float width = words.GetVisibleWidth(), height = words.GetVisibleHeight();
    Fvector2 at = words.GetTextOffset();
    if (words.GetTextAlignment() == CGameFont::alCenter)
        at.x += (GetWidth() - width) * 0.5f;
    else if (words.GetTextAlignment() == CGameFont::alRight)
        at.x += GetWidth() - width;
    if (words.GetVTextAlignment() == valCenter)
        at.y += (GetHeight() - height) * 0.5f;
    else if (words.GetVTextAlignment() == valBottom)
        at.y += GetHeight() - height;
    m_place.set(at.x, at.y, at.x + width, at.y + height);
}

void CUINotice::Draw()
{
    Hear();
    const bool says = m_place.width() > 0.f;
    if (m_shade)
    {
        m_shade->SetVisible(says);
        m_shade->SetWndRect(Frect().set(m_place.lt.x + m_shade_at.lt.x, m_place.lt.y + m_shade_at.lt.y,
            m_place.rb.x + m_shade_at.rb.x, m_place.rb.y + m_shade_at.rb.y));
    }
    if (m_sign)
    {
        m_sign->SetVisible(says);
        m_sign->SetWndPos({m_place.lt.x + m_sign_at.lt.x, m_place.lt.y + m_sign_at.lt.y});
        if (m_sign_as_words)
            m_sign->SetTextureColor(GetTextColor());
    }
    CUIStatic::Draw();
}

void CUINotice::Update()
{
    CUIStatic::Update();
    if (IsStale())
        Hear();

    Frect screen;
    GetAbsoluteRect(screen);
    if (m_place.width() > 0.f)
    {
        const Fvector2 corner = screen.lt;
        screen.set(m_place).add(corner.x, corner.y);
    }
    SetScale(UICore::SpaceOf(screen));

    if (!m_caption)
        return;
    Fvector2 shift{0.f, s_captions_down};
    size_t later = 0;
    for (const CUINotice* const other : s_captions)
    {
        if (other->m_said <= m_said || !(other->m_place.height() > 0.f) || !other->GetVisible())
            continue;
        shift.y -= other->m_place.height() + g_caption_look->gap;
        later = std::min(later + 1, g_caption_look->opacity.size() - 1);
    }
    SetMotion(shift, color_rgba(255, 255, 255, g_caption_look->opacity[later]));
}
