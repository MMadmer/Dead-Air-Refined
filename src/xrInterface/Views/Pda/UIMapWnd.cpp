// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Pda/UIMapWnd.h"

#include "Common/object_broker.h"
#include "xrCore/Tuning.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrInterface/Views/Pda/UIMap.h"
#include "xrInterface/Views/Pda/UIMarkName.h"
#include "xrInterface/Views/Pda/UITaskWnd.h"
#include "xrInterface/Views/Pda/map_hint.h"
#include "xrUICore/Buttons/UI3tButton.h"
#include "xrUICore/Cursor/UICursor.h"
#include "xrUICore/ListBox/UIListBoxItem.h"
#include "xrUICore/PropertiesBox/UIPropertiesBox.h"
#include "xrUICore/ScrollBar/UIFixedScrollBar.h"
#include "xrUICore/ScrollBar/UIScrollBar.h"
#include "xrUICore/Windows/UIFrameLineWnd.h"
#include "xrUICore/Windows/UIFrameWindow.h"
#include "xrUICore/XML/xrUIXmlParser.h"

#include <algorithm>

namespace
{
struct MapWindowData
{
    float move_step, steps_a_second;
    float zoom_step, held_zoom, stick_zoom, stick_zoom_way;
    float flight_speed, zoom_time, least_time, player_moved;
    Fvector2 menu_size, bars_inside;
    float bar_step;
    void Read(const Tuning::Section& in)
    {
        in(move_step, "move_step");
        in(steps_a_second, "steps_a_second");
        in(zoom_step, "zoom_step", EPS);
        in(held_zoom, "held_zoom", EPS);
        in(stick_zoom, "stick_zoom", EPS);
        in(stick_zoom_way, "stick_zoom_way", EPS);
        in(flight_speed, "flight_speed", EPS);
        in(zoom_time, "zoom_time");
        in(least_time, "least_time");
        in(player_moved, "player_moved");
        in(menu_size, "menu_size");
        in(bars_inside, "bars_inside");
        in(bar_step, "bar_step");
    }
};
const Tuning::Table<MapWindowData> g_map_window{"engine_map_window"};

// How many steps of what is held this frame makes.
float map_steps() { return Device.fTimeDeltaUnscaled * g_map_window->steps_a_second; }
} // namespace

CUIMapWnd::~CUIMapWnd() { delete_data(m_levels); }

// ---- the layout ------------------------------------------------------------------------------------------------------

bool CUIMapWnd::Init(cpcstr xml_name, cpcstr start_from, const bool critical /*= true*/)
{
    CUIXml xml;
    return xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, xml_name, critical) && InitFromXml(xml, start_from, critical);
}

bool CUIMapWnd::InitFromXml(CUIXml& xml, cpcstr start_from, const bool critical /*= true*/)
{
    string512 path;
    CUIXmlInit::InitWindow(xml, strconcat(path, start_from, ":main_wnd"), 0, this);
    m_move_step = xml.ReadAttribFlt(start_from, 0, "map_move_step", g_map_window->move_step);

    m_frame = UIHelper::CreateFrameWindow(xml, strconcat(path, start_from, ":main_map_frame"), this, false);
    if (!m_frame)
        m_frame = UIHelper::CreateFrameWindow(xml, strconcat(path, start_from, ":main_wnd:main_map_frame"), this, false);
    m_level_frame = UIHelper::CreateNormalWindow(xml, strconcat(path, start_from, ":level_frame"), this, false);
    if (!m_level_frame)
        m_level_frame = UIHelper::CreateNormalWindow(
            xml, strconcat(path, start_from, ":main_wnd:main_map_frame:level_frame"), m_frame);
    m_header = UIHelper::CreateFrameLine(xml, strconcat(path, start_from, ":main_map_header"), this, false);
    if (!m_header && m_frame)
        m_header =
            UIHelper::CreateFrameLine(xml, strconcat(path, start_from, ":main_wnd:map_header_frame_line"), m_frame, false);

    if (m_frame && xml.ReadAttribInt(start_from, 0, "scroll_enable", 0) == 1)
        InitScroll(xml, start_from);
    InitMaps(xml, start_from);
    InitButtons(xml, start_from, critical);

    m_hint = xr_new<CUIMapLocationHint>();
    m_hint->SetAutoDelete(true);
    m_hint->SetCustomDraw(true);
    m_hint->Init(xml, strconcat(path, start_from, ":map_hint_item"));
    m_hint->Show(false);
    AttachChild(m_hint);

    m_menu = xr_new<CUIPropertiesBox>();
    m_menu->SetAutoDelete(true);
    m_menu->InitPropertiesBox({0.f, 0.f}, g_map_window->menu_size);
    AttachChild(m_menu);
    m_menu->Hide();
    m_menu->SetWindowName("property_box");
    return true;
}

