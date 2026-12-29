// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Hud/UIMessagesWindow.h"

#include "xrInterface/Views/Hud/UIHudLook.h"
#include "xrInterface/Views/Items/UIItemPicture.h"
#include "xrInterface/Views/Kit/Icons.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/ScrollView/UIScrollView.h"
#include "xrUICore/Static/UILanimController.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
struct SNewsSign
{
    SUIShapeStyle::Kind kind;
    pcstr color;
    pcstr mark; // of the map, in place of the sign
};
constexpr SNewsSign news_signs[] = {
    {SUIShapeStyle::Kind::Void, "text", nullptr},                              // Message
    {SUIShapeStyle::Kind::Box, "text", "ui_inGame2_PDA_icon_Primary_mission"}, // TaskNew
    {SUIShapeStyle::Kind::Again, "text", nullptr},                             // TaskChanged
    {SUIShapeStyle::Kind::Check, "good", nullptr},                             // TaskDone
    {SUIShapeStyle::Kind::Cross, "bad", nullptr},                              // TaskFailed
    {SUIShapeStyle::Kind::Void, "text", nullptr},                              // TaskCancelled
    {SUIShapeStyle::Kind::Void, "text", nullptr},                              // Item
    {SUIShapeStyle::Kind::Void, "text", nullptr},                              // Money
    {SUIShapeStyle::Kind::Box, "text", "ui_inGame2_PDA_icon_secret"},          // Stash
};
static_assert(std::size(news_signs) == size_t(ui::HudNewsKind::Stash) + 1);

// "+4 500 RU"
void news_money(char (&text)[32], int sum)
{
    const u32 left = u32(std::abs(sum));
    const pcstr sign = sum < 0 ? "-" : "+";
    if (left >= 1000000)
        xr_sprintf(text, "%s%u %03u %03u RU", sign, left / 1000000, left / 1000 % 1000, left % 1000);
    else if (left >= 1000)
        xr_sprintf(text, "%s%u %03u RU", sign, left / 1000, left % 1000);
    else
        xr_sprintf(text, "%s%u RU", sign, left);
}
} // namespace

// One piece of news. With the attribute "one_line" of its words it is a picture, a sign on it that tells what has become
// of the thing, and one line; words without a number stand whole in full_static, under who wrote them and when. Without
// the attribute it has the time, the caption and the text, as long as it is.
class CUIMessagesWindow::Row final : public CUIColorAnimConrollerContainer
{
public:
    Row(u32 number, float width) : CUIColorAnimConrollerContainer("News"), m_number(number)
    {
        SetWidth(width);

        CUIXml xml;
        xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "maingame_pda_msg.xml");
        m_back = UIHelper::CreateStatic(xml, "back_static", this, false);
        m_icon = UIHelper::CreateStatic(xml, "icon_static", this);
        m_thing = xr_new<CUIItemIcon>("thing_static");
        m_thing->SetAutoDelete(true);
        CUIXmlInit::InitStatic(xml, "icon_static", 0, m_thing);
        AttachChild(m_thing);
        m_sign = UIHelper::CreateStatic(xml, "sign_static", this, false);
        m_mark = UIHelper::CreateStatic(xml, "mark_static", this, false);
        m_time = UIHelper::CreateStatic(xml, "time_static", this, false);
        m_caption = UIHelper::CreateStatic(xml, "caption_static", this, false);
        cpcstr words = xml.NavigateToNode("msg_static", 0) ? "msg_static" : "text_static";
        m_words = UIHelper::CreateStatic(xml, words, this, false);
        m_one_line = m_words && xml.ReadAttribInt(words, 0, "one_line", 0) == 1;
        if (m_one_line)
        {
            m_words->SetEllipsis(true);
            m_full = UIHelper::CreateStatic(xml, "full_static", this, false);
            if (m_caption)
                m_caption->SetEllipsis(true);
        }
        if (m_back)
        {
            m_beyond = m_back->GetWidth();
            m_back_height = m_back->GetHeight();
        }
        UIHelper::CreateStatic(xml, "name_static", this, false);
    }

    u32 Number() const { return m_number; }
    u32 Told() const { return m_told; }
    bool OneLine() const { return m_one_line; }

    void Tell(const ui::HudNews& news)
    {
        m_told = news.told;
        const bool thing = news.item.has_value();
        m_icon->Show(!thing || news.texture.size());
        m_thing->Show(false);
        if (thing && (m_one_line || !news.texture.size()))
        {
            m_icon->Show(false);
            m_thing->Show(true);
            m_thing->Show(*news.item, false, INV_GRID_HEIGHT);
        }
        else if (news.texture.size())
            m_icon->InitTexture(news.texture.c_str());

        if (m_time)
        {
            m_time->SetText(news.time.c_str());
            m_time->AdjustWidthToText();
        }
        if (m_caption)
        {
            m_caption->SetText(news.caption.c_str());
            const float gap = m_one_line ? 6.f : 3.f;
            if (m_time)
                m_caption->SetWndPos({m_time->GetWndPos().x + m_time->GetWidth() + gap, m_caption->GetWndPos().y});
        }
        TellSign(news.kind);
        TellWords(news);

        SetColorAnimation("ui_main_msgs_short", LA_ONLYALPHA | LA_TEXTCOLOR | LA_TEXTURECOLOR, news.seconds * 1000.f);
        ResetColorAnimation();

        const CUIStatic* const told = m_full && m_full->IsShown() ? m_full : m_words;
        const float words = told ? told->GetWndPos().y + told->GetHeight() : 0.f;
        const float height = std::max(m_icon->GetHeight(), words);
        SetHeight(height + 3.f);
        if (m_back)
            m_back->SetHeight(m_back_height + height - m_icon->GetHeight());
    }

    pcstr GetDebugType() override { return "CUIMessagesWindow::Row"; }

