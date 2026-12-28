// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/PdaPages.h"
#include "xrInterface/Views/Pda/UIPdaPage.h"
#include "xrInterface/Views/Pda/UIRows.h"
#include "xrUICore/Callbacks/UIWndCallback.h"
#include "xrUICore/XML/xrUIXmlParser.h"

class CUI3tButton;
class CUICharacterInfo;
class CUICheckButton;

// A message of the journal: the picture, who sent it and when, the words.
class CUILogsItem final : public CUIRow
{
public:
    CUILogsItem() : CUIRow("CUILogsItem") {}

    void Init(CUIXml& xml, pcstr path);
    using CUIWindow::Show;
    void Show(const ui::NewsView& news);
    pcstr GetDebugType() override { return "CUILogsItem"; }

private:
    CUIStatic* m_image{};
    CUIStatic* m_caption{};
    CUIStatic* m_faction{};
    CUIStatic* m_time{};
    CUIStatic* m_words{};
    CUIStatic* m_rule{};
    float m_caption_width{}, m_height{}, m_margin{};
};

// The journal: the messages of one day.
class CUILogsWnd final : public CUIPdaPage, public CUIWndCallback
{
    using inherited = CUIPdaPage;

public:
    CUILogsWnd() : CUIPdaPage("CUILogsWnd") {}

    bool Init();
    void Show(bool status) override;
    void Update() override;
    void SendMessage(CUIWindow* pWnd, s16 msg, void* pData) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
    pcstr GetDebugType() override { return "CUILogsWnd"; }

private:
    xr_vector<SInputRow> Inputs() override;
    bool ScrollByKey(int dik);
    void Choose();
    void Turn(int days);
    void OnFilter(CUIWindow*, void*) { Choose(); }
    void OnEarlier(CUIWindow*, void*) { Turn(-1); }
    void OnLater(CUIWindow*, void*) { Turn(1); }

    CUIXml m_xml;
    ui::Binder m_binder;

    CUICharacterInfo* m_character{};
    CUICheckButton* m_news{};
    CUICheckButton* m_talks{};
    CUIStatic* m_now{};
    CUIStatic* m_day{};
    CUI3tButton* m_earlier{};
    CUI3tButton* m_later{};
    CUIRows* m_rows{};
    bool m_turned{}; // the list begins with the newest of another day
};
