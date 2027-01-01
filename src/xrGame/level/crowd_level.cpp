// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "crowd_level.h"

#include "level_floor.h"
#include "object/CharacterPhysicsSupport.h"
#include "object/entity_alive.h"
#include "object/PHMovementControl.h"

#include "xrAICore/Navigation/PatrolPath/patrol_path.h"
#include "xrAICore/Navigation/PatrolPath/patrol_path_storage.h"
#include "xrEngine/EffectStage.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/xr_object_list.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\small_animals.ltx
struct CrowdBodies
{
    Fvector2 radius;

    void Read(const Tuning::Section& in) { in(radius, "radius", 0.f, 100.f); }
};
const Tuning::Table<CrowdBodies> g_crowd_bodies{"engine_crowd_bodies"};

// No restrictor holds a crowd: they are up for the search of one creature at a time.
class CrowdFloor final : public CLevelFloor<Nav::Floor>
{
public:
    bool is_open(u32) const override { return true; }
};

crowd::Service* crowds() { return g_pGamePersistent && g_pGamePersistent->HasEffects() ? &g_pGamePersistent->Effects().crowds() : nullptr; }

// A lane goes from one point where a path begins, ends or parts to the next such point.
void add_path(crowd::Lanes& lanes, const u32 kind, const CPatrolPath& path)
{
    xr_map<u32, u32> into; // by the number of a point: how many ways lead there
    for (const auto& [number, vertex] : path.vertices())
        for (const auto& edge : vertex->edges())
            ++into[edge.vertex_id()];
    xr_map<u32, xr_vector<u32>> from; // the lanes that begin at a point
    xr_vector<std::pair<u32, u32>> ends; // of each lane, the point it leads to
    xr_vector<std::pair<u32, u32>> taken; // edges
    const auto is_simple = [&](const u32 number) { return into[number] == 1 && path.vertex(number)->edges().size() == 1; };
    const auto follow = [&](const u32 first, u32 next) {
        xr_vector<Fvector> points{path.vertex(first)->data().position()};
        u32 last = first;
        while (true)
        {
            taken.emplace_back(last, next);
            points.push_back(path.vertex(next)->data().position());
            if (next == first || !is_simple(next))
                break;
            last = std::exchange(next, path.vertex(next)->edges().front().vertex_id());
        }
        if (const u32 lane = lanes.add(kind, points))
        {
            from[first].push_back(lane);
            ends.emplace_back(lane, next);
        }
    };
    // Then those that are a ring, and begin anywhere.
    for (const bool is_ring : {false, true})
        for (const auto& [number, vertex] : path.vertices())
            if (is_ring || !is_simple(number))
                for (const auto& edge : vertex->edges())
                    if (std::ranges::find(taken, std::pair{number, edge.vertex_id()}) == taken.end())
                        follow(number, edge.vertex_id());
    for (const auto& [lane, end] : ends)
        for (const u32 next : from[end])
            lanes.lead(lane, next);
}
} // namespace

namespace CrowdLevel
{
void Enter()
{
    crowd::Service* const service = crowds();
    if (!service)
        return;
    service->stand_on(std::make_unique<CrowdFloor>());
    for (const auto& [name, path] : ai().patrol_paths().patrol_paths())
        if (path && !path->vertices().empty())
            add_path(service->lanes(), effects::number_of_kind(name.c_str()), *path);
}

void Leave()
{
    if (crowd::Service* const service = crowds())
        service->leave();
}

void TellBodies()
{
    crowd::Service* const service = crowds();
    if (!service)
        return;
    service->bodies().clear();
    if (!service->wants_bodies())
        return;
    CObjectList& objects = g_pGameLevel->Objects;
    for (u32 i = 0; i < objects.o_count(); ++i)
    {
        IGameObject* const object = objects.o_get_by_iterator(i);
        CEntityAlive* const creature = object->getDestroy() ? nullptr : object->cast_entity_alive();
        if (!creature || !creature->g_Alive())
            continue;
        crowd::Service::Body& body = service->bodies().emplace_back();
        body.place = creature->Position();
        if (CCharacterPhysicsSupport* const support = creature->character_physics_support(); support && support->movement()->CharacterExist())
            support->movement()->GetCharacterVelocity(body.velocity);
        const Fbox& box = creature->BoundingBox();
        body.radius = std::clamp(std::min(box.vMax.x - box.vMin.x, box.vMax.z - box.vMin.z) * 0.5f,
            g_crowd_bodies->radius.x, g_crowd_bodies->radius.y);
    }
}
} // namespace CrowdLevel
