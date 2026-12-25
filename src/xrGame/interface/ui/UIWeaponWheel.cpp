// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "interface/ui/UIWeaponWheel.h"

#include "interface/ui/UICellItemFactory.h"
#include "interface/ui/UIHelper.h"
#include "player/Actor.h"
#include "item/Inventory.h"
#include "object/Level.h"
#include "item/WeaponMagazined.h"
#include "player/da_pda3d.h"
#include "xrEngine/xr_input.h"
#include "xrEngine/xr_level_controller.h"
#include "xrUICore/XML/xrUIXmlParser.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "interface/ui/UICellItem.h"
#include "item/Weapon.h"
#include "xrEngine/IGame_Level.h"
#include "base/inventory_space.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Static/UIShapeStyle.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/ui_base.h"
#include "xrUICore/ui_defs.h"

struct CUIWeaponWheel::Place
{
    u16 slot;
    EGameActions action;
    pcstr title;
};

// Clockwise from the top: what fires on the upper half, what helps on the lower.
const CUIWeaponWheel::Place CUIWeaponWheel::s_places[Places] = {
    { INV_SLOT_3, kWPN_3, "st_wheel_main" },
    { INV_SLOT_2, kWPN_2, "st_wheel_second" },
    { SIDEARM_SLOT, kWPN_5, "st_wheel_sidearm" },
    { GRENADE_SLOT, kWPN_4, "st_wheel_grenade" },
    { BOLT_SLOT, kWPN_6, "st_wheel_bolt" },
    { DETECTOR_SLOT, kDETECTOR, "st_wheel_detector" },
    { NVD_SLOT, kNIGHT_VISION, "st_wheel_night_vision" },
    { TORCH_SLOT, kTORCH, "st_wheel_torch" },
    { BINOCULAR_SLOT, kWPN_7, "st_wheel_binoculars" },
    { KNIFE_SLOT, kWPN_1, "st_wheel_knife" },
};

namespace
{
constexpr float Sector = PI_MUL_2 / 10.f;

bool Weapons(u16 slot)
{
    return (slot >= KNIFE_SLOT && slot <= BOLT_SLOT) || slot == BINOCULAR_SLOT;
}

u32 Faded(u32 color, float alpha) { return subst_alpha(color, iFloor(color_get_A(color) * alpha + 0.5f)); }
} // namespace

CUIWeaponWheel::CUIWeaponWheel() : CUIWindow("Weapon wheel")
{
    CUIXml xml;
    xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_weapon_wheel.xml");
    constexpr pcstr node = "weapon_wheel";
    const auto number = [&](pcstr name, float& value) { value = xml.ReadAttribFlt(node, 0, name, value); };
    number("outer", m_look.outer);
    number("inner", m_look.inner);
    number("gap", m_look.gap);
    number("dead", m_look.dead);
    number("hold", m_look.hold);
    number("rim_width", m_look.rim_width);
    number("cell", m_look.cell);
    const auto color = [&](pcstr name, u32 fallback) { return UIShape::ParseColor(xml.ReadAttrib(node, 0, name, nullptr), fallback); };
    m_look.plate = color("plate", 0xD0141414);
    m_look.plate_inner = color("plate_inner", 0x90141414);
    m_look.empty = color("empty", 0x60141414);
    m_look.empty_inner = color("empty_inner", 0x30141414);
    m_look.chosen = color("chosen", 0xF04A4742);
    m_look.chosen_inner = color("chosen_inner", 0xC02E2C29);
    m_look.rim = color("rim", 0x40E2E0DA);
    m_look.held = color("held", 0xFFE2E0DA);

    SetWndRect(Frect().set(0.f, 0.f, UI_BASE_WIDTH, UI_BASE_HEIGHT));
    m_title = UIHelper::CreateStatic(xml, "weapon_wheel:title", this);
    m_detail = UIHelper::CreateStatic(xml, "weapon_wheel:detail", this);
}

CActor* CUIWeaponWheel::Player()
{
    CActor* actor = g_pGameLevel ? smart_cast<CActor*>(Level().CurrentEntity()) : nullptr;
    return actor && actor->g_Alive() && !actor->inventory_disabled() ? actor : nullptr;
}

