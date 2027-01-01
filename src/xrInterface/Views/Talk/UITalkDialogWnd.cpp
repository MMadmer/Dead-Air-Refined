// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Talk/UITalkDialogWnd.h"

#include "xrCore/Tuning.h"
#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrInterface/Views/Pda/UIPdaPage.h"
#include "xrInterface/Views/Talk/UITalkLines.h"
#include "xrUICore/Buttons/UIBtnHint.h"
#include "xrUICore/Lines/UILines.h"
#include "xrUICore/ScrollBar/UIScrollBar.h"
#include "xrUICore/ScrollView/UIScrollView.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/Windows/UIFrameLineWnd.h"
#include "xrUICore/ui_focus.h"

#include <ranges>

// dar_dialog_position: the window at the screen's left edge (0), where its layout puts it (1) or at the right edge (2).
int g_dar_dialog_position = 1;

namespace
{
constexpr pcstr talk_item = "question_item";
constexpr pcstr talk_thing = "iconed_answer_item";

struct TalkPaneData
{
    float key_size, key_gap, edge;
    void Read(const Tuning::Section& in)
    {
        in(key_size, "key_size");
        in(key_gap, "key_gap");
        in(edge, "edge");
    }
};
const Tuning::Table<TalkPaneData> g_talk_pane{"engine_talk_pane"};

// A list of another height than it was made with. What stood at its end stays there when `keep_end`.
void talk_resize(CUIScrollView& list, const float height, const bool keep_end)
{
    const CUIScrollBar& bar = *list.ScrollBar();
    const bool at_end = keep_end && bar.GetScrollPos() + bar.GetPageSize() >= bar.GetMaxRange();
    list.SetHeight(height);
    list.ForceUpdate();
    if (at_end)
        list.ScrollToEnd();
    else
        list.SetScrollPos(list.GetCurrentScrollPos());
}
} // namespace

void CUITalkDoorButton::Init(CUIXml& xml, const pcstr path)
{
    CUIXmlInit::Init3tButton(xml, path, 0, this);
    m_sign = xml.ReadAttribInt(path, 0, "key_sign", 0) != 0;
    m_words = TextItemControl()->GetTextOffset();
}

void CUITalkDoorButton::DrawText()
{
    const int key = m_sign ? GetActionDik(kTALK_SWITCH_TO_TRADE, UIPadGlyph::InUse() ? 2 : 0) : SDL_SCANCODE_UNKNOWN;
    if (key == SDL_SCANCODE_UNKNOWN)
    {
        TextItemControl()->SetTextOffset(m_words);
        inherited::DrawText();
        return;
    }
    const float size = GetHeight() * g_talk_pane->key_size;
    const float gap = size * g_talk_pane->key_gap * UI().get_current_kx();
    const float sign = UIPadGlyph::Width(key, size) + gap;
    TextItemControl()->SetTextOffset({m_words.x + sign * 0.5f, m_words.y});
    inherited::DrawText();

    Frect rect;
    GetAbsoluteRect(rect);
    const float left = (rect.lt.x + rect.rb.x - TextItemControl()->GetVisibleWidth() - sign) * 0.5f;
    UIPadGlyph::DrawHint(key, "", {left, (rect.lt.y + rect.rb.y) * 0.5f}, size);
}

void CUITalkPerson::Init(CUIXml& talk, const pcstr path, CUIXml& card, CUIWindow* parent)
{
    m_place = UIHelper::CreateStatic(talk, path, parent, false);
    if (!m_place)
        return;
    m_figure = UIHelper::CreateStatic(card, "icon_none", m_place, false);
    m_place->AttachChild(&m_card);
    m_card.InitCharacterInfo({0.f, 0.f}, m_place->GetWndSize(), &card);
    m_attitude = UIHelper::CreateStatic(card, "attitude_sign", m_place, false);
    if (m_attitude)
        m_attitude_gap = m_attitude->GetWndPos().x;
    m_stacked = card.ReadAttribInt("name_static", 0, "stacked", 0) != 0;
}

