#include "pch.hpp"
#include "UIPropertiesBox.h"
#include "ListBox/UIListBoxItem.h"
#include "XML/UIXmlInitBase.h"
#include "Static/UIShape.h"
#include "xrCore/Tuning.h"

namespace
{
struct ContextMenu
{
    shared_str font;
    float edge, wider;

    void Read(const Tuning::Section& in)
    {
        in(font, "font");
        in(edge, "edge");
        in(wider, "wider");
    }
};
const Tuning::Table<ContextMenu> g_context_menu{"engine_context_menu"};
} // namespace

CUIPropertiesBox::CUIPropertiesBox(CUIPropertiesBox* sub_property_box)
    : CUIFrameWindow(CUIPropertiesBox::GetDebugType())
{
    m_UIListWnd.SetFont(UI().Font().Get(g_context_menu->font));
    m_UIListWnd.SetImmediateSelection(true);

    m_sub_property_box = sub_property_box;
    m_parent_sub_menu = nullptr;
    m_item_sub_menu_initiator = nullptr;
    if (m_sub_property_box)
        m_sub_property_box->SetParentSubMenu(this);
}

CUIPropertiesBox::~CUIPropertiesBox()
{
    R_ASSERT2(!m_sub_property_box || (!m_sub_property_box->IsShown()),
        "child sub menu is in shown mode - he'll tries to hide this menu");
}

void CUIPropertiesBox::InitPropertiesBox(Fvector2 pos, Fvector2 size)
{
    inherited::SetWndPos(pos);
    inherited::SetWndSize(size);

    AttachChild(&m_UIListWnd);

    CUIXml xml_doc;
    const bool loaded = xml_doc.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "actor_menu.xml", false);

    if (!loaded || !xml_doc.NavigateToNode("properties_box")) // SOC and CS compatibility
    {
        xml_doc.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "inventory_new.xml");
        R_ASSERT2(xml_doc.NavigateToNode("properties_box"), "Can't find properties_box in [actor_menu.xml]");
    }

    // a skinned box (shape="..." or <shape>) has no texture to ask for
    if (auto skin = UIShape::ReadSkin(xml_doc, "properties_box", 0))
        SetShapeSkin(std::move(skin));
    else
    {
        LPCSTR t = xml_doc.Read("properties_box:texture", 0, nullptr);
        R_ASSERT2(t, "Please, specify texture for properties_box");
        InitTexture(t);
    }

    CUIXmlInitBase::InitListBox(xml_doc, "properties_box:list", 0, &m_UIListWnd);

    m_UIListWnd.SetWndPos(Fvector2().set(g_context_menu->edge, g_context_menu->edge));
    m_UIListWnd.SetWndSize(Fvector2().set(size.x - g_context_menu->edge * 2, size.y - g_context_menu->edge * 2));
}

void CUIPropertiesBox::SendMessage(CUIWindow* pWnd, s16 msg, void* pData)
{
    if (pWnd == &m_UIListWnd)
    {
        if (msg == LIST_ITEM_CLICKED)
        {
            GetMessageTarget()->SendMessage(this, PROPERTY_CLICKED);
            if (!m_sub_property_box) // i'm the last sub menu
            {
                Hide();
                if (m_parent_sub_menu) // if i have a parent sub menu, close it
                    m_parent_sub_menu->Hide();
            }
        }
    }
    CUIWndCallback::OnEvent(pWnd, msg, pData);
    inherited::SendMessage(pWnd, msg, pData);
}

void CUIPropertiesBox::OnItemReceivedFocus(CUIWindow* w, void* d)
{
    VERIFY(m_sub_property_box);
    if (m_sub_property_box->IsShown() && (w != m_item_sub_menu_initiator))
    {
        m_sub_property_box->Hide();
    }
}