void CUIMapWnd::InitScroll(CUIXml& xml, cpcstr start_from)
{
    string512 path;
    strconcat(path, start_from, ":main_map_frame");
    const float dx = xml.ReadAttribFlt(path, 0, "dx", 0.f);
    const float dy = xml.ReadAttribFlt(path, 0, "dy", 0.f);
    const float sx = xml.ReadAttribFlt(path, 0, "sx", g_map_window->bars_inside.x);
    const float sy = xml.ReadAttribFlt(path, 0, "sy", g_map_window->bars_inside.y);
    const Frect frame = m_frame->GetWndRect();

    const auto make = [&](const Fvector2& at, const float length, const bool horizontal) -> CUIScrollBar* {
        auto* const fixed = xr_new<CUIFixedScrollBar>();
        CUIScrollBar* bar = fixed;
        if (!fixed->InitScrollBar(at, horizontal))
        {
            Msg("! No fixed scroll bar for the map, the ordinary one takes its place");
            xr_delete(bar);
            bar = xr_new<CUIScrollBar>();
            bar->InitScrollBar(at, length, horizontal, "pda");
        }
        const float page = horizontal ? m_level_frame->GetWidth() : m_level_frame->GetHeight();
        bar->SetStepSize(std::max(1, int(page * g_map_window->bar_step)));
        bar->SetPageSize(int(page));
        bar->SetAutoDelete(true);
        AttachChild(bar);
        Register(bar);
        return bar;
    };
    m_scroll_h = make({frame.lt.x + dx, frame.rb.y - sy}, frame.width() - dx * 2 - sx, true);
    AddCallback(m_scroll_h, SCROLLBAR_HSCROLL, MakeDelegate<&CUIMapWnd::OnScrollH>(this));
    m_scroll_v = make({frame.rb.x - sx, frame.lt.y + dy}, frame.height() - dy * 2, false);
    AddCallback(m_scroll_v, SCROLLBAR_VSCROLL, MakeDelegate<&CUIMapWnd::OnScrollV>(this));
}

void CUIMapWnd::InitButtons(CUIXml& xml, cpcstr start_from, const bool critical)
{
    m_panel = UIHelper::CreateStatic(xml, "btn_nav_parent", this, critical && !m_header);
    if (m_panel)
    {
        for (u8 i = 0; i < btn_count; ++i)
        {
            string64 path;
            xr_sprintf(path, "btn_nav_parent:btn_nav_%d", i);
            m_buttons[i] = UIHelper::Create3tButton(xml, path, m_panel);
        }
    }
    else if (m_header)
    {
        const auto create = [&](const Button button, const pcstr name) {
            string512 path;
            strconcat(path, start_from, ":main_wnd:map_header_frame_line:tool_bar:", name);
            m_buttons[button] = UIHelper::Create3tButton(xml, path, m_header, false);
        };
        create(btn_zoom_reset, "global_map_btn");
        create(btn_actor, "actor_btn");
        create(btn_zoom_more, "zoom_in_btn");
        create(btn_zoom_less, "zoom_out_btn");
    }

    const auto hear = [&](const Button button, const auto& act) {
        if (!m_buttons[button])
            return;
        Register(m_buttons[button]);
        AddCallback(m_buttons[button], BUTTON_DOWN, act);
    };
    hear(btn_legend, MakeDelegate<&CUIMapWnd::OnLegend>(this));
    hear(btn_zoom_more, MakeDelegate<&CUIMapWnd::OnZoomMore>(this));
    hear(btn_zoom_less, MakeDelegate<&CUIMapWnd::OnZoomLess>(this));
    hear(btn_actor, MakeDelegate<&CUIMapWnd::OnActor>(this));
    hear(btn_zoom_reset, MakeDelegate<&CUIMapWnd::OnZoomReset>(this));
}