private:
    void TellSign(ui::HudNewsKind kind)
    {
        const SNewsSign& sign = news_signs[size_t(kind)];
        if (m_mark)
        {
            m_mark->Show(sign.mark != nullptr);
            if (sign.mark)
                m_mark->InitTexture(sign.mark);
        }
        if (!m_sign)
            return;
        const bool cancelled = kind == ui::HudNewsKind::TaskCancelled;
        const bool shown = !sign.mark && (cancelled || sign.kind != SUIShapeStyle::Kind::Void);
        m_sign->Show(shown);
        if (!shown)
            return;
        auto skin = std::make_unique<SUIShapeSkin>();
        skin->looks[SUIShapeSkin::Normal] = ui::hud_look::Sign(sign.kind, ui::hud_look::Color(sign.color));
        m_sign->SetShapeSkin(std::move(skin));
    }

    void TellWords(const ui::HudNews& news)
    {
        if (!m_words)
            return;
        if (!m_one_line)
        {
            m_words->SetText(news.text.c_str());
            m_words->AdjustHeightToText();
            return;
        }
        if (news.count && news.kind == ui::HudNewsKind::Item)
        {
            string16 text;
            xr_sprintf(text, "%+d", news.count);
            m_words->SetText(text);
        }
        else if (news.count && news.kind == ui::HudNewsKind::Money)
        {
            string32 text;
            news_money(text, news.count);
            m_words->SetText(text);
        }
        else if (!m_full)
            m_words->SetText((news.text.size() ? news.text : news.caption).c_str());

        const bool full = m_full && !news.count;
        const bool written = full && news.kind == ui::HudNewsKind::Message && news.caption.size() && news.text.size();
        m_words->Show(!full);
        if (m_full)
            m_full->Show(full);
        for (CUIStatic* const part : {m_time, m_caption})
            if (part)
                part->Show(written);
        const float width =
            full ? TellInFull(news, written) : std::min(ui::hud_look::WidthOf(*m_words), m_words->GetWidth());
        // The shade ends as far behind the words as it is wide in the layout.
        if (m_back)
            m_back->SetWidth(m_words->GetWndPos().x - m_back->GetWndPos().x + width + m_beyond);
    }

    // As many lines as the words need, in the middle of the picture while they are lower than it.
    float TellInFull(const ui::HudNews& news, const bool written)
    {
        m_full->SetText((news.text.size() ? news.text : news.caption).c_str());
        m_full->AdjustHeightToText();
        const float left = m_full->GetWndPos().x, right = left + m_full->GetWidth();
        float head = 0.f, width = m_full->TextItemControl()->GetVisibleWidth();
        for (const CUIStatic* const part : {m_time, m_caption})
            if (part && written)
                head = std::max(head, part->GetHeight());
        const float top = std::max(0.f, (m_icon->GetHeight() - head - m_full->GetHeight()) * 0.5f);
        m_full->SetWndPos({left, top + head});
        if (written && m_time)
        {
            m_time->SetWndPos({m_time->GetWndPos().x, top});
            width = std::max(width, m_time->GetWndPos().x + m_time->GetWidth() - left);
        }
        if (written && m_caption)
        {
            const float x = m_caption->GetWndPos().x;
            m_caption->SetWndPos({x, top});
            m_caption->SetWidth(right - x);
            width = std::max(width, x - left + std::min(ui::hud_look::WidthOf(*m_caption), m_caption->GetWidth()));
        }
        return width;
    }

    const u32 m_number;
    u32 m_told{};
    CUIStatic* m_back{};
    float m_beyond{}, m_back_height{};
    CUIStatic* m_icon{};
    CUIItemIcon* m_thing{};
    CUIStatic* m_sign{};
    CUIStatic* m_mark{};
    CUIStatic* m_time{};
    CUIStatic* m_caption{};
    CUIStatic* m_words{};
    CUIStatic* m_full{};
    bool m_one_line{};
};

