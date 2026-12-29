// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Hud/UIWeaponWheel.h"

#include "xrInterface/Views/Hud/UIHudLook.h"
#include "xrInterface/Views/Items/UICellItem.h"
#include "xrInterface/Views/Items/UICellItemFactory.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrEngine/GameFont.h"
#include "xrEngine/xr_input.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
using WheelKind = SUIShapeStyle::Kind;

struct SWheelSign
{
    pcstr title;
    WheelKind kind;
    bool always{}; // one thing alone lies there, so the place says what it is
    bool drawn{}; // by its sign: the item is no thing of the bag and has no picture of its own
};
// What a place is called and what stands in it while it is empty, in the order of WheelSlot.
constexpr SWheelSign wheel_signs[] = {
    {"st_wheel_main", WheelKind::Rifle},
    {"st_wheel_second", WheelKind::Rifle},
    {"st_wheel_sidearm", WheelKind::Pistol},
    {"st_wheel_grenade", WheelKind::Grenade},
    {"st_wheel_bolt", WheelKind::Gear},
    {"st_wheel_detector", WheelKind::Gauge},
    {"st_wheel_pda", WheelKind::Radio, true},
    {"st_wheel_night_vision", WheelKind::Goggles},
    {"st_wheel_torch", WheelKind::Lamp, true, true},
    {"st_wheel_binoculars", WheelKind::Binocular},
    {"st_wheel_knife", WheelKind::Knife},
};
static_assert(std::size(wheel_signs) == size_t(ui::WheelSlot::Count));

constexpr float wheel_fade = 0.12f; // seconds
constexpr float wheel_empty_side = 38.4f;
constexpr float wheel_stock_side = 20.f;
const Fvector2 wheel_middle{UI_BASE_WIDTH * 0.5f, UI_BASE_HEIGHT * 0.5f};
} // namespace

CUIWeaponWheel::CUIWeaponWheel(ui::Wheel& model) : CUIWindow("Weapon wheel"), m_model(model)
{
    CUIXml xml;
    xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_weapon_wheel.xml");
    const auto number = [&](pcstr name, float& value) { value = xml.ReadAttribFlt("weapon_wheel", 0, name, value); };
    number("outer", m_outer);
    number("inner", m_inner);
    number("cell", m_cell_side);
    number("dead", m_dead);
    number("hold", m_hold);
    number("slowest", m_slowest);
    m_slowest = std::clamp(m_slowest, 0.05f, 1.f);

    SetWndRect(Frect().set(0.f, 0.f, UI_BASE_WIDTH, UI_BASE_HEIGHT));

    CUIShape* const shade = Look("wheel_shade", 0.f);
    shade->SetWndRect(GetWndRect());
    CUIShape* const shadow = Look("wheel_shadow", m_outer);
    shadow->style.Edit().radius = m_outer;

    CUIShape* const wheel = Look("wheel", m_outer);
    m_ring = wheel->style->border;
    m_spoke = wheel->style->gap;
    SUIShapeStyle& all = wheel->style.Edit();
    all.radius = m_inner;
    all.fraction = float(Places);

    constexpr float sector = PI_MUL_2 / float(Places);
    const float inside = m_outer - m_ring;
    m_chosen = Look("wheel_chosen", inside);
    SUIShapeStyle& chosen = m_chosen->style.Edit();
    chosen.gap = sector;
    chosen.border = inside - m_inner;
    chosen.radius = m_spoke;

    for (size_t i = 0; i < Places; ++i)
    {
        m_empty[i] = Look("slot_glyph", 0.f);
        m_empty[i]->style.Edit().kind = wheel_signs[i].kind;
        Around(*m_empty[i], (m_outer + m_inner) * 0.5f, sector * float(i), {wheel_empty_side, wheel_empty_side});
    }

    m_held = Look("wheel_held", m_outer - m_ring - 8.f);
    m_hand = Look("wheel_hand", 0.f);

    // so far from the steel
    constexpr float apart = 4.f;
    m_frame = Look("wheel_frame", inside - apart);
    SUIShapeStyle& frame = m_frame->style.Edit();
    frame.gap = sector;
    frame.border = inside - m_inner - 2.f * apart;
    frame.radius = m_spoke + 2.f * apart;

    m_title = UIHelper::CreateStatic(xml, "weapon_wheel:title", this, false);
    m_title_long = UIHelper::CreateStatic(xml, "weapon_wheel:title_long", this, false);
    m_detail = UIHelper::CreateStatic(xml, "weapon_wheel:detail", this, false);
    if (xml.NavigateToNode("weapon_wheel:rounds", 0))
    {
        m_rounds = UIHelper::CreateShape(xml, "weapon_wheel:rounds", this);
        if (const SUIShapeSkin* const skin = UITheme::Skin("wheel_rounds"))
            m_rounds->style = skin->looks[SUIShapeSkin::Normal];
        m_rounds_room = m_rounds->GetWndRect();
    }

    m_binder.Watch(m_model.places, [this] { ShowPlaces(); });
    SetVisible(false);
}

