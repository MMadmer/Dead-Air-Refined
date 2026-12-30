#include "pch.hpp"
#include "xrInterface/Views/Pda/UIPdaWnd.h"

#include "xrInterface/Model/Pda.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrInterface/Views/Pda/UIActorInfo.h"
#include "xrInterface/Views/Pda/UIFactionWarWnd.h"
#include "xrInterface/Views/Pda/UILogsWnd.h"
#include "xrInterface/Views/Pda/UIMapWnd.h"
#include "xrInterface/Views/Pda/UIMarkName.h"
#include "xrInterface/Views/Pda/UIPdaLayout.h"
#include "xrInterface/Views/Pda/UIPdaNoise.h"
#include "xrInterface/Views/Pda/UIRankingWnd.h"
#include "xrInterface/Views/Pda/UITaskWnd.h"
#include "xrUICore/Buttons/UI3tButton.h"
#include "xrUICore/Buttons/UIBtnHint.h"
#include "xrUICore/EditBox/UICustomEdit.h"
#include "xrUICore/Hint/UIHint.h"
#include "xrUICore/Lines/UILines.h"
#include "xrUICore/Static/UIAnimatedStatic.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/TabControl/UITabButton.h"
#include "xrUICore/TabControl/UITabControl.h"
#include "xrUICore/Windows/UIFrameLineWnd.h"
#include "xrUICore/XML/xrUIXmlParser.h"

#include <algorithm>
#include <array>

namespace
{
constexpr pcstr pda_layout_file = "pda.xml";
constexpr pcstr module_section = "eptModule";

// The tabs of Shadow of Chernobyl have numbers for names.
constexpr std::pair<pcstr, pcstr> sections_by_number[]{
    {"0", "eptTasks"},
    {"1", "eptMap"},
    {"2", "eptDiary"},
    {"3", "eptContacts"},
    {"4", "eptStalkersRanking"},
    {"5", "eptStatistics"},
    {"6", "eptEncyclopedia"},
};

template <class Page, class... Args>
void make_page(Page*& page, Args&&... args)
{
    page = xr_new<Page>(std::forward<Args>(args)...);
    if (!page->Init())
        xr_delete(page);
}
} // namespace

CUIPdaWnd::CUIPdaWnd() : CUIDialogWnd("CUIPdaWnd")
{
    StayAwake(true);
    // On foot, with his own hands before him, the player has it on the device.
    m_narrow = true;
    Build();
}

CUIPdaWnd::~CUIPdaWnd() { Clear(); }

void CUIPdaWnd::Clear()
{
    m_binder.Clear();
    PutPageAway(m_page);
    m_page = nullptr;
    // First: its windows lie under the glass, which the tree of windows deletes.
    xr_delete(m_layout);
    xr_delete(pUIMapWnd);
    xr_delete(pUITaskWnd);
    xr_delete(pUIFactionWarWnd);
    xr_delete(pUIActorInfo);
    xr_delete(pUIRankingWnd);
    xr_delete(pUILogsWnd);
    xr_delete(m_module_page);
    DetachAll();
    m_glass = m_noise = m_clock = m_date = m_caption = nullptr;
    m_dark = nullptr;
    m_torn = nullptr;
    m_tabs = nullptr;
    m_close = nullptr;
    m_hint = nullptr;
}