CUIMessagesWindow::CUIMessagesWindow() : CUIWindow("CUIMessagesWindow")
{
    SetWndRect(Frect{{0.f, 0.f}, {UI_BASE_WIDTH, UI_BASE_HEIGHT}});
    StayAwake(true);

    CUIXml xml;
    xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "messages_window.xml");
    m_log = UIHelper::CreateScrollView(xml, "sp_log_list", this);
    m_binder.Watch(ui::hud().news, [this] { ShowNews(); });
}

void CUIMessagesWindow::ShowNews()
{
    for (const auto& row : ui::hud().news.Rows())
    {
        const ui::HudNews& news = row.value;
        if (news.number > m_last)
        {
            m_last = news.number;
            if (Device.dwTimeContinual > news.told + u32(news.seconds * 1000.f))
                continue;
            Row* const shown = xr_new<Row>(news.number, m_log->GetDesiredChildWidth());
            shown->Tell(news);
            m_log->AddWindow(shown, true);
            continue;
        }
        // One that is still seen counts further.
        for (CUIWindow* const window : m_log->Items())
        {
            Row& shown = *static_cast<Row*>(window);
            if (shown.Number() != news.number || shown.Told() == news.told)
                continue;
            shown.Tell(news);
            m_log->ForceUpdate();
        }
    }
}

void CUIMessagesWindow::DropGone()
{
    Frect place;
    m_log->GetAbsoluteRect(place);
    const auto gone = [&place](CUIWindow* window)
    {
        if (!static_cast<Row*>(window)->IsColorAnimationPresent())
            return true;
        // Those there is no room for, even for a part, leave before their time.
        Frect rect;
        window->GetAbsoluteRect(rect);
        rect.shrink(3.f, 3.f);
        return !place.in(rect.lt.x, rect.lt.y) || !place.in(rect.rb.x, rect.rb.y);
    };
    auto& rows = m_log->Items();
    for (size_t i = 0; i < rows.size();)
    {
        if (gone(rows[i]))
            m_log->RemoveWindow(rows[i]);
        else
            ++i;
    }

    // The older, the paler.
    constexpr u32 opacity[] = {255, 241, 212, 170, 128};
    size_t age = 0;
    for (auto it = rows.rbegin(); it != rows.rend(); ++it, ++age)
        if (static_cast<Row*>(*it)->OneLine())
            (*it)->SetMotion({}, color_rgba(255, 255, 255, opacity[std::min(age, std::size(opacity) - 1)]));
}

void CUIMessagesWindow::Update()
{
    m_binder.Show(ui::hud());
    ui::hud_look::KeepSafe(*this, m_kept);
    CUIWindow::Update();
    if (!m_log->Empty())
        DropGone();
}
