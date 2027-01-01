// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Pda/UIMapSpots.h"
#include "xrInterface/Views/Pda/UIMap.h"

#include "xrCore/Tuning.h"

#include <algorithm>
#include <array>

namespace
{
constexpr u16 NoNode = ui::MarkLook::Nothing;

struct MapPointersData
{
    std::array<float, 3> distances;
    std::array<u32, 4> alphas; // one more than the distances: of everything farther
    float places_of_unit;
    void Read(const Tuning::Section& in)
    {
        in(distances, "distances");
        in(alphas, "alphas", 0, 255);
        in(places_of_unit, "places_of_unit", 1.f);
    }
};
const Tuning::Table<MapPointersData> g_map_pointers{"engine_map_pointers"};

// The closer the target is, the more solid is its pointer.
u32 PointerAlpha(const float distance)
{
    const MapPointersData& look = *g_map_pointers;
    for (size_t i = 0; i < look.distances.size(); ++i)
        if (distance < look.distances[i])
            return look.alphas[i];
    return look.alphas.back();
}

// A small part of a unit is no move: who walks on a map of the whole Zone does not have it drawn anew at every step.
Fvector2 NearestPlace(const Fvector2& place)
{
    const float parts = g_map_pointers->places_of_unit;
    return {floorf(place.x * parts + 0.5f) / parts, floorf(place.y * parts + 0.5f) / parts};
}
} // namespace

bool MapSpotsView::Seen::operator==(const Seen& other) const
{
    const auto same = [](const Frect& a, const Frect& b) {
        return a.lt.x == b.lt.x && a.lt.y == b.lt.y && a.rb.x == b.rb.x && a.rb.y == b.rb.y;
    };
    return marks == other.marks && same(map, other.map) && same(area, other.area) && heading == other.heading &&
        zoom == other.zoom;
}

MapSpotsView::~MapSpotsView()
{
    for (const Shown& shown : m_shown)
    {
        UI().Focus().UnregisterFocusable(shown.window);
        m_map.DetachChild(shown.window);
        xr_delete(shown.window);
    }
    DeletePools();
}

void MapSpotsView::DeletePools()
{
    for (Pool& pool : m_pools)
        for (CMapSpot* window : pool.free)
            xr_delete(window);
    m_pools.clear();
}

void MapSpotsView::Clear()
{
    m_passed = 0;
    Finish();
    m_seen = {};
}

void MapSpotsView::Update(const float zoom)
{
    ui::Map& map = ui::map();
    map.Refresh();
    if (m_looks != map.looks)
    {
        Clear();
        DeletePools();
        m_looks = map.looks;
    }

    Seen now{map.Changed(), {}, m_map.WorkingArea(), m_map.Heading() ? m_map.GetHeading() : 0.f, zoom};
    m_map.GetAbsoluteRect(now.map);
    if (now == m_seen)
    {
        m_map.SetPointerDistance(m_pointer_distance);
        return;
    }
    m_seen = now;
    m_zoom = zoom;
    m_pointer_distance = 0.f;

    m_passed = 0;
    const bool mini = m_kind == Kind::MiniMap;
    for (const auto& row : map.marks.Rows())
    {
        const ui::MarkView& mark = row.value;
        const ui::MarkLook& look = mini ? mark.on_mini : mark.on_level;
        if (look.spot == NoNode)
            continue;
        if (mark.level == m_map.MapName())
            ShowHere(mark, look);
        else if (mini && mark.way_out && look.pointer != NoNode && map.player->level == m_map.MapName())
            ShowPointer(mark, look.pointer, *mark.way_out);
    }
    Finish();
    m_map.SetPointerDistance(m_pointer_distance);
}

void MapSpotsView::Scale(const float zoom)
{
    for (const Shown& shown : m_shown)
        shown.window->Scale(zoom);
}

void MapSpotsView::ShowHere(const ui::MarkView& mark, const ui::MarkLook& look)
{
    // A map that turns is a circle until it is drawn: only then it takes the proportions of the screen.
    const Fvector2 place = m_map.ConvertRealToLocal(mark.at, false);
    const Fvector2 drawn = m_map.Heading() ? m_map.ConvertRealToLocal(mark.at, true) : NearestPlace(place);

    Frect box;
    if (BoxOf(look.spot, place, box) && m_map.IsRectVisible(box))
        Take(mark, MapSpotRole::Spot, look.spot).SetWndPos(drawn);

    Frect border;
    if (look.border != NoNode && BoxOf(look.border, place, border) && m_map.IsRectVisible(border))
        Take(mark, MapSpotRole::Border, look.border).SetWndPos(drawn);

    if (look.pointer != NoNode && m_map.NeedShowPointer(box))
        ShowPointer(mark, look.pointer, mark.at);
}

