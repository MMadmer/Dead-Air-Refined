// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Pda/UILogsWnd.h"

#include "xrCore/Tuning.h"
#include "xrEngine/xr_input.h"
#include "xrInterface/Views/Items/UICharacterInfo.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Buttons/UI3tButton.h"
#include "xrUICore/Buttons/UICheckButton.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/Windows/UIFrameLineWnd.h"
#include "xrUICore/Windows/UIFrameWindow.h"

namespace
{
struct PdaNewsData
{
    float name_gap, sign_gap;
    void Read(const Tuning::Section& in)
    {
        in(name_gap, "name_gap");
        in(sign_gap, "sign_gap");
    }
};
const Tuning::Table<PdaNewsData> g_pda_news{"engine_pda_news"};
} // namespace

// ---- a message
void CUILogsItem::Init(CUIXml& xml, const pcstr path)
{
    CUIXmlInit::InitWindow(xml, path, 0, this);
    const auto part = [&](const pcstr node) { return UIHelper::CreateStatic(xml, pda::Node(path, node), this, false); };
    m_image = part("image");
    m_caption = part("caption_static");
    m_faction = part("faction");
    m_time = part("date_static");
    m_words = part("text_static");
    if (!m_time)
        m_time = part("date_text_cont");
    if (!m_words)
        m_words = part("text_cont");
    m_rule = part("rule");
    m_height = GetHeight();
    if (m_caption)
    {
        m_caption->SetEllipsis(true);
        m_caption_width = m_caption->GetWidth();
    }
    if (m_words)
        m_margin = std::max(m_height - m_words->GetWndPos().y - m_words->GetHeight(), 0.f);
}

void CUILogsItem::Show(const ui::NewsView& news)
{
    pda::show_cut(m_image, news.picture);
    pda::write(m_caption, news.caption);
    pda::write(m_time, news.time);
    if (m_caption)
    {
        // Where the time stands first, the name goes on after it.
        float width = m_caption_width;
        if (m_time && m_time->GetWndPos().x < m_caption->GetWndPos().x && m_words)
        {
            m_time->AdjustWidthToText();
            const float from = m_time->GetWndPos().x + m_time->GetWidth() + g_pda_news->name_gap;
            m_caption->SetWndPos({from, m_caption->GetWndPos().y});
            width = std::min(width, m_words->GetWndPos().x + m_words->GetWidth() - from);
        }
        m_caption->SetWidth(width);
        m_caption->AdjustWidthToText();
        const float written = std::min(m_caption->GetWidth(), width);
        m_caption->SetWidth(width);
        if (m_faction)
            m_faction->SetWndPos(
                {m_caption->GetWndPos().x + written + g_pda_news->sign_gap, m_faction->GetWndPos().y});
    }
    pda::show_picture(m_faction, news.sign);

    float height = m_height;
    if (m_words)
    {
        m_words->SetText(news.words.c_str());
        m_words->AdjustHeightToText();
        height = std::max(height, m_words->GetWndPos().y + m_words->GetHeight() + m_margin);
    }
    SetHeight(height);
    if (m_rule)
        m_rule->SetWndPos({m_rule->GetWndPos().x, height - m_rule->GetHeight()});
}

