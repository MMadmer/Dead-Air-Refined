#include "pch.hpp"
#include "xrInterface/Views/Items/UICellItem.h"
#include "xrInterface/Views/Items/ItemCellLook.h"
#include "xrInterface/Views/Items/UIDragDropListEx.h"
#include "xrInterface/Views/Kit/UIHelper.h"

#include "Common/object_broker.h"
#include "xrEngine/device.h"
#include "xrEngine/xr_input.h"
#include "xrEngine/xr_level_controller.h"
#include "xrUICore/Cursor/UICursor.h"
#include "xrUICore/ProgressBar/UIProgressBar.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/XML/xrUIXmlParser.h"
#include "xrUICore/ui_base.h"
#include "xrUICore/ui_focus.h"

CUICellItem* CUICellItem::m_mouse_selected_item = nullptr;

namespace
{
// The layout that has the node. The parts of a cell stood in actor_menu_item.xml, and there a mod may have its own. A
// screen makes hundreds of cells in one frame: each layout is read once for all of them.
CUIXml* cell_layout(pcstr node)
{
    struct SLayout
    {
        pcstr name;
        CUIXml* xml;
        bool read;
    };
    static SLayout layouts[] = {
        {"actor_menu_item.xml", xr_new<CUIXml>(), false},
        {"actor_menu_cell.xml", xr_new<CUIXml>(), false},
    };
    static u32 read_frame = u32(-1);
    if (std::exchange(read_frame, Device.dwFrame) != Device.dwFrame)
        for (SLayout& layout : layouts)
            layout.read = layout.xml->Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, layout.name, false);
    for (const SLayout& layout : layouts)
        if (layout.read && layout.xml->NavigateToNode(node, 0))
            return layout.xml;
    return nullptr;
}

SUIShapeStyle* comb_of(CUIWindow& window)
{
    SUIShapeSkin* skin = window.GetShapeSkin();
    if (!skin || skin->looks[SUIShapeSkin::Normal].kind != SUIShapeStyle::Kind::Ticks)
        return nullptr;
    return &skin->looks[SUIShapeSkin::Normal];
}

// What stands at an end of a scale stays there whatever its length.
void lengthen(CUIWindow& piece, float by)
{
    const float middle = piece.GetWidth() * 0.5f;
    piece.SetWidth(piece.GetWidth() + by);
    for (CUIWindow* child : piece.GetChildWndList())
    {
        const Fvector2 at = child->GetWndPos();
        if (at.x >= middle)
            child->SetWndPos({at.x + by, at.y});
        else if (at.x + child->GetWidth() > middle)
            lengthen(*child, by);
    }
}

void set_length(CUIProgressBar& bar, float width)
{
    const float by = width - bar.GetWidth();
    if (fis_zero(by, 0.01f))
        return;
    bar.SetWidth(width);
    bar.m_UIProgressItem.SetWidth(width);
    lengthen(bar.m_UIBackgroundItem, by);
}

bool in_portions(const ui::ItemView& view) { return !view.rounds && view.uses >= 0 && view.uses_most > 1; }

// One block for each portion, as wide as the place lets them be.
void show_portions(CUIProgressBar& bar, SUIShapeStyle& comb, int portions, float width)
{
    const float across = UI().ClientToScreenScaledX(1.f), unit = UI().ClientToScreenScaledY(1.f);
    const float gap = std::max(1.f, std::round(comb.gap * unit));
    const float count = float(portions);
    const float step = std::max(gap + 1.f, std::floor(std::min(g_item_cell_look->portion_step * unit, (width * across + gap) / count)));
    comb.gap = gap / unit;
    comb.segment = step / unit;
    set_length(bar, (count * step - gap + 1.f) / across);
    bar.m_UIProgressItem.Stale();
}
} // namespace

CUICellItem::CUICellItem(const ui::ItemView& view) : CUIStatic("Cell Item"), m_view(view)
{
    UpdateItemText();
    UpdateConditionProgressBar();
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
    if (m_mouse_selected_item == this)
        m_mouse_selected_item = nullptr;

    delete_data(m_childs);

    UI().Focus().UnregisterFocusable(this);
}