void CUITalkPerson::Show(const bool shown)
{
    if (m_place)
        m_place->Show(shown);
}

void CUITalkPerson::Set(const u16 id)
{
    if (!m_place)
        return;
    m_card.InitCharacter(id);
    const ui::PersonView& person = m_card.Person();

    if (m_figure)
        m_figure->SetVisible(person.portrait.empty());
    CUIStatic* const name = m_card.GetIcon(CUICharacterInfo::eName);
    if (name)
    {
        CUILines& words = *name->TextItemControl();
        words.m_wndSize = name->GetWndSize();
        words.ParseText(true);
        if (m_stacked)
            Stack(*name);
    }

    if (!m_attitude)
        return;
    const SUIShapeSkin* const skin = name ? pda::attitude_skin(person.attitude) : nullptr;
    m_attitude->SetVisible(skin != nullptr);
    if (!skin)
        return;
    m_attitude->SetShapeSkin(std::make_unique<SUIShapeSkin>(*skin));
    CUILines& words = *name->TextItemControl();
    const Fvector2 at = name->GetWndPos();
    m_attitude->SetWndPos({at.x + words.GetTextOffset().x + words.GetVisibleWidth() + m_attitude_gap,
        at.y + (name->GetHeight() - m_attitude->GetHeight()) * 0.5f});
}

// The lines that say something go one under another, and all of them stay in the middle of the card.
void CUITalkPerson::Stack(CUIStatic& name)
{
    name.SetHeight(name.TextItemControl()->GetVisibleHeight());
    name.TextItemControl()->m_wndSize.y = name.GetHeight();
    CUIStatic* const lines[] = {&name, m_card.GetIcon(CUICharacterInfo::eRole), m_card.GetIcon(CUICharacterInfo::eCommunity),
        m_card.GetIcon(CUICharacterInfo::eRank)};
    const auto said = [](CUIStatic* const line) { return line && xr_strlen(line->GetText()); };
    float height = 0.f;
    for (const CUIStatic* const line : lines | std::views::filter(said))
        height += line->GetHeight();
    float top = (m_place->GetHeight() - height) * 0.5f;
    for (CUIStatic* const line : lines | std::views::filter(said))
    {
        line->SetWndPos({line->GetWndPos().x, top});
        top += line->GetHeight();
    }
}