// A part of the wheel round its middle.
CUIShape* CUIWeaponWheel::Look(pcstr style, float radius)
{
    auto* const shape = xr_new<CUIShape>();
    shape->SetAutoDelete(true);
    if (const SUIShapeSkin* const skin = UITheme::Skin(style))
        shape->style = skin->looks[SUIShapeSkin::Normal];
    AttachChild(shape);
    Around(*shape, 0.f, 0.f, {2.f * radius, 2.f * radius});
    return shape;
}

// Lays a window of `size`, in units of the height both, with its middle on the ring of `radius`.
void CUIWeaponWheel::Around(CUIWindow& window, float radius, float angle, const Fvector2& size) const
{
    const float kx = UI().get_current_kx();
    const Fvector2 at{wheel_middle.x + _sin(angle) * radius * kx, wheel_middle.y - _cos(angle) * radius};
    const Fvector2 half{size.x * 0.5f * kx, size.y * 0.5f};
    window.SetWndRect(Frect().set(at.x - half.x, at.y - half.y, at.x + half.x, at.y + half.y));
}

const ui::WheelPlace* CUIWeaponWheel::At(int place) const
{
    return place >= 0 ? m_model.places.Find(ui::WheelSlot(place)) : nullptr;
}

void CUIWeaponWheel::Press()
{
    m_model.Refresh();
    m_pressed = m_model.usable;
    m_pressed_at = Device.ContinualSeconds();
}

void CUIWeaponWheel::Release()
{
    if (!m_pressed)
        return;
    // Closed first: the key of the choice is not one that cancels the wheel.
    const bool open = Opened();
    const int chosen = m_selected;
    Close();
    if (!open)
        m_model.take_last();
    else if (chosen >= 0)
        m_model.take(ui::WheelSlot(chosen));
}

void CUIWeaponWheel::Cancel() { Close(); }

void CUIWeaponWheel::Open()
{
    m_mouse = {};
    m_binder.Show(m_model);
    m_selected = -1;
    ShowHub();
    SetMotion({}, color_rgba(255, 255, 255, iFloor(255.f * m_share + 0.5f)));
    SetVisible(true);
}

void CUIWeaponWheel::Close()
{
    m_pressed = false;
    SetVisible(false);
}

void CUIWeaponWheel::ShowPlaces()
{
    const Fvector2 room = {(m_outer - m_inner) * 0.85f, (m_outer - m_inner) * 0.575f};
    constexpr float sector = PI_MUL_2 / float(Places);
    int held = -1;
    for (int i = 0; i < int(Places); ++i)
    {
        const ui::WheelPlace* const place = At(i);
        const ui::ItemView* const item = place && place->item ? &*place->item : nullptr;
        const ui::ItemView* const shown = wheel_signs[i].drawn ? nullptr : item;
        m_empty[i]->SetVisible(!shown);
        if (wheel_signs[i].drawn)
            m_empty[i]->style.Edit().fill =
                item ? ui::hud_look::Color("text") : ui::hud_look::Faded(ui::hud_look::Color("text_muted"), 0.55f);
        if (item && place->held)
            held = i;

        CUICellItem*& cell = m_cell[i];
        if (cell && (!shown || cell->id() != shown->id))
        {
            DetachChild(cell);
            cell = nullptr;
        }
        if (!shown)
            continue;
        if (cell)
            cell->Show(*shown);
        else
        {
            cell = create_cell_item(*shown);
            cell->SetAutoDelete(true);
            AttachChild(cell);
        }
        const float side = std::min(m_cell_side, std::min(room.x / float(shown->size.x), room.y / float(shown->size.y)));
        Around(*cell, (m_outer + m_inner) * 0.5f, sector * float(i),
            {float(shown->size.x) * side, float(shown->size.y) * side});
    }

    m_held->SetVisible(held >= 0);
    m_hand->SetVisible(held >= 0);
    if (held >= 0)
    {
        constexpr float hand = 17.f;
        const float angle = sector * float(held);
        m_held->style.Edit().fraction = angle;
        Around(*m_hand, m_outer - m_ring - hand * 0.5f, angle, {hand, hand});
    }
    ShowHub();
}

void CUIWeaponWheel::Select(int place)
{
    if (place == m_selected)
        return;
    if (place >= 0)
        pInput->Feedback(CInput::FeedbackController, 0.f, 0.18f, 0.03f);
    m_selected = place;
    ShowHub();
}