CInventoryItem* CUIWeaponWheel::ItemOf(const CActor& actor, const Place& place)
{
    return actor.inventory().ItemFromSlot(place.slot);
}

void CUIWeaponWheel::Press()
{
    m_pressed = Player() != nullptr;
    m_pressed_at = Device.ContinualSeconds();
}

void CUIWeaponWheel::Release()
{
    if (!m_pressed)
        return;
    // Closed first: the key of the choice is not one that cancels the wheel.
    const bool open = m_open;
    Close();
    if (open)
        Choose();
    else
        LastWeapon();
}

void CUIWeaponWheel::Cancel() { Close(); }

void CUIWeaponWheel::Open()
{
    m_open = true;
    m_opened_at = Device.ContinualSeconds();
    m_selected = -1;
    m_mouse = {};
    Fill();
    Select(-1);
}

void CUIWeaponWheel::Close()
{
    m_open = m_pressed = false;
    for (CUICellItem*& cell : m_cell)
    {
        if (cell)
            DetachChild(cell);
        cell = nullptr;
    }
}

void CUIWeaponWheel::Fill()
{
    CActor* actor = Player();
    if (!actor)
        return;

    const float kx = UI().get_current_kx();
    const float middle = (m_look.outer + m_look.inner) * 0.5f;
    const Fvector2 room = { (m_look.outer - m_look.inner) * 0.94f, (m_look.outer - m_look.inner) * 0.6f };
    for (size_t i = 0; i < Places; ++i)
    {
        CInventoryItem* item = ItemOf(*actor, s_places[i]);
        CUICellItem*& cell = m_cell[i];
        if (cell ? item && cell->item() == item : !item)
            continue;
        if (cell)
            DetachChild(cell);
        cell = nullptr;
        if (!item)
            continue;

        cell = create_cell_item(item);
        cell->SetAutoDelete(true);
        const Ivector2 grid = cell->GetGridSize();
        const float unit = _min(m_look.cell, _min(room.x / grid.x, room.y / grid.y));
        const float angle = Sector * i;
        const Fvector2 size = { grid.x * unit * kx, grid.y * unit };
        cell->SetWndSize(size);
        cell->SetWndPos({ UI_BASE_WIDTH * 0.5f + _sin(angle) * middle * kx - size.x * 0.5f,
            UI_BASE_HEIGHT * 0.5f - _cos(angle) * middle - size.y * 0.5f });
        AttachChild(cell);
    }
}

void CUIWeaponWheel::Select(int place)
{
    if (place != m_selected && place >= 0)
        pInput->Feedback(CInput::FeedbackController, 0.f, 0.18f, 0.03f);
    m_selected = place;

    CActor* actor = Player();
    if (place < 0 || !actor)
    {
        m_title->SetText("");
        m_detail->SetText("");
        return;
    }

    CInventoryItem* item = ItemOf(*actor, s_places[place]);
    if (!item)
    {
        m_title->SetTextST(s_places[place].title);
        m_detail->SetTextST("st_wheel_empty");
        return;
    }
    m_title->SetText(item->NameItem());

    string256 detail = "";
    if (const auto weapon = smart_cast<CWeaponMagazined*>(item))
        xr_sprintf(detail, "%d / %d", weapon->GetAmmoElapsed(), weapon->GetSuitableAmmoTotal(true) - weapon->GetAmmoElapsed());
    else if (s_places[place].slot == GRENADE_SLOT)
        xr_sprintf(detail, "%u", actor->inventory().dwfGetSameItemCount(item->object().cNameSect(), true));
    m_detail->SetText(detail);
}

void CUIWeaponWheel::Point(const ControllerAxisState& stick)
{
    if (stick.magnitude < m_look.dead)
        return;
    const float angle = angle_normalize(atan2f(stick.x, -stick.y) + Sector * 0.5f);
    Select(iFloor(angle / Sector) % int(Places));
}

