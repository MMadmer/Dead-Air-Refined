// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/ViewModel.h"
#include "xrInterface/Stage/UIDialogWnd.h"

class CUICellItem;
class CUIDragDropListEx;
class CUIItemIcon;
class CUIItemInfo;
class CUIStatic;

// A container (ui::container()): what of the rucksack goes in, and what lies inside. One press moves a thing either way.
// The layout is actor_menu_container.xml; the window stands over the window of things.
class CUIContainerWnd final : public CUIDialogWnd
{
    using inherited = CUIDialogWnd;

public:
    CUIContainerWnd();
    ~CUIContainerWnd() override;

    // False: there is no layout.
    bool Init();
    void Open(u16 container);

    void Show(bool status) override;
    void Draw() override;
    void Update() override;
    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
    CUIWindow* PadEntry() override;

    pcstr GetDebugType() override { return "CUIContainerWnd"; }

private:
    CUIDragDropListEx* MakeList(CUIXml& xml, pcstr node);
    void ShowLook();
    void ShowThings();
    void ShowOne();
    void HideCard();
    // To the other side of the window.
    void Move(const CUICellItem& cell);

    bool OnPress(CUICellItem* cell);
    bool OnChoice(CUICellItem* cell);
    bool OnDrag(CUICellItem*) { return true; }
    bool OnLook(CUICellItem* cell);
    bool OnLookAway(CUICellItem*);
    u8 StateOf(CUICellItem* cell);

    CUIWindow* m_board{};
    CUIStatic *m_caption{}, *m_count{};
    CUIItemIcon* m_picture{};
    CUIDragDropListEx* m_fits{};
    CUIDragDropListEx* m_many{}; // what lies in a container of many things
    CUIDragDropListEx* m_one{};  // and in that of one, which hangs in the middle
    Ivector2 m_one_cell{};       // the largest there
    std::unique_ptr<CUIItemInfo> m_card;
    ui::Binder m_binder;
};
