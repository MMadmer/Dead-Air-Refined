// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Services/UIModsPage.h"
#include "xrInterface/Model/ItemDetails.h"

#include "xrCore/Tuning.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Buttons/UIButton.h"
#include "xrUICore/ProgressBar/UIProgressBar.h"
#include "xrUICore/ScrollView/UIScrollView.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
// The names of the services, in the order of XMS::LinkKind: they are the same in every language.
constexpr pcstr mods_page_links[]{"AP-PRO", "ModDB", "GitHub", "Telegram", "Discord", "Boosty", "Patreon"};
static_assert(std::size(mods_page_links) == ui::ModPage::Links);

struct ModsPageData
{
    float line_gap, block_gap, link_gap, link_padding, stars_down, button_gap;
    shared_str good, news, warn, bad, plain;
    void Read(const Tuning::Section& in)
    {
        in(line_gap, "line_gap");
        in(block_gap, "block_gap");
        in(link_gap, "link_gap");
        in(link_padding, "link_padding");
        in(stars_down, "stars_down");
        in(button_gap, "button_gap");
        in(good, "good");
        in(news, "news");
        in(warn, "warn");
        in(bad, "bad");
        in(plain, "plain");
    }
};
const Tuning::Table<ModsPageData> g_mods_page{"engine_mods_page"};

u32 mods_page_tone(ui::ModTone tone)
{
    switch (tone)
    {
    case ui::ModTone::Good: return ServiceParts::Color(g_mods_page->good.c_str());
    case ui::ModTone::News: return ServiceParts::Color(g_mods_page->news.c_str());
    case ui::ModTone::Warn: return ServiceParts::Color(g_mods_page->warn.c_str());
    case ui::ModTone::Bad: return ServiceParts::Color(g_mods_page->bad.c_str());
    default: return ServiceParts::Color(g_mods_page->plain.c_str());
    }
}
} // namespace

pcstr CUIModsPage::Words(ui::ModAct act)
{
    switch (act)
    {
    case ui::ModAct::Install: return "st_mods_install";
    case ui::ModAct::Update: return "st_mods_update";
    case ui::ModAct::Retry: return "st_mods_retry";
    case ui::ModAct::Keep: return "st_mods_keep";
    case ui::ModAct::Stop: return "st_mods_cancel";
    default: return "";
    }
}

bool CUIModsPage::Init(CUIXml& xml)
{
    if (!xml.NavigateToNode("main:details", 0))
        return false;
    m_xml = &xml;
    CUIXmlInit::InitWindow(xml, "main:details", 0, this);
    m_gap = xml.ReadAttribFlt("main:details", 0, "gap", g_mods_page->line_gap);
    m_block = xml.ReadAttribFlt("main:details", 0, "block", g_mods_page->block_gap);

    const auto words = [&](pcstr path) { return UIHelper::CreateStatic(xml, path, this, false); };
    m_thumb = words("main:details:thumb");
    m_initial = words("main:details:initial");
    ServiceParts::CreateSign(xml, "main:details:scan", this);
    m_name = words("main:details:name");
    m_author = words("main:details:author");
    m_version = words("main:details:version");
    m_newsSign = ServiceParts::CreateSign(xml, "main:details:news_sign", this);
    m_news = words("main:details:news");
    m_status = words("main:details:status");
    m_verdict = words("main:details:vt");
    m_mode = words("main:details:mode");
    m_tags = words("main:details:tags");
    m_network = words("main:details:network");
    if (m_author)
        m_author->SetEllipsis(true);
    m_stars.Init(xml, "main:details:star", this);
    m_rating = words("main:details:rating");
    m_votes = words("main:details:votes");
    m_load = UIHelper::CreateProgressBar(xml, "main:details:progress", this, false);

    static constexpr pcstr buttons[]{"primary", "stop", "toggle", "remove", "vt_report", "vt_check"};
    float right = 0.f;
    for (size_t i = 0; i < std::size(buttons); ++i)
        m_buttons[i] = ServiceParts::CreateButton(xml, (xr_string("main:details:") + buttons[i]).c_str(), this);
    for (const Press part : {Press::Primary, Press::Toggle, Press::Remove})
        if (const CUIButton* button = m_buttons[size_t(part)])
        {
            m_left = m_left ? std::min(m_left, button->GetWndPos().x) : button->GetWndPos().x;
            right = std::max(right, button->GetWndPos().x + button->GetWidth());
        }
    m_width = right - m_left;
    if (m_buttons[size_t(Press::Report)])
        m_shield = ServiceParts::CreateSign(xml, "main:details:vt_report:shield", m_buttons[size_t(Press::Report)]);

    m_linkGap = xml.ReadAttribFlt("main:details:link", 0, "gap", g_mods_page->link_gap);
    const float padding = xml.ReadAttribFlt("main:details:link", 0, "padding", g_mods_page->link_padding);
    for (size_t kind = 0; kind < ui::ModPage::Links; ++kind)
        if (CUIButton* link = m_links[kind] = ServiceParts::CreateButton(xml, "main:details:link", this))
        {
            link->SetText(mods_page_links[kind]);
            link->SetWidth(ServiceParts::WordsWidth(*link, mods_page_links[kind]) + padding * 2.f);
        }

    m_rule = UIHelper::CreateNormalWindow(xml, "main:details:body_rule", this, false);
    m_body = UIHelper::CreateScrollView(xml, "main:details:body", this, false);

    if (m_name)
        m_top = m_name->GetWndPos().y;
    if (m_thumb)
        m_pictureBottom = m_thumb->GetWndPos().y + m_thumb->GetHeight();
    return true;
}