// ---- the page
bool CUILogsWnd::Init()
{
    if (!m_xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "pda_logs.xml", false))
        return false;
    CUIXmlInit::InitWindow(m_xml, "main_wnd", 0, this);

    if (!UIHelper::CreateFrameWindow(m_xml, "background", this, false))
        std::ignore = UIHelper::CreateFrameLine(m_xml, "background", this, false);
    if (!UIHelper::CreateFrameWindow(m_xml, "center_background", this, false))
        std::ignore = UIHelper::CreateStatic(m_xml, "center_background", this, false);
    if (m_xml.NavigateToNode("actor_ch_info"))
    {
        m_character = xr_new<CUICharacterInfo>();
        m_character->SetAutoDelete(true);
        AttachChild(m_character);
        m_character->InitCharacterInfo(&m_xml, "actor_ch_info");
    }
    if (CUIStatic* const caption = UIHelper::CreateStatic(m_xml, "center_caption", this, false))
    {
        const shared_str rest = StringTable().translate("ui_logs_center_caption");
        const xr_string words = xr_string(caption->GetText()) + rest.c_str();
        caption->SetText(words.c_str());
    }

    const auto check = [this](const pcstr node) {
        CUICheckButton* const made = UIHelper::CreateCheck(m_xml, node, this, false);
        if (made)
        {
            made->SetCheck(true);
            Register(made);
            AddCallback(made, BUTTON_CLICKED, MakeDelegate<&CUILogsWnd::OnFilter>(this));
        }
        return made;
    };
    m_news = check("filter_news");
    m_talks = check("filter_talk");

    std::ignore = UIHelper::CreateStatic(m_xml, "date_caption", this, false);
    m_now = UIHelper::CreateStatic(m_xml, "date", this, false);
    std::ignore = UIHelper::CreateStatic(m_xml, "period_caption", this, false);
    m_day = UIHelper::CreateStatic(m_xml, "period", this, false);
    const auto button = [this](const pcstr node, const CUIWndCallback::void_function& click) {
        CUI3tButton* const made = UIHelper::Create3tButton(m_xml, node, this, false);
        if (made)
        {
            Register(made);
            AddCallback(made, BUTTON_CLICKED, click);
        }
        return made;
    };
    m_earlier = button("btn_prev_period", MakeDelegate<&CUILogsWnd::OnEarlier>(this));
    m_later = button("btn_next_period", MakeDelegate<&CUILogsWnd::OnLater>(this));

    m_rows = xr_new<CUIRows>();
    m_rows->SetAutoDelete(true);
    AttachChild(m_rows);
    m_rows->InitRows(m_xml, "logs_list");
    m_rows->SetRows(
        [this]() -> CUIWindow* {
            auto* const row = xr_new<CUILogsItem>();
            row->Init(m_xml, "logs_item");
            return row;
        },
        [](CUIWindow& row, const int number) { static_cast<CUILogsItem&>(row).Show(ui::journal().news(number)); });

    ui::Journal& journal = ui::journal();
    m_binder.Watch(journal.told, [this] {
        m_rows->Fill(ui::journal().count.Get());
        if (std::exchange(m_turned, false))
            m_rows->ScrollToBegin();
    });
    m_binder.Watch(journal.day, [this] { pda::write(m_day, ui::journal().day.Get()); });
    m_binder.Watch(journal.now, [this] { pda::write(m_now, ui::journal().now.Get()); });
    m_binder.Bind(journal.earlier, [this](const bool there) {
        if (m_earlier)
            m_earlier->Enable(there);
    });
    m_binder.Bind(journal.later, [this](const bool there) {
        if (m_later)
            m_later->Enable(there);
    });
    m_binder.Watch(journal.player, [this] {
        const u16 player = ui::journal().player.Get().id;
        if (m_character && player != ui::PersonView::Nobody)
            m_character->InitCharacter(player);
    });
    return true;
}

xr_vector<SInputRow> CUILogsWnd::Inputs()
{
    return {{
        .action = kUI_CLICK_2,
        .with = kUI_CLICK_1,
        .words = "st_pda_day",
        .act = [this](const int way) { Turn(way); },
    }};
}

void CUILogsWnd::Show(const bool status)
{
    if (status)
    {
        ui::journal().today();
        m_turned = true;
        Choose();
    }
    inherited::Show(status);
}

void CUILogsWnd::Update()
{
    m_binder.Show(ui::journal());
    inherited::Update();
}

void CUILogsWnd::Choose()
{
    ui::journal().show(!m_news || m_news->GetCheck(), !m_talks || m_talks->GetCheck());
    ui::journal().Expire();
}

void CUILogsWnd::Turn(const int days)
{
    if (!(days < 0 ? ui::journal().earlier : ui::journal().later).Get())
        return;
    ui::journal().turn(days);
    ui::journal().Expire();
    m_turned = true;
}

void CUILogsWnd::SendMessage(CUIWindow* pWnd, const s16 msg, void* pData)
{
    inherited::SendMessage(pWnd, msg, pData);
    CUIWndCallback::OnEvent(pWnd, msg, pData);
}

bool CUILogsWnd::OnKeyboardAction(const int dik, const EUIMessages keyboard_action)
{
    if ((keyboard_action == WINDOW_KEY_PRESSED || keyboard_action == WINDOW_KEY_HOLD) && ScrollByKey(dik))
        return true;
    return inherited::OnKeyboardAction(dik, keyboard_action);
}

bool CUILogsWnd::ScrollByKey(const int dik)
{
    const bool whole = pInput->iGetAsyncKeyState(SDL_SCANCODE_LCTRL) || pInput->iGetAsyncKeyState(SDL_SCANCODE_RCTRL);
    const float page = m_rows->GetHeight();
    switch (dik)
    {
    case SDL_SCANCODE_UP: m_rows->ScrollBy(-m_rows->Step()); return true;
    case SDL_SCANCODE_DOWN: m_rows->ScrollBy(m_rows->Step()); return true;
    case SDL_SCANCODE_PAGEUP: whole ? m_rows->ScrollToBegin() : m_rows->ScrollBy(-page); return true;
    case SDL_SCANCODE_PAGEDOWN: whole ? m_rows->ScrollToEnd() : m_rows->ScrollBy(page); return true;
    default: return false;
    }
}
