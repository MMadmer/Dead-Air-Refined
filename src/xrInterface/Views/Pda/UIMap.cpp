// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Pda/UIMap.h"

#include "xrCore/Tuning.h"
#include "xrCore/_fbox2.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Pda/UIMapWnd.h"
#include "xrUICore/UIQuads.h"

#include <algorithm>

namespace
{
struct MapPictureData
{
    float pointer_edge, name_height;
    u32 hint_wait, minimap_alpha;
    void Read(const Tuning::Section& in)
    {
        in(pointer_edge, "pointer_edge");
        in(name_height, "name_height");
        in(hint_wait, "hint_wait");
        in(minimap_alpha, "minimap_alpha", 0, 255);
    }
};
const Tuning::Table<MapPictureData> g_map_picture{"engine_map_picture"};
} // namespace

// ---- a map -----------------------------------------------------------------------------------------------------------

void CUICustomMap::Initialize(const shared_str& name, const pcstr shader)
{
    m_shader_name = shader;
    ui::MapSheet unknown;
    unknown.name = name;
    unknown.ground.set(0.f, 0.f, 1.f, 1.f);
    Take(ui::map().sheet(name).value_or(unknown));
}

void CUICustomMap::Take(const ui::MapSheet& sheet)
{
    m_name = sheet.name;
    m_texture = sheet.texture;
    m_bounds = sheet.ground;
    if (!Heading())
    {
        m_bounds.lt.x *= UI().get_current_kx();
        m_bounds.rb.x *= UI().get_current_kx();
    }

    Fvector2 size;
    m_bounds.getsize(size);
    SetWndPos({0.f, 0.f});
    SetWndSize(size);
    if (m_texture.size())
        InitTextureEx(m_texture.c_str(), m_shader_name.c_str());
    SetStretchTexture(true);
}

void CUICustomMap::Update()
{
    UpdateSpots();
    CUIStatic::Update();
}

void CUICustomMap::Draw()
{
    UI().PushScissor(m_area);
    CUIStatic::Draw();
    UI().PopScissor();
}

Fvector2 CUICustomMap::ToLocal(const Fvector2& src, const Frect& bounds) const
{
    const float zoom = GetCurrentZoom().x;
    return {(src.x - bounds.lt.x) * zoom, (bounds.height() - (src.y - bounds.lt.y)) * zoom};
}

Fvector2 CUICustomMap::ConvertRealToLocal(const Fvector2& src, const bool for_drawing)
{
    const float kx = UI().get_current_kx();
    if (!Heading())
    {
        Frect bounds = m_bounds;
        bounds.lt.x /= kx;
        bounds.rb.x /= kx;
        Fvector2 at = ToLocal(src, bounds);
        at.x *= kx;
        return at;
    }

    const Fvector2 pivot = GetStaticItem()->GetHeadingPivot();
    const Fvector2 at = ToLocal(src, m_bounds).sub(pivot);
    const float cosine = _cos(GetHeading()), sine = _sin(GetHeading());
    return {pivot.x + (at.x * cosine + at.y * sine) * (for_drawing ? kx : 1.f), pivot.y + at.y * cosine - at.x * sine};
}

bool CUICustomMap::GetPointerTo(const Fvector2& src, const float item_radius, Fvector2& pos, float& heading)
{
    Frect map, seen;
    GetAbsoluteRect(map);
    if (!seen.intersection(m_area, map))
        return false;

    Frect area = m_area;
    area.sub(map.lt.x, map.lt.y);
    Fbox2 box;
    box.set(area.lt.x, area.lt.y, area.rb.x, area.rb.y);

    Fvector2 centre, way, edge{};
    box.getcenter(centre);
    way.sub(centre, src);
    way.normalize_safe();
    if (!box.Pick2(src, way, edge))
        return false;

    heading = -way.getH();
    edge.mad(edge, way, item_radius);
    pos.set(floorf(edge.x), floorf(edge.y));
    return true;
}

void CUICustomMap::OptimalFit(const Frect& room)
{
    const float proportion = m_bounds.width() / m_bounds.height();
    if (m_bounds.height() / room.height() < m_bounds.width() / room.width())
        SetWndRect(Frect().set(0.f, 0.f, proportion * room.height(), room.height()));
    else
        SetWndRect(Frect().set(0.f, 0.f, room.width(), room.width() / proportion));
}

void CUICustomMap::SetActivePoint(const Fvector& point)
{
    Fvector2 at{point.x, point.z};
    if (!m_bounds.in(at))
        return;

    at = ToLocal(at, m_bounds);
    Frect map;
    GetAbsoluteRect(map);
    Fvector2 centre;
    m_area.getcenter(centre);
    MoveWndDelta(centre.sub(map.lt).sub(at));
    SetHeadingPivot(at, {0.f, 0.f}, false);
}

