// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Talk/UITalkLines.h"

#include "xrCore/Tuning.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Lines/UILines.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
constexpr int talk_digits = 10;

struct TalkLinesData
{
    float height_least;
    shared_str thing_colour;
    void Read(const Tuning::Section& in)
    {
        in(height_least, "height_least");
        in(thing_colour, "thing_colour");
    }
};
const Tuning::Table<TalkLinesData> g_talk_lines{"engine_talk_lines"};

// The name of the thing under the words of what happened to it, both in one text.
xr_string talk_thing_text(const ui::TalkLine& line)
{
    u32 color = 0xFFFFFFFF;
    UITheme::Color(g_talk_lines->thing_colour.c_str(), color);
    string64 tint;
    xr_sprintf(tint, "\\n %%c[%u,%u,%u,%u]", color_get_A(color), color_get_R(color), color_get_G(color),
        color_get_B(color));
    return xr_string(line.name.c_str()) + tint + line.text.c_str();
}
} // namespace

void CUIReplyButton::Init(CUIXml& xml, const pcstr path)
{
    CUIXmlInit::Init3tButton(xml, path, 0, this);
    m_air = xml.ReadAttribFlt(path, 0, "text_air", -1.f);
    m_right = xml.ReadAttribFlt(path, 0, "text_right", 0.f);
    m_keys = xml.ReadAttribFlt(path, 0, "text_keys", 0.f);
    m_low = GetHeight();
    m_words = TextItemControl()->GetTextOffset();
}

void CUIReplyButton::Fit(const bool keys)
{
    if (!WholeRow())
    {
        AdjustHeightToText();
        return;
    }
    CUILines& words = *TextItemControl();
    const float left = m_words.x + (keys ? m_keys : 0.f);
    words.SetTextOffset({left, m_words.y});
    words.m_wndSize.x = GetWidth() - left - m_right;
    words.ParseText(true);
    SetHeight(_max(m_low, words.GetVisibleHeight() + 2.f * m_air));
    words.m_wndSize.y = GetHeight();
}

void CUIReplyButton::DrawText()
{
    if (!WholeRow())
    {
        inherited::DrawText();
        return;
    }
    Fvector2 at;
    GetAbsolutePos(at);
    TextItemControl()->Draw(at.x, at.y);
}

CUIQuestionItem::CUIQuestionItem(
    CUIXml& xml, const pcstr path, const ui::TalkReply& reply, const int number, const bool leads_out)
    : CUIWindow("CUIQuestionItem"), m_id(reply.id), m_number(number)
{
    CUIXmlInit::InitWindow(xml, path, 0, this);
    m_min_height = xml.ReadAttribFlt(path, 0, "min_height", g_talk_lines->height_least);

    string512 part;
    m_text = xr_new<CUIReplyButton>();
    m_text->SetAutoDelete(true);
    AttachChild(m_text);
    m_text->Init(xml, strconcat(part, path, ":content_text"));
    m_text->TextItemControl()->SetText(reply.text.c_str());
    Register(m_text);
    AddCallback(m_text, BUTTON_CLICKED, MakeDelegate<&CUIQuestionItem::OnTextClicked>(this));

    m_num = UIHelper::CreateStatic(xml, strconcat(part, path, ":num_text"), this, false);
    if (number < talk_digits)
    {
        m_text->SetAccelerator(SDL_SCANCODE_1 + number, true, 0);
        if (m_num)
        {
            string16 digit;
            // On a plate of its own it is a key, else the number of a line.
            xr_sprintf(digit, m_num->GetShapeSkin() ? "%d" : "%d.", (number + 1) % talk_digits);
            m_num->SetText(digit);
        }
    }
    if (leads_out)
    {
        m_text->SetAccelerator(kUI_BACK, false, 2);
        m_text->SetAccelerator(kUSE, false, 3);
    }
}

void CUIQuestionItem::Fit(const float width, const bool keys)
{
    if (m_num && m_num->GetShapeSkin())
        m_num->SetVisible(keys && m_number < talk_digits);
    if (m_text->WholeRow())
    {
        SetWidth(width);
        m_text->SetWidth(width - m_text->GetWndPos().x);
    }
    m_text->Fit(keys);
    SetHeight(_max(m_min_height, m_text->GetWndPos().y + m_text->GetHeight()));
}

void CUIQuestionItem::SendMessage(CUIWindow* window, const s16 msg, void* data)
{
    CUIWndCallback::OnEvent(window, msg, data);
}

void CUIQuestionItem::OnTextClicked(CUIWindow*, void*)
{
    GetMessageTarget()->SendMessage(this, LIST_ITEM_CLICKED, this);
}

CUIAnswerItem::CUIAnswerItem(CUIXml& xml, const pcstr path, const ui::TalkLine& line) : CUIWindow("CUIAnswerItem")
{
    CUIXmlInit::InitWindow(xml, path, 0, this);

    string512 part;
    CUIStatic* const text = UIHelper::CreateStatic(xml, strconcat(part, path, ":content_text"), this);
    CUIStatic* const name = UIHelper::CreateStatic(xml, strconcat(part, path, ":name_caption"), this, false);
    const float height = text->GetHeight();
    // The picture says what happened, the words only name the thing.
    const bool only_text = xml.ReadAttribInt(path, 0, "only_text", 0) != 0;

    if (!line.Thing())
    {
        text->SetText(line.text.c_str());
        if (name)
            name->SetText(line.name.c_str());
    }
    else if (line.text.empty())
        text->SetText(line.name.c_str());
    else if (line.name.empty() || only_text)
        text->SetText(line.text.c_str());
    else
        text->SetText(talk_thing_text(line).c_str());

    CUIStatic* const icon =
        !line.picture.empty() ? UIHelper::CreateStatic(xml, strconcat(part, path, ":msg_icon"), this, false) : nullptr;
    if (icon)
    {
        icon->InitTexture(line.picture.c_str());
        if (line.part.width() > 0.f && line.part.height() > 0.f)
            icon->SetTextureRect(line.part);
        icon->TextureOn();
        icon->SetStretchTexture(true);
    }

    text->AdjustHeightToText();
    if (only_text)
        text->SetHeight(_max(height, text->GetHeight()));
    const float least = xml.ReadAttribFlt(path, 0, "min_height", g_talk_lines->height_least);
    SetHeight(_max(least, text->GetWndPos().y + text->GetHeight()) + xml.ReadAttribFlt(path, 0, "bottom_footer", 0.f));
}