// The glass of the device is of 4:3, a wide screen has layouts of its own.
void CUIPdaWnd::LayFor(const bool on_device)
{
    if (!UICore::is_widescreen())
        return;
    if (m_narrow == on_device)
    {
        // A script may have made its page before the PDA was ever opened, for the screen.
        if (!std::exchange(m_opened, true))
            ui::pda().canvas_changed();
        return;
    }
    m_opened = true;
    // The filters of the map are the player's and stay as he left them.
    const CUITaskWnd* const old = pUITaskWnd;
    const std::array filters{!old || old->IsTreasuresEnabled(), !old || old->IsQuestNpcsEnabled(),
        !old || old->IsSecondaryTasksEnabled(), !old || old->IsPrimaryObjectsEnabled()};
    Clear();
    m_narrow = on_device;
    ui::pda().canvas_changed();
    Build();
    if (!pUITaskWnd)
        return;
    pUITaskWnd->TreasuresEnabled(filters[0]);
    pUITaskWnd->QuestNpcsEnabled(filters[1]);
    pUITaskWnd->SecondaryTasksEnabled(filters[2]);
    pUITaskWnd->PrimaryObjectsEnabled(filters[3]);
}

void CUIPdaWnd::Build()
{
    const UINarrowCanvas canvas(m_narrow);

    CUIXml xml;
    xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, pda_layout_file);
    CUIXmlInit::InitWindow(xml, "main", 0, this);

    if (xml.NavigateToNode("under_glass"))
        CUIXmlInit::InitAutoStaticGroup(xml, "under_glass", 0, this);
    m_glass = UIHelper::CreateStatic(xml, "background_static", this);
    CUIXmlInit::InitAutoStaticGroup(xml, "", 0, this);
    m_caption = UIHelper::CreateStatic(xml, "caption_static", this, false);
    m_caption_words = m_caption ? m_caption->GetText() : "";
    CUIWindow* tabs_lie_in = this;
    if (UIHelper::CreateFrameLine(xml, "mbbackground_frame_line", m_glass, false))
        tabs_lie_in = m_glass; // Shadow of Chernobyl

    InitClock(xml);
    if (xml.NavigateToNode("anim_static"))
    {
        auto* const animated = xr_new<CUIAnimatedStatic>();
        AttachChild(animated);
        animated->SetAutoDelete(true);
        CUIXmlInit::InitAnimatedStatic(xml, "anim_static", 0, animated);
    }

    m_close = UIHelper::Create3tButton(xml, "close_button", this, false);
    if (m_close)
    {
        m_close->SetAccelerator(kUI_BACK, false, 2);
        UI().Focus().UnregisterFocusable(m_close);
    }
    InitHintStrip(xml);
    AddInput({.action = kPDA_MAP_ZOOM_OUT, .with = kPDA_MAP_ZOOM_IN, .words = "st_pda_zoom", .can = [this] { return !ui::pda().dark && ShowsBareMap(); }});

    m_hint = UIHelper::CreateHint(xml, "hint_wnd", false);
    if (m_hint)
    {
        m_hint->SetAutoDelete(true);
        m_hint->SetCustomDraw(true);
        AttachChild(m_hint);
    }

    pUIMapWnd = xr_new<CUIMapWnd>();
    if (!pUIMapWnd->Init("pda_map.xml", "map_wnd", false))
        xr_delete(pUIMapWnd);
    make_page(pUITaskWnd, m_hint);
    make_page(pUIFactionWarWnd, m_hint);
    make_page(pUIActorInfo);
    make_page(pUIRankingWnd);
    make_page(pUILogsWnd);

    InitTabs(xml, *tabs_lie_in);

    m_noise = xr_new<CUIStatic>("Noise");
    m_noise->SetAutoDelete(true);
    if (CUIXmlInit::InitStatic(xml, "noice_static", 0, m_noise, false))
    {
        m_noise->SetCustomDraw(true);
        AttachChild(m_noise);
        m_noise->Enable(false);
    }
    else
        xr_delete(m_noise);

    InitModulePage(xml);

    const Frect screen = m_noise ? m_noise->GetWndRect() : m_glass->GetWndRect();
    m_torn = xr_new<CUIPdaNoise>();
    m_torn->SetAutoDelete(true);
    m_torn->SetCustomDraw(true);
    m_torn->SetWndRect(screen);
    AttachChild(m_torn);
    m_dark = xr_new<CUIShape>();
    m_dark->SetAutoDelete(true);
    m_dark->SetCustomDraw(true);
    m_dark->SetWndRect(screen);
    SUIShapeStyle black;
    black.fill = 0xFF000000;
    m_dark->style = black;
    AttachChild(m_dark);
    m_dark->Show(false);

    ui::Pda& pda = ui::pda();
    m_binder.Watch(pda.time, [this] { ShowClock(); });
    m_binder.Watch(pda.date, [this] { ShowClock(); });
    m_binder.Watch(pda.dark, [this] { ShowGlass(); });
    m_binder.Watch(pda.interference, [this] { ShowGlass(); });
}