bool CUICustomMap::IsRectVisible(Frect r)
{
    Fvector2 pos;
    GetAbsolutePos(pos);
    r.add(pos.x, pos.y);
    return !!m_area.intersected(r);
}

bool CUICustomMap::NeedShowPointer(Frect r)
{
    Frect inner = m_area;
    inner.shrink(g_map_picture->pointer_edge, g_map_picture->pointer_edge);
    Fvector2 pos;
    GetAbsolutePos(pos);
    r.add(pos.x, pos.y);
    return !inner.intersected(r);
}

// ---- the Zone --------------------------------------------------------------------------------------------------------

CUIGlobalMap::CUIGlobalMap(CUIMapWnd& window) : m_window(window) { Show(false); }

void CUIGlobalMap::Take(const ui::MapSheet& sheet)
{
    inherited::Take(sheet);
    m_max_zoom = sheet.zoom_most;
}

Fvector2 CUIGlobalMap::ConvertRealToLocal(const Fvector2& src, bool)
{
    const float zoom = GetCurrentZoom().x;
    return {(src.x - BoundRect().lt.x) * zoom, (src.y - BoundRect().lt.y) * zoom};
}

namespace
{
// The corner of a map of this size nearest to the wanted one with which it leaves no edge of the room free.
Fvector2 kept_to_edges(const Fvector2& corner, const float width, const float height, const Frect& room)
{
    return {std::min(std::max(corner.x, room.width() - width), 0.f),
        std::min(std::max(corner.y, room.height() - height), 0.f)};
}
} // namespace

void CUIGlobalMap::MoveMap(const Fvector2& by)
{
    SetWndPos(kept_to_edges(Fvector2(GetWndPos()).add(by), GetWidth(), GetHeight(), WorkingArea()));
}

float CUIGlobalMap::CalcOpenRect(const Fvector2& centre, const float zoom, Frect& rect) const
{
    const Frect room = m_window.ActiveMapRect();
    const float width = BoundRect().width() * zoom, height = BoundRect().height() * zoom;
    const Fvector2 corner = kept_to_edges(
        {room.width() * 0.5f - centre.x * zoom, room.height() * 0.5f - centre.y * zoom}, width, height, room);
    rect.set(corner.x, corner.y, corner.x + width, corner.y + height);

    const float now = GetCurrentZoom().x;
    const auto middle_of = [](const Frect& r, const float scale) {
        return Fvector2{(r.lt.x + r.rb.x) * 0.5f / scale, (r.lt.y + r.rb.y) * 0.5f / scale};
    };
    return middle_of(GetWndRect(), now).distance_to(middle_of(rect, zoom));
}

// ---- a level ---------------------------------------------------------------------------------------------------------

CUILevelMap::CUILevelMap(CUIMapWnd& window) : m_window(window) { Show(false); }

void CUILevelMap::Take(const ui::MapSheet& sheet)
{
    inherited::Take(sheet);
    m_on_zone = sheet.on_zone;
    m_on_zone.lt.x *= UI().get_current_kx();
    m_on_zone.rb.x *= UI().get_current_kx();
}

Fvector2 CUILevelMap::OnZone(const Fvector2& ground) const
{
    const Frect& bounds = BoundRect();
    const float scale = m_on_zone.height() / bounds.height();
    return {m_on_zone.lt.x + (ground.x * UI().get_current_kx() - bounds.lt.x) * scale,
        m_on_zone.lt.y + (bounds.rb.y - ground.y) * scale};
}

void CUILevelMap::AddCaption(CUIXml& xml, const pcstr path)
{
    m_caption = UIHelper::CreateStatic(xml, path, this, false);
    if (!m_caption)
        return;
    const float shade = m_caption->GetWidth(); // around the words
    m_caption->SetTextST(MapName().c_str());
    m_caption->AdjustWidthToText();
    m_caption->SetWidth(m_caption->GetWidth() + shade);
}

float CUILevelMap::Zoom() const { return m_window.GlobalMap()->GetCurrentZoom().x; }

void CUILevelMap::UpdateSpots()
{
    Frect rect;
    GetAbsoluteRect(rect);
    if (m_window.ActiveMapRect().intersected(rect))
        m_spots.Update(Zoom());
    else
        m_spots.Clear();
}

void CUILevelMap::Show(const bool status)
{
    if (!status)
        m_spots.Clear();
    inherited::Show(status);
}

void CUILevelMap::Update()
{
    CUIGlobalMap& zone = *m_window.GlobalMap();
    Frect rect;
    rect.lt = zone.ConvertRealToLocal(m_on_zone.lt, false);
    rect.rb = zone.ConvertRealToLocal(m_on_zone.rb, false);
    SetWndRect(rect);

    if (m_caption)
    {
        // At the upper edge: what lies in the middle of a level has its marks there.
        m_caption->SetVisible(m_caption->GetWidth() <= GetWidth());
        m_caption->SetWndPos(
            {(GetWidth() - m_caption->GetWidth()) * 0.5f, GetHeight() * g_map_picture->name_height});
    }

    inherited::Update();
    m_spots.Scale(Zoom());

    if (m_bCursorOverWindow && Device.dwTimeContinual > m_dwFocusReceiveTime + g_map_picture->hint_wait)
    {
        if (zone.AtMinZoom() && !(m_caption && m_caption->IsShown()))
            m_window.ShowHintStr(this, MapName().c_str());
        else
            m_window.HideHint(this);
    }
}