void CUICellItem::Show(const ui::ItemView& view)
{
    if (m_view == view)
        return;
    m_view = view;
    UpdateItemText();
    UpdateConditionProgressBar();
    Stale();
}

void CUICellItem::Draw()
{
    PlaceParts();
    inherited::Draw();
}

void CUICellItem::DrawTexture()
{
    if (!m_bTextureEnable)
        return;

    const bool upright = m_pParentList && m_pParentList->GetVerticalPlacement();
    u32 color = GetTextureColor();
    if (m_carried && m_childs.empty())
        color = subst_alpha(color, color_get_A(color) * g_item_cell_look->pale / 255);

    Frect rect;
    GetAbsoluteRect(rect);
    ItemPicture::Draw(m_view, ItemPicture::Fit(m_view, rect, upright), upright, color);
}

// The number keeps to the right lower corner, the wear to the left one, as far from it as their nodes say.
void CUICellItem::PlaceParts()
{
    if (m_text && m_text->GetVisible())
        m_text->SetWndPos({GetWidth() - m_text->GetWidth() - m_text_margin.x,
            GetHeight() - m_text->GetHeight() - m_text_margin.y});
    if (!m_wear || !m_wear->GetVisible())
        return;
    m_wear->SetWndPos({m_wear_margin.x, GetHeight() - m_wear->GetHeight() - m_wear_margin.y});
    ShowWear(*m_wear, m_view, std::min(m_wear_width, std::max(GetWidth() - 2.f * m_wear_margin.x, 1.f)),
        g_item_cell_look->wear_steps);
}

void CUICellItem::ShowWear(CUIProgressBar& bar, const ui::ItemView& view, float width, float steps)
{
    CUIStatic& fill = bar.m_UIProgressItem;
    const bool portions = in_portions(view);
    const auto show = [&](float share)
    {
        const float least = bar.GetRange_min();
        bar.ForceSetProgressPos(least + share * (bar.GetRange_max() - least));
    };

    const float share = portions ? std::clamp(float(view.uses) / float(view.uses_most), 0.f, 1.f) : view.condition;
    bar.UseGradient(!portions);
    bar.ShowPercent(portions ? -1.f : share);
    if (SUIShapeStyle* comb = comb_of(fill))
    {
        const bool counted = portions && view.uses_most <= g_item_cell_look->portions_counted;
        bar.ShowBackground(!counted);
        if (counted)
            show_portions(bar, *comb, view.uses_most, width);
        else
            set_length(bar, width);
        show(share);

        // A layout that names no colours of its own has the theme's three degrees.
        Fcolor least, middle, most;
        bool with_middle;
        if (!bar.GetFillTint(least, middle, most, with_middle))
        {
            u32 color = 0xFFFFFFFF;
            UITheme::Color((portions ? g_item_cell_look->wear_colors[0] : g_item_worn_from->ColorOf(share, 1.f)).c_str(), color);
            fill.SetTextureColor(color);
        }
        return;
    }

    // A picture of a scale: so many steps of wear, or one segment of the picture for each portion.
    const int segments = g_item_cell_look->scale_portions;
    set_length(bar, width);
    bar.ShowBackground(!portions || view.uses_most >= segments);
    if (!portions)
        show(float(iCeil(share * steps)) / steps);
    else if (view.uses_most > segments || !view.uses)
        show(share);
    else
        show((float(view.uses) - 0.5f) / float(segments));
}

void CUICellItem::UpdateItemText()
{
    int count = 0;
    if (m_view.rounds)
    {
        count = m_carried ? 0 : std::max(m_view.uses, 0);
        for (const CUICellItem* child : m_childs)
            count += std::max(child->m_view.uses, 0);
    }
    else if (const int things = int(ChildsCount()) + (m_carried ? 0 : 1); things > 1)
        count = things;
    else if (m_view.inside > 1)
        count = int(m_view.inside);
    ShowCount(count);

    if (m_view.upgraded && !m_upgrade)
        if (CUIXml* xml = cell_layout("cell_item_upgrade"))
            m_upgrade = UIHelper::CreateStatic(*xml, "cell_item_upgrade", this, false);
    if (m_upgrade)
        m_upgrade->SetVisible(m_view.upgraded);
}

