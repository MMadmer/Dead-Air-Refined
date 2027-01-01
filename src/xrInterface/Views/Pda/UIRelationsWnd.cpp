// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Pda/UIRelationsWnd.h"

#include "xrCore/Tuning.h"
#include "xrInterface/Model/Person.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrInterface/Views/Pda/UICompanions.h"
#include "xrUICore/Buttons/UI3tButton.h"
#include "xrUICore/Buttons/UICheckButton.h"
#include "xrUICore/Cursor/UICursor.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/Windows/UIFrameWindow.h"

namespace
{
struct PdaRelationsData
{
    xr_vector<shared_str> squad_colours;
    shared_str calm_colour;
    float calm_size;
    u32 calm_alpha;
    int columns_least;
    void Read(const Tuning::Section& in)
    {
        in(squad_colours, "squad_colours");
        in(calm_colour, "calm_colour");
        in(calm_size, "calm_size");
        in(calm_alpha, "calm_alpha", 0, 255);
        in(columns_least, "columns_least", 1);
    }
};
const Tuning::Table<PdaRelationsData> g_pda_relations{"engine_pda_relations"};

// The squads of the companions are told apart by the colour of their leaders' stars.
u32 squad_color(const size_t squad)
{
    const xr_vector<shared_str>& colours = g_pda_relations->squad_colours;
    return pda::color(colours.empty() ? "" : colours[squad % colours.size()].c_str());
}

// Moves a part to the middle of a place, by its own size.
void put_middle(CUIWindow& part, const Fvector2& middle)
{
    part.SetWndPos({middle.x - part.GetWidth() * 0.5f, middle.y - part.GetHeight() * 0.5f});
}

pcstr attitude_words(const ui::Attitude attitude)
{
    switch (attitude)
    {
    case ui::Attitude::None: return "";
    case ui::Attitude::Friend: return StringTable().translate("st_goodwill_friendly").c_str();
    case ui::Attitude::Neutral: return StringTable().translate("st_goodwill_indifferent").c_str();
    default: return StringTable().translate("st_goodwill_enemy").c_str();
    }
}
} // namespace

// ---- a faction
void CUIFactionRow::Init(CUIXml& xml, const pcstr path)
{
    m_xml = &xml;
    m_path = path;
    CUIXmlInit::InitWindow(xml, path, 0, this);
    const auto part = [&](const pcstr node) { return UIHelper::CreateStatic(xml, pda::Node(path, node), this, false); };
    m_sign = part("sign");
    m_name = part("name");
    m_player = part("player");
    m_self = part("self");
}

void CUIFactionRow::Lay(const float width, const float first, const size_t count)
{
    SetWidth(width);
    m_first = first;
    m_column = count ? (width - first) / float(count) : 0.f;
    while (m_cells.size() > count)
    {
        DetachChild(m_cells.back().sign);
        DetachChild(m_cells.back().number);
        m_cells.pop_back();
    }
    while (m_cells.size() < count)
    {
        CUIShape* const sign = UIHelper::CreateShape(*m_xml, pda::Node(m_path.c_str(), "cell_sign"), this);
        CUIStatic* const number = UIHelper::CreateStatic(*m_xml, pda::Node(m_path.c_str(), "cell"), this);
        m_mark = sign->GetWndSize();
        m_cells.push_back({sign, number});
    }
}

void CUIFactionRow::Show(const ui::FactionView& faction, const bool numbers)
{
    pda::show_picture(m_sign, faction.sign);
    pda::write(m_name, faction.name);
    pda::write(m_player, faction.player.goodwill);
    if (m_player)
        m_player->SetTextColor(pda::attitude_color(faction.player.attitude));
    if (m_self)
        m_self->SetVisible(false);

    for (size_t i = 0; i < m_cells.size() && i < faction.others.size(); ++i)
    {
        const ui::FactionView::Cell& cell = faction.others[i];
        const Cell& shown = m_cells[i];
        const Fvector2 middle = {m_first + (float(i) + 0.5f) * m_column, GetHeight() * 0.5f};
        const bool self = cell.attitude == ui::Attitude::None;
        shown.number->SetVisible(numbers && !self);
        shown.sign->SetVisible(!numbers && !self);
        if (self)
        {
            pda::show_picture(m_self, faction.sign);
            if (m_self)
                put_middle(*m_self, middle);
        }
        else if (numbers)
        {
            pda::write(shown.number, cell.goodwill);
            const bool calm = cell.attitude == ui::Attitude::Neutral;
            shown.number->SetTextColor(
                calm ? pda::color(g_pda_relations->calm_colour.c_str()) : pda::attitude_color(cell.attitude));
            put_middle(*shown.number, middle);
        }
        else
        {
            // Nothing between the two is a dot.
            const bool calm = cell.attitude == ui::Attitude::Neutral;
            const float scale = calm ? g_pda_relations->calm_size : 1.f;
            shown.sign->SetWndSize({m_mark.x * scale, m_mark.y * scale});
            if (calm)
                pda::set_sign(shown.sign, SUIShapeStyle::Kind::Box,
                    subst_alpha(pda::color(g_pda_relations->calm_colour.c_str()), g_pda_relations->calm_alpha));
            else
                pda::set_attitude(shown.sign, cell.attitude);
            put_middle(*shown.sign, middle);
        }
    }
}

