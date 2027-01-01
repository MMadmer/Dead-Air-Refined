// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Pda/UICompanions.h"

#include "xrCore/Tuning.h"
#include "xrInterface/Model/Person.h"
#include "xrUICore/StickStep.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Cursor/UICursor.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/ui_focus.h"

namespace
{
using Kind = SUIShapeStyle::Kind;

// configs\engine\pda_look.ltx
struct CompanionHealth
{
    int well, badly;

    void Read(const Tuning::Section& in)
    {
        in(well, "well");
        in(badly, "badly");
    }
};
const Tuning::Table<CompanionHealth> g_companion_health{"engine_pda_companions"};

struct OrderWords
{
    ui::Order order;
    pcstr name;
    // By the value from 1; one alone: it is switched on and off.
    std::array<pcstr, 3> values;

    [[nodiscard]] bool Switch() const { return !values[0]; }
    [[nodiscard]] u8 Count() const { return Switch() ? 2 : values[2] ? 3 : 2; }
};

// In the order of the sheet.
constexpr std::array<OrderWords, ui::OrderKinds> orders{{
    {ui::Order::Move, "st_mm_pda_movement", {"st_pda_action_1__2_2_2_off", "st_pda_action_1__2_2_2_on", nullptr}},
    {ui::Order::Distance, "st_distance_to", {"st_pda_mode_dist_far", "st_pda_mode_dist_near", nullptr}},
    {ui::Order::Combat, "st_mm_pda_combat",
        {"st_pda_action_1__2_3_4", "st_pda_action_1__2_3_2", "st_pda_action_1__2_3_3"}},
    {ui::Order::Stealth, "st_mm_pda_stealth", {}},
    {ui::Order::Gather, "st_mm_pda_pickup_items", {}},
    {ui::Order::Loot, "st_mm_pda_loot_corpses", {}},
}};

// How he behaves now, by the value of the order; the patrol of the scripts cannot be ordered.
constexpr pcstr moves[] = {
    "st_set_companion_to_wait_state", "st_set_companion_to_follow_state", "st_set_companion_to_patrol_state"};
constexpr pcstr fights[] = {"st_set_companion_to_attack_state", "st_set_companion_to_ignore_combat_state",
    "st_set_companion_to_attack_only_actor_combat_enemy_state"};
constexpr pcstr distances[] = {"st_pda_mode_dist_far", "st_pda_mode_dist_near"};

template <size_t Count>
void write_state(CUIStatic* const place, const pcstr (&words)[Count], const u8 value)
{
    pda::write(place, value && value <= Count ? StringTable().translate(words[value - 1]) : shared_str());
}

void show_answer(CUIShape* const sign, const bool yes)
{
    pda::set_sign(sign, yes ? Kind::Check : Kind::Cross, pda::color(yes ? "$screen_ink" : "$screen_dim"));
}
} // namespace

// ---- the card
void CUICompanionCard::Init(CUIXml& xml, const pcstr path)
{
    CUIXmlInit::InitWindow(xml, path, 0, this);
    m_person.Init(xml, path, this);
    m_leader = pda::make_shape(xml, pda::Node(path, "leader"), this);
    m_place = UIHelper::CreateStatic(xml, pda::Node(path, "place"), this, false);
    m_heart = pda::make_shape(xml, pda::Node(path, "heart"), this);
    m_health = pda::make_shape(xml, pda::Node(path, "health"), this);
}

void CUICompanionCard::Stretch(const float width)
{
    const float by = width - GetWidth();
    if (fis_zero(by))
        return;
    SetWidth(width);
    for (CUIWindow* const part : std::initializer_list<CUIWindow*>{m_person.name, m_person.rank, m_place, m_health})
        if (part)
            part->SetWidth(std::max(part->GetWidth() + by, 1.f));
    if (m_leader)
        m_leader->SetWndPos({m_leader->GetWndPos().x + by, m_leader->GetWndPos().y});
}

