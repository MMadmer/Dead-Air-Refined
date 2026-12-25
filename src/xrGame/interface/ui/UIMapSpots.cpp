// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "interface/ui/UIMapSpots.h"
#include "interface/ui/UIMap.h"

#include "player/Actor.h"
#include "level/GameTask.h"
#include "level/GametaskManager.h"
#include "object/Level.h"
#include "level/map_manager.h"

#include "xrCore/XMS/xms_xml.h"
#include "xrUICore/ui_base.h"

#include <algorithm>
#include "object/GameObject.h"
#include "alife/GameTaskDefs.h"
#include "alife/map_location.h"
#include "alife/map_location_list.h"
#include "object/map_route.h"
#include "level/map_spot_style.h"
#include "xrEngine/IGame_Level.h"
#include "alife/xrServer_Objects_ALife.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/Windows/UIWindow.h"

namespace
{
constexpr u16 NoNode = MapSpotLook::Nothing;

// The closer the target is, the more solid is its pointer.
u32 PointerAlpha(const float distance)
{
    if (distance < 10.f)
        return 255;
    if (distance < 50.f)
        return 200;
    return distance < 100.f ? 150 : 100;
}
} // namespace

MapSpotsFile::MapSpotsFile(CMapManager& manager) : m_manager(manager) { Read(); }

void MapSpotsFile::Read()
{
    m_xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "map_spots.xml");
    if (!m_patch.empty())
        XMS::ApplyXmlPatchText(m_xml, m_patch.c_str(), m_patch_owner.c_str());
    m_manager.OnSpotsRead(m_xml, UICore::get_current_kx());
}

void MapSpotsFile::SetPatch(const pcstr patch, const pcstr owner_id)
{
    if (m_patch == (patch ? patch : ""))
        return;
    m_patch = patch ? patch : "";
    m_patch_owner = owner_id ? owner_id : "";
    Read();
}