int CUIFactionRow::ColumnUnderCursor() const
{
    Frect row;
    GetAbsoluteRect(row);
    const Fvector2 cursor = GetUICursor().GetCursorPosition();
    const float at = cursor.x - row.lt.x - m_first;
    if (!(m_column > 0.f) || at < 0.f || cursor.y < row.lt.y || cursor.y >= row.rb.y)
        return -1;
    const int column = int(at / m_column);
    return column < int(m_cells.size()) ? column : -1;
}

// ---- the page
bool CUIRelationsWnd::Init()
{
    if (!m_xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "pda_relations.xml", false))
        return false;
    CUIXmlInit::InitWindow(m_xml, "main_wnd", 0, this);
    m_content = xr_new<CUIWindow>("Relations");
    m_content->SetAutoDelete(true);
    AttachChild(m_content);
    m_content->SetWndSize(GetWndSize());

    std::ignore = UIHelper::CreateFrameWindow(m_xml, "frame", m_content, false);
    std::ignore = UIHelper::CreateStatic(m_xml, "center_background", m_content, false);
    std::ignore = UIHelper::CreateFrameWindow(m_xml, "companion_frame", m_content, false);
    std::ignore = UIHelper::CreateStatic(m_xml, "companion_background", m_content, false);
    InitTable();
    InitCompanions();
    if (m_xml.NavigateToNode("hint_wnd"))
    {
        m_hint = xr_new<CUIPdaHint>();
        m_hint->SetAutoDelete(true);
        AttachChild(m_hint);
        m_hint->Init(m_xml, "hint_wnd");
    }

    ui::Relations& relations = ui::relations();
    m_binder.Watch(relations.player, [this] { pda::show_picture(m_portrait, ui::relations().player.Get().portrait); });
    m_binder.Watch(relations.factions, [this] { ShowFactions(); });
    m_binder.Bind(relations.numbers, [this](const bool numbers) {
        if (m_numbers)
            m_numbers->SetCheck(numbers);
        ShowFactions();
        OfferInputs();
    });
    m_binder.Watch(relations.companions, [this] { ShowCompanions(); });
    m_binder.Bind(relations.by_itself, [this](const bool by_itself) {
        if (m_by_itself)
            m_by_itself->SetCheck(by_itself);
    });
    return true;
}

void CUIRelationsWnd::InitTable()
{
    m_numbers = UIHelper::CreateCheck(m_xml, "btn_to_text", m_content, false);
    if (m_numbers)
    {
        Register(m_numbers);
        AddCallback(m_numbers, BUTTON_CLICKED, MakeDelegate<&CUIRelationsWnd::OnNumbers>(this));
    }
    m_table = UIHelper::CreateNormalWindow(m_xml, "tab", m_content, false);
    if (!m_table || !m_xml.NavigateToNode("tab:list") || !m_xml.NavigateToNode("tab:row"))
        return;
    m_first = m_xml.ReadAttribFlt("tab", 0, "first");
    std::ignore = UIHelper::CreateStatic(m_xml, "tab:caption", m_table, false);
    m_portrait = UIHelper::CreateStatic(m_xml, "tab:portrait", m_table, false);
    m_factions = xr_new<CUIRows>();
    m_factions->SetAutoDelete(true);
    m_table->AttachChild(m_factions);
    m_factions->InitRows(m_xml, "tab:list");
    m_factions->SetRows(
        [this]() -> CUIWindow* {
            auto* const row = xr_new<CUIFactionRow>();
            row->Init(m_xml, "tab:row");
            return row;
        },
        [this](CUIWindow& window, const int number) {
            const auto& factions = ui::relations().factions;
            if (size_t(number) >= factions.Size())
                return;
            auto& row = static_cast<CUIFactionRow&>(window);
            row.Lay(m_factions->RowWidth(), m_first, factions.Size());
            row.Show(factions[number], ui::relations().numbers.Get());
        });
}