void CUIPdaWnd::InitClock(CUIXml& xml)
{
    m_date = UIHelper::CreateStatic(xml, "clock_date_wnd", this, false);
    m_clock = UIHelper::CreateStatic(xml, "clock_wnd", this, false);
    if (m_clock)
        return;
    auto* const line = UIHelper::CreateFrameLine(xml, "timer_frame_line", m_glass, false);
    m_clock = line ? line->GetTitleText() : nullptr;
    m_clock_with_date = m_clock != nullptr;
}

void CUIPdaWnd::InitTabs(CUIXml& xml, CUIWindow& parent)
{
    m_tabs = xr_new<CUITabControl>();
    m_tabs->SetAutoDelete(true);
    parent.AttachChild(m_tabs);
    CUIXmlInit::InitTabControl(xml, "tab", 0, m_tabs, true, false);
    m_tabs->SetMessageTarget(this);
    m_tabs->SetAcceleratorsMode(true);

    for (CUITabButton* const tab : *m_tabs->GetButtonsVector())
    {
        // The bumpers turn the pages: the focus stays in the page.
        UI().Focus().UnregisterFocusable(tab);
        if (!tab->IsIdDefaultAssigned())
            continue;
        const auto known = std::ranges::find_if(sections_by_number, [&](const auto& pair) { return tab->m_btn_id == pair.first; });
        if (known != std::end(sections_by_number))
            tab->m_btn_id = known->second;
    }
}

// ---- the page of a module --------------------------------------------------------------------------------------------

void CUIPdaWnd::InitModulePage(CUIXml& xml)
{
    const auto file = ui::pda().page_file();
    if (!file)
        return;
    m_layout = xr_new<CUIPdaLayout>(*this);
    if (!m_layout->Read(*file))
    {
        xr_delete(m_layout);
        return;
    }

    // The screen of the device is where its noise lies (pda.xml and pda_16.xml alike).
    Frect screen = m_glass->GetWndRect();
    if (m_noise)
        screen = m_noise->GetWndRect();
    screen.sub(m_glass->GetWndPos().x, m_glass->GetWndPos().y);

    if (m_layout->Tab().size())
    {
        AddModuleTab(xml, m_layout->Tab());
        m_module_page = xr_new<CUIWindow>("module_page");
        if (!xml.NavigateToNode("module_page"))
        {
            Frect tabs;
            m_tabs->GetAbsoluteRect(tabs);
            screen.lt.y = std::max(screen.lt.y, tabs.rb.y - GetWndPos().y - m_glass->GetWndPos().y);
            m_module_page->SetWndRect(screen);
        }
        else
            CUIXmlInit::InitWindow(xml, "module_page", 0, m_module_page);
        m_layout->Build(*m_module_page, Frect().set(0.f, 0.f, m_module_page->GetWidth(), m_module_page->GetHeight()));
        return;
    }

    // The chrome steps aside: the layout's own windows are the only ones shown on the screen.
    for (CUIWindow* const window : m_glass->GetChildWndList())
        window->Show(false);
    for (CUIWindow* const window : GetChildWndList())
        if (window != m_glass && window != m_noise && window != m_hint && (window != m_close || !m_layout->KeepClose()))
            window->Show(false);
    if (m_noise && !m_layout->KeepNoise())
        m_noise->Show(false);
    // Its canvas is laid over the glass per axis, and those of the glass were always these.
    constexpr float glass_width = 1.52f;
    if (const float wide = screen.height() * glass_width * UICore::get_current_kx(); screen.width() > wide)
        screen.grow((wide - screen.width()) * 0.5f, 0.f);
    m_layout->Build(*m_glass, screen);
}