void CUIMapWnd::InitMaps(CUIXml& xml, cpcstr start_from)
{
    m_zone = xr_new<CUIGlobalMap>(*this);
    m_zone->SetAutoDelete(true);
    m_zone->Initialize();
    m_level_frame->AttachChild(m_zone);
    m_zone->OptimalFit(m_level_frame->GetWndRect());
    m_zoom = m_zone->GetCurrentZoom().x;
    m_zone->SetMinZoom(m_zoom);

    string512 caption;
    strconcat(caption, start_from, ":level_name");
    for (const shared_str& name : ui::map().levels())
    {
        auto* const level = xr_new<CUILevelMap>(*this);
        level->SetAutoDelete(false);
        level->Initialize(name, "hud" DELIMITER "default");
        level->AddCaption(xml, caption);
        m_zone->AttachChild(level);
        const bool added = m_levels.emplace(name, level).second;
        R_ASSERT2(added, "Duplicate level name not allowed");
    }
}

void CUIMapWnd::MoveTop(const float by)
{
    SetWndPos({GetWndPos().x, GetWndPos().y + by});
    SetHeight(GetHeight() - by);
    m_level_frame->SetHeight(m_level_frame->GetHeight() - by);
    if (m_panel)
        m_panel->SetWndPos({m_panel->GetWndPos().x, m_panel->GetWndPos().y - by});
    m_room_changed = true;
}

// ---- the page --------------------------------------------------------------------------------------------------------

Frect CUIMapWnd::ActiveMapRect() const
{
    Frect rect;
    m_level_frame->GetAbsoluteRect(rect);
    return rect;
}

void CUIMapWnd::Show(const bool status)
{
    inherited::Show(status);
    m_renames = false;
    m_zooms = kNOTBINDED;
    if (m_mark_name)
        m_mark_name->Close();
    HideCurHint();
    if (!m_zone)
        return;
    m_zone->Show(status);
    for (const auto& [name, level] : m_levels)
        level->Show(status);
    if (!status)
        return;

    ui::Map& map = ui::map();
    map.Refresh();
    if (!m_player_at || m_player_at->distance_to(map.player->at) > g_map_window->player_moved)
        ViewActor();
    map.shown();
}

void CUIMapWnd::Reset()
{
    inherited::Reset();
    m_flight = {};
}

void CUIMapWnd::Update()
{
    // A key that is let go of after the device has lost the input is not heard here.
    if (const bool at_face = ui::pda().at_face(); at_face != m_at_face)
    {
        m_at_face = at_face;
        m_zooms = kNOTBINDED;
    }
    if (m_zone)
    {
        const Frect room = ActiveMapRect();
        m_zone->WorkingArea() = room;
        for (const auto& [name, level] : m_levels)
            level->WorkingArea() = room;
        if (std::exchange(m_room_changed, false))
            m_zone->MoveMap({});
        UpdateButtons();
        UpdateFlight();
    }
    if (std::exchange(m_renames, false))
    {
        if (const auto words = ui::map().own_words(m_menu_mark))
        {
            if (!m_mark_name)
            {
                m_mark_name = xr_new<CUIMarkName>();
                m_mark_name->SetAutoDelete(true);
                AttachChild(m_mark_name);
            }
            m_mark_name->Open(m_menu_mark, *words);
        }
    }
    inherited::Update();
}

void CUIMapWnd::DrawHint()
{
    if (m_hint && m_hint->IsShown())
        m_hint->Paint();
}

// ---- moving over the map ---------------------------------------------------------------------------------------------

void CUIMapWnd::MoveMap(const Fvector2& by)
{
    const Fvector2 before = m_zone->GetWndPos();
    m_zone->MoveMap(by);
    ShiftFlight(before);
    UpdateScroll();
    HideCurHint();
}

// The map was moved from there by hand: what flies goes on, as far aside as it was moved.
void CUIMapWnd::ShiftFlight(const Fvector2& before)
{
    if (m_flight.leg == Flight::Leg::None)
        return;
    m_target.mad(Fvector2(before).sub(m_zone->GetWndPos()), 1.f / m_zone->GetCurrentZoom().x);
    m_zone->CalcOpenRect(m_target, m_flight.leg == Flight::Leg::Away ? m_zone->GetMinZoom() : m_zoom, m_flight.rect);
}

void CUIMapWnd::FlyTo(const Fvector2& centre, const float zoom)
{
    m_target = centre;
    m_zoom = clampr(zoom, m_zone->GetMinZoom(), m_zone->GetMaxZoom());

    const float now = m_zone->GetCurrentZoom().x;
    Fvector2 at;
    m_zone->GetAbsolutePos(at);
    at.mad(centre, now);
    Frect near_by = ActiveMapRect();
    near_by.grow(near_by.width(), near_by.height());
    Take(near_by.in(at) ? Flight::Leg::There : Flight::Leg::Away);
}