void CUIRelationsWnd::InitCompanions()
{
    m_all = UIHelper::Create3tButton(m_xml, "btn_all", m_content, false);
    if (m_all)
    {
        Register(m_all);
        AddCallback(m_all, BUTTON_CLICKED, MakeDelegate<&CUIRelationsWnd::OnAll>(this));
    }
    m_by_itself = UIHelper::CreateCheck(m_xml, "auto_check", m_content, false);
    if (m_by_itself)
    {
        Register(m_by_itself);
        AddCallback(m_by_itself, BUTTON_CLICKED, MakeDelegate<&CUIRelationsWnd::OnByItself>(this));
    }
    if (m_xml.NavigateToNode("companion_wnd") && m_xml.NavigateToNode("companion_item"))
    {
        m_companions = xr_new<CUIRows>();
        m_companions->SetAutoDelete(true);
        m_content->AttachChild(m_companions);
        m_companions->InitRows(m_xml, "companion_wnd");
        m_card = std::max(m_xml.ReadAttribFlt("companion_item", 0, "width"), 1.f);
        m_companions->SetRows(
            [this]() -> CUIWindow* {
                auto* const card = xr_new<CUICompanionCard>();
                card->Init(m_xml, "companion_item");
                return card;
            },
            [this](CUIWindow& window, const int number) { ShowCompanion(window, number); });
    }
    if (m_xml.NavigateToNode("companion_sheet"))
    {
        m_sheet = xr_new<CUICompanionSheet>();
        m_sheet->SetAutoDelete(true);
        AttachChild(m_sheet);
        m_sheet->Init(m_xml, "companion_sheet");
    }
    if (m_xml.NavigateToNode("orders"))
    {
        m_orders = xr_new<CUIOrdersSheet>();
        m_orders->SetAutoDelete(true);
        AttachChild(m_orders);
        m_orders->Init(m_xml, "orders");
    }
}

xr_vector<SInputRow> CUIRelationsWnd::Inputs()
{
    const auto free = [this] { return !m_orders || !m_orders->IsShown(); };
    const bool numbers = ui::relations().numbers.Get();
    return {
        {.action = kUI_ACTION_1, .words = numbers ? "st_pda_signs" : "st_pda_numbers",
            .act = [](int) { ui::relations().show_numbers(!ui::relations().numbers.Get()); }, .can = free},
        {.action = kUI_ACTION_2, .words = "st_pda_order_to_all", .act = [this](int) { OpenOrdersToAll(); },
            .can = [this, free] { return m_orders && free() && !ui::relations().companions.Empty(); }},
    };
}

void CUIRelationsWnd::Opened()
{
    if (m_orders)
        m_orders->Show(false);
    // They are looked at when the page opens even if they are not after that.
    ui::Relations& relations = ui::relations();
    relations.renew_by_itself(relations.by_itself.Get());
    relations.Expire();
}

void CUIRelationsWnd::Update()
{
    m_binder.Show(ui::relations());
    inherited::Update();
    m_content->Enable(!m_orders || !m_orders->IsShown());
    ShowSheet();
    ShowMeaning();
}

void CUIRelationsWnd::ShowMeaning()
{
    if (!m_hint || !m_factions || m_heads.empty())
        return;
    // The gamepad stands on a whole row, never on one of its cells.
    const bool looks = !UIPadGlyph::InUse() && (!m_orders || !m_orders->IsShown());
    std::pair<int, int> now{-1, -1};
    const CUIWindow* over = nullptr;
    if (looks)
    {
        const auto head = std::ranges::find_if(m_heads, [](const CUIStatic* const it) { return it->CursorOverWindow(); });
        const int row = m_factions->Hovered();
        if (head != m_heads.end())
        {
            now.second = int(head - m_heads.begin());
            over = *head;
        }
        else if (row >= 0)
        {
            over = m_factions->Row(row);
            now = {row, static_cast<const CUIFactionRow*>(over)->ColumnUnderCursor()};
            if (now.second < 0)
                over = nullptr;
        }
    }
    if (!over)
        now = {-1, -1};
    if (now == m_meant)
        return;
    m_meant = now;

    const auto& factions = ui::relations().factions;
    const auto [row, column] = now;
    if (!over || size_t(column) >= factions.Size())
    {
        m_hint->Tell(nullptr, {});
        return;
    }
    xr_string words = factions[column].name.c_str();
    if (row >= 0 && row != column)
    {
        words = xr_string(factions[row].name.c_str()) + ", " + words;
        const xr_vector<ui::FactionView::Cell>& cells = factions[row].others;
        if (size_t(column) < cells.size())
            words += xr_string("\\n") + attitude_words(cells[column].attitude);
    }
    m_hint->Tell(over, words.c_str());
}