// One more tab as the last of the layout's; the others make room for it.
void CUIPdaWnd::AddModuleTab(CUIXml& xml, const shared_str& words)
{
    const int last = int(xml.GetNodesNum("tab", 0, "button")) - 1;
    if (last < 0)
        return;
    auto* const tab = xr_new<CUITabButton>();
    xml.SetLocalRoot(xml.NavigateToNode("tab", 0));
    CUIXmlInit::Init3tButton(xml, "button", last, tab);
    xml.SetLocalRoot(xml.GetRoot());
    tab->m_btn_id = module_section;
    tab->m_hint_text = "";
    tab->TextItemControl()->SetText(words.c_str());

    const TABS_VECTOR& tabs = *m_tabs->GetButtonsVector();
    const Frect first = tabs.front()->GetWndRect();
    const float left = first.lt.x, share = float(tabs.size()) / float(tabs.size() + 1);
    const float step = tabs.size() > 1 ? tabs[1]->GetWndPos().x - left : first.width();
    for (CUITabButton* const each : tabs)
    {
        each->SetWndPos({left + (each->GetWndPos().x - left) * share, each->GetWndPos().y});
        each->SetWidth(each->GetWidth() * share);
    }
    tab->SetWndPos({tabs.back()->GetWndPos().x + step * share, tabs.back()->GetWndPos().y});
    tab->SetWidth(tabs.back()->GetWidth());
    m_tabs->AddItem(tab);
    UI().Focus().UnregisterFocusable(tab);
}

CUIPdaLayout* CUIPdaWnd::WholeLayout() const { return m_module_page ? nullptr : m_layout; }

void CUIPdaWnd::OpenModulePage()
{
    if (m_module_page)
        OpenTab(module_section);
}

// ---- the pages -------------------------------------------------------------------------------------------------------

CUIWindow* CUIPdaWnd::PageOf(const shared_str& section) const
{
    const std::pair<pcstr, CUIWindow*> pages[]{
        {"eptMap", pUIMapWnd},
        {"eptTasks", pUITaskWnd},
        {"eptFractionWar", pUIFactionWarWnd},
        {"eptStatistics", pUIActorInfo},
        {"eptRanking", pUIRankingWnd},
        {"eptLogs", pUILogsWnd},
        {module_section, m_module_page},
    };
    const auto found = std::ranges::find_if(pages, [&](const auto& page) { return section == page.first; });
    return found != std::end(pages) ? found->second : nullptr;
}

void CUIPdaWnd::PutPageAway(CUIWindow* const page)
{
    if (!page)
        return;
    if (m_glass->IsChild(page))
        m_glass->DetachChild(page);
    page->Show(false);
    if (page == m_module_page)
        m_layout->OnHide();
}

void CUIPdaWnd::SetActiveSubdialog(const shared_str& section)
{
    const UINarrowCanvas canvas(m_narrow);
    if (CUIPdaLayout* const layout = WholeLayout())
        layout->OpenStock(section.c_str());
    else
        ShowStockSection(section);
}

void CUIPdaWnd::OpenTab(const shared_str& section)
{
    const UINarrowCanvas canvas(m_narrow);
    SetActiveSubdialog(section);
    m_tabs->SetActiveTab(section);
}