void CUICellItem::ShowCount(int count)
{
    if (count > 0 && !m_text)
    {
        CUIXml* xml = cell_layout("cell_item_text");
        m_text = xml ? UIHelper::CreateStatic(*xml, "cell_item_text", this, false) : nullptr;
        if (m_text)
        {
            m_text_margin = m_text->GetWndPos();
            m_text_size = m_text->GetWndSize();
        }
    }
    if (!m_text)
        return;

    m_text->SetVisible(count > 0);
    if (count <= 0)
        return;
    string16 text;
    xr_sprintf(text, "%d", count);
    m_text->SetText(text);
    m_text->AdjustWidthToText();
    // The plate stands out from the number by a part of its own height.
    const float around = m_text_size.y * g_item_cell_look->plate_around * UI().get_current_kx();
    m_text->SetWidth(std::max(m_text_size.x, m_text->GetWidth() + around));
}

void CUICellItem::UpdateConditionProgressBar()
{
    const bool shown = m_pParentList && m_pParentList->GetConditionProgBarVisibility() &&
        (m_view.condition >= 0.f || in_portions(m_view));
    if (shown && !m_wear)
    {
        // the first is the name Dead Air's layouts have
        for (const pcstr node : {"condition_progess_bar", "condition_progress_bar"})
            if (CUIXml* xml = m_wear ? nullptr : cell_layout(node))
                m_wear = UIHelper::CreateProgressBar(*xml, node, this, false);
        if (m_wear)
        {
            m_wear_margin = m_wear->GetWndPos();
            m_wear_width = m_wear->GetWidth();
        }
    }
    if (m_wear)
        m_wear->SetVisible(shown);
}

void CUICellItem::Carry(bool carried)
{
    m_carried = carried;
    UpdateItemText();
}

void CUICellItem::Update()
{
    inherited::Update();

    if (!m_pParentList || !CursorOverWindow())
        return;
    if (InSight())
        GetMessageTarget()->SendMessage(this, DRAG_DROP_ITEM_FOCUSED_UPDATE, nullptr);
    else
        OnFocusLost();
}

// Whether the cursor stands on what the list shows of the cell: the rest of it lies under other windows.
bool CUICellItem::InSight() const
{
    if (!m_pParentList)
        return true;
    Frect area;
    m_pParentList->GetClientArea(area);
    return area.in(GetUICursor().GetCursorPosition());
}

void CUICellItem::OnFocusReceive()
{
    if (InSight())
        inherited::OnFocusReceive();
}

bool CUICellItem::OnMouseAction(float /*x*/, float /*y*/, EUIMessages mouse_action)
{
    switch (mouse_action)
    {
    case WINDOW_LBUTTON_DOWN:
        m_mouse_selected_item = this;
        GetMessageTarget()->SendMessage(this, DRAG_DROP_ITEM_LBUTTON_CLICK, nullptr);
        // The answer may have taken the cell away.
        if (m_mouse_selected_item == this)
            GetMessageTarget()->SendMessage(this, DRAG_DROP_ITEM_SELECTED, nullptr);
        return false;
    case WINDOW_MOUSE_MOVE:
        if (m_mouse_selected_item == this && pInput->iGetAsyncKeyState(MOUSE_1))
        {
            GetMessageTarget()->SendMessage(this, DRAG_DROP_ITEM_DRAG, nullptr);
            return true;
        }
        break;
    case WINDOW_LBUTTON_DB_CLICK: GetMessageTarget()->SendMessage(this, DRAG_DROP_ITEM_DB_CLICK, nullptr); return true;
    case WINDOW_RBUTTON_DOWN: GetMessageTarget()->SendMessage(this, DRAG_DROP_ITEM_RBUTTON_CLICK, nullptr); return true;
    default: break;
    }

    m_mouse_selected_item = nullptr;
    return false;
}

