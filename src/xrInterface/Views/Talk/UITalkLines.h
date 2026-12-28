// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The rows of the talk (talk.xml): what was said or changed hands, and what may be answered. A row is a node of the
// layout, so a module may give its own to the things it hands over.
#pragma once

#include "xrInterface/Model/Talk.h"
#include "xrUICore/Buttons/UI3tButton.h"
#include "xrUICore/Callbacks/UIWndCallback.h"

class CUIXml;

// The words of a reply. With `text_air` in the layout the whole row is the button: its words stand apart from the edges
// and it grows with them. Without it the button is as large as its words.
class CUIReplyButton final : public CUI3tButton
{
    using inherited = CUI3tButton;

public:
    void Init(CUIXml& xml, pcstr path);
    [[nodiscard]] bool WholeRow() const { return m_air >= 0.f; }
    // `keys`: the words make room for the key of the reply.
    void Fit(bool keys);

    void DrawText() override;

    pcstr GetDebugType() override { return "CUIReplyButton"; }

private:
    float m_air{-1.f};
    float m_right{}, m_keys{};
    float m_low{}; // the height of a reply of one line
    Fvector2 m_words{};
};

// One reply; it tells its target of a click with LIST_ITEM_CLICKED.
class CUIQuestionItem final : public CUIWindow, public CUIWndCallback
{
    using inherited = CUIWindow;

public:
    // `number` counts from nought: the first ten answer to the digits of the keyboard. `leads_out`: the button of the
    // way back chooses it too.
    CUIQuestionItem(CUIXml& xml, pcstr path, const ui::TalkReply& reply, int number, bool leads_out);

    void Fit(float width, bool keys);

    [[nodiscard]] const shared_str& Id() const { return m_id; }
    [[nodiscard]] CUIReplyButton& Text() const { return *m_text; }

    void SendMessage(CUIWindow* window, s16 msg, void* data = nullptr) override;

    pcstr GetDebugType() override { return "CUIQuestionItem"; }

private:
    void OnTextClicked(CUIWindow*, void*);

    shared_str m_id;
    int m_number;
    float m_min_height;
    CUIStatic* m_num{};
    CUIReplyButton* m_text;
};

// A turn of the talk, or a thing with its picture.
class CUIAnswerItem final : public CUIWindow
{
    using inherited = CUIWindow;

public:
    CUIAnswerItem(CUIXml& xml, pcstr path, const ui::TalkLine& line);

    pcstr GetDebugType() override { return "CUIAnswerItem"; }
};