void CUIModsPage::Bind(ui::Binder& binder)
{
    binder.Bind(m_model.page, [this](const ui::ModPage& page) { ShowPage(page); });
    binder.Watch(m_model.reviews, [this] { m_bodyDirty = true; });
    binder.Bind(m_model.reviews_note, [this](const xr_string&) { m_bodyDirty = true; });
}

void CUIModsPage::Follow()
{
    if (std::exchange(m_layDirty, false))
        Lay();
    if (std::exchange(m_bodyDirty, false))
        ShowBody();
}

CUIWindow* CUIModsPage::Entry() const
{
    for (CUIButton* button : m_buttons)
        if (button && button->IsShown() && button->IsEnabled())
            return button;
    return nullptr;
}

CUIWindow* CUIModsPage::Button(Press what) const { return m_buttons[size_t(what)]; }

void CUIModsPage::SendMessage(CUIWindow* window, s16 message, void* data)
{
    if (message == BUTTON_CLICKED && window)
    {
        for (size_t i = 0; i < std::size(m_buttons); ++i)
            if (m_buttons[i] == window)
            {
                press(Press(i));
                return;
            }
        for (size_t kind = 0; kind < std::size(m_links); ++kind)
            if (m_links[kind] == window)
            {
                m_model.follow_link(m_model.page->id, kind);
                return;
            }
    }
    inherited::SendMessage(window, message, data);
}

// The wheel, and the stick of a gamepad that stands on a button, turn what is written below.
bool CUIModsPage::OnMouseAction(float x, float y, EUIMessages mouse_action)
{
    if (inherited::OnMouseAction(x, y, mouse_action))
        return true;
    if (!m_body || (mouse_action != WINDOW_MOUSE_WHEEL_UP && mouse_action != WINDOW_MOUSE_WHEEL_DOWN))
        return false;
    return m_body->OnMouseAction(x - m_body->GetWndPos().x, y - m_body->GetWndPos().y, mouse_action);
}

bool CUIModsPage::ScrollAt(const Fvector2& at, const float by)
{
    return inherited::ScrollAt(at, by) || (m_body && m_body->ScrollAt({}, by));
}