// The button of the choice sends the thing where a double click would; held, it takes the thing into the hand.
bool CUICellItem::OnKeyboardAction(int dik, EUIMessages keyboard_action)
{
    const EGameActions bound = GetBindedAction(dik, EKeyContext::UI);
    if (!CursorOverWindow() || (bound != kUI_ACCEPT && bound != kUI_ACTION_1))
    {
        if (bound == kUI_ACCEPT)
            m_pressed_at = 0;
        return inherited::OnKeyboardAction(dik, keyboard_action);
    }

    if (bound == kUI_ACTION_1)
    {
        if (keyboard_action != WINDOW_KEY_PRESSED)
            return false;
        GetMessageTarget()->SendMessage(this, DRAG_DROP_ITEM_RBUTTON_CLICK, nullptr);
        return true;
    }

    switch (keyboard_action)
    {
    case WINDOW_KEY_PRESSED:
        m_pressed_at = std::max(Device.dwTimeContinual, 1u);
        // Outside the lists nothing is carried.
        if (m_pParentList)
            return true;
        break;
    case WINDOW_KEY_HOLD:
        if (!m_pressed_at)
            return false;
        if (Device.dwTimeContinual - m_pressed_at >= g_item_cell_look->hold_to_carry)
        {
            m_pressed_at = 0;
            GetMessageTarget()->SendMessage(this, DRAG_DROP_ITEM_DRAG, this);
        }
        return true;
    case WINDOW_KEY_RELEASED:
        if (!m_pressed_at)
            return false;
        break;
    default: return false;
    }

    m_pressed_at = 0;
    GetMessageTarget()->SendMessage(this, DRAG_DROP_ITEM_DB_CLICK, nullptr);
    return true;
}

CUIDragItem* CUICellItem::CreateDragItem(bool by_pad)
{
    const bool upright = m_pParentList && m_pParentList->GetVerticalPlacement();
    Frect cell;
    GetAbsoluteRect(cell);
    Frect hand = ItemPicture::Fit(m_view, cell, upright);
    if (upright || by_pad)
    {
        // In the hand it lies as its picture does.
        const Fvector2 size{float(std::max(m_view.size.x, 1)), float(std::max(m_view.size.y, 1))};
        const float side = hand.height() / (upright ? size.x : size.y);
        const Fvector2 half{size.x * side * UI().get_current_kx() * 0.5f, size.y * side * 0.5f};
        const Fvector2 cursor = GetUICursor().GetCursorPosition();
        hand.set(cursor.x - half.x, cursor.y - half.y, cursor.x + half.x, cursor.y + half.y);
    }
    return xr_new<CUIDragItem>(this, hand, by_pad);
}

void CUICellItem::SetOwnerList(CUIDragDropListEx* list)
{
    if (m_pParentList == list)
        return;
    m_pParentList = list;
    UpdateConditionProgressBar();
    Stale();
}

bool CUICellItem::EqualTo(CUICellItem* other) { return m_view.stack && m_view.stack == other->m_view.stack; }

void CUICellItem::PushChild(CUICellItem* cell)
{
    R_ASSERT(cell->ChildsCount() == 0);
    VERIFY(this != cell);
    m_childs.push_back(cell);
    UpdateItemText();
}

CUICellItem* CUICellItem::PopChild(CUICellItem* needed)
{
    CUICellItem* cell = m_childs.back();
    m_childs.pop_back();

    CUICellItem* other = needed ? needed : this;
    if (cell != other)
    {
        const ui::ItemView taken = other->m_view;
        other->Show(cell->m_view);
        cell->Show(taken);
    }
    UpdateItemText();
    R_ASSERT(cell->ChildsCount() == 0);
    cell->SetOwnerList(nullptr);
    return cell;
}

bool CUICellItem::HasChild(const CUICellItem* cell) const { return std::ranges::contains(m_childs, cell); }

// -------------------------------------------------------------------------------------------------