void CUIPdaWnd::ShowStockSection(const shared_str& section)
{
    if (m_section == section && m_page && m_page->IsShown())
        return;

    // A page of the scripts takes the place of the PDA's own, by the answer or by SetActiveDialog; a section without any
    // keeps the page that was open.
    PutPageAway(m_page);
    if (CUIWindow* const own = PageOf(section))
        m_page = own;
    if (CUIWindow* const of_scripts = ui::pda().script_page(section))
        m_page = of_scripts;

    m_section = m_page ? section : shared_str{""};
    if (m_page)
    {
        ui::pda().opened(section);
        if (!m_glass->IsChild(m_page))
            m_glass->AttachChild(m_page);
        m_page->Show(true);
        if (m_page == m_module_page)
            m_layout->OnShow();
        ShowCaption();
        // A script opens a page without its tab.
        if (m_tabs->GetButtonById(section))
            m_tabs->SetActiveTab(section);
    }
    ShowGlass();
}

void CUIPdaWnd::HideStockSection()
{
    PutPageAway(m_page);
    m_page = nullptr;
    m_section = "";
}

void CUIPdaWnd::ShowCaption()
{
    if (!m_caption)
        return;
    const TABS_VECTOR& tabs = *m_tabs->GetButtonsVector();
    const auto tab = std::ranges::find(tabs, m_section, &CUITabButton::m_btn_id);
    if (tab == tabs.end())
        return;
    string256 words;
    strconcat(words, m_caption_words.c_str(), (*tab)->TextItemControl()->GetText());
    m_caption->SetText(words);
}

void CUIPdaWnd::Show_SecondTaskWnd(const bool status)
{
    if (CUIPdaLayout* const layout = WholeLayout())
    {
        if (status)
            layout->OpenKey("tasks");
        return;
    }
    if (!pUITaskWnd)
        return;
    const UINarrowCanvas canvas(m_narrow);
    if (status)
        OpenTab("eptTasks");
    pUITaskWnd->Show_TaskListWnd(status);
}

void CUIPdaWnd::Show_MapWnd(const bool status)
{
    if (CUIPdaLayout* const layout = WholeLayout())
    {
        if (status)
            layout->OpenKey("map");
        return;
    }
    const UINarrowCanvas canvas(m_narrow);
    if (status && (pUIMapWnd || pUITaskWnd))
        OpenTab(pUIMapWnd ? "eptMap" : "eptTasks");
    if (!pUIMapWnd && pUITaskWnd)
        pUITaskWnd->Show_TaskListWnd(false);
}

// ---- the window ------------------------------------------------------------------------------------------------------

void CUIPdaWnd::Show(const bool status)
{
    if (status)
        LayFor(m_on_device);
    const UINarrowCanvas canvas(m_narrow);
    inherited::Show(status);
    ui::pda().shown(status);
    if (status)
    {
        ui::pda().Expire();
        if (CUIPdaLayout* const layout = WholeLayout())
            layout->OnShow();
        else if (m_section.size())
            OpenTab(m_section);
        else
        {
            OpenTab(pUIMapWnd && !pUITaskWnd ? "eptMap" : "eptTasks");
            if (pUITaskWnd)
                pUITaskWnd->Show_TaskListWnd(true);
        }
        return;
    }

    if (CUIPdaLayout* const layout = WholeLayout())
    {
        // It brings its page back, a stock section included, when the PDA opens again.
        layout->OnHide();
        HideStockSection();
    }
    else if (m_page)
    {
        PutPageAway(m_page);
        // A page of the scripts may be gone by the next time.
        m_page = pUITaskWnd;
    }
    g_btnHint->Discard();
    g_statHint->Discard();
}

void CUIPdaWnd::Reset()
{
    const UINarrowCanvas canvas(m_narrow);
    inherited::ResetAll();
    for (CUIWindow* const page : {static_cast<CUIWindow*>(pUIMapWnd), static_cast<CUIWindow*>(pUITaskWnd),
             static_cast<CUIWindow*>(pUIFactionWarWnd), static_cast<CUIWindow*>(pUIActorInfo),
             static_cast<CUIWindow*>(pUIRankingWnd), static_cast<CUIWindow*>(pUILogsWnd)})
        if (page)
            page->ResetAll();
}

