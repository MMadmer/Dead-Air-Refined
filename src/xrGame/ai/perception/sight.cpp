// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "sight.h"

#include "Level.h"
#include "entity_alive.h"
#include "ai_trace.h"

#include "Include/xrRender/Kinematics.h"
#include "xrCDB/Frustum.h"
#include "xrCDB/Intersect.hpp"
#include "xrCDB/SpatialIndex.h"
#include "xrCore/Memory/Scratch.h"
#include "xrCore/Threading/TaskManager.hpp"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/xr_collide_form.h"
#include "xrMaterialSystem/GameMtlLib.h"

#include <algorithm>
#include <chrono>

BOOL g_ai_use_old_vision = 0;

namespace Perception
{
namespace
{
// Nearer than this there is nothing between the eye and the point.
constexpr float at_the_eye = .001f;

template <typename Work>
void for_each(size_t count, bool alone, const Work& work)
{
    if (!alone && count > 1)
    {
        TaskScheduler->ForEachIndex("ai: sight", count, work);
        return;
    }
    for (size_t i = 0; i < count; ++i)
        work(i);
}

// The time of one eye in the decision trace, whichever thread it is on.
class TracedCost
{
    using clock = std::chrono::steady_clock;

    const u16 m_object;
    const bool m_on{AiTrace::tracing()};
    clock::time_point m_from;

public:
    explicit TracedCost(u16 object) : m_object(object)
    {
        if (m_on)
            m_from = clock::now();
    }
    ~TracedCost()
    {
        if (!m_on)
            return;
        const auto spent = std::chrono::duration_cast<std::chrono::nanoseconds>(clock::now() - m_from).count();
        AiTrace::put(AiTrace::Event::Cost, m_object, u32(spent), 0, 0, u8(AiTrace::Work::Vision));
    }
};

float material_transparency(u32 material) { return GMLib.GetMaterialByIdx(u16(material))->fVisTransparencyFactor; }

// The share of the light that gets through what stands between the owner and the target: doors and boxes by what they are
// made of, another body that can be seen not at all.
float through_things(const IGameObject* owner, const IGameObject* target, const Fvector& from, const Fvector& dir, float range,
    const Watcher::Rays& rays, float share)
{
    const ScratchScope scratch;
    ScratchVector<ISpatial*> met(scratch);
    thread_local collide::rq_results hits;

    const auto form_of = [owner, target, &rays](ISpatial* thing, IGameObject*& object) -> ICollisionForm* {
        object = thing->dcast_GameObject();
        if (!object || object == owner || object == target || object == rays.carrier)
            return nullptr;
        ICollisionForm* form = object->GetCForm();
        return form && form->Type() == cftObject ? form : nullptr;
    };

    const SpatialIndex& things = g_pGamePersistent->SpatialSpace;
    const collide::ray_defs by_material(from, dir, range, rays.flags, collide::rqtObject);
    things.q_ray(met, STYPE_COLLIDEABLE | STYPE_OBSTACLE, from, dir, range);
    for (ISpatial* thing : met)
    {
        IGameObject* object;
        ICollisionForm* form = form_of(thing, object);
        hits.r_clear();
        if (!form || !form->_RayQuery(by_material, hits))
            continue;
        for (const collide::rq_result& hit : *hits.r_get())
            share *= transparency(object, hit.element);
        if (share < rays.threshold)
            return 0.f;
    }

    const collide::ray_defs any(from, dir, range, CDB::OPT_ONLYFIRST, collide::rqtObject);
    things.q_ray(met, STYPE_VISIBLEFORAI, from, dir, range);
    for (ISpatial* thing : met)
    {
        IGameObject* object;
        ICollisionForm* form = form_of(thing, object);
        hits.r_clear();
        if (form && form->_RayQuery(any, hits))
            return 0.f;
    }
    return share;
}
} // namespace

float transparency(IGameObject* object, u32 element)
{
    if (!object)
        return material_transparency(Level().ObjectSpace.GetStaticTris()[element].material);
    IKinematics* bones = smart_cast<IKinematics*>(object->Visual());
    return bones ? material_transparency(bones->LL_GetData(u16(element)).game_mtl_idx) : 1.f;
}

float through_level(const CDB::MODEL& level, const Fvector& from, const Fvector& dir, float range, const Watcher::Rays& rays,
    float (*through)(u32 material), Eye::Wall& wall)
{
    const u32 ground = level.terrain_serial();
    if (wall.known && wall.ground == ground)
    {
        float u, v, at;
        if (CDB::TestRayTri(from, dir, wall.verts, u, v, at, rays.flags & CDB::OPT_CULL) && at > 0 && at < range)
            return 0.f;
    }

    struct Light
    {
        float (*through)(u32);
        Eye::Wall& wall;
        float threshold;
        u32 ground;
        float share;
    } light{through, wall, rays.threshold, ground, 1.f};
    CDB::ray_visit(
        rays.flags, level, from, dir, range,
        [](void* context, const CDB::RAY_HIT& hit) {
            Light& light = *static_cast<Light*>(context);
            const float part = light.through(hit.material);
            light.share *= part;
            if (fis_zero(part))
                light.wall = {{hit.verts[0], hit.verts[1], hit.verts[2]}, light.ground, true};
            return light.share >= light.threshold;
        },
        &light);
    return light.share < rays.threshold ? 0.f : light.share;
}

void Sight::ask(Eye& eye, Glance glance)
{
    const std::lock_guard lock(m_lock);
    if (eye.m_asked)
        return;
    eye.m_asked = this;
    m_waiting.push_back({.eye = &eye, .glance = glance});
}

void Sight::cancel(Eye& eye)
{
    const std::lock_guard lock(m_lock);
    std::erase_if(m_waiting, [&eye](const Asked& asked) { return asked.eye == &eye; });
    eye.m_asked = nullptr;
}

void Sight::run(bool alone)
{
    m_running.clear();
    {
        const std::lock_guard lock(m_lock);
        m_running.swap(m_waiting);
        for (const Asked& asked : m_running)
            asked.eye->m_asked = nullptr;
    }
    std::erase_if(m_running, [](const Asked& asked) { return !asked.eye->m_watcher.eye_open(); });
    if (m_running.empty())
        return;

    auto& stats = Level().AIStats;
    stats.Vis.Begin();
    for (Asked& asked : m_running)
    {
        const bool whole = asked.glance == Glance::Whole;
        asked.looks = whole || !asked.eye->m_rays_next;
        asked.casts = whole || asked.eye->m_rays_next;
        asked.eye->m_rays_next = !asked.casts;
    }

    stats.VisQuery.Begin();
    for_each(m_running.size(), alone, [this](size_t i) { look(m_running[i]); });
    stats.VisQuery.End();

    m_bodies.clear();
    m_parts.clear();
    for (Asked& asked : m_running)
        choose(asked);
    std::sort(m_bodies.begin(), m_bodies.end(), [](const Body& a, const Body& b) { return a.id < b.id; });
    m_bodies.erase(std::unique(m_bodies.begin(), m_bodies.end(), [](const Body& a, const Body& b) { return a.id == b.id; }),
        m_bodies.end());
    // One after another: the skeletons share a lock.
    for (Body& body : m_bodies)
        pose(body);

    stats.VisRayTests.Begin();
    for_each(m_running.size(), alone, [this](size_t i) { cast(m_running[i]); });
    stats.VisRayTests.End();
    stats.Vis.End();
}

void Sight::look(Asked& asked) const
{
    Eye& eye = *asked.eye;
    asked.from = eye.m_watcher.eye_place();
    if (!asked.looks)
        return;

    const TracedCost cost(eye.m_owner->ID());
    Fmatrix view = eye.m_watcher.eye_view();
    CFrustum frustum;
    frustum.CreateFromMatrix(view, FRUSTUM_P_LRTB | FRUSTUM_P_FAR);
    const ScratchScope scratch;
    ScratchVector<ISpatial*> met(scratch);
    g_pGamePersistent->SpatialSpace.q_frustum(met, STYPE_VISIBLEFORAI, frustum);

    eye.m_met.clear();
    for (ISpatial* thing : met)
        if (IGameObject* object = thing->dcast_GameObject(); object && object != eye.m_owner)
            eye.m_met.push_back(object);
    const auto id_of = [](const ObjectRef<IGameObject>& object) { return object.handle().id; };
    std::ranges::sort(eye.m_met, {}, id_of);
    const auto repeated = std::ranges::unique(eye.m_met, {}, id_of);
    eye.m_met.erase(repeated.begin(), repeated.end());
}

void Sight::choose(Asked& asked)
{
    Eye& eye = *asked.eye;
    if (asked.looks)
    {
        eye.m_kin.clear();
        std::erase_if(eye.m_met, [&eye](const ObjectRef<IGameObject>& object) {
            const Notice notice = eye.m_watcher.eye_notices(*object);
            if (notice == Notice::Kin)
                eye.m_kin.push_back(object);
            return notice != Notice::Look;
        });
    }

    const auto need = [this](const Eye::Target& target) { m_bodies.push_back({.object = target.object, .id = target.id}); };
    if (asked.casts)
    {
        eye.take_met();
        std::for_each(eye.m_targets.begin(), eye.m_targets.end(), need);
    }
    else if (asked.keeps_on = eye.m_watcher.eye_keeps_on(); asked.keeps_on)
    {
        if (const Eye::Target* target = eye.target(asked.keeps_on))
            need(*target);
    }
}

void Sight::pose(Body& body)
{
    const ICollisionForm* form = body.object->GetCForm();
    body.solid = form;
    if (!form)
        return;

    body.world = body.object->XFORM();
    Fvector middle, half;
    form->getBBox().getcenter(middle);
    form->getBBox().getradius(half);
    Fmatrix size;
    size.scale(half);
    size.c.set(middle);
    body.box.mul_43(body.world, size);

    if (g_ai_use_old_vision || !body.object->cast_entity_alive())
        return;
    IKinematics* bones = smart_cast<IKinematics*>(body.object->Visual());
    if (!bones)
        return;
    body.first_part = u32(m_parts.size());
    float weight = 0.f;
    for (u16 i = 0, count = bones->LL_BoneCount(); i < count; ++i)
    {
        if (!bones->LL_GetBoneVisible(i))
            continue;
        const SBoneShape& shape = bones->LL_GetData(i).shape;
        const float own = shape_weight(shape);
        if (own <= 0.f)
            continue;
        weight += own;
        m_parts.push_back({&shape, i, weight});
    }
    body.parts = u32(m_parts.size()) - body.first_part;
    if (!body.parts)
        return;
    bones->CalculateBones(TRUE);
    body.bones = bones;
}

const Sight::Body& Sight::body_of(const Eye::Target& target) const
{
    return *std::lower_bound(m_bodies.begin(), m_bodies.end(), target.id, [](const Body& body, u16 id) { return body.id < id; });
}

void Sight::aim(Eye::Target& target, const Body& body, RandomStream& random) const
{
    target.aimed = true;
    if (!body.bones)
    {
        target.bone = Eye::no_bone;
        target.local.random_dir(random).mul(.7f);
        return;
    }
    const BodyPart& part = pick_part(&m_parts[body.first_part], body.parts, random);
    target.bone = part.bone;
    target.local = shape_point(*part.shape, random);
}

void Sight::cast(const Asked& asked) const
{
    if (!asked.casts && !asked.keeps_on)
        return;
    Eye& eye = *asked.eye;
    const TracedCost cost(eye.m_owner->ID());
    RandomStream random = random_of(eye.m_owner->ID(), eye.m_turn++);
    const Watcher::Rays rays = eye.m_watcher.eye_rays();
    for (Eye::Target& target : eye.m_targets)
        if (asked.casts || target.object == asked.keeps_on)
            cast_at(eye, target, asked.from, rays, random);
}

void Sight::cast_at(Eye& eye, Eye::Target& target, const Fvector& from, const Watcher::Rays& rays,
    RandomStream& random) const
{
    const Body& body = body_of(target);
    target.seen = false;
    target.share = 0.f;
    if (!body.solid)
        return;

    // Nothing was aimed at yet, or the body has changed since.
    const bool on_bone = target.bone != Eye::no_bone;
    if (!target.aimed || on_bone != !!body.bones || (on_bone && target.bone >= body.bones->LL_BoneCount()))
        aim(target, body, random);

    if (target.bone == Eye::no_bone)
        body.box.transform_tiny(target.point, target.local);
    else
    {
        Fvector on_body;
        body.bones->LL_GetTransform(target.bone).transform_tiny(on_body, target.local);
        body.world.transform_tiny(target.point, on_body);
    }

    Fvector dir;
    dir.sub(target.point, from);
    const float range = dir.magnitude();
    if (range <= at_the_eye)
        target.share = 1.f;
    else
    {
        dir.div(range);
        const float share = through_level(
            *Level().ObjectSpace.GetStaticModel(), from, dir, range, rays, &material_transparency, target.wall);
        if (share >= rays.threshold)
            target.share = through_things(eye.m_owner, target.object, from, dir, range, rays, share);
    }
    target.seen = target.share >= rays.threshold;
    // A point that is hidden is given up for another one.
    if (!target.seen)
        aim(target, body, random);
}
} // namespace Perception