void CUILevelMap::SendMessage(CUIWindow* pWnd, const s16 msg, void* pData)
{
    switch (msg)
    {
    case MAP_SHOW_HINT: m_window.ShowHintSpot(*static_cast<CMapSpot*>(pWnd)); break;
    case MAP_HIDE_HINT: m_window.HideHint(pWnd); break;
    case MAP_SELECT_SPOT: m_window.SpotSelected(*static_cast<CMapSpot*>(pWnd)); break;
    case MAP_SELECT_SPOT2: m_window.OpenMenu(*static_cast<CMapSpot*>(pWnd)); break;
    default: inherited::SendMessage(pWnd, msg, pData);
    }
}

void CUILevelMap::OnFocusLost()
{
    inherited::OnFocusLost();
    m_window.HideHint(this);
}

// ---- around the player -----------------------------------------------------------------------------------------------

void CUIMiniMap::Take(const ui::MapSheet& sheet)
{
    inherited::Take(sheet);
    SetTextureColor(color_rgba(255, 255, 255, g_map_picture->minimap_alpha));
}

void CUIMiniMap::Draw()
{
    if (!IsRounded())
    {
        inherited::Draw();
        return;
    }

    constexpr u32 segments_count = 32;
    constexpr float step = PI_MUL_2 / segments_count;

    const u32 color = m_UIStaticItem.GetTextureColor();
    const float angle = GetHeading();
    const float kx = UI().get_current_kx();
    const float radius = WorkingArea().width() / 2.f;
    Fvector2 centre;
    WorkingArea().getcenter(centre);

    const float on_texture = radius / GetWidth();
    const float proportion = GetWidth() / GetHeight();
    const Fvector2 middle{
        m_UIStaticItem.vHeadingPivot.x / GetWidth(), m_UIStaticItem.vHeadingPivot.y / GetHeight()};

    const auto vertex = [&](u32 i, float share, u32 tint) -> UIVertex
    {
        const float turn = step * float(i);
        Fvector2 at;
        UI().ClientToScreenScaled(
            at, centre.x + radius * share * _cos(turn + angle) * kx, centre.y - radius * share * _sin(turn + angle));
        return {at.x, at.y, 0.f, tint, on_texture * share * _cos(turn) + middle.x,
            middle.y - on_texture * share * _sin(turn) * proportion};
    };

    // From the last point to the first: clockwise on the screen.
    UIVertex ring[segments_count];
    for (u32 i = 0; i < segments_count; ++i)
        ring[segments_count - 1 - i] = vertex(i, 1.f - m_rim, color);

    UIQuads quads;
    quads.Fan(ring[segments_count - 1], {ring, segments_count - 1});
    if (m_rim > 0.f)
    {
        const u32 gone = subst_alpha(color, 0);
        for (u32 i = 0; i < segments_count; ++i)
            quads.Quad(vertex(i + 1, 1.f - m_rim, color), vertex(i + 1, 1.f, gone), vertex(i, 1.f - m_rim, color),
                vertex(i, 1.f, gone));
    }
    quads.Draw(m_UIStaticItem.GetShader(), UI().m_currentPointType);
    CUIWindow::Draw();
}

bool CUIMiniMap::GetPointerTo(const Fvector2& src, const float item_radius, Fvector2& pos, float& heading)
{
    if (!IsRounded())
        return inherited::GetPointerTo(src, item_radius, pos, heading);

    const Fvector2 centre = GetStaticItem()->GetHeadingPivot();
    Fvector2 way;
    way.sub(centre, src);
    heading = -way.getH();

    const float radius = WorkingArea().width() / 2.f;
    pos.set(centre.x - radius * _sin(heading) * UI().get_current_kx(), centre.y - radius * _cos(heading));
    return true;
}

bool CUIMiniMap::NeedShowPointer(Frect r)
{
    if (!IsRounded())
        return inherited::NeedShowPointer(r);
    Fvector2 at;
    r.getcenter(at);
    return GetStaticItem()->GetHeadingPivot().distance_to(at) + r.width() / 2.f > WorkingArea().width() / 2.f;
}

// The spots are round.
bool CUIMiniMap::IsRectVisible(Frect r)
{
    if (!IsRounded())
        return inherited::IsRectVisible(r);
    Fvector2 at;
    r.getcenter(at);
    return GetStaticItem()->GetHeadingPivot().distance_to(at) + r.width() / 2.f < WorkingArea().width() / 2.f;
}