void CUIWeaponWheel::Point(float dx, float dy)
{
    m_mouse.add({ dx * psUICursorSens / 90.f, dy * psUICursorSens / 90.f });
    const float length = m_mouse.magnitude();
    if (length > 1.f)
        m_mouse.div(length);
    ControllerAxisState stick;
    stick.x = m_mouse.x;
    stick.y = m_mouse.y;
    stick.magnitude = _min(length, 1.f);
    Point(stick);
}

void CUIWeaponWheel::Step(int by)
{
    Select(m_selected < 0 ? 0 : (m_selected + by + int(Places)) % int(Places));
}

void CUIWeaponWheel::Choose()
{
    CActor* actor = Player();
    if (m_selected < 0 || !actor)
        return;
    const Place& place = s_places[m_selected];
    if (!ItemOf(*actor, place))
        return;
    // Already in hand: stays there.
    if (Weapons(place.slot) && actor->inventory().GetActiveSlot() == place.slot && actor->inventory().ActiveItem())
        return;

    // By the key of the action, for the scripts that listen to keys: Dead Air's own lamps are switched by one.
    for (int i = 0; i < 3; ++i)
    {
        if (const int key = GetActionDik(place.action, i))
        {
            Level().IR_OnKeyboardPress(key);
            Level().IR_OnKeyboardRelease(key);
            return;
        }
    }
    smart_cast<IInputReceiver*>(Level().CurrentEntity())->IR_OnKeyboardPress(place.action);
}

void CUIWeaponWheel::LastWeapon()
{
    CActor* actor = Player();
    if (!actor)
        return;
    CInventory& inventory = actor->inventory();
    const u16 slot = inventory.ActiveItem() ? m_previous_slot : m_current_slot;
    if (slot != NO_ACTIVE_SLOT && inventory.ItemFromSlot(slot))
    {
        da_pda3d::hide_window();
        inventory.Activate(slot);
    }
}

void CUIWeaponWheel::Update()
{
    CActor* actor = Player();
    if (!actor)
    {
        Close();
        return;
    }

    const u16 slot = actor->inventory().GetActiveSlot();
    if (slot != m_current_slot && Weapons(slot))
    {
        m_previous_slot = m_current_slot;
        m_current_slot = slot;
    }

    if (m_pressed && !m_open && Device.ContinualSeconds() - m_pressed_at > m_look.hold)
        Open();
    if (m_open)
    {
        Fill(); // an item may be gone or taken meanwhile
        CUIWindow::Update();
    }
}

void CUIWeaponWheel::Draw()
{
    if (!m_open)
        return;
    CActor* actor = Player();
    if (!actor)
        return;

    const float shown = clampr((Device.ContinualSeconds() - m_opened_at) / 0.12f, 0.f, 1.f);
    const float kx = UI().get_current_kx();
    const Fvector2 centre = { UI_BASE_WIDTH * 0.5f, UI_BASE_HEIGHT * 0.5f };
    const auto box = [&](float radius) { return Frect().set(centre.x - radius * kx, centre.y - radius, centre.x + radius * kx, centre.y + radius); };

    SUIShapeStyle sector;
    sector.kind = SUIShapeStyle::Kind::Sector;
    sector.gap = Sector;
    for (size_t i = 0; i < Places; ++i)
    {
        const bool chosen = int(i) == m_selected;
        const CInventoryItem* item = ItemOf(*actor, s_places[i]);
        const bool held = item && item == actor->inventory().ActiveItem();
        const float outer = m_look.outer + (chosen ? 8.f : 0.f);

        sector.fraction = Sector * i;
        sector.radius = m_look.gap;
        sector.border = outer - m_look.inner;
        sector.fill = Faded(chosen ? m_look.chosen : item ? m_look.plate : m_look.empty, shown);
        sector.line = Faded(chosen ? m_look.chosen_inner : item ? m_look.plate_inner : m_look.empty_inner, shown);
        UIShape::Draw(box(outer), sector);

        // The rim says what is in hand.
        sector.radius = m_look.gap;
        sector.border = held ? m_look.rim_width * 2.f : m_look.rim_width;
        sector.fill = sector.line = Faded(held ? m_look.held : m_look.rim, shown);
        UIShape::Draw(box(outer + sector.border + 2.f), sector);
    }
    CUIWindow::Draw();
}
