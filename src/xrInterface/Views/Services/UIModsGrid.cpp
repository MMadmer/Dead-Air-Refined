// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Services/UIModsGrid.h"
#include "xrInterface/Model/ItemDetails.h"

#include "xrCore/Tuning.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrInterface/Views/Services/ServiceParts.h"
#include "xrUICore/Buttons/UICheckButton.h"
#include "xrUICore/ProgressBar/UIProgressBar.h"
#include "xrUICore/ScrollView/UIScrollView.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"
#include "xrUICore/ui_focus.h"

namespace
{
struct ModsGridData
{
    float card_gap;
    shared_str off_colour;
    void Read(const Tuning::Section& in)
    {
        in(card_gap, "card_gap");
        in(off_colour, "off_colour");
    }
};
const Tuning::Table<ModsGridData> g_mods_grid{"engine_mods_grid"};
} // namespace

// ---- a card -------------------------------------------------------------------------------------------

CUIModCard::CUIModCard(ui::Mods& model, CUIXml& xml, const std::function<void()>& open)
    : CUIWindow("CUIModCard"), m_model(model), m_open(open)
{
    CUIXmlInit::InitWindow(xml, "main:row", 0, this);
    // in the order they lie: the picture, what covers it, the words, the frames
    ServiceParts::CreateSign(xml, "main:row:thumb_frame", this);
    m_thumb = UIHelper::CreateStatic(xml, "main:row:thumb", this, false);
    m_initial = UIHelper::CreateStatic(xml, "main:row:initial", this, false);
    ServiceParts::CreateSign(xml, "main:row:scan", this);
    m_off = ServiceParts::CreateSign(xml, "main:row:off", this);
    m_name = UIHelper::CreateStatic(xml, "main:row:name", this, false);
    m_author = UIHelper::CreateStatic(xml, "main:row:meta", this, false);
    m_tags = UIHelper::CreateStatic(xml, "main:row:tags", this, false);
    m_star = ServiceParts::CreateSign(xml, "main:row:star", this);
    m_rating = UIHelper::CreateStatic(xml, "main:row:rating", this, false);
    m_sign = ServiceParts::CreateSign(xml, "main:row:sign", this);
    m_load = UIHelper::CreateProgressBar(xml, "main:row:progress", this, false);
    m_check = UIHelper::CreateCheck(xml, "main:row:check", this, false);
    m_chosen = ServiceParts::CreateSign(xml, "main:row:chosen", this);
    m_low = ServiceParts::CreateSign(xml, "main:row:low", this);
    m_focus = ServiceParts::CreateSign(xml, "main:row:focus", this);
    if (m_name)
        m_nameColor = m_name->GetTextColor();
    for (CUIStatic* line : {m_name, m_author, m_tags})
        if (line)
            line->SetEllipsis(true);
    if (m_focus)
        m_focus->Show(false);
    // the gamepad steps from card to card; the page has the same switch
    if (m_check)
        UI().Focus().UnregisterFocusable(m_check);
    UI().Focus().RegisterFocusable(this);
}

CUIModCard::~CUIModCard() { UI().Focus().UnregisterFocusable(this); }

void CUIModCard::Set(const ui::ModView& mod, u32 changed, bool chosen)
{
    if (m_chosen)
        m_chosen->Show(chosen);
    if (m_low)
        m_low->Show(chosen);
    // The same mod looks otherwise in the other list.
    if (m_id == mod.id && m_seen == changed && m_in_browser == m_model.browser)
        return;
    m_seen = changed;
    m_in_browser = m_model.browser;
    const bool another = m_id != mod.id;
    m_id = mod.id;
    if (another || m_picture != mod.picture)
    {
        m_picture = mod.picture;
        ServiceParts::SetPicture(m_thumb, m_initial, mod.picture, mod.name);
    }
    if (m_off)
        m_off->Show(!mod.works);
    if (m_name)
    {
        m_name->SetText(mod.name.c_str());
        m_name->SetTextColor(mod.works ? m_nameColor : ServiceParts::Color(g_mods_grid->off_colour.c_str()));
    }
    if (m_author)
    {
        m_author->SetText(mod.author.c_str());
        m_author->Show(!mod.loading || !m_load);
    }
    if (m_tags)
        m_tags->SetText(mod.tags.c_str());
    if (m_load)
    {
        m_load->Show(mod.loading);
        m_load->ForceSetProgressPos(static_cast<float>(mod.percent));
    }
    if (m_check)
    {
        m_check->Show(mod.installed && !m_model.browser);
        m_check->Enable(mod.switches && !m_model.browser);
        m_check->SetCheck(mod.enabled);
    }
    const bool rated = m_model.browser && mod.rating && !mod.loading;
    if (m_star)
        m_star->Show(rated);
    if (m_rating)
    {
        m_rating->Show(rated);
        if (rated)
            m_rating->SetText(ui::decimal(static_cast<float>(mod.rating) / 100.f, 1).c_str());
    }
    if (m_sign)
        ServiceParts::SetSign(*m_sign, mod.sign);
    // it is in sight, so its picture is wanted
    if (mod.picture.empty())
        m_model.look(m_id);
}

