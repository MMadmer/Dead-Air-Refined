// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Inventory/UIContainerWnd.h"

#include "xrEngine/device.h"
#include "xrEngine/xr_input.h"
#include "xrEngine/xr_level_controller.h"
#include "xrInterface/Model/Container.h"
#include "xrInterface/Stage/PadStage.h"
#include "xrInterface/Views/Inventory/BagWindowLook.h"
#include "xrInterface/Views/Items/UICellItem.h"
#include "xrInterface/Views/Items/UIDragDropListEx.h"
#include "xrInterface/Views/Items/UIItemInfo.h"
#include "xrInterface/Views/Items/UIItemPicture.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Cursor/UICursor.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"
#include "xrUICore/ui_base.h"

#include <algorithm>

CUIContainerWnd::CUIContainerWnd() : CUIDialogWnd("container_window") { m_bWorkInPause = true; }

CUIContainerWnd::~CUIContainerWnd() = default;

bool CUIContainerWnd::Init()
{
    CUIXml xml;
    if (!xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "actor_menu_container.xml", false))
        return false;

    CUIXmlInit::InitWindow(xml, "container_window", 0, this);
    m_board = UIHelper::CreateNormalWindow(xml, "container_window:board", this);
    xml.SetLocalRoot(xml.NavigateToNode("container_window:board", 0));
    m_caption = UIHelper::CreateStatic(xml, "caption", m_board);
    m_count = UIHelper::CreateStatic(xml, "count", m_board);
    m_picture = xr_new<CUIItemIcon>("picture");
    m_picture->SetAutoDelete(true);
    m_board->AttachChild(m_picture);
    CUIXmlInit::InitStatic(xml, "picture", 0, m_picture);
    m_fits = MakeList(xml, "fits");
    m_many = MakeList(xml, "inside");
    m_one = MakeList(xml, "inside_one");
    m_one_cell = m_one->CellSize();
    InitHintStrip(xml, "hint_strip", m_board);
    SetPadHint(kUI_ACCEPT, "st_pad_drag");

    m_card = std::make_unique<CUIItemInfo>();
    m_card->InitItemInfo("actor_menu_item.xml");
    m_card->Hide();

    const ui::Container& model = ui::container();
    m_binder.Watch(model.look, [this] { ShowLook(); });
    m_binder.Watch(model.most, [this] { ShowLook(); });
    m_binder.Watch(model.inside, [this] { ShowThings(); });
    m_binder.Watch(model.fits, [this] { ShowThings(); });
    return true;
}

CUIDragDropListEx* CUIContainerWnd::MakeList(CUIXml& xml, const pcstr node)
{
    CUIDragDropListEx* const list = UIHelper::CreateDragDropListEx(xml, node, m_board);
    list->m_f_item_lbutton_click = MakeDelegate<&CUIContainerWnd::OnPress>(this);
    list->m_f_item_db_click = MakeDelegate<&CUIContainerWnd::OnChoice>(this);
    list->m_f_item_start_drag = MakeDelegate<&CUIContainerWnd::OnDrag>(this);
    list->m_f_item_focused_update = MakeDelegate<&CUIContainerWnd::OnLook>(this);
    list->m_f_item_focus_lost = MakeDelegate<&CUIContainerWnd::OnLookAway>(this);
    list->SetCellState(MakeDelegate<&CUIContainerWnd::StateOf>(this));
    return list;
}

void CUIContainerWnd::Open(const u16 container)
{
    if (ui::container().open(container))
        return;
    m_binder.Forget();
    m_binder.Show(ui::container());
    if (!IsShown())
        ShowDialog(false);
}

void CUIContainerWnd::Show(const bool status)
{
    const bool closes = IsShown() && !status;
    inherited::Show(status);
    if (!closes)
        return;
    HideCard();
    ui::container().closed();
}

void CUIContainerWnd::ShowLook()
{
    const ui::Container& model = ui::container();
    m_caption->SetText(model.look->name.c_str());
    m_picture->Show(model.look.Get());

    const bool many = model.most.Get() > 1;
    m_many->Show(many);
    m_one->Show(!many);
    string32 count;
    xr_sprintf(count, "%zu / %u", model.inside.Size(), model.most.Get());
    m_count->SetText(count);
    m_count->Show(many);
}

