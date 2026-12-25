#include "StdAfx.h"
#include "interface/ui/UICellItem.h"
#include "object/frame_systems.h"
#include "xrUICore/Cursor/UICursor.h"
#include "item/inventory_item.h"
#include "interface/ui/UIDragDropListEx.h"
#include "item/eatable_item.h"
#include "xrEngine/xr_level_controller.h"
#include "xrEngine/xr_input.h"
#include "Common/object_broker.h"
#include "interface/ui/UIXmlInit.h"
#include "xrUICore/ProgressBar/UIProgressBar.h"
#include "interface/ui/UIHelper.h"
#include "object/GameObject.h"
#include "object/PhysicsShellHolder.h"
#include "base/inventory_space.h"
#include "xrUICore/Static/UIStaticItem.h"
#include "xrUICore/ui_base.h"
#include "xrUICore/ui_focus.h"
#include "xrUICore/XML/UIXmlInitBase.h"
#include "xrUICore/XML/xrUIXmlParser.h"

CUICellItem* CUICellItem::m_mouse_selected_item = nullptr;

CUICellItem::CUICellItem()
    : CUIStatic("Cell Item")
{
    m_pParentList = nullptr;
    m_custom_draw = nullptr;
    m_text = nullptr;
    m_upgrade = nullptr;
    m_pConditionState = nullptr;
    m_drawn_frame = 0;
    SetAccelerator(0);
    m_b_destroy_childs = true;
    m_selected = false;
    m_select_armament = false;
    m_cur_mark = false;
    m_has_upgrade = false;

    init();

    UI().Focus().RegisterFocusable(this);
}

CUICellItemRef& CUICellItemRef::operator=(CUICellItem* cell)
{
    if (m_cell == cell)
        return *this;

    if (m_cell)
    {
        CUICellItemRef** link = &m_cell->m_refs;
        while (*link != this)
            link = &(*link)->m_next;
        *link = m_next;
    }

    m_cell = cell;
    m_next = cell ? std::exchange(cell->m_refs, this) : nullptr;
    return *this;
}

CUICellItem::~CUICellItem()
{
    while (m_refs)
        *m_refs = nullptr;

    if (m_b_destroy_childs)
        delete_data(m_childs);

    delete_data(m_custom_draw);

    UI().Focus().UnregisterFocusable(this);
}

void CUICellItem::init()
{
    // A screen makes hundreds of cells in one frame: the markup is read once for all of them.
    static CUIXml& uiXml = *xr_new<CUIXml>();
    static u32 read_frame = u32(-1);
    static bool read = false;
    if (std::exchange(read_frame, Device.dwFrame) != Device.dwFrame)
        read = uiXml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "actor_menu_item.xml", false);
    if (!read)
        return;

    m_text = xr_new<CUIStatic>("Text");
    m_text->SetAutoDelete(true);
    AttachChild(m_text);
    CUIXmlInit::InitStatic(uiXml, "cell_item_text", 0, m_text);
    m_text->Show(false);

    m_upgrade = xr_new<CUIStatic>("Upgrade");
    m_upgrade->SetAutoDelete(true);
    AttachChild(m_upgrade);
    CUIXmlInit::InitStatic(uiXml, "cell_item_upgrade", 0, m_upgrade);
    m_upgrade_pos = m_upgrade->GetWndPos();
    m_upgrade->Show(false);

    // Try progress first and then progess
    m_pConditionState = UIHelper::CreateProgressBar(uiXml, "condition_progress_bar", this, false);

    if (!m_pConditionState)
        m_pConditionState = UIHelper::CreateProgressBar(uiXml, "condition_progess_bar", this, false);

    if (m_pConditionState)
        m_pConditionState->Show(true);
}

void CUICellItem::Draw()
{
    m_drawn_frame = Device.dwFrame;

    inherited::Draw();
    if (m_custom_draw)
        m_custom_draw->OnDraw(this);
};