void CUIMapWnd::Take(const Flight::Leg leg)
{
    const float speed = g_map_window->flight_speed;
    const float zoom_time = g_map_window->zoom_time, least_time = g_map_window->least_time;

    const float zoom = leg == Flight::Leg::Away ? m_zone->GetMinZoom() : m_zoom;
    const float way = m_zone->CalcOpenRect(m_target, zoom, m_flight.rect);
    const bool zooms = !fsimilar(zoom, m_zone->GetCurrentZoom().x, EPS_L);
    m_flight.leg = leg;
    m_flight.left = leg == Flight::Leg::Away ? zoom_time :
        zooms                                ? std::max(zoom_time, way / speed) :
        fis_zero(way, EPS_L)                 ? 0.f :
                                               std::max(least_time, way / speed);
}

void CUIMapWnd::UpdateFlight()
{
    if (m_flight.leg == Flight::Leg::None)
        return;

    const float passed = Device.fTimeDeltaUnscaled;
    if (m_flight.left > passed)
    {
        Frect rect = m_zone->GetWndRect();
        const float part = passed / m_flight.left;
        rect.lt.mad(Fvector2(m_flight.rect.lt).sub(rect.lt), part);
        rect.rb.mad(Fvector2(m_flight.rect.rb).sub(rect.rb), part);
        m_flight.left -= passed;
        m_zone->SetWndRect(rect);
    }
    else
    {
        m_zone->SetWndRect(m_flight.rect);
        if (m_flight.leg == Flight::Leg::Away)
            Take(Flight::Leg::There);
        else
            m_flight = {};
    }
    UpdateScroll();
}

void CUIMapWnd::UpdateZoom(const bool more) { UpdateZoom(more, g_map_window->zoom_step); }

void CUIMapWnd::UpdateZoom(const bool more, const float by)
{
    const float before = m_zoom;
    const float wanted = clampr(more ? before * by : before / by, m_zone->GetMinZoom(), m_zone->GetMaxZoom());
    if (fsimilar(before, wanted))
        return;

    // What is in the middle stays there.
    Fvector2 centre, at;
    ActiveMapRect().getcenter(centre);
    m_zone->GetAbsolutePos(at);
    FlyTo(centre.sub(at).div(m_zone->GetCurrentZoom().x), wanted);
    HideCurHint();
}

void CUIMapWnd::ViewGlobalMap()
{
    Fvector2 centre, at;
    ActiveMapRect().getcenter(centre);
    m_zone->GetAbsolutePos(at);
    FlyTo(centre.sub(at).div(m_zone->GetCurrentZoom().x), m_zone->GetMinZoom());
}

void CUIMapWnd::ViewActor()
{
    const ui::MapPlace& player = ui::map().player;
    m_player_at = player.at;
    if (m_levels.contains(player.level))
        SetTargetMap(player.level, player.at, true);
    else
        ViewGlobalMap();
}

void CUIMapWnd::SetTargetMap(const shared_str& level, const Fvector2& pos, const bool zoom_in)
{
    const auto found = m_levels.find(level);
    if (found == m_levels.end())
    {
        Msg("~ Level Map '%s' not registered", level.c_str());
        return;
    }
    FlyTo(found->second->OnZone(pos).sub(m_zone->BoundRect().lt), zoom_in ? m_zone->GetMaxZoom() : m_zoom);
}

// ---- the bars and the buttons ----------------------------------------------------------------------------------------

void CUIMapWnd::UpdateScroll()
{
    if (!m_scroll_v)
        return;
    const Fvector2& at = m_zone->GetWndPos();
    m_scroll_v->SetRange(m_scroll_v->GetMinRange(), iFloor(m_zone->GetHeight()));
    m_scroll_h->SetRange(m_scroll_h->GetMinRange(), iFloor(m_zone->GetWidth()));
    m_scroll_v->SetScrollPos(iFloor(-at.y));
    m_scroll_h->SetScrollPos(iFloor(-at.x));
}

void CUIMapWnd::OnScrollV(CUIWindow*, void*)
{
    const Fvector2 before = m_zone->GetWndPos();
    m_zone->SetWndPos({before.x, -float(m_scroll_v->GetScrollPos())});
    ShiftFlight(before);
}