void CUICompanionCard::Show(const ui::CompanionView& companion, const u32 star)
{
    const std::optional<ui::PersonView> person = ui::person()(companion.id);
    m_person.Show(person ? &*person : nullptr);
    if (m_leader)
    {
        m_leader->SetVisible(companion.leader);
        m_leader->style.Edit().fill = star;
    }
    if (companion.metres)
    {
        string64 metres;
        xr_sprintf(metres, "%d %s", *companion.metres, StringTable().translate("st_pda_metres").c_str());
        pda::write(m_place, metres);
    }
    else
        pda::write(m_place, companion.level);

    const bool known = companion.health.has_value();
    const int health = companion.health.value_or(0);
    const u32 color = pda::color(
        health > g_companion_health->well ? "$good" : health < g_companion_health->badly ? "$bad" : "$screen_ink");
    if (m_heart)
    {
        m_heart->SetVisible(known);
        m_heart->style.Edit().fill = color;
    }
    if (m_health)
    {
        m_health->SetVisible(known);
        m_health->style.Edit().fill = color;
        m_health->style.Edit().fraction = health * 0.01f;
    }
}

// ---- what is known of him
void CUICompanionSheet::Init(CUIXml& xml, const pcstr path)
{
    CUIXmlInit::InitWindow(xml, path, 0, this);
    m_person.Init(xml, path, this);
    const auto part = [&](const pcstr node) { return UIHelper::CreateStatic(xml, pda::Node(path, node), this, false); };
    const auto sign = [&](const pcstr node) { return pda::make_shape(xml, pda::Node(path, node), this); };
    m_level = part("level");
    m_move = part("move");
    m_combat = part("combat");
    m_distance = part("distance");
    m_stealth = sign("stealth");
    m_may_go = sign("may_go");
    m_may_travel = sign("may_travel");
    m_stalkers = part("stalkers");
    m_mutants = part("mutants");
    m_artefacts = part("artefacts");
    SetVisible(false);
}

void CUICompanionSheet::Tell(const ui::CompanionView& companion, const CUIWindow& card)
{
    const std::optional<ui::PersonView> person = ui::person()(companion.id);
    m_person.Show(person ? &*person : nullptr);
    pda::write(m_level, companion.level);
    const auto order = [&](const ui::Order kind) { return companion.orders[size_t(kind)]; };
    write_state(m_move, moves, order(ui::Order::Move));
    write_state(m_combat, fights, order(ui::Order::Combat));
    write_state(m_distance, distances, order(ui::Order::Distance));
    show_answer(m_stealth, order(ui::Order::Stealth) == 1);
    show_answer(m_may_go, companion.may_go);
    show_answer(m_may_travel, companion.may_travel);
    pda::write(m_stalkers, companion.stalkers);
    pda::write(m_mutants, companion.mutants);
    pda::write(m_artefacts, companion.artefacts);
    SetVisible(true);
    pda::put_beside(*this, card, false);
}

// ---- the orders
void CUIOrdersSheet::Row::Update()
{
    CUIRow::Update();
    const bool turns = value->IsShown() && Hot();
    less->SetVisible(turns);
    more->SetVisible(turns);
}

void CUIOrdersSheet::Init(CUIXml& xml, const pcstr path)
{
    CUIXmlInit::InitWindow(xml, path, 0, this);
    const pda::Node row_path(path, "row");
    float y = xml.ReadAttribFlt(row_path, 0, "y");
    const float margin = y;
    for (size_t i = 0; i < orders.size(); ++i)
    {
        Row* const row = m_rows[i] = xr_new<Row>();
        row->SetAutoDelete(true);
        AttachChild(row);
        CUIXmlInit::InitWindow(xml, row_path, 0, row);
        row->SetWndPos({row->GetWndPos().x, y});
        y += row->GetHeight();

        CUIStatic* const name = UIHelper::CreateStatic(xml, pda::Node(row_path, "name"), row);
        name->SetTextST(orders[i].name);
        row->value = UIHelper::CreateStatic(xml, pda::Node(row_path, "value"), row);
        row->check = UIHelper::CreateShape(xml, pda::Node(row_path, "check"), row);
        row->mark = UIHelper::CreateShape(xml, pda::Node(row_path, "mark"), row);
        row->less = UIHelper::CreateShape(xml, pda::Node(row_path, "less"), row);
        row->more = UIHelper::CreateShape(xml, pda::Node(row_path, "more"), row);
        // The left arrow leads back, everything else on the row goes on.
        row->act = [this, row, i] {
            const Fvector2 cursor = GetUICursor().GetCursorPosition();
            Frect less;
            row->less->GetAbsoluteRect(less);
            const bool over = cursor.x >= less.lt.x && cursor.x < less.rb.x;
            const bool back = over && row->less->IsShown() && !UIPadGlyph::InUse();
            Turn(i, back ? -1 : 1);
        };
    }
    SetHeight(y + margin);
    Show(false);
}