MapSpotsView::~MapSpotsView()
{
    for (const Shown& shown : m_shown)
    {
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
}

void MapSpotsView::Update(const float zoom)
{
    CMapManager& manager = Level().MapManager();
    if (m_revision != manager.Styles().Revision())
    {
        Clear();
        DeletePools();
        m_revision = manager.Styles().Revision();
    }

    m_zoom = zoom;
    const auto followed = [](const ETaskType type) {
        CGameTask* task = Level().GameTaskManager().ActiveTask(type);
        return task && task->GetTaskState() == eTaskStateInProgress ? task->LinkedMapLocation() : MapLocationId{};
    };
    m_followed = {followed(eTaskTypeStoryline), followed(eTaskTypeAdditional)};

    m_passed = 0;
    for (CMapLocation& location : manager.Locations())
        Show(location);
    Finish();
}

void MapSpotsView::Scale(const float zoom)
{
    for (const Shown& shown : m_shown)
    {
        CMapSpot& window = *shown.window;
        if (window.m_bScale)
            window.SetWndSize(
                Fvector2(window.m_originSize).mul(clampr(zoom, window.m_scale_bounds.x, window.m_scale_bounds.y)));
    }
}

const MapSpotLook* MapSpotsView::LookOf(const CMapLocation& location) const
{
    CMapManager& manager = Level().MapManager();
    const auto look_of = [&](const CMapLocation& from) -> const MapSpotLook& {
        const MapSpotStyle& style = manager.Styles()[from.Style()];
        return m_kind == Kind::MiniMap ? style.mini : style.level;
    };

    if (location.IsRelation())
    {
        // What somebody is to the player gives way to any other mark over him.
        const bool has_another = manager.Locations().FindOf(location.ObjectID(), [&](const CMapLocation& other) {
            return other.Id() != location.Id() && look_of(other).spot != NoNode;
        });
        if (!location.RelationVisible() || has_another)
            return nullptr;
    }

    const MapSpotStyle& style = manager.Styles()[location.Style()];
    const MapSpotLook& look =
        m_kind == Kind::LevelMap && style.complex.spot != NoNode ? style.complex : look_of(location);
    return look.spot != NoNode ? &look : nullptr;
}

void MapSpotsView::Show(CMapLocation& location)
{
    if (!location.SpotEnabled())
        return;

    const bool is_here = location.GetLevelName() == m_map.MapName();
    if (!is_here && (m_kind == Kind::LevelMap || !location.PointerEnabled()))
        return;

    const MapSpotLook* look = LookOf(location);
    if (!look)
        return;

    if (is_here)
        ShowHere(location, *look);
    else if (look->pointer != NoNode)
        ShowWayOut(location, look->pointer);
}

void MapSpotsView::ShowHere(CMapLocation& location, const MapSpotLook& look)
{
    const CSE_ALifeDynamicObject* object = location.ServerObject();
    if (!object || (location.HiddenOffline() && !object->m_bOnline) ||
        !object->m_flags.test(CSE_ALifeObject::flVisibleForMap))
        return;

    const Fvector position = location.GetPosition();
    const Fvector2 ground{position.x, position.z};
    // A map that turns is a circle until it is drawn: only then it takes the proportions of the screen.
    const Fvector2 place = m_map.ConvertRealToLocal(ground, false);
    const Fvector2 drawn = m_map.Heading() ? m_map.ConvertRealToLocal(ground, true) : place;

    Frect box;
    if (BoxOf(look.spot, place, box) && m_map.IsRectVisible(box))
    {
        CMapSpot& spot = Take(location, MapSpotRole::Spot, look.spot);
        spot.SetWndPos(drawn);
        spot.show_static_border(IsFollowed(location));
        if (spot.FollowsHeading())
            spot.SetHeading(m_map.GetHeading() + location.GetDirection().getH());

        const MapSpotKind kind = Level().MapManager().Styles().Node(look.spot).kind;
        if (kind == MapSpotKind::Plain)
            spot.SetTextureColor(location.SpotColor().value_or(spot.OwnColor()));
        else if (kind == MapSpotKind::Complex)
            static_cast<CComplexMapSpot&>(spot).SetTimerFinish(location.TimerFinish());
        else if (const IGameObject* viewer = Level().CurrentViewEntity())
            static_cast<CMiniMapSpot&>(spot).SetHeight(position.y - viewer->Position().y);
    }

    Frect border_box;
    const u16 border = location.PointerEnabled() ? look.border : look.border_inactive;
    if (border != NoNode && BoxOf(border, place, border_box) && m_map.IsRectVisible(border_box))
        Take(location, MapSpotRole::Border, border).SetWndPos(drawn);

    if (location.PointerEnabled() && look.pointer != NoNode && m_map.NeedShowPointer(box))
        ShowPointer(location, look.pointer, ground);
}

void MapSpotsView::ShowWayOut(CMapLocation& location, const u16 pointer)
{
    const CActor* actor = Actor();
    const CSE_ALifeDynamicObject* object = location.ServerObject();
    if (!actor || !object || Level().name() != m_map.MapName())
        return;

    constexpr float too_close = 45.f; // the passage itself is in sight
    const Fvector* exit = Level().MapManager().Routes().WayOut(*actor, object->m_tGraphID);
    if (exit && actor->Position().distance_to_sqr(*exit) > _sqr(too_close))
        ShowPointer(location, pointer, {exit->x, exit->z});
}

void MapSpotsView::ShowPointer(const CMapLocation& location, const u16 node, const Fvector2& target)
{
    const IGameObject* viewer = Level().CurrentEntity();
    if (!viewer)
        return;

    const Fvector2 place = m_map.ConvertRealToLocal(target, m_map.Heading() && !m_map.IsRounded());
    Fvector2 position;
    float heading;
    if (!m_map.GetPointerTo(place, PoolOf(node).box.width() / 2.f, position, heading))
        return;

    CMapSpot& pointer = Take(location, MapSpotRole::Pointer, node);
    pointer.SetWndPos(position);
    pointer.SetHeading(heading);

    const float distance = Fvector2{viewer->Position().x, viewer->Position().z}.distance_to(target);
    pointer.SetTextureColor(subst_alpha(pointer.GetTextureColor(), PointerAlpha(distance)));
    if (Level().GameTaskManager().HasGameTask(location.Id(), true))
        m_map.SetPointerDistance(distance);
}

bool MapSpotsView::IsFollowed(const CMapLocation& location) const
{
    return std::ranges::contains(m_followed, location.Id());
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

// The windows stand in the order of their locations, and so do the calls of a pass: what is shown already is the next
// of the last pass.
CMapSpot& MapSpotsView::Take(const CMapLocation& location, const MapSpotRole role, const u16 node)
{
    Shown wanted{nullptr, location.Number(), role, node};
    while (m_passed < m_shown.size() && m_shown[m_passed].Place() < wanted.Place())
        Release(m_shown[m_passed++]);

    if (m_passed < m_shown.size() && m_shown[m_passed].Place() == wanted.Place())
    {
        const Shown& shown = m_shown[m_passed++];
        if (shown.node == node && shown.window->LocationId() == location.Id())
        {
            m_next.push_back(shown);
            return *shown.window;
        }
        Release(shown);
    }

    Pool& pool = PoolOf(node);
    if (pool.free.empty())
        pool.free.push_back(Make(node));
    wanted.window = pool.free.back();
    pool.free.pop_back();
    wanted.window->Assign(location, role);
    m_map.AttachChild(wanted.window);
    m_is_reordered = true;
    m_next.push_back(wanted);
    return *wanted.window;
}

void MapSpotsView::Release(const Shown& shown)
{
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
        VERIFY(m_map.GetChildWndList().size() == m_shown.size());
        std::ranges::transform(m_shown, m_map.GetChildWndList().begin(), &Shown::window);
    }
}

CMapSpot* MapSpotsView::Make(const u16 node) const
{
    const MapSpotNode& from = Level().MapManager().Styles().Node(node);
    CMapSpot* window{};
    switch (from.kind)
    {
    case MapSpotKind::Plain: window = xr_new<CMapSpot>(); break;
    case MapSpotKind::MiniMap: window = xr_new<CMiniMapSpot>(); break;
    case MapSpotKind::Complex: window = xr_new<CComplexMapSpot>(); break;
    }
    window->Load(Level().MapSpots().Xml(), from.path.c_str());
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
        pool.scales = window->m_bScale;
        pool.scale_bounds = window->m_scale_bounds;
        pool.is_measured = true;
        pool.free.push_back(window);
    }
    return pool;
}