void CUIMapWnd::OnScrollH(CUIWindow*, void*)
{
    const Fvector2 before = m_zone->GetWndPos();
    m_zone->SetWndPos({-float(m_scroll_h->GetScrollPos()), before.y});
    ShiftFlight(before);
}

void CUIMapWnd::OnLegend(CUIWindow*, void*)
{
    if (auto* const tasks = smart_cast<CUITaskWnd*>(GetParent()))
        tasks->Switch_ShowMapLegend();
}

void CUIMapWnd::UpdateButtons()
{
    const float step = m_move_step * map_steps();
    const struct
    {
        Button button;
        Fvector2 by;
    } moves[]{{btn_up, {0.f, step}}, {btn_left, {step, 0.f}}, {btn_right, {-step, 0.f}}, {btn_down, {0.f, -step}}};
    for (const auto& [index, by] : moves)
    {
        CUI3tButton* const button = m_buttons[index];
        if (!button || !button->CursorOverWindow() || button->GetButtonState() != CUIButton::BUTTON_PUSHED)
            continue;
        MoveMap(by);
        return;
    }
}

// ---- the card --------------------------------------------------------------------------------------------------------

void CUIMapWnd::ShowHint(CUIWindow* const owner, const Frect& room)
{
    m_hint->SetOwner(owner);
    if (!fit_in_rect(m_hint, room))
        return HideCurHint();
    Fvector2 at;
    GetAbsolutePos(at);
    m_hint->SetWndPos(Fvector2(m_hint->GetWndPos()).sub(at));
    m_hint->Show(true);
}

void CUIMapWnd::ShowHintStr(CUIWindow* const owner, const pcstr text)
{
    if (m_hint->GetOwner())
        return;
    ui::MapCard card;
    card.words = StringTable().translate(text);
    m_hint->Tell(card);
    ShowHint(owner, ActiveMapRect());
}

void CUIMapWnd::ShowHintSpot(CMapSpot& spot)
{
    if (const CUIWindow* const owner = m_hint->GetOwner())
    {
        const auto* const other = smart_cast<const CMapSpot*>(owner);
        if (!other || other->Layer() >= spot.Layer())
            return;
    }
    if (const auto card = ui::map().card(spot.Mark()))
    {
        m_hint->Tell(*card);
        ShowHint(&spot, ActiveMapRect());
    }
}

void CUIMapWnd::ShowHintTask(const ui::MapCard& card, CUIWindow* const owner)
{
    m_hint->Tell(card);
    ShowHint(owner, Frect().set(0.f, 0.f, UI_BASE_WIDTH, UI_BASE_HEIGHT));
}

void CUIMapWnd::HideHint(const CUIWindow* const owner)
{
    if (m_hint->GetOwner() == owner)
        HideCurHint();
}

void CUIMapWnd::HideCurHint()
{
    if (!m_hint)
        return;
    m_hint->SetOwner(nullptr);
    m_hint->Show(false);
}

// ---- the marks -------------------------------------------------------------------------------------------------------

void CUIMapWnd::SpotSelected(const CMapSpot& spot)
{
    ui::map().follow(spot.Mark());
    ui::map().Expire();
}

void CUIMapWnd::OpenMenu(const CMapSpot& spot)
{
    const ui::Map& map = ui::map();
    m_menu_mark = spot.Mark();
    m_menu->RemoveAll();
    map.fill_menu(m_menu_mark, *m_menu);
    if (map.own_words(m_menu_mark))
    {
        m_menu->AddItem("st_pda_change_spot_hint", nullptr, MAP_CHANGE_SPOT_HINT_ACT);
        m_menu->AddItem("st_pda_delete_spot", nullptr, MAP_REMOVE_SPOT_ACT);
    }
    if (!m_menu->GetItemsCount())
        return;

    m_menu->AutoUpdateSize();
    Frect rect;
    GetAbsoluteRect(rect);
    m_menu->Show(rect, GetUICursor().GetCursorPosition().sub(rect.lt));
}

void CUIMapWnd::SendMessage(CUIWindow* pWnd, const s16 msg, void* pData)
{
    OnEvent(pWnd, msg, pData);
    if (pWnd != m_menu || msg != PROPERTY_CLICKED)
        return;
    CUIListBoxItem* const item = m_menu->GetClickedItem();
    if (!item)
        return;

    ui::Map& map = ui::map();
    const u32 act = item->GetTAG();
    map.menu_chosen(m_menu_mark, *m_menu);
    // The menu closes after this and gives back what it had captured.
    if (act == MAP_CHANGE_SPOT_HINT_ACT)
        m_renames = true;
    else if (act == MAP_REMOVE_SPOT_ACT)
        map.remove(m_menu_mark);
    map.Expire();
}

