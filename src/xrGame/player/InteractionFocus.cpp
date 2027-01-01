// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "player/InteractionFocus.h"

#include "player/Actor.h"
#include "player/FocusScore.h"
#include "object/Interaction.h"
#include "object/Level.h"
#include "item/inventory_item.h"
#include "xrCDB/Frustum.h"
#include "xrCore/Tuning.h"
#include "xrCDB/ISpatial.h"
#include "xrEngine/Environment.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrMaterialSystem/GameMtlLib.h"

#include <algorithm>
#include "base/actor_defs.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "object/GlobalFeelTouch.hpp"
#include "object/seats/SeatOccupant.h"
#include "xrCDB/xr_area.h"
#include "xrEngine/env/EnvironmentFrame.h"
#include "xrEngine/env/WeatherFrame.h"
#include "xrEngine/IGame_Level.h"

namespace
{
// configs\engine\player_hands.ltx
struct PointsData
{
    float nearest, at_eyes, clear_enough;

    void Read(const Tuning::Section& in)
    {
        in(nearest, "nearest");
        in(at_eyes, "at_eyes", EPS);
        in(clear_enough, "clear_enough");
    }
};
const Tuning::Table<PointsData> g_points{"engine_player_points"};

struct LookAlong
{
    collide::rq_result& ray;
    float clearness;
};

const SGameMtl* material_met(const collide::rq_result& hit)
{
    return GMLib.GetMaterialByIdx(Level().ObjectSpace.GetStaticTris()[hit.element].face.material);
}

bool look_through(collide::rq_result& hit, void* user_data)
{
    LookAlong& look = *static_cast<LookAlong*>(user_data);
    if (!hit.O)
    {
        const SGameMtl* const material = material_met(hit);
        look.clearness *= material ? material->fVisTransparencyFactor : 0.f;
        if (look.clearness > g_points->clear_enough)
            return true;
    }
    look.ray = hit;
    return false;
}

// Of the objects only an obstacle hides what lies behind it, of the level everything that is not passed through.
bool look_past(collide::rq_result& hit, void* user_data)
{
    if (hit.O)
    {
        if (hit.O == Level().CurrentEntity() || !(hit.O->GetSpatialData().type & STYPE_OBSTACLE))
            return true;
    }
    else if (const SGameMtl* const material = material_met(hit); material && material->Flags.is(SGameMtl::flPassable))
        return true;
    *static_cast<bool*>(user_data) = true;
    return false;
}

bool may_be_taken(const IGameObject& object) { return !object.getDestroy() && !Level().m_feel_deny.is_object_denied(&object); }
} // namespace

void InteractionFocus::Update(const float around)
{
    Look();
    FindObject();
    FindItem(around);
}

void InteractionFocus::Clear()
{
    m_ray.set(nullptr, 0.f, -1);
    m_pointed = nullptr;
    m_object = nullptr;
    m_item = nullptr;
    m_tip = nullptr;
    m_around.clear();
}

collide::rq_result InteractionFocus::Ray() const
{
    collide::rq_result ray = m_ray;
    ray.O = m_pointed;
    return ray;
}

void InteractionFocus::Look()
{
    m_ray.set(nullptr, env::frame().weather.far_plane * 0.99f, -1);
    const collide::ray_defs ray(
        Device.vCameraPosition, Device.vCameraDirection, m_ray.range, CDB::OPT_CULL, collide::rqtBoth);
    LookAlong look{m_ray, 1.f};
    m_hits.r_clear();
    if (Level().ObjectSpace.RayQuery(m_hits, ray, look_through, &look, nullptr, &m_holder))
        m_ray.range = std::max(m_ray.range, g_points->nearest);
    m_pointed = m_ray.O;
}

void InteractionFocus::FindObject()
{
    m_object = nullptr;
    m_tip = nullptr;
    if (!m_ray.O || !m_ray.O->getVisible() || m_holder.sitting() || m_holder.input_external_handler_installed() ||
        !m_holder.getEnabled() || !m_holder.Ready())
        return;

    CGameObject* const object = smart_cast<CGameObject*>(m_ray.O);
    if (!object)
        return;
    const Interaction offer = object->interaction(m_holder);
    if (m_ray.range >= offer.reach)
        return;
    m_object = object;
    m_tip = offer.tip;
}

void InteractionFocus::FindItem(const float around)
{
    CInventoryItem* const meant = m_item;
    m_item = nullptr;
    m_around.clear();
    if (!m_holder.g_Alive() || m_holder.sitting() || Level().CurrentViewEntity() != &m_holder)
        return;

    if (CGameObject* const object = m_object; object && object->nonscript_usable() && may_be_taken(*object))
    {
        if (CInventoryItem* const item = object->cast_inventory_item(); item && item->Useful())
            m_item = {item, object};
    }

    // Not pointing at one, he means the nearest to the look: his own look alone.
    const bool by_reach = !m_item && m_holder.active_cam() == eacFirstEye;
    const Handling& hands = m_holder.handling();
    const float within = std::max(by_reach ? hands.pickup_reach : 0.f, around);
    if (within <= 0.f)
        return;

    CFrustum frustum;
    frustum.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_LRTB | FRUSTUM_P_FAR);
    const Fvector& feet = m_holder.Position();
    const focus::Sight sight{feet, Device.vCameraPosition, Device.vCameraDirection};
    focus::BestFew<CInventoryItem*, 3> best;

    m_near.clear();
    // An object lies in this space by a sphere round its middle: none within reach is missed.
    g_pGamePersistent->SpatialSpace.q_box(m_near, STYPE_COLLIDEABLE, feet, Fvector().set(within, within, within));
    for (ISpatial* const spatial : m_near)
    {
        IGameObject* const object = spatial->dcast_GameObject();
        CInventoryItem* const item = object ? object->cast_inventory_item() : nullptr;
        if (!item || object->H_Parent() || object->getDestroy() || !object->getVisible())
            continue;
        const Fsphere& sphere = spatial->GetSpatialData().sphere;
        u32 planes = frustum.getMask();
        if (frustum.testSphere(sphere.P, sphere.R, planes) == fcvNone)
            continue;

        if (around > 0.f && item->Useful() && feet.distance_to(sphere.P) < around + sphere.R && IsSeen(*object))
            m_around.push_back(item);

        if (!by_reach || !item->IsTakenByReach() || !may_be_taken(*object))
            continue;
        Fvector middle;
        object->Center(middle);
        if (const std::optional<float> miss = focus::miss(sight, middle, item == meant, hands.pickup_reach, hands.pickup_miss))
            best.offer(item, *miss);
    }
    if (CInventoryItem* const item = best.first([this](CInventoryItem* seen) { return IsSeen(seen->object()); }))
        m_item = {item, &item->object()};
}

bool InteractionFocus::IsSeen(IGameObject& object)
{
    Fvector way;
    object.Center(way);
    way.sub(Device.vCameraPosition);
    const float range = way.magnitude();
    if (range <= g_points->at_eyes)
        return true;

    bool hidden = false;
    m_hits.r_clear();
    const collide::ray_defs ray(Device.vCameraPosition, way.div(range), range, CDB::OPT_CULL, collide::rqtBoth);
    Level().ObjectSpace.RayQuery(m_hits, ray, look_past, &hidden, nullptr, &object);
    return !hidden;
}