void CUICellItem::Update()
{
    // A cell of its own, outside the grids (the weapon wheel), lies as it is.
    EnableHeading(m_pParentList && m_pParentList->GetVerticalPlacement());
    if (Heading())
    {
        SetHeading(90.0f * (PI / 180.0f));
        SetHeadingPivot(Fvector2().set(0.0f, 0.0f), Fvector2().set(0.0f, GetWndSize().y), true);
    }
    else
        ResetHeadingPivot();

    inherited::Update();

    // Outside a list the cell is as large as its owner made it: its text keeps to the bottom as in a list.
    if (!m_pParentList && m_text)
        m_text->SetWndPos({ 1.f, GetHeight() - m_text->GetHeight() - 2.f });

    if (m_pParentList && CursorOverWindow())
    {
        Frect clientArea;
        m_pParentList->GetClientArea(clientArea);
        Fvector2 cp = GetUICursor().GetCursorPosition();
        if (clientArea.in(cp))
            GetMessageTarget()->SendMessage(this, DRAG_DROP_ITEM_FOCUSED_UPDATE, nullptr);
    }

    PIItem item = this->item();
    m_has_upgrade = item ? item->has_any_upgrades() : false;
    if (m_upgrade)
    {
        if (item)
        {
            Fvector2 pos;
            pos.set(m_upgrade_pos);
            if (ChildsCount())
            {
                const float textSize = m_text ? m_text->GetWndSize().x : 0.f;
                pos.x += textSize + 2.0f;
            }
            m_upgrade->SetWndPos(pos);
        }
        m_upgrade->Show(m_has_upgrade);
    }

}

bool CUICellItem::OnMouseAction(float x, float y, EUIMessages mouse_action)
{
    if (mouse_action == WINDOW_LBUTTON_DOWN)
    {
        GetMessageTarget()->SendMessage(this, DRAG_DROP_ITEM_LBUTTON_CLICK, nullptr);
        GetMessageTarget()->SendMessage(this, DRAG_DROP_ITEM_SELECTED, nullptr);
        m_mouse_selected_item = this;
        return false;
    }
    else if (mouse_action == WINDOW_MOUSE_MOVE)
    {
        if (pInput->iGetAsyncKeyState(MOUSE_1) && m_mouse_selected_item && m_mouse_selected_item == this)
        {
            GetMessageTarget()->SendMessage(this, DRAG_DROP_ITEM_DRAG, nullptr);
            return true;
        }
    }
    else if (mouse_action == WINDOW_LBUTTON_DB_CLICK)
    {
        GetMessageTarget()->SendMessage(this, DRAG_DROP_ITEM_DB_CLICK, nullptr);
        return true;
    }
    else if (mouse_action == WINDOW_RBUTTON_DOWN)
    {
        GetMessageTarget()->SendMessage(this, DRAG_DROP_ITEM_RBUTTON_CLICK, nullptr);
        return true;
    }

    m_mouse_selected_item = nullptr;
    return false;
};

bool CUICellItem::OnKeyboardAction(int dik, EUIMessages keyboard_action)
{
    if (WINDOW_KEY_PRESSED == keyboard_action)
    {
        if (GetAccelerator() == dik)
        {
            GetMessageTarget()->SendMessage(this, DRAG_DROP_ITEM_DB_CLICK, nullptr);
            return true;
        }
        if (CursorOverWindow())
        {
            const auto [x, y] = UI().GetUICursor().GetCursorPosition();
            switch (GetBindedAction(dik, EKeyContext::UI))
            {
            case kUI_ACCEPT:
                return OnMouseAction(x, y, WINDOW_LBUTTON_DB_CLICK);
            case kUI_ACTION_1:
                return OnMouseAction(x, y, WINDOW_RBUTTON_DOWN);
            default: break;
            } // switch (GetBindedAction(dik, EKeyContext::UI))
        }
    }
    return inherited::OnKeyboardAction(dik, keyboard_action);
}

