// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/PdaPages.h"
#include "xrInterface/Views/Pda/UIPdaPage.h"
#include "xrInterface/Views/Pda/UIRows.h"
#include "xrUICore/Callbacks/UIWndCallback.h"
#include "xrUICore/XML/xrUIXmlParser.h"

class CUICheckButton;

// Somebody the device hears: a trader has his scales instead of the sign of a faction.
class CUIContactCard final : public CUIRow
{
public:
    CUIContactCard() : CUIRow("CUIContactCard") {}

    void Init(CUIXml& xml, pcstr path);
    using CUIWindow::Show;
    void Show(const ui::ContactView& contact);
    // The attitude and the reputation in words, which the card shows by signs.
    [[nodiscard]] const shared_str& Words() const { return m_words; }
    pcstr GetDebugType() override { return "CUIContactCard"; }

private:
    SPersonParts m_person;
    CUIShape* m_trader{};
    shared_str m_words;
};

// The page of the contacts.
class CUIContactsWnd final : public CUIPdaPage, public CUIWndCallback
{
    using inherited = CUIPdaPage;

public:
    CUIContactsWnd() : CUIPdaPage("CUIContactsWnd") {}

    bool Init();
    void Update() override;
    void SendMessage(CUIWindow* pWnd, s16 msg, void* pData) override;
    pcstr GetDebugType() override { return "CUIContactsWnd"; }

private:
    void Opened() override;
    void OnKnown(CUIWindow*, void*);
    void OnByItself(CUIWindow*, void*);

    CUIXml m_xml;
    ui::Binder m_binder;
    CUICheckButton* m_known{};
    CUICheckButton* m_by_itself{};
    CUIRows* m_people{};
    CUIPdaHint* m_hint{};
    int m_told{-1};
};