void CUIWeaponWheel::ShowHub()
{
    const ui::WheelPlace* const place = At(m_selected);
    const ui::ItemView* const item = place && place->item ? &*place->item : nullptr;

    m_chosen->SetVisible(item);
    m_frame->SetVisible(item);
    if (item)
        m_chosen->style.Edit().fraction = m_frame->style.Edit().fraction = PI_MUL_2 / float(Places) * float(m_selected);

    shared_str called;
    if (item && !wheel_signs[m_selected].always)
        called = item->name;
    else if (place)
        called = StringTable().translate(wheel_signs[m_selected].title);
    const pcstr name = called.size() ? called.c_str() : "";
    if (m_title)
    {
        // a name too long for one line is set smaller, in two
        const bool fits = !m_title_long ||
            m_title->GetFont()->SizeOf_(name) <= UI().ClientToScreenScaledX(m_title->GetWidth());
        m_title->SetText(fits ? name : "");
        if (m_title_long)
            m_title_long->SetText(fits ? "" : name);
    }
    if (m_detail)
        m_detail->SetText(place && !item ? StringTable().translate("st_wheel_empty").c_str() : "");
    if (m_rounds)
    {
        m_rounds->SetVisible(item && place->magazine > 0);
        if (m_rounds->GetVisible())
            ShowRounds(*place);
        ShowStock(item ? place->left : 0);
    }
}

// What is loaded as a row of cartridges, each on whole pixels.
void CUIWeaponWheel::ShowRounds(const ui::WheelPlace& place)
{
    const float unit = UI().ClientToScreenScaledY(1.f), across = UI().ClientToScreenScaledX(1.f);
    const int count = std::min(place.magazine, Rounds);
    const float room = m_rounds_room.width() * across;
    // of the pixels of one: more than a quarter is the gap
    const float pitch = std::max(2.f, std::floor(std::min(15.6f * unit, room / float(count))));
    const float gap = std::max(1.f, std::round(pitch * 0.28f));

    SUIShapeStyle& ticks = m_rounds->style.Edit();
    ticks.segment = pitch / unit;
    ticks.gap = gap / unit;
    ticks.fraction = float(place.loaded) / float(place.magazine);
    const float width = (float(count) * pitch - gap) / across;
    m_rounds->SetWndRect(Frect().set(m_rounds_room.lt.x + (m_rounds_room.width() - width) * 0.5f, m_rounds_room.lt.y,
        m_rounds_room.lt.x + (m_rounds_room.width() + width) * 0.5f, m_rounds_room.rb.y));
}

void CUIWeaponWheel::ShowStock(int count)
{
    count = std::min(count, 28);
    while (int(m_stock.size()) < count)
        m_stock.push_back(Look("wheel_stock", 0.f));
    const float kx = UI().get_current_kx();
    const float pitch = std::min(wheel_stock_side * 1.07f * kx, m_rounds_room.width() / float(std::max(count, 1)));
    for (int i = 0; i < int(m_stock.size()); ++i)
    {
        CUIShape& sign = *m_stock[i];
        sign.SetVisible(i < count);
        if (i >= count)
            continue;
        const float aside = (float(i) - float(count - 1) * 0.5f) * pitch;
        const float middle = (m_rounds_room.lt.x + m_rounds_room.rb.x) * 0.5f + aside;
        const float half = wheel_stock_side * 0.5f;
        const float down = (m_rounds_room.lt.y + m_rounds_room.rb.y) * 0.5f;
        sign.SetWndRect(Frect().set(middle - half * kx, down - half, middle + half * kx, down + half));
    }
}

void CUIWeaponWheel::Point(const ControllerAxisState& stick)
{
    if (stick.magnitude < m_dead)
        return;
    constexpr float sector = PI_MUL_2 / float(Places);
    const float angle = angle_normalize(atan2f(stick.x, -stick.y) + sector * 0.5f);
    Select(iFloor(angle / sector) % int(Places));
}

void CUIWeaponWheel::Point(float dx, float dy)
{
    m_mouse.add({dx * psUICursorSens / 90.f, dy * psUICursorSens / 90.f});
    const float length = m_mouse.magnitude();
    if (length > 1.f)
        m_mouse.div(length);
    ControllerAxisState stick;
    stick.x = m_mouse.x;
    stick.y = m_mouse.y;
    stick.magnitude = std::min(length, 1.f);
    Point(stick);
}

void CUIWeaponWheel::Step(int by)
{
    Select(m_selected < 0 ? 0 : (m_selected + by + int(Places)) % int(Places));
}

// The game calls it once a frame, open or not.
void CUIWeaponWheel::Update()
{
    const float now = Device.ContinualSeconds();
    const float step = (now - std::exchange(m_moved_at, now)) / wheel_fade;
    if (const float share = std::clamp(m_share + (Opened() ? step : -step), 0.f, 1.f); share != m_share)
    {
        m_share = share;
        if (Opened())
            SetMotion({}, color_rgba(255, 255, 255, iFloor(255.f * m_share + 0.5f)));
    }
    if (!m_pressed && !Opened())
        return;
    m_binder.Show(m_model); // a thing may be gone or taken meanwhile
    if (m_pressed && !m_model.usable)
    {
        Close();
        return;
    }
    if (!Opened())
    {
        if (now - m_pressed_at <= m_hold)
            return;
        Open();
    }
    CUIWindow::Update();
}