void CUIOrdersSheet::Open(const u16 who, const CUIWindow& owner)
{
    m_who = who;
    Refill();
    Show(true);
    pda::put_beside(*this, owner, false);
    if (UIPadGlyph::InUse())
        UI().Focus().SetFocused(m_rows.front());
}

void CUIOrdersSheet::Show(const bool status)
{
    if (status == IsShown())
        return;
    inherited::Show(status);
    // The way back closes the sheet before it closes the PDA.
    GetParent()->SetKeyboardCapture(this, status);
}

u8 CUIOrdersSheet::ValueOf(const ui::Order order) const
{
    const auto& companions = ui::relations().companions;
    const size_t kind = size_t(order);
    if (m_who != ui::Relations::All)
    {
        const ui::CompanionView* const companion = companions.Find(m_who);
        return companion ? companion->orders[kind] : 0;
    }
    // Of all of them only what they have in common.
    u8 value = 0;
    for (size_t i = 0; i < companions.Size(); ++i)
    {
        const u8 his = companions[i].orders[kind];
        if (i && his != value)
            return 0;
        value = his;
    }
    return value;
}

void CUIOrdersSheet::Refill()
{
    for (size_t i = 0; i < orders.size(); ++i)
    {
        const OrderWords& order = orders[i];
        const Row& row = *m_rows[i];
        const u8 value = ValueOf(order.order);
        const bool checks = order.Switch();
        row.value->SetVisible(!checks);
        row.check->SetVisible(checks);
        row.mark->SetVisible(checks && value == 1);
        if (!checks)
            pda::write(row.value,
                value && value <= order.Count() ? StringTable().translate(order.values[value - 1]) : shared_str());
    }
}

void CUIOrdersSheet::Turn(const size_t row, const int way)
{
    const OrderWords& order = orders[row];
    const int count = order.Count();
    const int value = ValueOf(order.order);
    // From nothing in common to the first; a switch that is off is its second value.
    const int next = !value ? 1 : (value - 1 + way + count) % count + 1;
    ui::relations().order(m_who, order.order, u8(next));
    ui::relations().Expire();
    ui::relations().Refresh();
    Refill();
}

int CUIOrdersSheet::Hovered() const
{
    const auto it = std::ranges::find_if(m_rows, [](const Row* const row) { return row->Hot(); });
    return it != m_rows.end() ? int(it - m_rows.begin()) : -1;
}

bool CUIOrdersSheet::OnKeyboardAction(const int dik, const EUIMessages keyboard_action)
{
    const int row = Hovered();
    switch (keyboard_action == WINDOW_KEY_PRESSED ? GetBindedAction(dik, EKeyContext::UI) : kNOTBINDED)
    {
    case kUI_BACK: Show(false); break;
    case kUI_MOVE_LEFT:
        if (row >= 0)
            Turn(row, -1);
        break;
    case kUI_MOVE_RIGHT:
        if (row >= 0)
            Turn(row, 1);
        break;
    default: return inherited::OnKeyboardAction(dik, keyboard_action);
    }
    return true;
}

bool CUIOrdersSheet::OnControllerAction(
    const int axis, const ControllerAxisState& state, const EUIMessages controller_action)
{
    const int row = Hovered();
    if (controller_action != WINDOW_KEY_PRESSED || _abs(state.x) < ui::g_stick_step->along || row < 0)
        return inherited::OnControllerAction(axis, state, controller_action);
    Turn(row, state.x < 0.f ? -1 : 1);
    return true;
}
