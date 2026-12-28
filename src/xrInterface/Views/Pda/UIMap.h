// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Views/Pda/UIMapSpots.h"
#include "xrUICore/Static/UIStatic.h"

class CUIMapWnd;
class CUIXml;

// A sheet of ground: its texture stands where the window is, and the places on the ground are counted from it.
class CUICustomMap : public CUIStatic
{
public:
    CUICustomMap() : CUIStatic("Custom Map") { StayAwake(true); }

    void Initialize(const shared_str& name, pcstr shader);
    const shared_str& MapName() const { return m_name; }
    // In metres; where the map does not turn, x has the proportions of the screen in it.
    const Frect& BoundRect() const { return m_bounds; }
    Fvector2 GetCurrentZoom() const
    {
        return {GetWndRect().height() / BoundRect().height(), GetWndRect().width() / BoundRect().width()};
    }
    // What of the screen the map is seen through.
    Frect& WorkingArea() { return m_area; }

    // From metres to the window's own units.
    virtual Fvector2 ConvertRealToLocal(const Fvector2& src, bool for_drawing);
    // Where the pointer to a place past the edge stands and where it points.
    virtual bool GetPointerTo(const Fvector2& src, float item_radius, Fvector2& pos, float& heading);
    virtual bool IsRectVisible(Frect r);
    virtual bool NeedShowPointer(Frect r);

    // Moves the map under the middle of what it is seen through.
    void SetActivePoint(const Fvector& point);
    void OptimalFit(const Frect& room);

    bool IsRounded() const { return m_rounded; }
    void SetRounded(bool rounded) { Change(m_rounded, rounded); }
    // To the task past the edge; 0: there is none.
    void SetPointerDistance(float distance) { m_pointer_distance = distance; }
    float GetPointerDistance() const { return m_pointer_distance; }

    void Draw() override;
    void Update() override;

    pcstr GetDebugType() override { return "CUICustomMap"; }

    shared_str m_texture;
    shared_str m_shader_name;

protected:
    virtual void Take(const ui::MapSheet& sheet);
    virtual void UpdateSpots() {}
    Fvector2 ToLocal(const Fvector2& src, const Frect& bounds) const;

private:
    shared_str m_name;
    Frect m_bounds{};
    Frect m_area{};
    float m_pointer_distance{};
    bool m_rounded{};
};

// The whole Zone. The maps of the levels lie on it.
class CUIGlobalMap final : public CUICustomMap
{
    using inherited = CUICustomMap;

public:
    explicit CUIGlobalMap(CUIMapWnd& window);

    void Initialize() { inherited::Initialize(ui::MapSheet::Zone, "hud" DELIMITER "default"); }
    // From the units of the Zone.
    Fvector2 ConvertRealToLocal(const Fvector2& src, bool for_drawing) override;

    void SetMinZoom(float zoom) { m_min_zoom = zoom; }
    float GetMinZoom() const { return m_min_zoom; }
    float GetMaxZoom() const { return m_max_zoom; }
    bool AtMinZoom() const { return fsimilar(GetCurrentZoom().x, m_min_zoom, EPS_L); }

    void MoveMap(const Fvector2& by);
    // Where the map would stand at `zoom` with `centre` (of the Zone) in the middle, kept to its edges; the way there.
    float CalcOpenRect(const Fvector2& centre, float zoom, Frect& rect) const;

    pcstr GetDebugType() override { return "CUIGlobalMap"; }

protected:
    void Take(const ui::MapSheet& sheet) override;

private:
    CUIMapWnd& m_window;
    float m_min_zoom{1.f};
    float m_max_zoom{1.f};
};

class CUILevelMap final : public CUICustomMap
{
    using inherited = CUICustomMap;

public:
    explicit CUILevelMap(CUIMapWnd& window);

    void Show(bool status) override;
    void Update() override;
    void SendMessage(CUIWindow* pWnd, s16 msg, void* pData) override;
    void OnFocusLost() override;

    // From metres of the level to the units of the Zone.
    Fvector2 OnZone(const Fvector2& ground) const;
    // Its name on it, by the node of the layout. Before the first spot.
    void AddCaption(CUIXml& xml, pcstr path);

    pcstr GetDebugType() override { return "CUILevelMap"; }

protected:
    void Take(const ui::MapSheet& sheet) override;
    void UpdateSpots() override;

private:
    float Zoom() const;

    CUIMapWnd& m_window;
    CUIStatic* m_caption{};
    Frect m_on_zone{}; // its place on the map of the Zone
    MapSpotsView m_spots{*this, MapSpotsView::Kind::LevelMap};
};

// Of the level the player is on; turns with him.
class CUIMiniMap final : public CUICustomMap
{
    using inherited = CUICustomMap;

public:
    CUIMiniMap() { SetRounded(true); }

    // How much of the radius of a round one melts away at its edge.
    void SetRim(float share) { Change(m_rim, share); }

    void Draw() override;
    bool GetPointerTo(const Fvector2& src, float item_radius, Fvector2& pos, float& heading) override;
    bool NeedShowPointer(Frect r) override;
    bool IsRectVisible(Frect r) override;

    pcstr GetDebugType() override { return "CUIMiniMap"; }

protected:
    void Take(const ui::MapSheet& sheet) override;
    void UpdateSpots() override { m_spots.Update(); }

private:
    MapSpotsView m_spots{*this, MapSpotsView::Kind::MiniMap};
    float m_rim{};
};