CUITalkDialogWnd::CUITalkDialogWnd(ui::Talk& talk) : CUIWindow("CUITalkDialogWnd"), m_talk(talk)
{
    m_xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "talk.xml");
    CUIXml card;
    if (!card.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "talk_character.xml", false))
        card.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "trade_character.xml");

    if (!CUIXmlInit::InitWindow(m_xml, "main", 0, this, false))
        SetWndRect({{0.f, 0.f}, {UI_BASE_WIDTH, UI_BASE_HEIGHT}});

    std::ignore = UIHelper::CreateStatic(m_xml, "top_background", this, false);
    std::ignore = UIHelper::CreateStatic(m_xml, "bottom_background", this, false);
    m_pane = UIHelper::CreateStatic(m_xml, "pane", this, false);

    m_player.Init(m_xml, "right_character_icon", card, this);
    m_partner.Init(m_xml, "left_character_icon", card, this);

    // Clear Sky and Call of Pripyat have the replies under the history in frames of their own, Shadow of Chernobyl
    // has two lines with the names on them, the history's first.
    m_frame_replies = UIHelper::CreateStatic(m_xml, "frame_bottom", this, false);
    m_frame_history = UIHelper::CreateStatic(m_xml, "frame_top", this, false);
    if (!m_frame_history)
        m_frame_history = UIHelper::CreateFrameLine(m_xml, "frame_line_window", 0, this, false);
    if (!m_frame_replies)
        m_frame_replies = UIHelper::CreateFrameLine(m_xml, "frame_line_window", 1, this, false);

    m_history = UIHelper::CreateScrollView(m_xml, "answers_list", m_frame_history ? m_frame_history : this);
    m_history->SetWindowName("---UIAnswersList");
    m_replies = UIHelper::CreateScrollView(m_xml, "questions_list", m_frame_replies ? m_frame_replies : this);
    m_replies->SetWindowName("---UIQuestionsList");
    AddCallbackStr(talk_item, LIST_ITEM_CLICKED, MakeDelegate<&CUITalkDialogWnd::OnReply>(this));

    m_rail_head = UIHelper::CreateStatic(m_xml, "rail_head", this, false);
    m_rail_replies = UIHelper::CreateStatic(m_xml, "rail_replies", this, false);

    m_door = xr_new<CUITalkDoorButton>();
    m_door->SetAutoDelete(true);
    AttachChild(m_door);
    m_door->Init(m_xml, "button");
    Register(m_door);
    AddCallback(m_door, BUTTON_CLICKED, MakeDelegate<&CUITalkDialogWnd::OnDoor>(this));
    m_door_place = m_door->GetWndPos();

    m_exit = UIHelper::Create3tButton(m_xml, "button_exit", this, false);
    if (m_exit)
    {
        Register(m_exit);
        AddCallback(m_exit, BUTTON_CLICKED, MakeDelegate<&CUITalkDialogWnd::OnExit>(this));
        m_exit_place = m_exit->GetWndPos();
    }

    m_min = m_xml.ReadAttribFlt("questions_list", 0, "min_height", 0.f);
    m_max = m_xml.ReadAttribFlt("questions_list", 0, "max_height", 0.f);
    m_scroll_room = m_xml.ReadAttribFlt("questions_list", 0, "scroll_room", 0.f);
    m_grows = m_max > 0.f && m_frame_history && m_frame_replies;
    if (m_frame_history)
        m_history_place = m_frame_history->GetWndRect();
    if (m_frame_replies)
        m_replies_place = m_frame_replies->GetWndRect();
    if (m_rail_replies)
        m_rail_place = m_rail_replies->GetWndPos().y;
    if (m_pane)
    {
        m_pane_place = m_pane->GetWndRect();
        m_voice_low = m_xml.ReadAttribFlt("pane", 0, "voice_low", 0.f);
        m_voice_air = m_xml.ReadAttribFlt("pane", 0, "voice_air", 0.f);
    }

    for (const CUIWindow* const child : GetChildWndList())
    {
        const Frect rect = child->GetWndRect();
        m_extent.x = _min(m_extent.x, rect.lt.x);
        m_extent.y = _max(m_extent.y, rect.rb.x);
    }
}

CUITalkDialogWnd::~CUITalkDialogWnd() { LeaveFocus(); }

void CUITalkDialogWnd::LeaveFocus()
{
    if (UI().Focus().GetLocker() == m_replies)
        UI().Focus().Unlock();
}

void CUITalkDialogWnd::Open()
{
    const float margin = m_xml.ReadAttribFlt("pane", 0, "edge", g_talk_pane->edge);
    float by = 0.f;
    if (m_extent.x < m_extent.y && g_dar_dialog_position != 1)
        by = g_dar_dialog_position ? UI_BASE_WIDTH - margin - m_extent.y : margin - m_extent.x;
    SetWndPos({by, GetWndPos().y});

    Show(true);
    ResetAll();
    UI().Focus().LockToWindow(m_replies);
}

void CUITalkDialogWnd::Close()
{
    LeaveFocus();
    Show(false);
    g_btnHint->Discard();
}

void CUITalkDialogWnd::SetTitle(CUIWindow* frame, const u16 person)
{
    CUIFrameLineWnd* const line = smart_cast<CUIFrameLineWnd*>(frame);
    CUIStatic* const title = line ? line->GetTitleText() : nullptr;
    if (!title)
        return;
    const std::optional<ui::PersonView> found = ui::person()(person);
    title->SetText(found ? found->name.c_str() : "");
}