void CUIModCard::Leave()
{
    m_id.clear();
    m_picture.clear();
    m_seen = 0;
    ServiceParts::SetPicture(m_thumb, m_initial, {}, {});
    Show(false);
}

bool CUIModCard::OverCheck() const
{
    return m_check && m_check->IsShown() && m_check->IsEnabled() && m_check->CursorOverWindow();
}

void CUIModCard::SendMessage(CUIWindow* window, s16 message, void* data)
{
    if (window == m_check && message == BUTTON_CLICKED)
    {
        m_model.choose(m_id);
        m_model.enable(m_id, m_check->GetCheck());
        return;
    }
    CUIWindow::SendMessage(window, message, data);
}

bool CUIModCard::OnMouseDown(int button)
{
    // the check is a child: it has the click when the card lets it go
    if (button != MOUSE_1 || OverCheck())
        return CUIWindow::OnMouseDown(button);
    if (UI().Focus().Stepping() && m_model.page->id == m_id)
        m_open();
    else
        m_model.choose(m_id);
    return true;
}

bool CUIModCard::OnDbClick()
{
    if (OverCheck())
        return false;
    m_open();
    return true;
}

void CUIModCard::OnFocusReceive()
{
    CUIWindow::OnFocusReceive();
    if (m_focus)
        m_focus->Show(true);
    // a step of the gamepad turns the page; the mouse only passes over
    if (UI().Focus().Stepping())
        m_model.choose(m_id);
}

void CUIModCard::OnFocusLost()
{
    CUIWindow::OnFocusLost();
    if (m_focus)
        m_focus->Show(false);
}

// ---- the grid -----------------------------------------------------------------------------------------

bool CUIModsGrid::Init(CUIXml& xml, CUIWindow* parent)
{
    m_xml = &xml;
    m_view = UIHelper::CreateScrollView(xml, "main:list", parent, false);
    if (!m_view || !xml.NavigateToNode("main:row", 0))
        return false;
    m_card.set(xml.ReadAttribFlt("main:row", 0, "width"), xml.ReadAttribFlt("main:row", 0, "height"));
    const float gap = xml.ReadAttribFlt("main:row", 0, "gap", g_mods_grid->card_gap);
    // the gap is one on the screen, so across it is narrower where the interface is stretched
    m_step.set(m_card.x + gap * UI().get_current_kx(), m_card.y + gap);
    const float width = m_view->GetDesiredChildWidth();
    m_columns = std::max<size_t>(static_cast<size_t>((width + gap + 0.5f) / m_step.x), 1);

    m_field = xr_new<CUIWindow>("mods");
    m_field->SetWndSize(Fvector2{width, 1.f});
    m_view->AddWindow(m_field, true);
    return true;
}

void CUIModsGrid::Show(bool shown)
{
    if (m_view)
        m_view->Show(shown);
}

void CUIModsGrid::ToBegin()
{
    if (m_view)
        m_view->ScrollToBegin();
}

float CUIModsGrid::Above() const
{
    Frect view, field;
    m_view->GetAbsoluteRect(view);
    m_field->GetAbsoluteRect(field);
    return view.lt.y - field.lt.y;
}