void CUIContainerWnd::ShowThings()
{
    const ui::Container& model = ui::container();
    if (model.most.Get() > 1)
    {
        m_one->Show(std::span<const ui::ItemView>{});
        m_many->Show(model.inside);
    }
    else
    {
        m_many->Show(std::span<const ui::ItemView>{});
        ShowOne();
    }
    m_fits->Show(model.fits);
    ShowLook();
}

// As large as there is room for, whatever its size.
void CUIContainerWnd::ShowOne()
{
    const auto& inside = ui::container().inside;
    if (!inside.Empty() && !m_one->CellsCapacity().similar(inside[0].size))
    {
        const Ivector2 size = inside[0].size;
        const float part = std::min({1.f, m_one->GetWidth() / float(size.x * m_one_cell.x), m_one->GetHeight() / float(size.y * m_one_cell.y)});
        m_one->Show(std::span<const ui::ItemView>{});
        m_one->SetCellSize({int(float(m_one_cell.x) * part), int(float(m_one_cell.y) * part)});
        m_one->SetCellsCapacity(size);
    }
    m_one->Show(inside);
}

void CUIContainerWnd::Draw()
{
    inherited::Draw();
    if (m_card->IsShown())
        m_card->Paint();
}

void CUIContainerWnd::Update()
{
    inherited::Update();
    m_binder.Show(ui::container());
    // it was dropped, sold or taken away by a script
    if (ui::container().look->id == ui::ItemView::NoObject)
    {
        HideDialog();
        return;
    }
    if (m_card->IsShown())
        m_card->Update();
}

void CUIContainerWnd::HideCard()
{
    if (!m_card->IsShown())
        return;
    m_card->Hide();
    Stale();
}

void CUIContainerWnd::Move(const CUICellItem& cell)
{
    HideCard();
    const ui::Container& model = ui::container();
    (cell.OwnerList() == m_fits ? model.put : model.take)(cell.id());
}

bool CUIContainerWnd::OnPress(CUICellItem* const cell)
{
    Move(*cell);
    return true;
}

// The button of the choice comes as a double click. The second press of a mouse is no other one.
bool CUIContainerWnd::OnChoice(CUICellItem* const cell)
{
    if (!pInput->iGetAsyncKeyState(MOUSE_1))
        Move(*cell);
    return true;
}

bool CUIContainerWnd::OnLook(CUICellItem* const cell)
{
    if (Device.dwTimeContinual < cell->FocusReceiveTime() + m_card->delay)
        return true;
    if (m_card->shown() != cell->id())
    {
        m_card->Show(cell->id());
        Stale();
    }
    fit_in_rect(m_card.get(), Frect().set(0.f, 0.f, UI_BASE_WIDTH, UI_BASE_HEIGHT), g_bag_window_look->card_edge);
    return true;
}

bool CUIContainerWnd::OnLookAway(CUICellItem*)
{
    HideCard();
    return true;
}

u8 CUIContainerWnd::StateOf(CUICellItem* const cell)
{
    return cell->view().refused ? CUIDragDropListEx::cellRefused : 0;
}

CUIWindow* CUIContainerWnd::PadEntry()
{
    for (CUIDragDropListEx* const list : {m_fits, m_many, m_one})
    {
        if (list->IsShown() && list->ItemsCount())
            return list->GetItemIdx(0);
    }
    return nullptr;
}

bool CUIContainerWnd::OnMouseAction(const float x, const float y, const EUIMessages mouse_action)
{
    if (mouse_action == WINDOW_LBUTTON_DOWN || mouse_action == WINDOW_RBUTTON_DOWN)
    {
        // a click beside the window closes it
        Frect board;
        m_board->GetAbsoluteRect(board);
        if (!board.in(GetUICursor().GetCursorPosition()))
        {
            HideDialog();
            return true;
        }
    }
    inherited::OnMouseAction(x, y, mouse_action);
    return true;
}

bool CUIContainerWnd::OnKeyboardAction(const int dik, const EUIMessages keyboard_action)
{
    if (inherited::OnKeyboardAction(dik, keyboard_action))
        return true;
    const bool inventory = !CPadStage::IsButton(dik) && IsBinded(kINVENTORY, dik);
    if (keyboard_action != WINDOW_KEY_PRESSED ||
        !(inventory || IsBinded(kQUIT, dik) || IsBinded(kUI_BACK, dik, EKeyContext::UI)))
        return false;
    HideDialog();
    return true;
}