void CUIRelationsWnd::ShowFactions()
{
    if (!m_factions)
        return;
    const auto& factions = ui::relations().factions;
    const size_t count = factions.Size();
    while (m_heads.size() > count)
    {
        m_table->DetachChild(m_heads.back());
        m_heads.pop_back();
    }
    while (m_heads.size() < count)
        m_heads.push_back(UIHelper::CreateStatic(m_xml, "tab:faction", m_table));
    const float column = count ? (m_factions->RowWidth() - m_first) / float(count) : 0.f;
    for (size_t i = 0; i < count; ++i)
    {
        CUIStatic& head = *m_heads[i];
        pda::show_picture(&head, factions[i].sign);
        head.SetWndPos({m_factions->GetWndPos().x + m_first + (float(i) + 0.5f) * column - head.GetWidth() * 0.5f,
            head.GetWndPos().y});
    }
    m_factions->Fill(int(count));
}

void CUIRelationsWnd::ShowCompanions()
{
    m_told = -1;
    const auto& companions = ui::relations().companions;
    const bool any = !companions.Empty();
    if (m_all)
        m_all->Enable(any && m_orders);
    if (m_orders && m_orders->IsShown())
    {
        if (any && (m_orders->Who() == ui::Relations::All || companions.Find(m_orders->Who())))
            m_orders->Refill();
        else
            m_orders->Show(false);
    }
    if (!m_companions)
        return;
    m_squads.clear();
    for (size_t i = 0; i < companions.Size(); ++i)
        if (std::ranges::find(m_squads, companions[i].squad) == m_squads.end())
            m_squads.push_back(companions[i].squad);
    // No fewer than these beside each other, more while a card has the room it needs.
    const int least = g_pda_relations->columns_least;
    const int fits = int(m_companions->GetWidth() / m_card);
    m_companions->SetColumns(std::clamp(int(companions.Size()), least, std::max(fits, least)));
    m_companions->Fill(int(companions.Size()));
}

void CUIRelationsWnd::ShowCompanion(CUIWindow& window, const int number)
{
    const auto& companions = ui::relations().companions;
    if (size_t(number) >= companions.Size())
        return;
    const ui::CompanionView& companion = companions[number];
    const size_t squad = std::ranges::find(m_squads, companion.squad) - m_squads.begin();
    auto& card = static_cast<CUICompanionCard&>(window);
    card.Stretch(m_companions->RowWidth());
    card.Show(companion, squad_color(squad));
    card.act = [this, id = companion.id, &card] {
        if (m_orders)
            m_orders->Open(id, card);
    };
}

void CUIRelationsWnd::ShowSheet()
{
    if (!m_sheet || !m_companions)
        return;
    const auto& companions = ui::relations().companions;
    const int now = m_orders && m_orders->IsShown() ? -1 : m_companions->Hovered();
    if (now == m_told && (now >= 0) == m_sheet->IsShown())
        return;
    m_told = now;
    const CUIWindow* const card = now >= 0 ? m_companions->Row(now) : nullptr;
    if (card && size_t(now) < companions.Size())
        m_sheet->Tell(companions[now], *card);
    else
        m_sheet->SetVisible(false);
}

void CUIRelationsWnd::OpenOrdersToAll()
{
    if (!m_orders || ui::relations().companions.Empty())
        return;
    m_orders->Open(ui::Relations::All, m_all ? static_cast<const CUIWindow&>(*m_all) : *this);
}

void CUIRelationsWnd::OnNumbers(CUIWindow*, void*) { ui::relations().show_numbers(m_numbers->GetCheck()); }
void CUIRelationsWnd::OnAll(CUIWindow*, void*) { OpenOrdersToAll(); }
void CUIRelationsWnd::OnByItself(CUIWindow*, void*) { ui::relations().renew_by_itself(m_by_itself->GetCheck()); }

void CUIRelationsWnd::SendMessage(CUIWindow* pWnd, const s16 msg, void* pData)
{
    inherited::SendMessage(pWnd, msg, pData);
    CUIWndCallback::OnEvent(pWnd, msg, pData);
}

bool CUIRelationsWnd::OnMouseDown(const int mouse_btn)
{
    // A press beside the orders only puts them away.
    if (!m_orders || !m_orders->IsShown() || m_orders->CursorOverWindow())
        return inherited::OnMouseDown(mouse_btn);
    m_orders->Show(false);
    return true;
}