// ---- the input -------------------------------------------------------------------------------------------------------

bool CUIMapWnd::OnKeyboardAction(const int dik, const EUIMessages keyboard_action)
{
    // A menu or a name being written has the keys.
    if (GetKeyboardCapturer())
        return inherited::OnKeyboardAction(dik, keyboard_action);

    const EGameActions action = GetBindedAction(dik, EKeyContext::PDA);
    if (action == kPDA_MAP_ZOOM_IN || action == kPDA_MAP_ZOOM_OUT)
    {
        // The press and the release are taken too: a trigger would click with them. One that is held since before the page
        // was opened, as the trigger that raises the device in the hands is, does nothing until it is pressed again.
        if (keyboard_action == WINDOW_KEY_PRESSED)
            m_zooms = action;
        else if (keyboard_action == WINDOW_KEY_RELEASED && m_zooms == action)
            m_zooms = kNOTBINDED;
        else if (keyboard_action == WINDOW_KEY_HOLD && m_zooms == action)
            UpdateZoom(action == kPDA_MAP_ZOOM_IN, powf(g_map_window->held_zoom, Device.fTimeDeltaUnscaled));
        return true;
    }
    if (keyboard_action == WINDOW_KEY_PRESSED)
    {
        switch (action)
        {
        case kPDA_MAP_ZOOM_RESET: ViewGlobalMap(); return true;
        case kPDA_MAP_SHOW_ACTOR: ViewActor(); return true;
        case kPDA_MAP_SHOW_LEGEND: OnLegend(this, nullptr); return true;
        default: break;
        }
    }
    else if (keyboard_action == WINDOW_KEY_HOLD)
    {
        const float step = m_move_step * map_steps();
        switch (action)
        {
        case kPDA_MAP_MOVE_UP: MoveMap({0.f, step}); return true;
        case kPDA_MAP_MOVE_DOWN: MoveMap({0.f, -step}); return true;
        case kPDA_MAP_MOVE_LEFT: MoveMap({step, 0.f}); return true;
        case kPDA_MAP_MOVE_RIGHT: MoveMap({-step, 0.f}); return true;
        default: break;
        }
    }
    return inherited::OnKeyboardAction(dik, keyboard_action);
}

bool CUIMapWnd::OnControllerAction(const int axis, const ControllerAxisState& state, const EUIMessages controller_action)
{
    if (GetKeyboardCapturer())
        return inherited::OnControllerAction(axis, state, controller_action);
    if (GetBindedAction(axis, EKeyContext::PDA) != kPDA_MAP_MOVE)
        return OnKeyboardAction(axis, controller_action) || inherited::OnControllerAction(axis, state, controller_action);
    if (controller_action != WINDOW_KEY_HOLD)
        return inherited::OnControllerAction(axis, state, controller_action);
    MoveMap(Fvector2{-state.x, -state.y}.mul(m_move_step * map_steps()));
    return true;
}

// The map comes nearer and goes away.
bool CUIMapWnd::ScrollAt(const Fvector2& at, const float by)
{
    if (inherited::ScrollAt(at, by))
        return true;
    if (!ActiveMapRect().in(GetUICursor().GetCursorPosition()))
        return false;
    UpdateZoom(by > 0.f, powf(g_map_window->stick_zoom, _abs(by) / g_map_window->stick_zoom_way));
    return true;
}

bool CUIMapWnd::OnMouseAction(const float x, const float y, const EUIMessages mouse_action)
{
    if (inherited::OnMouseAction(x, y, mouse_action))
        return true;
    const Frect room = ActiveMapRect();
    const Fvector2 cursor = GetUICursor().GetCursorPosition();
    if (!room.in(cursor.x, cursor.y))
        return false;

    switch (mouse_action)
    {
    case WINDOW_MOUSE_MOVE:
        if (!pInput->iGetAsyncKeyState(MOUSE_1))
            return false;
        MoveMap(GetUICursor().GetCursorPositionDelta());
        return true;
    case WINDOW_MOUSE_WHEEL_DOWN: UpdateZoom(true); return true;
    case WINDOW_MOUSE_WHEEL_UP: UpdateZoom(false); return true;
    default: return false;
    }
}