CUIDragItem* CUICellItem::CreateDragItem()
{
    CUIDragItem* tmp;
    tmp = xr_new<CUIDragItem>(this);
    Frect r;
    GetAbsoluteRect(r);

    if (m_UIStaticItem.GetFixedLTWhileHeading())
    {
        float t1, t2;
        t1 = r.width();
        t2 = r.height() * UI().get_current_kx();

        Fvector2 cp = GetUICursor().GetCursorPosition();

        r.lt.x = (cp.x - t2 / 2.0f);
        r.lt.y = (cp.y - t1 / 2.0f);
        r.rb.x = r.lt.x + t2;
        r.rb.y = r.lt.y + t1;
    }
    tmp->Init(GetShader(), r, GetUIStaticItem().GetTextureRect());
    return tmp;
}

void CUICellItem::SetOwnerList(CUIDragDropListEx* p)
{
    m_pParentList = p;
    if (p && m_text)
    {
        Ivector2 itemGridSize = GetGridSize();
        if (p->GetVerticalPlacement())
            std::swap(itemGridSize.x, itemGridSize.y);

        const Ivector2 cellSize = p->CellSize();
        const Ivector2 cellSpacing = p->CellsSpacing();
        const float y = itemGridSize.y * (cellSize.y + cellSpacing.y) - m_text->GetHeight() - 2.f;
        m_text->SetWndPos({1.f, y});
    }
}

void CUICellItem::UpdateConditionProgressBar()
{
    if (!m_pConditionState)
        return;

    if (m_pParentList && m_pParentList->GetConditionProgBarVisibility())
    {
        PIItem itm = item();

        if (itm && itm->IsUsingCondition())
        {
            if (itm->object().cast_explosive())
            {
                m_pConditionState->Show(false);
                return;
            }

            float cond = itm->GetCondition();

            // Cell widgets are pooled: the eatable branch below switches the gradient and the
            // background off and nothing switched them back, so one food item stripped the
            // gradient from every condition bar drawn after it. Reset to the defaults per item.
            m_pConditionState->UseGradient(true);
            m_pConditionState->ShowBackground(true);

            CEatableItem* eitm = smart_cast<CEatableItem*>(itm);
            if (eitm)
            {
                const u8 max_uses = eitm->GetMaxUses();
                if (max_uses > 0)
                {
                    const u8 remaining_uses = eitm->GetRemainingUses();

                    if (max_uses < 8)
                        m_pConditionState->ShowBackground(false);

                    if (remaining_uses < 1)
                        cond = 0.f;
                    else if (max_uses > 8)
                        cond = (float)remaining_uses / (float)max_uses;
                    else
                        cond = (float)remaining_uses * 0.125f - 0.0625f;

                    m_pConditionState->UseGradient(false);
                }
            }

            Ivector2 itm_grid_size = GetGridSize();
            if (m_pParentList->GetVerticalPlacement())
                std::swap(itm_grid_size.x, itm_grid_size.y);

            Ivector2 cell_size = m_pParentList->CellSize();
            Ivector2 cell_space = m_pParentList->CellsSpacing();
            float x = 1.f;
            float y = itm_grid_size.y * (cell_size.y + cell_space.y) - m_pConditionState->GetHeight() - 2.f;

            m_pConditionState->SetWndPos(Fvector2().set(x, y));
            m_pConditionState->SetProgressPos(iCeil(cond * 13.0f) / 13.0f);
            m_pConditionState->Show(true);
            return;
        }
    }
    m_pConditionState->Show(false);
}

bool CUICellItem::EqualTo(CUICellItem* itm)
{
    return (m_grid_size.x == itm->GetGridSize().x) && (m_grid_size.y == itm->GetGridSize().y);
}

u32 CUICellItem::ChildsCount() { return u32(m_childs.size()); }
void CUICellItem::PushChild(CUICellItem* c)
{
    R_ASSERT(c->ChildsCount() == 0);
    VERIFY(this != c);
    m_childs.push_back(c);
    UpdateItemText();
}

