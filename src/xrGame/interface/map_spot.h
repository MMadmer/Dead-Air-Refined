#pragma once

#include "xrUICore/Static/UIStatic.h"
#include "base/alife_space.h"
#include "alife/map_location.h"
#include "xrUICore/ui_defs.h"

class CUIXml;

enum class MapSpotRole : u8
{
    Spot,
    Border, // around the spot
    Pointer, // at the edge of the map, to a spot past it
};

// A window of a map that shows a location. The map gives it another one when it needs it for another
// (ui/UIMapSpots.h).
class CMapSpot : public CUIStatic
{
private:
    using inherited = CUIStatic;
    MapLocationId m_location;
    MapSpotRole m_role{};
    bool m_follows_heading{};
    int m_location_level{};
    u32 m_own_color{};

    CUIStatic* m_border_static{};

public:
    bool m_bScale{};
    Fvector2 m_scale_bounds{-1.0f, -1.0f};

    Fvector2 m_originSize{};

public:
    CMapSpot();
    virtual void Load(CUIXml& xml, LPCSTR path);

    void Assign(const CMapLocation& location, MapSpotRole role);
    MapLocationId LocationId() const { return m_location; }
    // Nothing once the location is gone.
    CMapLocation* MapLocation() const;
    MapSpotRole Role() const { return m_role; }
    // Turned the way the object of the location looks.
    bool FollowsHeading() const { return m_follows_heading; }
    u32 OwnColor() const { return m_own_color; }

    int get_location_level() { return m_location_level; }
    void Update() override;
    bool OnMouseDown(int mouse_btn) override;
    void OnFocusLost() override;

    void show_static_border(bool status);

    pcstr GetDebugType() override { return "CMapSpot"; }
};

class CMiniMapSpot final : public CMapSpot
{
    using inherited = CMapSpot;
    ui_shader m_icon_above, m_icon_normal, m_icon_below;
    Frect m_tex_rect_above, m_tex_rect_normal, m_tex_rect_below;

    void LoadIcon(CUIXml& xml, LPCSTR path, LPCSTR name, ui_shader& icon, Frect& rect);

public:
    void Load(CUIXml& xml, LPCSTR path) override;
    // How much higher than the viewer the object of the location is: it has a picture for another storey.
    void SetHeight(float height) override;
    pcstr GetDebugType() override { return "CMiniMapSpot"; }
};

// -------------------------------------------------------------------------------------------------
class CUIStaticOrig final : public CUIStatic
{
protected:
    using inherited = CUIStatic;
    Fvector2 m_origin_pos;
    Fvector2 m_origin_size;

public:
    CUIStaticOrig() : CUIStatic("CUIStaticOrig") {}
    IC void SetWndPosOrigin(const Fvector2& pos) { m_origin_pos = pos; }
    IC void SetWndSizeOrigin(const Fvector2& size) { m_origin_size = size; }
    IC const Fvector2& GetWndPosOrigin() const { return m_origin_pos; }
    IC const Fvector2& GetWndSizeOrigin() const { return m_origin_size; }
    void InitWndOrigin();
    void ScaleOrigin(float k);
    pcstr GetDebugType() override { return "CUIStaticOrig"; }
}; // class CUIStaticOrig

class CComplexMapSpot final : public CMapSpot
{
    using inherited = CMapSpot;

    CUIStaticOrig* m_timer{};
    u32 m_timer_age{}; // milliseconds since the text of the timer was written
    ALife::_TIME_ID m_timer_finish{};

public:
    void Load(CUIXml& xml, LPCSTR path) override;
    void Update() override;
    void SetWndSize(const Fvector2& size) override;

    // The game time the timer counts down to, 0 - it has none.
    void SetTimerFinish(ALife::_TIME_ID time);

    pcstr GetDebugType() override { return "CComplexMapSpot"; }

protected:
    CUIStaticOrig* CreateStaticOrig(CUIXml& xml, LPCSTR ui_path);

}; // class CComplexMapSpot
