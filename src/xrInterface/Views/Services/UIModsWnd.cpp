// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Services/UIModsWnd.h"

#include "xrCore/Tuning.h"
#include "xrXms/xms_core.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrInterface/Views/Services/ServiceParts.h"
#include "xrInterface/Views/Services/UIModsDialogs.h"
#include "xrInterface/Views/Services/UIModsPage.h"
#include "xrInterface/Views/Services/UIModsTags.h"
#include "xrUICore/Buttons/UICheckButton.h"
#include "xrUICore/ComboBox/UIComboBox.h"
#include "xrUICore/EditBox/UIEditBox.h"
#include "xrUICore/ProgressBar/UIProgressBar.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/XML/xrUIXmlParser.h"
#include "xrUICore/ui_focus.h"

namespace
{
constexpr pcstr mods_wnd_orders[]{"st_services_sort_load", "st_mods_sort_relevance", "st_mods_sort_rating",
    "st_mods_sort_newest", "st_mods_sort_name"};
static_assert(std::size(mods_wnd_orders) == size_t(ui::ModOrder::Count));
// for the console, by the same order
constexpr pcstr mods_wnd_order_names[]{"load", "relevance", "rating", "newest", "name"};
constexpr size_t mods_wnd_key = 64; // characters of a key of VirusTotal

struct ModsTabsData
{
    float key_size, key_aside;
    void Read(const Tuning::Section& in)
    {
        in(key_size, "key_size");
        in(key_aside, "key_aside");
    }
};
const Tuning::Table<ModsTabsData> g_mods_tabs{"engine_mods_tabs"};

xr_vector<xr_string>& mods_wnd_queue()
{
    static xr_vector<xr_string> queue;
    return queue;
}

xr_string mods_wnd_words(pcstr id) { return StringTable().translate(id).c_str(); }

// A switch is a check, or in an older layout a button that stays pressed.
CUIStatic* mods_wnd_switch(CUIXml& xml, pcstr path, CUIWindow* parent)
{
    if (xml.NavigateToNode((xr_string(path) + ":normal").c_str(), 0))
        return ServiceParts::CreateButton(xml, path, parent);
    return UIHelper::CreateCheck(xml, path, parent, false);
}

void mods_wnd_set_switch(CUIStatic* window, bool on, pcstr words)
{
    if (auto* check = dynamic_cast<CUICheckButton*>(window))
        check->SetCheck(on);
    else if (auto* button = dynamic_cast<CUIButton*>(window))
    {
        ServiceParts::SetOn(*button, on);
        button->SetText(StringTable().translate(words).c_str());
    }
}

xr_string mods_wnd_size(u64 bytes) { return bytes ? ui::SizeText(bytes) : xr_string("-"); }
} // namespace

CUIModsWnd::CUIModsWnd(ui::Mods& model) : CUIDialogWnd(CUIModsWnd::GetDebugType()), m_model(model), m_grid(model)
{
    m_bWorkInPause = true;
    StayAwake(true);
}

CUIModsWnd::~CUIModsWnd()
{
    ShowTags(false);
    if (m_prompt && m_prompt->IsShown())
        m_prompt->HideDialog();
    if (m_review && m_review->IsShown())
        m_review->HideDialog();
}

void CUIModsWnd::Queue(pcstr command)
{
    if (command && *command)
        mods_wnd_queue().emplace_back(command);
}