CUICellItem* CUICellItem::PopChild(CUICellItem* needed)
{
    CUICellItem* itm = m_childs.back();
    m_childs.pop_back();

    if (needed)
    {
        if (itm != needed)
            std::swap(itm->m_item, needed->m_item);
    }
    else
    {
        std::swap(itm->m_item, m_item);
    }
    UpdateItemText();
    R_ASSERT(itm->ChildsCount() == 0);
    itm->SetOwnerList(nullptr);
    return itm;
}

bool CUICellItem::HasChild(CUICellItem* item)
{
    return (m_childs.end() != std::find(m_childs.begin(), m_childs.end(), item));
}

void CUICellItem::UpdateItemText()
{
    string32 tempStr;
    pcstr finalText = nullptr;
    if (ChildsCount())
    {
        xr_sprintf(tempStr, "x%d", ChildsCount() + 1);
        finalText = tempStr;
    }

    if (m_text)
    {
        m_text->Show(nullptr != finalText);
        m_text->SetText(finalText);
    }
    else
    {
        this->SetText(finalText);
    }
}

void CUICellItem::Mark(bool status) { m_cur_mark = status; }
void CUICellItem::SetCustomDraw(ICustomDrawCellItem* c)
{
    if (m_custom_draw)
        xr_delete(m_custom_draw);
    m_custom_draw = c;
}

// -------------------------------------------------------------------------------------------------

CUIDragItem::CUIDragItem(CUICellItem* parent)
    : CUIWindow(CUIDragItem::GetDebugType()), m_static("Static")
{
    m_pParent = parent;
    AttachChild(&m_static);
    Device.overlays.Add(this, CRenderDevice::OverlayCarriedItem);
    GameFrame::windows.Add(this, GameFrame::DraggedItem);
    VERIFY(m_pParent->GetMessageTarget());
}

CUIDragItem::~CUIDragItem()
{
    Device.overlays.Remove(this);
    GameFrame::windows.Remove(this);
    delete_data(m_custom_draw);
}

void CUIDragItem::SetCustomDraw(ICustomDrawDragItem* c)
{
    if (m_custom_draw)
        xr_delete(m_custom_draw);
    m_custom_draw = c;
}

void CUIDragItem::Init(const ui_shader& sh, const Frect& rect, const Frect& text_rect)
{
    SetWndRect(rect);
    m_static.SetShader(sh);
    m_static.SetTextureRect(text_rect);
    m_static.SetWndPos(Fvector2().set(0.0f, 0.0f));
    m_static.SetWndSize(GetWndSize());
    m_static.TextureOn();
    m_static.SetTextureColor(color_rgba(255, 255, 255, 170));
    m_static.SetStretchTexture(true);
    m_pos_offset.sub(rect.lt, GetUICursor().GetCursorPosition());
}

bool CUIDragItem::OnMouseAction(float x, float y, EUIMessages mouse_action)
{
    if (mouse_action == WINDOW_LBUTTON_UP)
    {
        m_pParent->GetMessageTarget()->SendMessage(m_pParent, DRAG_DROP_ITEM_DROP, nullptr);
        return true;
    }
    return false;
}

void CUIDragItem::OnRender() { Draw(); }
void CUIDragItem::OnFrame() { Update(); }
void CUIDragItem::Draw()
{
    Fvector2 tmp;
    tmp.sub(GetWndPos(), GetUICursor().GetCursorPosition());
    tmp.sub(m_pos_offset);
    tmp.mul(-1.0f);
    MoveWndDelta(tmp);
    inherited::Draw();
    if (m_custom_draw)
        m_custom_draw->OnDraw(this);
}

void CUIDragItem::SetBackList(CUIDragDropListEx* l)
{
    if (m_back_list)
        m_back_list->OnDragEvent(this, false);

    m_back_list = l;

    if (m_back_list)
        l->OnDragEvent(this, true);
}

Fvector2 CUIDragItem::GetPosition() { return Fvector2().add(m_pos_offset, GetUICursor().GetCursorPosition()); }
