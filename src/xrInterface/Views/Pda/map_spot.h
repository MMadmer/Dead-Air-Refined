// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/Map.h"
#include "xrUICore/Static/UIStatic.h"

#include <array>

class CUIXml;

enum class MapSpotRole : u8
{
    Spot,
    Border, // around the spot
    Pointer, // at the edge of the map, to a spot past it
};

// A window of a map that shows a mark. The map gives it another one when it needs it for another (UIMapSpots.h).
class CMapSpot : public CUIStatic
{
    using inherited = CUIStatic;

public:
    CMapSpot() : CUIStatic("Map Spot") {}
    virtual void Load(CUIXml& xml, pcstr path);

    void Assign(const ui::MarkView& mark, MapSpotRole role);
    // What of the mark the window itself shows; `turn` is that of the map.
    virtual void Tell(const ui::MarkView& mark, float turn);
    // The spots of a scaled node grow with the map, between their bounds.
    void Scale(float zoom);

    ui::MarkId Mark() const { return m_mark; }
    MapSpotRole Role() const { return m_role; }
    int Layer() const { return m_layer; }
    bool Scales() const { return m_scales; }
    const Fvector2& ScaleBounds() const { return m_scale_bounds; }
    void SetPointerAlpha(u32 alpha);

    void Update() override;
    bool OnMouseDown(int mouse_btn) override;
    void OnFocusLost() override;

    pcstr GetDebugType() override { return "CMapSpot"; }

protected:
    Fvector2 m_origin_size{};

private:
    ui::MarkId m_mark{};
    MapSpotRole m_role{};
    bool m_of_task{};
    bool m_scales{};
    bool m_follows_heading{}; // turned the way the object of the mark looks
    int m_layer{}; // of two spots under the cursor the higher one tells of itself
    Fvector2 m_scale_bounds{-1.f, -1.f};
    u32 m_own_color{};
    u32 m_color{}; // what a light animation gives back when it ends

    CUIStatic* m_brackets{}; // around the task the player follows
};

class CMiniMapSpot final : public CMapSpot
{
    using inherited = CMapSpot;

    struct Icon
    {
        ui_shader shader;
        Frect rect{};
    };

    Icon m_above, m_normal, m_below; // one for each storey against the player's
    s8 m_storey{};

    Icon LoadIcon(CUIXml& xml, pcstr path, pcstr name);

public:
    void Load(CUIXml& xml, pcstr path) override;
    void Tell(const ui::MarkView& mark, float turn) override;
    pcstr GetDebugType() override { return "CMiniMapSpot"; }
};

// With icons at its sides and the time that is left over it.
class CComplexMapSpot final : public CMapSpot
{
    using inherited = CMapSpot;

    struct Part
    {
        CUIStatic* window;
        Frect origin;
    };

    std::array<Part, 4> m_parts{}; // the last one is the timer

public:
    void Load(CUIXml& xml, pcstr path) override;
    void Tell(const ui::MarkView& mark, float turn) override;
    void SetWndSize(const Fvector2& size) override;

    pcstr GetDebugType() override { return "CComplexMapSpot"; }
};