void CUITalkDialogWnd::ShowPeople()
{
    m_player.Set(m_talk.player);
    m_partner.Set(m_talk.partner);
    SetTitle(m_frame_history, m_talk.partner);
    SetTitle(m_frame_replies, m_talk.player);
}

void CUITalkDialogWnd::ShowHistory()
{
    const ui::List<ui::TalkLine>& lines = m_talk.history;
    // A talk begins with a history of its own; its first line is a later one than those of the talk before.
    if (lines.Empty() || lines[0].number > m_last)
        m_history->Clear();
    for (const auto& row : lines.Rows())
    {
        const ui::TalkLine& line = row.value;
        if (line.number <= m_last)
            continue;
        pcstr node = line.mine ? "actor_answer_item" : "other_answer_item";
        if (line.Thing())
            node = m_xml.NavigateToNode(line.look.c_str()) ? line.look.c_str() : talk_thing;
        if (m_xml.NavigateToNode(node))
            m_history->AddWindow(xr_new<CUIAnswerItem>(m_xml, node, line), true);
        m_last = line.number;
    }
    m_history->ScrollToEnd();
}

void CUITalkDialogWnd::ShowReplies()
{
    m_replies->Clear();
    int number = 0;
    for (const auto& row : m_talk.replies.Rows())
    {
        const bool leads_out = m_talk.unbreakable && row.value.ends;
        auto* const item = xr_new<CUIQuestionItem>(m_xml, talk_item, row.value, number++, leads_out);
        item->SetWindowName(talk_item);
        m_replies->AddWindow(item, true);
        Register(item);
    }
}

void CUITalkDialogWnd::ShowDoor(const ui::TalkDoor door)
{
    m_door->Show(door != ui::TalkDoor::None);
    if (door == ui::TalkDoor::None)
        return;
    const bool repair = door == ui::TalkDoor::Repair;
    m_door->TextItemControl()->SetTextST(repair ? "ui_st_inv_repair" : "ui_st_trade");
    const pcstr hint = repair ? "ui_st_upgrade_hint" : "ui_st_trade_hint";
    m_door->m_hint_text = StringTable().has_translation(hint) ? hint : "";
}

float CUITalkDialogWnd::FitReplies(const float width, const bool keys)
{
    for (CUIWindow* const row : m_replies->Items())
        if (CUIQuestionItem* const item = Reply(row))
            item->Fit(width, keys);
    m_replies->ForceUpdate();
    return m_replies->GetPadSize().y;
}

void CUITalkDialogWnd::Arrange(const bool keys)
{
    const bool voice = m_talk.voice;
    m_player.Show(!voice);
    m_partner.Show(!voice);
    m_history->Show(!voice);
    if (m_frame_history)
        m_frame_history->Show(!voice);
    if (m_rail_head)
        m_rail_head->SetVisible(!voice);
    if (m_rail_replies)
        m_rail_replies->SetVisible(!voice);

    const float width = m_replies->GetWidth();
    float height = FitReplies(width, keys);
    if (m_grows && height > m_max + 0.5f)
        height = FitReplies(width - m_scroll_room, keys);

    if (m_exit)
    {
        // Two buttons stand where the layout has them, one alone between those places.
        m_exit->Show(!m_talk.unbreakable);
        const Fvector2 between{(m_door_place.x + m_exit_place.x) * 0.5f, m_door_place.y};
        const bool both = m_exit->IsShown() && m_door->IsShown();
        m_door->SetWndPos(both ? m_door_place : between);
        m_exit->SetWndPos(both ? m_exit_place : between);
    }
    if (!m_grows)
        return;

    float low = m_replies_place.rb.y;
    if (!m_door->IsShown())
        low = m_door_place.y + m_door->GetHeight();
    const bool lone = voice && m_pane;
    if (lone)
        low = m_pane_place.rb.y - m_voice_low - m_voice_air;
    // Without the door its place goes to the replies, and the history keeps its own.
    const float least = lone ? 0.f : _max(low - m_replies_place.rb.y, 0.f) + m_min;
    height = _max(least, _min(height, m_max));
    const float top = low - height;
    const float moved = top - m_replies_place.lt.y;

    m_frame_replies->SetWndRect({{m_replies_place.lt.x, top}, {m_replies_place.rb.x, low}});
    talk_resize(*m_replies, height, false);
    m_frame_history->SetWndRect({m_history_place.lt, {m_history_place.rb.x, m_history_place.rb.y + moved}});
    talk_resize(*m_history, m_history_place.height() + moved, true);
    if (m_rail_replies)
        m_rail_replies->SetWndPos({m_rail_replies->GetWndPos().x, m_rail_place + moved});
    if (m_pane)
    {
        m_pane->SetWndRect(!lone ? m_pane_place :
            Frect{{m_pane_place.lt.x, top - m_voice_air}, {m_pane_place.rb.x, low + m_voice_air}});
    }
}