void MapSpotsView::ShowPointer(const ui::MarkView& mark, const u16 node, const Fvector2& target)
{
    const Fvector2 place = m_map.ConvertRealToLocal(target, m_map.Heading() && !m_map.IsRounded());
    Fvector2 position;
    float heading;
    if (!m_map.GetPointerTo(place, PoolOf(node).box.width() / 2.f, position, heading))
        return;

    CMapSpot& pointer = Take(mark, MapSpotRole::Pointer, node);
    pointer.SetWndPos(position);
    pointer.SetHeading(heading);

    const float distance = ui::map().player->at.distance_to(target);
    pointer.SetPointerAlpha(PointerAlpha(distance));
    if (mark.of_task)
        m_pointer_distance = distance;
}

bool MapSpotsView::BoxOf(const u16 node, const Fvector2& position, Frect& box)
{
    const Pool& pool = PoolOf(node);
    const bool follows_zoom = m_kind == Kind::LevelMap;
    const float scale = follows_zoom && pool.scales ? clampr(m_zoom, pool.scale_bounds.x, pool.scale_bounds.y) : 1.f;
    box.mul(pool.box, scale, scale);
    box.add(position.x, position.y);
    return !follows_zoom || pool.scales || pool.scale_bounds.x < m_zoom;
}

// The windows stand in the order of their marks, and so do the calls of a pass: what is shown already is the next of the
// last pass.
CMapSpot& MapSpotsView::Take(const ui::MarkView& mark, const MapSpotRole role, const u16 node)
{
    Shown wanted{nullptr, mark.order, role, node};
    while (m_passed < m_shown.size() && m_shown[m_passed].Place() < wanted.Place())
        Release(m_shown[m_passed++]);

    if (m_passed < m_shown.size() && m_shown[m_passed].Place() == wanted.Place())
    {
        const Shown& shown = m_shown[m_passed++];
        if (shown.node == node && shown.window->Mark() == mark.id)
        {
            m_next.push_back(shown);
            shown.window->Tell(mark, m_seen.heading);
            return *shown.window;
        }
        Release(shown);
    }

    Pool& pool = PoolOf(node);
    if (pool.free.empty())
        pool.free.push_back(Make(node));
    wanted.window = pool.free.back();
    pool.free.pop_back();
    wanted.window->Assign(mark, role);
    wanted.window->Tell(mark, m_seen.heading);
    m_map.AttachChild(wanted.window);
    // The pad steps from mark to mark.
    if (m_kind == Kind::LevelMap && role == MapSpotRole::Spot)
        UI().Focus().RegisterFocusable(wanted.window);
    m_is_reordered = true;
    m_next.push_back(wanted);
    return *wanted.window;
}

void MapSpotsView::Release(const Shown& shown)
{
    if (m_kind == Kind::LevelMap && shown.role == MapSpotRole::Spot)
        UI().Focus().UnregisterFocusable(shown.window);
    shown.window->OnFocusLost();
    m_map.DetachChild(shown.window);
    m_pools[shown.node].free.push_back(shown.window);
}

void MapSpotsView::Finish()
{
    while (m_passed < m_shown.size())
        Release(m_shown[m_passed++]);
    m_shown.swap(m_next);
    m_next.clear();

    if (std::exchange(m_is_reordered, false))
    {
        auto& children = m_map.GetChildWndList();
        VERIFY(children.size() >= m_shown.size());
        std::ranges::transform(m_shown, children.end() - m_shown.size(), &Shown::window);
    }
}

CMapSpot* MapSpotsView::Make(const u16 node) const
{
    const ui::MarkNode from = ui::map().node(node);
    CMapSpot* window{};
    switch (from.window)
    {
    case ui::MarkWindow::Plain: window = xr_new<CMapSpot>(); break;
    case ui::MarkWindow::MiniMap: window = xr_new<CMiniMapSpot>(); break;
    case ui::MarkWindow::Complex: window = xr_new<CComplexMapSpot>(); break;
    }
    window->Load(*ui::map().spots(), from.path.c_str());
    return window;
}

MapSpotsView::Pool& MapSpotsView::PoolOf(const u16 node)
{
    if (node >= m_pools.size())
        m_pools.resize(node + 1u);

    Pool& pool = m_pools[node];
    if (!pool.is_measured)
    {
        CMapSpot* window = Make(node);
        window->SetWndPos({0.f, 0.f});
        pool.box = window->GetWndRect();
        pool.scales = window->Scales();
        pool.scale_bounds = window->ScaleBounds();
        pool.is_measured = true;
        pool.free.push_back(window);
    }
    return pool;
}