void CUIPdaWnd::SendMessage(CUIWindow* pWnd, const s16 msg, void* pData)
{
    if (msg == TAB_CHANGED)
    {
        if (pWnd == m_tabs)
            SetActiveSubdialog(m_tabs->GetActiveId());
    }
    else if (msg == BUTTON_CLICKED)
    {
        if (m_close && pWnd == m_close)
            HideDialog();
    }
    else if (m_page)
        m_page->SendMessage(pWnd, msg, pData);
}

void CUIPdaWnd::ShowDialog(const bool bDoHideIndicators)
{
    if (!ui::pda().toggle_device())
        inherited::ShowDialog(bDoHideIndicators);
}

void CUIPdaWnd::ShowOrHideDialog(const bool bDoHideIndicators)
{
    if (IsShown())
        HideDialog();
    else
        ShowDialog(bDoHideIndicators);
}

void CUIPdaWnd::HideDialog()
{
    if (!ui::pda().hide_device())
        inherited::HideDialog();
}

void CUIPdaWnd::SetOnDevice(const bool on_device)
{
    if (std::exchange(m_on_device, on_device) != on_device)
        ShowGlass();
}

void CUIPdaWnd::ShowClock()
{
    const ui::Pda& pda = ui::pda();
    if (m_date)
        m_date->SetText(pda.date->c_str());
    if (!m_clock)
        return;
    if (!m_clock_with_date)
    {
        m_clock->SetText(pda.time->c_str());
        return;
    }
    string64 words;
    xr_sprintf(words, "%s %s", pda.time->c_str(), pda.date->c_str());
    std::replace(words, words + xr_strlen(words), '.', '/');
    m_clock->SetText(words);
}

// The device in the hands loses its rows and goes dark by its own shader.
void CUIPdaWnd::ShowGlass()
{
    const ui::Pda& pda = ui::pda();
    m_dark->Show(pda.dark && !m_on_device);
    // A page of the scripts with nothing but its ground is what a jammed PDA has instead of its own.
    const auto bare = [](const CUIWindow& page) {
        const auto& inside = page.GetChildWndList();
        return inside.empty() || (inside.size() == 1 && inside.front()->GetChildWndList().empty());
    };
    const bool alone = m_page && m_page != m_module_page && m_page != PageOf(m_section) && bare(*m_page);
    m_torn->Tell(m_on_device ? 0 : int(pda.interference), alone);
}

void CUIPdaWnd::Update()
{
    const UINarrowCanvas canvas(m_narrow);
    m_binder.Show(ui::pda());
    inherited::Update();
    if (m_page && !m_glass->IsChild(m_page))
        m_page->Update();
    if (m_layout && (!m_module_page || m_page == m_module_page))
        m_layout->Update();
    if (CUIPdaPage::Closed())
        CUIPdaPage::TakeBackRows(*this);
}

void CUIPdaWnd::Draw()
{
    inherited::Draw();
    DrawHint();
    for (CUIWindow* const over : {static_cast<CUIWindow*>(m_torn), static_cast<CUIWindow*>(m_noise), static_cast<CUIWindow*>(m_dark)})
        if (over && over->IsShown())
            over->Paint();
}

void CUIPdaWnd::DrawHint()
{
    if (m_page && m_page == pUITaskWnd)
        pUITaskWnd->DrawHint();
    else if (m_page && m_page == pUIMapWnd)
        pUIMapWnd->DrawHint();
    if (m_layout)
        m_layout->DrawHint();
    if (m_hint)
        m_hint->Paint();
}