CUIQuestionItem* CUITalkDialogWnd::Reply(CUIWindow* row) const { return smart_cast<CUIQuestionItem*>(row); }

CUIWindow* CUITalkDialogWnd::FirstReply() const
{
    const CUIQuestionItem* const first = m_replies->Empty() ? nullptr : Reply(m_replies->Items().front());
    return first ? &first->Text() : nullptr;
}

void CUITalkDialogWnd::FocusReply(const size_t number)
{
    if (number >= m_replies->GetSize())
        return;
    if (const CUIQuestionItem* const item = Reply(m_replies->GetItem(u32(number))))
        UI().Focus().SetFocused(&item->Text());
}

void CUITalkDialogWnd::StepReply(const bool next)
{
    const auto& rows = m_replies->Items();
    if (rows.empty())
        return;
    const CUIWindow* const focused = UI().Focus().GetFocused();
    const auto it = std::ranges::find_if(rows, [&](CUIWindow* row) { return focused && focused->GetParent() == row; });
    const size_t count = rows.size();
    const size_t now = size_t(std::distance(rows.begin(), it));
    // From nowhere it is the first.
    FocusReply(now == count ? 0 : (now + (next ? 1 : count - 1)) % count);
}

bool CUITalkDialogWnd::SayFocused()
{
    const CUIWindow* const focused = UI().Focus().GetFocused();
    CUIQuestionItem* const item = focused ? Reply(focused->GetParent()) : nullptr;
    if (!item || !m_replies->IsChild(item->GetParent()))
        return false;
    m_talk.say(item->Id());
    return true;
}

bool CUITalkDialogWnd::ReadHistory(const float by) { return m_history->IsShown() && m_history->ScrollAt({}, by); }

bool CUITalkDialogWnd::ScrollHistory(const int by)
{
    if (!m_history->IsShown())
        return false;
    m_history->SetScrollPos(m_history->GetCurrentScrollPos() + by);
    return true;
}

void CUITalkDialogWnd::SendMessage(CUIWindow* window, const s16 msg, void* data)
{
    CUIWndCallback::OnEvent(window, msg, data);
}

void CUITalkDialogWnd::OnReply(CUIWindow* row, void*)
{
    if (const CUIQuestionItem* const item = Reply(row))
        m_talk.say(item->Id());
}

void CUITalkDialogWnd::OnDoor(CUIWindow*, void*)
{
    (m_talk.door == ui::TalkDoor::Repair ? m_talk.repair : m_talk.trade)();
}

void CUITalkDialogWnd::OnExit(CUIWindow*, void*)
{
    if (auto* const window = smart_cast<CUIDialogWnd*>(GetParent()))
        window->HideDialog();
}