void CUIModsGrid::Follow()
{
    if (!m_field)
        return;
    const size_t lines = (m_model.mods.Size() + m_columns - 1) / m_columns;
    if (m_ordered != m_model.mods.Ordered())
    {
        m_ordered = m_model.mods.Ordered();
        const float height = std::max(static_cast<float>(lines) * m_step.y - (m_step.y - m_card.y), 1.f);
        if (!fsimilar(height, m_field->GetHeight()))
        {
            m_field->SetHeight(height);
            m_view->ForceUpdate();
        }
        m_first = size_t(-1);
    }

    const float above = Above();
    const size_t first = static_cast<size_t>(std::max(iFloor(above / m_step.y) - 1, 0));
    const size_t last =
        std::min(static_cast<size_t>(std::max(iCeil((above + m_view->GetHeight()) / m_step.y) + 1, 0)), lines);
    if (first == m_first && last == m_last && m_seen == m_model.mods.Changed() && m_seenPage == m_model.page.Changed())
        return;
    m_first = first;
    m_last = last;
    m_seen = m_model.mods.Changed();
    m_seenPage = m_model.page.Changed();
    Place(first * m_columns, std::min(last * m_columns, m_model.mods.Size()));
}

void CUIModsGrid::Place(size_t first, size_t last)
{
    const auto& rows = m_model.mods.Rows();
    const auto in_sight = [&](const xr_string& id)
    {
        for (size_t i = first; i < last; ++i)
            if (rows[i].value.id == id)
                return true;
        return false;
    };
    for (CUIModCard* card : m_cards)
        if (card->IsShown() && !in_sight(card->Id()))
            card->Leave();

    for (size_t i = first; i < last; ++i)
    {
        const ui::ModView& mod = rows[i].value;
        auto it = std::ranges::find_if(m_cards,
            [&](const CUIModCard* card) { return card->IsShown() && card->Id() == mod.id; });
        if (it == m_cards.end())
            it = std::ranges::find_if(m_cards, [](const CUIModCard* card) { return !card->IsShown(); });
        CUIModCard* card = it != m_cards.end() ? *it : nullptr;
        if (!card)
        {
            card = m_cards.emplace_back(xr_new<CUIModCard>(m_model, *m_xml, open));
            card->SetAutoDelete(true);
            m_field->AttachChild(card);
        }
        card->Show(true);
        card->SetWndPos(Fvector2{static_cast<float>(i % m_columns) * m_step.x,
            static_cast<float>(i / m_columns) * m_step.y});
        card->Set(mod, rows[i].changed, mod.id == m_model.page->id);
    }
}

void CUIModsGrid::Reveal(const xr_string& id)
{
    if (!m_field)
        return;
    const auto& rows = m_model.mods.Rows();
    const auto it = std::ranges::find_if(rows, [&](const auto& row) { return row.value.id == id; });
    if (it == rows.end())
        return;
    const float top = static_cast<float>(static_cast<size_t>(it - rows.begin()) / m_columns) * m_step.y;
    const float above = Above();
    if (top < above)
        m_view->SetScrollPos(iFloor(top));
    else if (top + m_card.y > above + m_view->GetHeight())
        m_view->SetScrollPos(iCeil(top + m_card.y - m_view->GetHeight() + m_view->GetVertIndent()));
}

void CUIModsGrid::Step(int across, int down)
{
    const auto& rows = m_model.mods.Rows();
    const auto it = std::ranges::find_if(rows, [this](const auto& row) { return row.value.id == m_model.page->id; });
    if (it == rows.end())
        return;
    const auto next = (it - rows.begin()) + across + down * static_cast<ptrdiff_t>(m_columns);
    if (next < 0 || next >= static_cast<ptrdiff_t>(rows.size()))
        return;
    // a copy: the list may change under the command
    const xr_string id = rows[next].value.id;
    m_model.choose(id);
    Reveal(id);
}

CUIWindow* CUIModsGrid::Entry() const
{
    const auto it = std::ranges::find_if(m_cards,
        [this](const CUIModCard* card) { return card->IsShown() && card->Id() == m_model.page->id; });
    return it != m_cards.end() ? *it : nullptr;
}