CUIDragItem::CUIDragItem(CUICellItem* parent, const Frect& rect, bool by_pad)
    : CUIWindow(CUIDragItem::GetDebugType()), m_view(parent->view()), m_by_pad(by_pad)
{
    VERIFY(parent->GetMessageTarget());
    m_pParent = parent;
    SetWndRect(rect);
    m_pos_offset.sub(rect.lt, GetUICursor().GetCursorPosition());
    m_pParent->Carry(true);
    Device.overlays.Add(this, CRenderDevice::OverlayCarriedItem);
}

CUIDragItem::~CUIDragItem()
{
    Device.overlays.Remove(this);
    if (m_pParent)
        m_pParent->Carry(false);
}

void CUIDragItem::SetCustomDraw(ICustomDrawDragItem* c)
{
    m_custom_draw.reset(c);
    Stale();
}

bool CUIDragItem::OnMouseAction(float /*x*/, float /*y*/, EUIMessages mouse_action)
{
    if (mouse_action != WINDOW_LBUTTON_UP)
        return false;
    Put();
    return true;
}

// The answer deletes this window.
void CUIDragItem::Put()
{
    if (m_pParent)
        m_pParent->GetMessageTarget()->SendMessage(m_pParent, DRAG_DROP_ITEM_DROP, nullptr);
}

// Taken by a gamepad, the thing stays in the hand when the button is let go; the next press puts it, the way back
// returns it. Everything else goes on to whoever steps from place to place.
bool CUIDragItem::OnKeyboardAction(int dik, EUIMessages keyboard_action)
{
    if (!m_by_pad)
        return false;

    switch (GetBindedAction(dik, EKeyContext::UI))
    {
    case kUI_BACK:
        if (keyboard_action == WINDOW_KEY_PRESSED && m_pParent && m_pParent->OwnerList())
            m_pParent->OwnerList()->CancelDrag();
        return true;
    case kUI_ACCEPT:
        if (keyboard_action == WINDOW_KEY_PRESSED)
            m_button_down = true;
        // Between the lists it stays in the hand.
        else if (keyboard_action == WINDOW_KEY_RELEASED && m_button_down && m_back_list)
            Put();
        return true;
    default: return false;
    }
}

void CUIDragItem::OnRender()
{
    // By whole pixels, or the picture swims on its way.
    const auto whole = [](float units, float pixel) { return std::round(units * pixel) / pixel; };
    const Fvector2 at = GetPosition();
    SetScale(UI().Space());
    SetMotion({whole(at.x - GetWndPos().x, UI().ClientToScreenScaledX(1.f)),
        whole(at.y - GetWndPos().y, UI().ClientToScreenScaledY(1.f))});
    m_surface.Show(*this);
}

void CUIDragItem::Draw()
{
    Frect rect;
    GetAbsoluteRect(rect);
    u32 shade = 0;
    if (UITheme::Color("shade", shade))
    {
        const Fvector2& aside = g_item_cell_look->carried_shade;
        ItemPicture::Draw(m_view, Frect(rect).add(aside.x * UI().get_current_kx(), aside.y), false, shade);
    }
    ItemPicture::Draw(m_view, rect, false, 0xFFFFFFFF);
    if (m_custom_draw)
        m_custom_draw->OnDraw(this);
}

void CUIDragItem::SetBackList(CUIDragDropListEx* l)
{
    if (m_back_list == l)
        return;
    if (m_back_list)
        m_back_list->OnDragEvent(this, false);

    m_back_list = l;

    if (m_back_list)
        l->OnDragEvent(this, true);
}

Fvector2 CUIDragItem::GetFirstCell() const
{
    const Fvector2 at = GetPosition();
    return {at.x + GetWidth() * 0.5f / float(std::max(m_view.size.x, 1)),
        at.y + GetHeight() * 0.5f / float(std::max(m_view.size.y, 1))};
}

Fvector2 CUIDragItem::GetPosition() const { return Fvector2().add(m_pos_offset, GetUICursor().GetCursorPosition()); }

xr_string CUICellItem::Spoken() const
{
    xr_string words = m_view.name.size() ? m_view.name.c_str() : "";
    if (const u32 count = ChildsCount() + 1; count > 1)
        words += ", " + xr_string(std::to_string(count).c_str());
    return words;
}