bool CUIPropertiesBox::AddItem(LPCSTR str, void* pData, u32 tag_value)
{
    CUIListBoxItem* itm = m_UIListWnd.AddTextItem(str);
    itm->SetTAG(tag_value);
    itm->SetData(pData);
    if (m_sub_property_box)
    {
        AddCallback(
            itm, WINDOW_FOCUS_RECEIVED, MakeDelegate<&CUIPropertiesBox::OnItemReceivedFocus>(this));
        Register(itm);
    }
    return true;
}
void CUIPropertiesBox::RemoveItemByTAG(u32 tag) { m_UIListWnd.RemoveWindow(m_UIListWnd.GetItemByTAG(tag)); }
void CUIPropertiesBox::RemoveAll() { m_UIListWnd.Clear(); }
void CUIPropertiesBox::Show(const Frect& parent_rect, const Fvector2& point)
{
    // To the right of the point and down; at the edges of the parent, back into it.
    const Fvector2 size = GetWndSize();
    m_last_show_rect = parent_rect;
    Fvector2 at = point;
    if (point.y + size.y > parent_rect.rb.y)
        at.y = point.y - size.y >= parent_rect.lt.y ? point.y - size.y : parent_rect.rb.y - size.y;
    at.x = std::max(std::min(at.x, parent_rect.rb.x - size.x), parent_rect.lt.x);
    at.y = std::max(at.y, parent_rect.lt.y);
    SetWndPos(at);

    inherited::Show(true);
    inherited::Enable(true);

    ResetAll();

    GetParent()->SetCapture(this, true);
    GetParent()->SetKeyboardCapture(this, true);
    UI().Focus().LockToWindow(this);
    m_UIListWnd.Reset();
    if (pInput->IsCurrentInputTypeController())
        m_UIListWnd.SelectFirst();
}

void CUIPropertiesBox::Hide()
{
    CUIWindow::Show(false);
    CUIWindow::Enable(false);

    m_pMouseCapturer = nullptr;

    if (GetParent()->GetMouseCapturer() == this)
        GetParent()->SetCapture(this, false);

    if (GetParent()->GetKeyboardCapturer() == this)
        GetParent()->SetKeyboardCapture(this, false);

    if (UI().Focus().GetLocker())
        UI().Focus().Unlock();

    if (m_sub_property_box)
        m_sub_property_box->Hide();
}

bool CUIPropertiesBox::OnMouseAction(float x, float y, EUIMessages mouse_action)
{
    bool cursor_on_box;

    if (x >= 0 && x < GetWidth() && y >= 0 && y < GetHeight())
        cursor_on_box = true;
    else
        cursor_on_box = false;

    if (mouse_action == WINDOW_LBUTTON_DOWN && !cursor_on_box)
    {
        Hide();
        return true;
    }
    if (mouse_action == WINDOW_RBUTTON_DOWN && !cursor_on_box)
    {
        Hide();
    }
    if (mouse_action == WINDOW_MOUSE_WHEEL_DOWN || mouse_action == WINDOW_MOUSE_WHEEL_UP)
        return true;

    return inherited::OnMouseAction(x, y, mouse_action);
}

// Nothing under the menu scrolls while it is open.
bool CUIPropertiesBox::ScrollAt(const Fvector2& at, const float by)
{
    inherited::ScrollAt(at, by);
    return true;
}

void CUIPropertiesBox::AutoUpdateSize()
{
    Fvector2 sz = GetWndSize();
    // a list higher than the screen turns
    sz.y = std::min(m_UIListWnd.GetItemHeight() * m_UIListWnd.GetSize() + m_UIListWnd.GetVertIndent(), UI_BASE_HEIGHT);
    sz.x = float(m_UIListWnd.GetLongestLength() + m_UIListWnd.GetHorizIndent()) + g_context_menu->wider;
    SetWndSize(sz);
    m_UIListWnd.SetWndSize(GetWndSize());
    m_UIListWnd.UpdateChildrenLenght();
}

CUIListBoxItem* CUIPropertiesBox::GetClickedItem() { return m_UIListWnd.GetSelectedItem(); }
bool CUIPropertiesBox::OnKeyboardAction(int dik, EUIMessages keyboard_action)
{
    if (inherited::OnKeyboardAction(dik, keyboard_action))
        return true;

    EGameActions action = GetBindedAction(dik, EKeyContext::UI);
    if (action == kNOTBINDED)
        action = GetBindedAction(dik);

    switch (action)
    {
    case kFWD:
    case kBACK:
    case kL_STRAFE:
    case kR_STRAFE:
        // Allow player to walk
        return false;

    case kUI_MOVE_LEFT:
    case kUI_MOVE_RIGHT:
    case kUI_MOVE_UP:
    case kUI_MOVE_DOWN:
        // Allow focus system to work
        return false;

    case kUI_BACK:
    case kQUIT:
        Hide();
        return true;
    default: break;
    }
    return true;
}
