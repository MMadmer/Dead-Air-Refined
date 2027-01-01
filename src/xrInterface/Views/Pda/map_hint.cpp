// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Pda/map_hint.h"

#include "xrCore/Tuning.h"
#include "xrInterface/Model/Map.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"

#include <algorithm>

namespace
{
// configs\engine\map_marks.ltx
struct MarkCard
{
    float margin, room, least, line, paragraph;

    void Read(const Tuning::Section& in)
    {
        in(margin, "margin");
        in(room, "room");
        in(least, "least");
        in(line, "line");
        in(paragraph, "paragraph");
    }
};
const Tuning::Table<MarkCard> g_mark_card{"engine_map_card"};
} // namespace

void CUIMapLocationHint::Init(CUIXml& xml, const pcstr path)
{
    m_margin = g_mark_card->margin;
    if (!CUIXmlInit::InitFrameWindow(xml, path, 0, this, false))
    {
        // A map of a layout without a card of its own.
        CUIXml own;
        own.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "hint_item.xml");
        CUIXmlInit::InitWindow(own, "hint_item", 0, this);
        m_border = UIHelper::CreateFrameWindow(own, "hint_item:frame", this);
        m_words = UIHelper::CreateStatic(own, "hint_item:description", this);
        return;
    }

    const auto create = [&](const pcstr name, const bool needed = true) {
        string512 node;
        return UIHelper::CreateStatic(xml, strconcat(node, path, ":", name), this, needed);
    };
    m_words = create("simple_text");
    m_picture = create("t_icon");
    m_name = create("t_caption");
    m_received = create("t_time", false);
    m_left = create("t_time_rem", false);
    m_text = create("t_hint_text");
    m_edge = m_picture->GetWndPos().x;
    m_beside = m_name->GetWndPos().x;
    m_margin = xml.ReadAttribFlt(path, 0, "margin", m_margin);
    m_words_width = m_words->GetWidth();
}

void CUIMapLocationHint::Tell(const ui::MapCard& card)
{
    const bool of_task = card.OfTask() && m_name;
    m_words->Show(!of_task);
    for (CUIStatic* const part : {m_picture, m_name, m_received, m_left, m_text})
        if (part)
            part->Show(of_task);
    if (of_task)
        TellTask(card);
    else
        TellWords(card.OfTask() ? card.name : card.words);
}

void CUIMapLocationHint::TellWords(const shared_str& words)
{
    m_words->SetText(words.c_str());
    if (!m_border)
    {
        // As wide as the words, up to the width of the layout. A line keeps a letter's room at its end.
        m_words->AdjustWidthToText();
        m_words->SetWidth(std::min(m_words->GetWidth() + g_mark_card->room, m_words_width));
        m_words->AdjustHeightToText();
        const Frect inner = m_words->GetWndRect();
        SetWndSize({inner.rb.x + m_margin, inner.rb.y + m_margin});
        return;
    }
    m_words->AdjustHeightToText();
    const Frect inner = m_words->GetWndRect();
    SetWndSize({GetWidth(), std::max(g_mark_card->least, inner.rb.y + m_margin)});
    m_border->SetWndSize(GetWndSize());
}

void CUIMapLocationHint::TellTask(const ui::MapCard& card)
{
    // Without a picture the name begins at the edge.
    const bool pictured = card.picture.size() != 0;
    m_picture->Show(pictured);
    if (pictured)
    {
        m_picture->InitTexture(card.picture.c_str());
        m_picture->SetStretchTexture(true);
    }
    const float at = pictured ? m_beside : m_edge;
    const float right = m_text->GetWndPos().x + m_text->GetWidth();

    m_name->SetWndPos({at, m_name->GetWndPos().y});
    m_name->SetWidth(right - at);
    m_name->SetText(card.name.c_str());
    m_name->AdjustHeightToText();
    float bottom = m_name->GetWndRect().rb.y;

    const auto put = [&](CUIStatic* const window, const shared_str& words) {
        if (!window)
            return;
        window->Show(words.size() != 0);
        if (!words.size())
            return;
        window->SetText(words.c_str());
        window->SetWndPos({at, bottom + g_mark_card->line});
        bottom = window->GetWndRect().rb.y;
    };
    put(m_received, card.received);
    put(m_left, card.left);
    if (pictured)
        bottom = std::max(bottom, m_picture->GetWndRect().rb.y);

    m_text->SetText(card.text.c_str());
    m_text->AdjustHeightToText();
    m_text->SetWndPos({m_edge, bottom + g_mark_card->paragraph});
    SetWndSize({right + m_margin, m_text->GetWndRect().rb.y + m_margin});
}