bool CUIModsWnd::Init()
{
    m_xml = std::make_unique<CUIXml>();
    CUIXml& xml = *m_xml;
    if (!xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_mods.xml", false))
        return false;
    if (!CUIXmlInit::InitWindow(xml, "main", 0, this, false))
        return false;

    for (const pcstr part : {"main:shade", "main:shadow", "main:frame"})
        ServiceParts::CreateSign(xml, part, this);
    UIHelper::CreateStatic(xml, "main:caption", this, false);
    m_tabs[0] = ServiceParts::CreateButton(xml, "main:tab_installed", this);
    m_tabs[1] = ServiceParts::CreateButton(xml, "main:tab_browser", this);
    m_protect = mods_wnd_switch(xml, "main:protect", this);
    m_versions = mods_wnd_switch(xml, "main:versions", this);
    m_updateAll = ServiceParts::CreateButton(xml, "main:update_all", this);
    // where the first layouts had it
    if (CUIWindow* summary = m_updateAll ? nullptr : UIHelper::CreateNormalWindow(xml, "main:summary", this, false))
        m_updateAll = ServiceParts::CreateButton(xml, "main:summary:update_all", summary);
    ServiceParts::CreateSign(xml, "main:list_back", this);

    if ((m_toolbar = UIHelper::CreateNormalWindow(xml, "main:toolbar", this, false)))
    {
        ServiceParts::CreateSign(xml, "main:toolbar:search_back", m_toolbar);
        ServiceParts::CreateSign(xml, "main:toolbar:search_icon", m_toolbar);
        m_searchHint = UIHelper::CreateStatic(xml, "main:toolbar:search_hint", m_toolbar, false);
        m_search = UIHelper::CreateEditBox(xml, "main:toolbar:search", m_toolbar, false);
        m_searchClear = ServiceParts::CreateButton(xml, "main:toolbar:search_clear", m_toolbar);
        m_stored = ServiceParts::CreateSign(xml, "main:toolbar:stored", m_toolbar);
        // the first layouts had a button that turned the orders
        if (xml.NavigateToNode("main:toolbar:sort", 0) && !xml.NavigateToNode("main:toolbar:sort:normal", 0))
        {
            m_sort = xr_new<CUIComboBox>();
            m_sort->SetAutoDelete(true);
            m_toolbar->AttachChild(m_sort);
            CUIXmlInit::InitComboBox(xml, "main:toolbar:sort", 0, m_sort);
        }
        m_tagsButton = ServiceParts::CreateButton(xml, "main:toolbar:tags_button", m_toolbar);
    }

    const bool listed = m_grid.Init(xml, this);
    m_grid.open = [this] { PressPrimary(); };
    m_listStatus = UIHelper::CreateStatic(xml, "main:list_status", this, false);
    m_page = xr_new<CUIModsPage>(m_model);
    m_page->SetAutoDelete(true);
    AttachChild(m_page);
    if (!listed || !m_page->Init(xml))
        return false;
    m_page->press = [this](CUIModsPage::Press what) { Press(size_t(what)); };
    UIHelper::CreateStatic(xml, "main:disclaimer", this, false);
    m_back = ServiceParts::CreateButton(xml, "main:back", this);

    if ((m_catalog = UIHelper::CreateNormalWindow(xml, "main:catalog", this, false)))
    {
        ServiceParts::CreateSign(xml, "main:catalog:globe", m_catalog);
        m_catalogCross = ServiceParts::CreateSign(xml, "main:catalog:cross", m_catalog);
        m_catalogText = UIHelper::CreateStatic(xml, "main:catalog:text", m_catalog, false);
        m_catalogReason = UIHelper::CreateStatic(xml, "main:catalog:reason", m_catalog, false);
        m_catalogScale = UIHelper::CreateProgressBar(xml, "main:catalog:progress", m_catalog, false);
        m_catalogRetry = ServiceParts::CreateButton(xml, "main:catalog:retry", m_catalog);
    }
    m_pane = UIHelper::CreateNormalWindow(xml, "main:pane", this, false);

    // over the grid
    m_tags = xr_new<CUIModsTags>(m_model);
    m_tags->SetAutoDelete(true);
    AttachChild(m_tags);
    const bool tags = m_tags->Init(xml);
    if (!tags)
        m_tags->Show(false);
    if (m_tagsButton)
        m_tagsButton->Show(tags);
    InitHintStrip(xml, "main:hint_strip");
    for (CUIWindow* part :
        std::initializer_list<CUIWindow*>{m_updateAll, m_searchClear, m_sort, m_tagsButton, m_catalogRetry})
        if (part)
            part->SetMessageTarget(this);

    m_prompt = std::make_unique<CUIModsPrompt>();
    m_review = std::make_unique<CUIModsReview>();
    if (!m_prompt->Init(xml) || !m_review->Init(xml))
        return false;
    m_review->onSent = [this] { OnReviewSent(); };

    AddInput({.action = kUI_TAB_PREV, .with = kUI_TAB_NEXT, .act = [this](int way) { OpenList(way > 0); },
        .can = [this] { return !m_tags->IsShown(); }});
    AddInput({.action = kUI_ACTION_1, .words = "st_mods_disable", .act = [this](int)
        {
            if (m_tags->IsShown())
                m_model.untag();
            else
                Press(size_t(CUIModsPage::Press::Toggle));
        },
        .can = [this] {
            return m_tags->IsShown() ? m_tags->Any() : m_model.page->switches && !m_model.page->loading;
        }});
    AddInput({.action = kUI_ACTION_2, .words = "st_mods_update_all", .act = [this](int) { AskUpdateAll(); },
        .can = [this] { return !m_tags->IsShown() && m_model.updates; }});

    m_binder.Bind(m_model.browser, [this](bool browser)
    {
        for (size_t i = 0; i < std::size(m_tabs); ++i)
            if (m_tabs[i])
                ServiceParts::SetOn(*m_tabs[i], browser == bool(i));
        ShowOrders();
        ShowParts();
        m_grid.ToBegin();
    });
    m_binder.Bind(m_model.catalog, [this](ui::CatalogState) { ShowParts(); });
    m_binder.Bind(m_model.trouble, [this](const xr_string&) { ShowParts(); });
    m_binder.Watch(m_model.mods, [this] { ShowParts(); });
    m_binder.Bind(m_model.query, [this](const xr_string& words)
    {
        if (m_search && words != m_search->GetText())
            m_search->SetText(words.c_str());
        m_words = words;
        if (m_searchClear)
            m_searchClear->Show(!words.empty());
    });
    m_binder.Bind(m_model.order, [this](ui::ModOrder order)
    {
        if (m_sort)
            m_sort->SetItemToken(int(order));
    });
    m_binder.Watch(m_model.tags, [this]
    {
        if (m_tags->IsShown())
            m_tags->Fill();
        ShowTagsWord();
    });
    m_binder.Bind(m_model.protection, [this](bool) { ShowModes(); });
    m_binder.Bind(m_model.any_version, [this](bool) { ShowModes(); });
    m_binder.Bind(m_model.updates, [this](u32 count)
    {
        if (m_updateAll)
            m_updateAll->Show(count != 0);
    });
    m_page->Bind(m_binder);
    m_binder.Bind(m_model.page, [this](const ui::ModPage&) { ShowActWords(); });
    return true;
}

void CUIModsWnd::Show(bool status)
{
    inherited::Show(status);
    ShowTags(false);
    if (!status)
        return;
    m_model.open();
    m_binder.Show(m_model);
    m_page->Follow();
    m_grid.Reveal(m_model.page->id);
}

void CUIModsWnd::Update()
{
    inherited::Update();

    // the console's commands wait for a window that draws; "wait <ms>" holds the rest, the menu's pause or not
    xr_vector<xr_string>& queue = mods_wnd_queue();
    while (!queue.empty() && Device.dwTimeContinual >= m_queueResume)
    {
        const xr_string command = queue.front();
        queue.erase(queue.begin());
        RunCommand(command);
        // the next one sees what this one did
        m_binder.Show(m_model);
    }

    if (m_search && m_words != m_search->GetText())
    {
        m_words = m_search->GetText();
        m_model.search(m_words);
        m_grid.ToBegin();
    }
    if (m_searchHint)
        m_searchHint->Show(m_words.empty() && !(m_search && m_search->IsInputFocused()));
    m_binder.Show(m_model);
    m_page->Follow();
    m_grid.Follow();
    if (m_catalogScale && m_catalogScale->IsShown())
        ServiceParts::RunScale(*m_catalogScale);
    if (m_signs != UIPadGlyph::InUse())
        Stale();
    if (m_model.restart)
        AskRestart();
}

void CUIModsWnd::Draw()
{
    inherited::Draw();
    m_signs = UIPadGlyph::InUse();
    if (!m_signs || !m_tabs[0] || !m_tabs[1])
        return;
    const float size = g_mods_tabs->key_size;
    const float aside = size * g_mods_tabs->key_aside * UI().get_current_kx();
    Frect first, last;
    m_tabs[0]->GetAbsoluteRect(first);
    m_tabs[1]->GetAbsoluteRect(last);
    UIPadGlyph::Draw(GetActionDik(kUI_TAB_PREV, 2), {first.lt.x - aside, (first.lt.y + first.rb.y) * 0.5f}, size);
    UIPadGlyph::Draw(GetActionDik(kUI_TAB_NEXT, 2), {last.rb.x + aside, (last.lt.y + last.rb.y) * 0.5f}, size);
}

CUIWindow* CUIModsWnd::PadEntry()
{
    if (m_catalog && m_catalog->IsShown())
        return m_catalogRetry;
    return m_grid.Entry();
}

pcstr CUIModsWnd::BackWords() const
{
    return m_tags && m_tags->IsShown() ? "st_update_major_close" : inherited::BackWords();
}

// ---- what is shown ----------------------------------------------------------------------------------

void CUIModsWnd::OpenList(bool browser)
{
    ShowTags(false);
    if (m_model.browser == browser)
        return;
    m_model.browse(browser);
    // with a gamepad the keyboard opens when the field is chosen
    if (m_search)
        m_search->CaptureFocus(browser && !UIPadGlyph::InUse());
}

void CUIModsWnd::ShowTags(bool shown)
{
    if (!m_tags || m_tags->IsShown() == shown)
        return;
    if (shown)
        m_tags->Fill();
    m_tags->Show(shown);
    ShowActWords();
}

void CUIModsWnd::ShowActWords()
{
    SetPadHint(kUI_ACTION_1, m_tags->IsShown() ? "st_services_untag" :
        m_model.page->enabled ? "st_mods_disable" : "st_mods_enable");
}

void CUIModsWnd::ShowParts()
{
    using ui::CatalogState;
    const CatalogState state = m_model.catalog;
    const bool missing = m_model.browser && (state == CatalogState::Missing || state == CatalogState::Loading);
    const bool instead = missing && m_catalog;
    if (m_catalog)
    {
        const bool lost = state == CatalogState::Missing;
        m_catalog->Show(instead);
        if (m_catalogCross)
            m_catalogCross->Show(lost);
        if (m_catalogText)
            m_catalogText->Show(lost);
        if (m_catalogReason)
        {
            m_catalogReason->Show(lost);
            m_catalogReason->SetText(m_model.trouble->c_str());
        }
        if (m_catalogScale)
            m_catalogScale->Show(!lost);
        if (m_catalogRetry)
            m_catalogRetry->Show(lost);
    }
    for (CUIWindow* part : {m_pane, m_toolbar})
        if (part)
            part->Show(!instead);
    m_grid.Show(!instead);
    if (m_stored)
        m_stored->Show(m_model.browser && state == CatalogState::Stored);
    if (!m_listStatus)
        return;
    pcstr said = nullptr;
    if (missing)
        said = state == CatalogState::Missing ? "st_services_no_net" : "st_mods_catalog_loading";
    else if (m_model.mods.Empty())
        said = m_model.filtered ? "st_mods_empty_search" : m_model.browser ? "st_mods_empty_catalog" : "st_mods_empty";
    m_listStatus->Show(said && !instead);
    if (said)
        ServiceParts::SetWords(m_listStatus, said);
}

void CUIModsWnd::ShowModes()
{
    mods_wnd_set_switch(m_protect, m_model.protection,
        m_model.protection ? "st_mods_protect_on" : "st_mods_protect_off");
    mods_wnd_set_switch(m_versions, m_model.any_version,
        m_model.any_version ? "st_mods_versions_on" : "st_mods_versions_off");
}

void CUIModsWnd::ShowOrders()
{
    if (!m_sort)
        return;
    using ui::ModOrder;
    m_sort->ClearList();
    // the order they are loaded in is that of the disk, and how well the words fit is asked of a catalog
    for (const ModOrder order :
        {ModOrder::Load, ModOrder::Relevance, ModOrder::Rating, ModOrder::Newest, ModOrder::Name})
        if (order != (m_model.browser ? ModOrder::Load : ModOrder::Relevance) &&
            (m_model.browser || order != ModOrder::Newest))
            m_sort->AddItem_(mods_wnd_words(mods_wnd_orders[size_t(order)]).c_str(), int(order));
    m_sort->SetItemToken(int(m_model.order.Get()));
}

void CUIModsWnd::ShowTagsWord()
{
    if (!m_tagsButton)
        return;
    xr_string words;
    u32 more = 0;
    for (const auto& row : m_model.tags.Rows())
        if (row.value.on && !words.empty())
            ++more;
        else if (row.value.on)
            words = row.value.name;
    if (more)
    {
        string32 count;
        xr_sprintf(count, " +%u", more);
        words += count;
    }
    ServiceParts::SetOn(*m_tagsButton, !words.empty());
    m_tagsButton->SetText(words.empty() ? mods_wnd_words("st_services_tags").c_str() : words.c_str());
}

// ---- what is pressed ----------------------------------------------------------------------------------

void CUIModsWnd::SendMessage(CUIWindow* window, s16 message, void* data)
{
    if (window && message == BUTTON_CLICKED)
    {
        if (window == m_tabs[0] || window == m_tabs[1])
            OpenList(window == m_tabs[1]);
        else if (window == m_protect)
        {
            // it is switched by the answer
            ShowModes();
            AskProtection();
        }
        else if (window == m_versions)
        {
            ShowModes();
            m_model.take_any_version(!m_model.any_version);
        }
        else if (window == m_updateAll)
            AskUpdateAll();
        else if (window == m_searchClear)
            m_search->SetText("");
        else if (window == m_tagsButton)
        {
            ShowTags(!m_tags->IsShown());
            ShowTagsWord();
        }
        else if (window == m_catalogRetry)
            m_model.refresh();
        else if (window == m_back)
        {
            HideDialog();
            return;
        }
    }
    else if (window == m_sort && message == LIST_ITEM_SELECT)
    {
        m_model.sort(ui::ModOrder(m_sort->CurrentID()));
        m_grid.ToBegin();
        return;
    }
    inherited::SendMessage(window, message, data);
}

bool CUIModsWnd::OnMouseAction(float x, float y, EUIMessages mouse_action)
{
    // a click past the open list closes it and does nothing more
    if (m_tags && m_tags->IsShown() && mouse_action == WINDOW_LBUTTON_DOWN)
    {
        const Fvector2 cursor = GetUICursor().GetCursorPosition();
        Frect list;
        m_tags->GetAbsoluteRect(list);
        if (!list.in(cursor.x, cursor.y))
        {
            ShowTags(false);
            return true;
        }
    }
    return inherited::OnMouseAction(x, y, mouse_action);
}

bool CUIModsWnd::OnKeyboardAction(int dik, EUIMessages keyboardAction)
{
    // an open drop-down has the keys
    if (keyboardAction == WINDOW_KEY_PRESSED && !CUIComboBox::AnyOpen())
    {
        if (IsBinded(kQUIT, dik))
        {
            if (m_tags->IsShown())
                ShowTags(false);
            else
                HideDialog();
            return true;
        }
        // the gamepad steps by its focus, and the field of the search needs the letters and the arrows itself
        const bool typing = m_search && m_search->IsInputFocused();
        if (dik < XR_CONTROLLER_BUTTON_INVALID && !m_tags->IsShown() && (!typing || dik == SDL_SCANCODE_UP || dik == SDL_SCANCODE_DOWN))
            switch (GetBindedAction(dik, EKeyContext::UI))
            {
            case kUI_MOVE_LEFT: m_grid.Step(-1, 0); return true;
            case kUI_MOVE_RIGHT: m_grid.Step(1, 0); return true;
            case kUI_MOVE_UP: m_grid.Step(0, -1); return true;
            case kUI_MOVE_DOWN: m_grid.Step(0, 1); return true;
            default: break;
            }
    }
    return inherited::OnKeyboardAction(dik, keyboardAction);
}

// The chosen mod was pressed again: what its page offers first, or the page itself.
void CUIModsWnd::PressPrimary()
{
    const ui::ModPage& page = m_model.page;
    if (page.ready && page.act != ui::ModAct::None && page.act != ui::ModAct::Stop)
        Press(size_t(CUIModsPage::Press::Primary));
    else if (UI().Focus().Stepping())
        if (CUIWindow* entry = m_page->Entry())
            UI().Focus().SetFocused(entry);
}

void CUIModsWnd::Press(size_t what)
{
    using enum CUIModsPage::Press;
    // a copy: the page may change under the command
    const xr_string id = m_model.page->id;
    if (id.empty())
        return;
    switch (CUIModsPage::Press(what))
    {
    case Primary:
        switch (m_model.page->act)
        {
        case ui::ModAct::Keep: m_model.keep(id); break;
        case ui::ModAct::None:
        case ui::ModAct::Stop: break;
        default:
            // every download is asked for with the disclaimer first (MOD_CATALOG 14)
            if (m_model.page->installed)
                AskUpdate(id);
            else
                AskInstall(id);
            break;
        }
        break;
    case Stop: m_model.stop(id); break;
    case Toggle:
        if (m_model.page->switches)
            m_model.enable(id, !m_model.page->enabled);
        break;
    case Remove: AskRemove(id); break;
    case Report: m_model.report(id); break;
    case Check:
        if (m_model.has_key())
            m_model.check(id);
        else
            AskKey(id);
        break;
    case Review: m_review->Open(id, m_model.page->name); break;
    default: break;
    }
}

// ---- what is asked ------------------------------------------------------------------------------------

void CUIModsWnd::AskInstall(const xr_string& id)
{
    const ui::ModOffer offer = m_model.offer(id);
    CUIModsPrompt::Question question;
    question.caption = StringTable().Format("st_mods_install_caption", offer.name.c_str());
    question.said = StringTable().Format("st_mods_install_text", offer.version.c_str(),
        mods_wnd_size(offer.bytes).c_str());
    question.text = mods_wnd_words("st_mods_disclaimer");
    question.accept = mods_wnd_words("st_mods_install");
    question.offers = {offer};
    question.onAccept = [this, id, caption = question.caption]() -> pcstr
    {
        const pcstr refused = m_model.install(id);
        if (!refused)
            return nullptr;
        CUIModsPrompt::Question answer;
        answer.caption = caption;
        answer.text = StringTable().Format("st_mods_install_refused", mods_wnd_words(refused).c_str());
        m_prompt->Ask(std::move(answer));
        m_prompt->SetWindowName("install_refused");
        return nullptr;
    };
    m_prompt->Ask(std::move(question));
    m_prompt->SetWindowName(("install:" + id).c_str());
}

void CUIModsWnd::AskUpdate(const xr_string& id)
{
    const ui::ModOffer offer = m_model.offer(id);
    CUIModsPrompt::Question question;
    question.caption = StringTable().Format("st_mods_update_caption", offer.name.c_str());
    question.said = StringTable().Format("st_mods_update_text", offer.version.c_str(),
        mods_wnd_size(offer.bytes).c_str());
    question.text = mods_wnd_words("st_mods_disclaimer");
    question.accept = mods_wnd_words(CUIModsPage::Words(m_model.page->act));
    question.offers = {offer};
    question.sign = ui::ModSign::Update;
    question.onAccept = [this, id]() -> pcstr { return m_model.update(id); };
    m_prompt->Ask(std::move(question));
    m_prompt->SetWindowName(("update:" + id).c_str());
}

void CUIModsWnd::AskUpdateAll()
{
    CUIModsPrompt::Question question;
    question.offers = m_model.offers();
    if (question.offers.empty())
        return;
    question.caption = StringTable().Format("st_mods_update_all_caption", static_cast<u32>(question.offers.size()));
    question.text = mods_wnd_words("st_mods_disclaimer");
    question.accept = mods_wnd_words("st_mods_update_all");
    question.sign = ui::ModSign::Update;
    question.onAccept = [this]() -> pcstr { return m_model.update_all(); };
    m_prompt->Ask(std::move(question));
    m_prompt->SetWindowName("update_all");
}

void CUIModsWnd::AskRemove(const xr_string& id)
{
    ui::ModOffer offer = m_model.offer(id);
    CUIModsPrompt::Question question;
    question.caption = StringTable().Format("st_mods_remove_caption", offer.name.c_str());
    question.said = StringTable().Format("st_mods_remove_text", id.c_str());
    question.accept = mods_wnd_words("st_mods_remove");
    question.note = "modules/" + id;
    question.sign = ui::ModSign::Removal;
    // nothing of it is to be loaded
    offer.version.clear();
    offer.bytes = 0;
    offer.network = false;
    offer.doubt.clear();
    question.offers = {std::move(offer)};
    question.onAccept = [this, id]() -> pcstr { return m_model.remove(id); };
    m_prompt->Ask(std::move(question));
    m_prompt->SetWindowName(("remove:" + id).c_str());
}

void CUIModsWnd::AskProtection()
{
    CUIModsPrompt::Question question;
    const bool on = m_model.protection;
    if (m_model.protection_locked)
    {
        question.caption = mods_wnd_words("st_mods_protect_caption");
        question.text = mods_wnd_words("st_mods_protect_locked");
    }
    else
    {
        question.caption = mods_wnd_words(on ? "st_mods_protect_off_caption" : "st_mods_protect_on_caption");
        question.text = mods_wnd_words(on ? "st_mods_protect_off_text" : "st_mods_protect_on_text");
        question.accept = mods_wnd_words(on ? "st_mods_turn_off" : "st_mods_turn_on");
        question.enterAccepts = !on;
        question.onAccept = [this, on]() -> pcstr { return m_model.protect(!on); };
    }
    m_prompt->Ask(std::move(question));
    m_prompt->SetWindowName(on ? "protect_off" : "protect_on");
}

void CUIModsWnd::AskKey(const xr_string& id)
{
    CUIModsPrompt::Question question;
    question.caption = mods_wnd_words("st_mods_vt_key_caption");
    question.said = mods_wnd_words("st_mods_vt_key_text");
    question.accept = mods_wnd_words("st_mods_save");
    question.enterAccepts = true;
    question.input = true;
    question.inputLength = mods_wnd_key;
    question.onAccept = [this, id]() -> pcstr
    {
        if (const pcstr wrong = m_model.set_key(m_prompt->Input()))
            return wrong;
        m_model.check(id);
        return nullptr;
    };
    m_prompt->Ask(std::move(question));
    m_prompt->SetWindowName(("vt_key:" + id).c_str());
}

void CUIModsWnd::AskRestart()
{
    // only from this window and only when it has the input: a box opened under another
    // dialog would answer to nobody
    if (!IsShown() || !GetHolder() || GetHolder()->TopInputReceiver() != this)
        return;
    m_model.start_later();
    CUIModsPrompt::Question question;
    question.caption = mods_wnd_words("st_mods_restart_caption");
    question.text = mods_wnd_words("st_mods_restart_prompt");
    question.accept = mods_wnd_words("st_mods_restart");
    question.cancel = mods_wnd_words("st_mods_later");
    question.onAccept = [this]() -> pcstr { return m_model.start_again(); };
    m_prompt->Ask(std::move(question));
    m_prompt->SetWindowName("restart");
}

void CUIModsWnd::OnReviewSent()
{
    CUIModsPrompt::Question question;
    question.caption = mods_wnd_words("st_mods_review_sent_caption");
    question.text = mods_wnd_words("st_mods_review_sent");
    m_prompt->Ask(std::move(question));
    m_prompt->SetWindowName("review_sent");
}

// ---- the console ------------------------------------------------------------------------------------

void CUIModsWnd::RunCommand(const xr_string& command)
{
    const size_t space = command.find(' ');
    const xr_string verb = command.substr(0, space);
    const xr_string rest = space == xr_string::npos ? xr_string() : command.substr(space + 1);
    if (verb == "view")
        OpenList(rest == "browser");
    else if (verb == "search" || verb == "clear")
    {
        m_words = verb == "clear" ? xr_string() : rest;
        if (m_search)
        {
            m_search->SetText(m_words.c_str());
            m_words = m_search->GetText();
        }
        m_model.search(m_words);
    }
    else if (verb == "sort")
    {
        for (size_t order = 0; order < std::size(mods_wnd_order_names); ++order)
            if (rest == mods_wnd_order_names[order])
                m_model.sort(ui::ModOrder(order));
    }
    else if (verb == "tag")
    {
        if (m_model.tags.Find(rest))
            m_model.tag(rest);
    }
    else if (verb == "select")
    {
        m_model.choose(rest);
        m_grid.Reveal(rest);
    }
    else if (verb == "press")
        PressByName(rest);
    else if (verb == "answer" && m_prompt->IsShown())
        m_prompt->Answer(rest == "yes");
    else if (verb == "key" && m_prompt->IsShown())
        m_prompt->SetInput(rest.c_str());
    else if (verb == "review" && m_review->IsShown())
    {
        const size_t split = rest.find(' ');
        m_review->Fill(static_cast<u32>(atoi(rest.substr(0, split).c_str())),
            split == xr_string::npos ? "" : rest.c_str() + split + 1);
    }
    else if (verb == "send" && m_review->IsShown())
        m_review->Send();
    else if (verb == "state")
        LogState();
    else if (verb == "wait")
        m_queueResume = Device.dwTimeContinual + static_cast<u32>(std::max(0, atoi(rest.c_str())));
    else if (verb == "mark")
        Msg("* [mods-ui] mark %s", rest.c_str());
    else
        Msg("* [mods-ui] commands: view installed|browser, search <words>, clear, "
            "sort load|relevance|rating|newest|name, tag <tag>, select <id>, "
            "press primary|toggle|remove|vt_check|vt_report|review|stop|update_all|protect|versions|tags|"
            "installed|browser|back, answer yes|no, key <text>, review <stars> <text>, send, state, wait <ms>, "
            "mark <text>");
}

// What a click does, where a click would do it.
void CUIModsWnd::PressByName(const xr_string& name)
{
    m_page->Follow();
    const std::pair<pcstr, CUIWindow*> buttons[]{
        {"primary", m_page->Button(CUIModsPage::Press::Primary)},
        {"stop", m_page->Button(CUIModsPage::Press::Stop)},
        {"toggle", m_page->Button(CUIModsPage::Press::Toggle)},
        {"remove", m_page->Button(CUIModsPage::Press::Remove)},
        {"vt_report", m_page->Button(CUIModsPage::Press::Report)},
        {"vt_check", m_page->Button(CUIModsPage::Press::Check)},
        {"review", m_page->Button(CUIModsPage::Press::Review)},
        {"update_all", m_updateAll},
        {"protect", m_protect},
        {"versions", m_versions},
        {"tags", m_tagsButton},
        {"installed", m_tabs[0]},
        {"browser", m_tabs[1]},
        {"back", m_back}
    };
    if (name == "back" && !m_back)
        HideDialog();
    for (const auto& [called, button] : buttons)
        if (name == called && button && button->IsEnabled() && button->IsShown())
        {
            button->GetMessageTarget()->SendMessage(button, BUTTON_CLICKED, nullptr);
            return;
        }
}

void CUIModsWnd::LogState() const
{
    const auto badge = [](ui::ModSign sign) -> pcstr
    {
        using ui::ModSign;
        switch (sign)
        {
        case ModSign::Official: return "st_mods_badge_official";
        case ModSign::Installed: return "st_mods_badge_installed";
        case ModSign::Update: return "st_mods_badge_update";
        case ModSign::Loading: return "st_mods_badge_working";
        case ModSign::Restart: return "st_mods_badge_restart";
        case ModSign::Removal: return "st_mods_badge_removal";
        case ModSign::Off:
        case ModSign::Unfit: return "st_mods_badge_off";
        case ModSign::Blocked: return "st_mods_badge_blocked";
        case ModSign::Refused: return "st_mods_badge_refused";
        case ModSign::Failed: return "st_mods_badge_failed";
        default: return nullptr;
        }
    };
    xr_string tags;
    for (const auto& row : m_model.tags.Rows())
        if (row.value.on)
            tags += (tags.empty() ? "" : ",") + row.value.id;
    Msg("* [mods-ui] view %s, %zu item(s), sort %s, query \"%s\", tags %s, catalog %u, list \"%s\"",
        m_model.browser ? "browser" : "installed", m_model.mods.Size(),
        mods_wnd_order_names[size_t(m_model.order.Get())], m_model.query->c_str(), tags.empty() ? "-" : tags.c_str(),
        static_cast<u32>(m_model.catalog.Get()),
        m_listStatus && m_listStatus->IsShown() ? m_listStatus->GetText() : "");
    const ui::ModPage& page = m_model.page;
    for (const auto& row : m_model.mods.Rows())
    {
        const ui::ModView& mod = row.value;
        const pcstr said = badge(mod.sign);
        string32 rating{"-"};
        if (mod.rating)
            xr_sprintf(rating, "%.1f", static_cast<float>(mod.rating) / 100.f);
        Msg("* [mods-ui] row %s \"%s\" badge=%s rating=%s thumbnail=%s%s", mod.id.c_str(), mod.name.c_str(),
            said ? StringTable().translate(said).c_str() : "-", rating, mod.picture.empty() ? "no" : "yes",
            mod.id == page.id ? " selected" : "");
    }
    if (page.id.empty())
        Msg("* [mods-ui] card none: hint %s, %u other part(s) shown", m_page->IsShown() ? "hidden" : "shown", 0u);
    else
    {
        string128 rating;
        if (!page.listed)
            xr_strcpy(rating, StringTable().translate("st_mods_rating_unlisted").c_str());
        else if (!page.votes)
            xr_strcpy(rating, StringTable().translate("st_mods_rating_none").c_str());
        else
            xr_strcpy(rating,
                StringTable().Format("st_mods_rating", static_cast<float>(page.rating) / 100.f, page.votes).c_str());
        const CUIWindow* review = m_page->Button(CUIModsPage::Press::Review);
        Msg("* [mods-ui] card %s: status \"%s\", primary \"%s\"%s, vt \"%s\", rating \"%s\", reviews %zu, "
            "review button %s",
            page.id.c_str(), page.status.c_str(), mods_wnd_words(CUIModsPage::Words(page.act)).c_str(),
            page.ready ? "" : " (off)", page.verdict.empty() ? "-" : page.verdict.c_str(), rating,
            m_model.reviews.Size(),
            review ? "on" : page.listed ? "off" : "none");
        xr_string links;
        for (size_t kind = 0; kind < std::size(page.links); ++kind)
            if (!page.links[kind].empty())
                links += xr_string(links.empty() ? "" : " ") + XMS::LinkKey(XMS::LinkKind(kind)) + "=" +
                    page.links[kind];
        Msg("* [mods-ui] card %s: network %s, links %s", page.id.c_str(), page.network ? "yes" : "no",
            links.empty() ? "-" : links.c_str());
    }
    if (m_prompt->IsShown())
        Msg("* [mods-ui] prompt %s \"%s\"", m_prompt->WindowName().c_str(), m_prompt->Caption().c_str());
    if (m_review->IsShown())
        Msg("* [mods-ui] review dialog for %s", m_review->ModuleId().c_str());
}

xr_string ModsDisplayText(const xr_string& text) { return ui::ModText(text); }
