// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the talk is drawn with (talk.xml): the heads of those who talk, what was said, what may be answered, the way to
// the trade or the repair. The window it lies in (CUITalkWnd) says when it shows them.
//
// The replies stand on the lower edge and take of the history as much as they need, from `min_height` to `max_height`
// of questions_list; both lists fill their frames then. A layout without these keeps the places it gives. Whatever a
// layout leaves out is not shown.
#pragma once

#include "xrInterface/Model/Talk.h"
#include "xrInterface/Views/Items/UICharacterInfo.h"
#include "xrUICore/Buttons/UI3tButton.h"
#include "xrUICore/Callbacks/UIWndCallback.h"
#include "xrUICore/XML/xrUIXmlParser.h"

class CUIQuestionItem;
class CUIScrollView;

// The button of the trade or the repair. With key_sign="1" in the layout its key stands before the words, the gamepad's
// or the keyboard's.
class CUITalkDoorButton final : public CUI3tButton
{
    using inherited = CUI3tButton;
    bool m_sign{};
    Fvector2 m_words{};

public:
    void Init(CUIXml& xml, pcstr path);
    void DrawText() override;

    pcstr GetDebugType() override { return "CUITalkDoorButton"; }
};

// One who talks: his card (talk_character.xml), and what the layout may have beside it - the sign of his attitude to
// the player after his name, his faction in words when it has no patch, a figure where he has no portrait.
class CUITalkPerson
{
public:
    // Into the node `path` of the talk's layout; nothing comes of it when there is none.
    void Init(CUIXml& talk, pcstr path, CUIXml& card, CUIWindow* parent);
    void Set(u16 id);
    void Show(bool shown);

private:
    void Stack(CUIStatic& name);

    CUIStatic* m_place{};
    CUICharacterInfo m_card;
    CUIStatic* m_attitude{};
    CUIStatic* m_figure{};
    float m_attitude_gap{};
    bool m_stacked{}; // the name, the faction and the rank stand one under another
};

class CUITalkDialogWnd final : public CUIWindow, public CUIWndCallback
{
    using inherited = CUIWindow;

public:
    explicit CUITalkDialogWnd(ui::Talk& talk);
    ~CUITalkDialogWnd() override;

    // The window opens, or comes back from under the trade.
    void Open();
    void Close();

    void ShowPeople();
    void ShowHistory();
    void ShowReplies();
    void ShowDoor(ui::TalkDoor door);
    // Those that depend on how the talk goes and on what the player holds.
    void Arrange(bool keys);

    // Steps to the next reply or the one before, from the last to the first.
    void StepReply(bool next);
    void FocusReply(size_t number);
    [[nodiscard]] CUIWindow* FirstReply() const;
    // Says the reply under the focus; false when there is none.
    bool SayFocused();
    // By so many units; false when no history is shown.
    bool ScrollHistory(int by);
    bool ReadHistory(float by);

    void SendMessage(CUIWindow* window, s16 msg, void* data = nullptr) override;

    pcstr GetDebugType() override { return "CUITalkDialogWnd"; }

private:
    void LeaveFocus();
    void SetTitle(CUIWindow* frame, u16 person);
    // How high the replies stand when they are so wide.
    float FitReplies(float width, bool keys);
    [[nodiscard]] CUIQuestionItem* Reply(CUIWindow* row) const;

    void OnDoor(CUIWindow*, void*);
    void OnReply(CUIWindow* row, void*);
    void OnExit(CUIWindow*, void*);

    ui::Talk& m_talk;
    CUIXml m_xml;

    CUITalkPerson m_player, m_partner;
    CUIStatic* m_pane{};
    CUIStatic* m_rail_head{};
    CUIStatic* m_rail_replies{};
    CUIWindow* m_frame_history{};
    CUIWindow* m_frame_replies{};
    CUIScrollView* m_history{};
    CUIScrollView* m_replies{};
    CUITalkDoorButton* m_door{};
    CUI3tButton* m_exit{};

    // As the layout places them.
    Frect m_pane_place{}, m_history_place{}, m_replies_place{};
    float m_rail_place{};
    Fvector2 m_door_place{}, m_exit_place{};
    Fvector2 m_extent{flt_max, -flt_max}; // from the left to the right edge of all of it, for dar_dialog_position
    float m_min{}, m_max{}; // the height of the replies
    float m_scroll_room{}; // what a bar takes of the width of the replies
    float m_voice_low{}, m_voice_air{}; // of the pane under a voice alone: below it, and round the replies

    bool m_grows{};
    u32 m_last{}; // the number of the last line shown
};