void CUIModsPage::ShowPage(const ui::ModPage& page)
{
    Show(!page.id.empty());
    if (page.id.empty())
    {
        m_shown.clear();
        return;
    }
    m_layDirty = true;
    const auto say = [](CUIStatic* line, const xr_string& words, bool shown = true)
    {
        if (!line)
            return;
        line->SetText(words.c_str());
        line->Show(shown && !words.empty());
    };

    if (m_shown != page.id || m_picture != page.picture)
    {
        m_picture = page.picture;
        ServiceParts::SetPicture(m_thumb, m_initial, page.picture, page.name);
    }
    say(m_name, page.name);
    say(m_author, page.author);
    say(m_version, page.version);
    say(m_news, page.news);
    if (m_newsSign)
        m_newsSign->Show(!page.news.empty());
    say(m_mode, page.mode);
    say(m_tags, page.tags);
    if (m_network)
        m_network->Show(page.network);
    // what is well shows itself; the words are for what is wrong and for what is on its way
    say(m_status, page.status, page.loading || page.tone == ui::ModTone::Warn || page.tone == ui::ModTone::Bad);
    if (m_status)
        m_status->SetTextColor(mods_page_tone(page.tone));
    say(m_verdict, page.verdict, page.checking || page.shield == ui::ModTone::Warn || page.shield == ui::ModTone::Bad);
    if (m_verdict)
        m_verdict->SetTextColor(mods_page_tone(page.shield));

    m_stars.Show(page.listed && page.votes);
    m_stars.Set(static_cast<float>(page.rating) / 100.f);
    if (m_rating)
    {
        m_rating->Show(page.listed && page.votes);
        if (page.votes)
            m_rating->SetText(ui::decimal(static_cast<float>(page.rating) / 100.f, 1).c_str());
    }
    say(m_votes, page.votes ? StringTable().Format("st_services_votes", page.votes) :
                              xr_string(StringTable().translate("st_mods_rating_none").c_str()), page.listed);

    const auto button = [this](Press part, bool shown, bool enabled = true, pcstr words = nullptr)
    {
        CUIButton* it = m_buttons[size_t(part)];
        if (!it)
            return;
        it->Show(shown);
        it->Enable(shown && enabled);
        if (words)
            it->SetText(StringTable().translate(words).c_str());
    };
    using ui::ModAct;
    const bool main = page.act != ModAct::None && page.act != ModAct::Stop &&
        (page.ready || page.act == ModAct::Install);
    button(Press::Primary, main, page.ready, Words(page.act));
    button(Press::Stop, page.loading);
    button(Press::Toggle, page.switches && !page.loading, true, page.enabled ? "st_mods_disable" : "st_mods_enable");
    button(Press::Remove, page.removes);
    button(Press::Report, page.listed);
    button(Press::Check, page.listed, !page.checking);
    if (m_shield)
        ServiceParts::SetSign(*m_shield, SUIShapeStyle::Kind::Shield, mods_page_tone(page.shield));
    if (m_load)
    {
        m_load->Show(page.loading);
        m_load->ForceSetProgressPos(static_cast<float>(page.load.percent));
    }
    for (size_t kind = 0; kind < std::size(m_links); ++kind)
        if (m_links[kind])
            m_links[kind]->Show(!page.links[kind].empty());

    if (std::exchange(m_shown, page.id) != page.id)
        m_bodyDirty = true;
}

// The words stand beside the picture as they come; the rest follows them down to what is written of the mod.
void CUIModsPage::Lay()
{
    const float words = ServiceParts::Flow(
        {m_name, m_author, m_tags, m_version, m_status, m_verdict, m_mode, m_network}, m_top, m_gap);
    if (m_version && m_news && m_news->IsShown())
    {
        const float y = m_version->GetWndPos().y;
        float x = m_version->GetWndPos().x + ServiceParts::WordsWidth(*m_version, m_version->GetText()) +
            m_block * UI().get_current_kx();
        if (m_newsSign)
        {
            m_newsSign->SetWndPos(Fvector2{x, y + (m_version->GetHeight() - m_newsSign->GetHeight()) * 0.5f});
            x += m_newsSign->GetWidth() + m_linkGap * UI().get_current_kx();
        }
        m_news->SetWndPos(Fvector2{x, y});
        m_news->SetHeight(m_version->GetHeight());
    }

    float y = std::max(words, m_pictureBottom);
    if (m_votes && m_votes->IsShown())
    {
        // at the foot of the picture, or lower when the words are many
        const float height = m_votes->GetHeight();
        const float top = std::max(m_pictureBottom - height, words + m_gap);
        m_votes->SetWndPos(Fvector2{m_votes->GetWndPos().x, top});
        if (m_rating)
            m_rating->SetWndPos(Fvector2{m_rating->GetWndPos().x, top + (height - m_rating->GetHeight()) * 0.5f});
        m_stars.SetTop(top + height * g_mods_page->stars_down);
        y = std::max(y, top + height);
    }
    y += m_block;

    // the buttons that can be pressed share the width
    CUIButton* row[3];
    size_t count = 0;
    for (const Press part : {Press::Primary, Press::Toggle, Press::Remove})
        if (CUIButton* button = m_buttons[size_t(part)]; button && button->IsShown())
            row[count++] = button;
    const CUIButton* stop = m_buttons[size_t(Press::Stop)];
    if (m_load && m_load->IsShown())
    {
        m_load->SetWndPos(Fvector2{m_load->GetWndPos().x, y});
        if (stop)
            m_buttons[size_t(Press::Stop)]->SetWndPos(
                Fvector2{stop->GetWndPos().x, y + (m_load->GetHeight() - stop->GetHeight()) * 0.5f});
        y += std::max(m_load->GetHeight(), stop ? (m_load->GetHeight() + stop->GetHeight()) * 0.5f : 0.f) + m_block;
    }
    if (count)
    {
        const float gap = m_block * g_mods_page->button_gap * UI().get_current_kx();
        const float width = (m_width - gap * static_cast<float>(count - 1)) / static_cast<float>(count);
        for (size_t i = 0; i < count; ++i)
        {
            row[i]->SetWndPos(Fvector2{m_left + (width + gap) * static_cast<float>(i), y});
            row[i]->SetWidth(width);
        }
        y += row[0]->GetHeight() + m_block;
    }

    // the links, in as many lines as they take
    float x = m_left, height = 0.f;
    const auto chip = [&](CUIWindow* window)
    {
        if (!window || !window->IsShown())
            return;
        const float gap = m_linkGap * UI().get_current_kx();
        if (x > m_left && x + window->GetWidth() > m_left + m_width + 0.5f)
        {
            x = m_left;
            y += height + m_linkGap;
        }
        window->SetWndPos(Fvector2{x, y});
        x += window->GetWidth() + gap;
        height = window->GetHeight();
    };
    chip(m_buttons[size_t(Press::Report)]);
    chip(m_buttons[size_t(Press::Check)]);
    for (CUIButton* link : m_links)
        chip(link);
    if (height > 0.f)
        y += height + m_block;

    if (m_rule)
    {
        m_rule->SetWndPos(Fvector2{m_rule->GetWndPos().x, y});
        y += m_rule->GetHeight();
    }
    if (m_body)
    {
        m_body->SetWndPos(Fvector2{m_body->GetWndPos().x, y});
        m_body->SetHeight(std::max(GetHeight() - y, 1.f));
        m_body->ForceUpdate();
    }
}