bool CUIPdaWnd::GetScreenRectUV(Fvector4& uv) const
{
    Frect glass;
    m_glass->GetAbsoluteRect(glass);
    if (glass.width() < 1.f || glass.height() < 1.f)
        return false;
    const float across = (m_narrow ? UICore::get_current_kx() : 1.f) / UI_BASE_WIDTH;
    uv.set(glass.lt.x * across, glass.lt.y / UI_BASE_HEIGHT, glass.width() * across, glass.height() / UI_BASE_HEIGHT);
    return true;
}

// ---- the input -------------------------------------------------------------------------------------------------------

bool CUIPdaWnd::NeedCursor() const
{
    if (ui::pda().dark)
        return false;
    return (m_page && m_page->IsUsingCursorRightNow()) || inherited::NeedCursor();
}

// Over a map the stick moves the cursor, until a list over it takes the focus.
bool CUIPdaWnd::PointsFreely() const
{
    if (UI().Focus().GetLocker())
        return false;
    return ShowsBareMap() || (m_page && m_page == pUITaskWnd && pUITaskWnd->PointsFreely());
}

bool CUIPdaWnd::ShowsBareMap() const { return (m_page && m_page == pUIMapWnd) || (m_layout && m_layout->ShowsMap()); }

bool CUIPdaWnd::OnMouseAction(const float x, const float y, const EUIMessages mouse_action)
{
    const ui::Pda& pda = ui::pda();
    if (pda.at_face())
    {
        // The cursor pushes the stick of the device under the thumb. Only two frames in a row make a way.
        if (mouse_action == WINDOW_MOUSE_MOVE)
        {
            const Fvector2 now{x, y};
            if (Device.dwFrame - m_cursor_frame <= 2)
                pda.push_stick(Fvector2(now).sub(m_cursor));
            m_cursor = now;
            m_cursor_frame = Device.dwFrame;
        }
        else if (mouse_action == WINDOW_LBUTTON_DOWN)
            pda.press_stick();
    }
    if (!pda.dark)
    {
        const UINarrowCanvas canvas(m_narrow);
        inherited::OnMouseAction(x, y, mouse_action);
    }
    return true; // the player goes on walking and looks at the PDA alone: StopAnyMove
}

bool CUIPdaWnd::ScrollAt(const Fvector2& at, const float by)
{
    const UINarrowCanvas canvas(m_narrow);
    return ui::pda().dark || inherited::ScrollAt(at, by);
}

// Words are being written in it: every key is a letter of theirs or their own.
bool CUIPdaWnd::IsTyping() const
{
    for (const CUIWindow* window = GetKeyboardCapturer(); window; window = window->GetKeyboardCapturer())
    {
        if (smart_cast<const CUICustomEdit*>(window) || smart_cast<const CUIMarkName*>(window))
            return true;
    }
    return false;
}

bool CUIPdaWnd::OnKeyboardAction(const int dik, const EUIMessages keyboard_action)
{
    const ui::Pda& pda = ui::pda();
    // Escape and the keys of the PDA only lower the device from the face: whoever holds it hears of it in his frame, and
    // the window stays. It has the input here, so nobody else gets these keys.
    if (keyboard_action == WINDOW_KEY_PRESSED && pda.at_face() && (pda.dark || !IsTyping()) &&
        (IsBinded(kQUIT, dik) || IsBinded(kACTIVE_JOBS, dik) || IsBinded(kMAP, dik) || IsBinded(kCONTACTS, dik)))
    {
        pda.lower();
        return true;
    }
    // A dark PDA can only be put away.
    if (pda.dark && !IsBinded(kQUIT, dik) && !IsBinded(kUI_BACK, dik, EKeyContext::UI))
        return false;
    const UINarrowCanvas canvas(m_narrow);
    return inherited::OnKeyboardAction(dik, keyboard_action);
}

bool CUIPdaWnd::OnControllerAction(const int axis, const ControllerAxisState& state, const EUIMessages controller_action)
{
    const UINarrowCanvas canvas(m_narrow);
    return !ui::pda().dark && inherited::OnControllerAction(axis, state, controller_action);
}
