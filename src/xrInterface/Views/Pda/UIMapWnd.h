// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/Map.h"
#include "xrUICore/Callbacks/UIWndCallback.h"
#include "xrUICore/Windows/UIWindow.h"

#include <array>

class CMapSpot;
class CUI3tButton;
class CUIFrameLineWnd;
class CUIFrameWindow;
class CUIGlobalMap;
class CUILevelMap;
class CUIMapLocationHint;
class CUIMarkName;
class CUIPropertiesBox;
class CUIScrollBar;
class CUIXml;

using GAME_MAPS = xr_map<shared_str, CUILevelMap*>;

// The map of the PDA: the Zone with the maps of the levels on it, seen through the frame of the layout.
class CUIMapWnd final : public CUIWindow, public CUIWndCallback
{
    using inherited = CUIWindow;

public:
    CUIMapWnd() : CUIWindow("CUIMapWnd") { StayAwake(true); }
    ~CUIMapWnd() override;

    bool Init(cpcstr xml_name, cpcstr start_from, bool critical = true);
    // The same from a document in memory: a module's PDA layout describes its map at run time (CUIPdaLayout).
    bool InitFromXml(CUIXml& xml, cpcstr start_from, bool critical = true);

    void Show(bool status) override;
    void Reset() override;
    void Update() override;
    // The card of the mark under the cursor, over everything the page draws.
    void DrawHint();

    // Gives up a row over the map or takes it back; its bottom stays.
    void MoveTop(float by);

    void ViewGlobalMap();
    void ViewActor();
    void ViewZoomIn() { UpdateZoom(true); }
    void ViewZoomOut() { UpdateZoom(false); }
    // Puts the place in metres of a level in the middle.
    void SetTargetMap(const shared_str& level, const Fvector2& pos, bool zoom_in = false);

    void ShowHintStr(CUIWindow* owner, pcstr text);
    void ShowHintSpot(CMapSpot& spot);
    void ShowHintTask(const ui::MapCard& card, CUIWindow* owner);
    void HideHint(const CUIWindow* owner);
    void HideCurHint();

    // Of a mark on a level.
    void SpotSelected(const CMapSpot& spot);
    void OpenMenu(const CMapSpot& spot);

    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    bool ScrollAt(const Fvector2& at, float by) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
    bool OnControllerAction(int axis, const ControllerAxisState& state, EUIMessages controller_action) override;
    void SendMessage(CUIWindow* pWnd, s16 msg, void* pData = nullptr) override;

    Frect ActiveMapRect() const;
    CUIGlobalMap* GlobalMap() const { return m_zone; }
    const GAME_MAPS& GameMaps() const { return m_levels; }

    pcstr GetDebugType() override { return "CUIMapWnd"; }

private:
    enum Button : u8
    {
        btn_legend,
        btn_up,
        btn_zoom_more,
        btn_left,
        btn_actor,
        btn_right,
        btn_zoom_less,
        btn_down,
        btn_zoom_reset,
        btn_count
    };

    // The way of the map to the wanted place: far from it, over the whole Zone.
    struct Flight
    {
        enum class Leg : u8
        {
            None,
            Away,
            There
        };

        Leg leg{};
        float left{}; // seconds
        Frect rect{};
    };

    void InitScroll(CUIXml& xml, cpcstr start_from);
    void InitButtons(CUIXml& xml, cpcstr start_from, bool critical);
    void InitMaps(CUIXml& xml, cpcstr start_from);

    void OnLegend(CUIWindow*, void*);
    void OnZoomMore(CUIWindow*, void*) { ViewZoomIn(); }
    void OnZoomLess(CUIWindow*, void*) { ViewZoomOut(); }
    void OnActor(CUIWindow*, void*) { ViewActor(); }
    void OnZoomReset(CUIWindow*, void*) { ViewGlobalMap(); }
    void OnScrollV(CUIWindow*, void*);
    void OnScrollH(CUIWindow*, void*);

    void MoveMap(const Fvector2& by);
    void UpdateButtons();
    void UpdateZoom(bool more);
    void UpdateZoom(bool more, float by);
    void UpdateScroll();
    void FlyTo(const Fvector2& centre, float zoom);
    void ShiftFlight(const Fvector2& before);
    void Take(Flight::Leg leg);
    void UpdateFlight();
    void ShowHint(CUIWindow* owner, const Frect& room);

    CUIFrameWindow* m_frame{};
    CUIWindow* m_level_frame{};
    CUIStatic* m_panel{}; // of the buttons
    CUIFrameLineWnd* m_header{}; // the buttons lie in it in the layouts of Shadow of Chernobyl
    CUIScrollBar* m_scroll_v{};
    CUIScrollBar* m_scroll_h{};
    std::array<CUI3tButton*, btn_count> m_buttons{};

    CUIGlobalMap* m_zone{};
    GAME_MAPS m_levels;
    EGameActions m_zooms{kNOTBINDED}; // pressed on the map
    bool m_at_face{};
    bool m_room_changed{};

    CUIMapLocationHint* m_hint{};
    CUIPropertiesBox* m_menu{};
    CUIMarkName* m_mark_name{};
    ui::MarkId m_menu_mark{};
    bool m_renames{}; // when the menu has closed

    Flight m_flight;
    Fvector2 m_target{}; // what stands in the middle, in units of the Zone
    float m_zoom{1.f};
    float m_move_step{}; // of a key that is held; how many a second stands in engine_map_window
    std::optional<Fvector2> m_player_at; // where he stood when the map was last opened
};