void CUIModsPage::ShowBody()
{
    if (!m_body)
        return;
    CUIXml& xml = *m_xml;
    const ui::ModPage& page = m_model.page;
    const float width = m_body->GetDesiredChildWidth();
    m_body->Clear();
    m_buttons[size_t(Press::Review)] = nullptr;

    const auto text = [&](pcstr path, const xr_string& words)
    {
        if (words.empty() || !xml.NavigateToNode(path, 0))
            return;
        auto* it = xr_new<CUIStatic>("text");
        CUIXmlInit::InitStatic(xml, path, 0, it);
        it->SetWidth(width);
        it->SetText(words.c_str());
        it->AdjustHeightToText();
        m_body->AddWindow(it, true);
    };
    text("main:details:body_text", page.description);

    if (page.listed)
    {
        if (xml.NavigateToNode("main:details:reviews_head", 0))
        {
            auto* head = xr_new<CUIWindow>("reviews_head");
            CUIXmlInit::InitWindow(xml, "main:details:reviews_head", 0, head);
            head->SetWidth(width);
            ServiceParts::SetWords(UIHelper::CreateStatic(xml, "main:details:reviews_head:title", head, false),
                "st_mods_reviews");
            // its place is counted from the right edge
            if (CUIButton* write = page.reviewable ?
                    ServiceParts::CreateButton(xml, "main:details:reviews_head:write", head) : nullptr)
            {
                write->SetWndPos(Fvector2{width + write->GetWndPos().x, write->GetWndPos().y});
                write->SetMessageTarget(this);
                m_buttons[size_t(Press::Review)] = write;
            }
            m_body->AddWindow(head, true);
        }
        text("main:details:body_note", m_model.reviews_note);
        for (const auto& row : m_model.reviews.Rows())
            AddReview(row.value);
    }
    m_body->ScrollToBegin();
}

void CUIModsPage::AddReview(const ui::ReviewView& review)
{
    CUIXml& xml = *m_xml;
    if (!xml.NavigateToNode("main:details:review", 0))
        return;
    auto* block = xr_new<CUIWindow>("review");
    CUIXmlInit::InitWindow(xml, "main:details:review", 0, block);
    block->SetWidth(m_body->GetDesiredChildWidth());
    ServiceParts::Stars stars;
    stars.Init(xml, "main:details:review:star", block);
    stars.Set(static_cast<float>(review.stars));
    if (CUIStatic* head = UIHelper::CreateStatic(xml, "main:details:review:head", block, false))
    {
        head->SetWidth(block->GetWidth() - head->GetWndPos().x);
        head->SetText(review.head.c_str());
    }
    if (CUIStatic* text = UIHelper::CreateStatic(xml, "main:details:review:text", block, false))
    {
        text->SetWidth(block->GetWidth() - text->GetWndPos().x);
        text->SetText(review.text.c_str());
        text->AdjustHeightToText();
        block->SetHeight(text->GetWndPos().y + text->GetHeight());
    }
    m_body->AddWindow(block, true);
}
