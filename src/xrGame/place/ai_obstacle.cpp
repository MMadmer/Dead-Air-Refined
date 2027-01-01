////////////////////////////////////////////////////////////////////////////
//	Module 		: ai_obstacle.cpp
//	Created 	: 02.04.2007
//  Modified 	: 06.04.2007
//	Author		: Dmitriy Iassenev
//	Description : ai obstacle class inline functions
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "object/ai_obstacle.h"
#include "base/ai_space.h"
#include "xrAICore/Navigation/level_graph.h"
#include "object/PhysicObject.h"
#include "Include/xrRender/Kinematics.h"
#include "xrCore/Animation/Bone.hpp"
#include "xrCore/Memory/Scratch.h"
#include "xrCore/Tuning.h"

#include <mutex>
#include "object/GameObject.h"

const bool use_additional_radius = true;

namespace
{
// The path builds of different stalkers run as parallel frame tasks and meet the same physics
// objects. Rebuilding one area from two tasks tore its vector apart: double frees of the old
// buffer and vertex ids stored into freed blocks. Rebuilds are rare, so one lock serves them all.
std::mutex g_obstacle_compute_lock;

// configs\engine\way_obstacles.ltx
struct WayObstacles
{
    float step; // metres
    u32 points;

    void Read(const Tuning::Section& in)
    {
        in(step, "step");
        in(points, "points", 1);
    }
};
const Tuning::Table<WayObstacles> g_way_obstacles{"engine_way_obstacles"};
} // namespace

static const Fvector local_points[8] = {Fvector().set(-1.f, -1.f, -1.f), Fvector().set(-1.f, -1.f, +1.f),
    Fvector().set(-1.f, +1.f, +1.f), Fvector().set(-1.f, +1.f, -1.f), Fvector().set(+1.f, +1.f, +1.f),
    Fvector().set(+1.f, +1.f, -1.f), Fvector().set(+1.f, -1.f, +1.f), Fvector().set(+1.f, -1.f, -1.f)};

IC bool ai_obstacle::inside(const Fvector& position, const float& radius) const
{
    for (u32 i = 0; i < PLANE_COUNT; ++i)
    {
        if (m_box.m_planes[i].classify(position) > radius)
            return (false);
    }
    return (true);
}

IC bool ai_obstacle::inside(
    const Fvector& position, const float& radius, const float& increment, const u32 step_count) const
{
    Fvector temp = position;
    for (u32 i = 0; i < step_count; ++i, temp.y += increment)
    {
        if (inside(temp, radius))
            return (true);
    }
    return (false);
}

IC bool ai_obstacle::inside(const u32& vertex_id) const
{
    constexpr auto construct_position = [](u32 level_vertex_id, float x, float z) -> Fvector
    {
        return { x, ai().level_graph().vertex_plane_y(level_vertex_id, x, z), z };
    };

    const float offset = ai().level_graph().header().cell_size() * .5f - EPS_L;
    const float step = g_way_obstacles->step;
    const u32 points = g_way_obstacles->points;

    const auto& [x, y, z] = ai().level_graph().vertex_position(vertex_id);

    return (inside(construct_position(vertex_id, x + offset, z + offset), EPS_L, step, points) ||
        inside(construct_position(vertex_id, x + offset, z - offset), EPS_L, step, points) ||
        inside(construct_position(vertex_id, x - offset, z + offset), EPS_L, step, points) ||
        inside(construct_position(vertex_id, x - offset, z - offset), EPS_L, step, points) ||
        inside({ x, y, z }, EPS_L, step, points));
}

void ai_obstacle::compute_matrix(Fmatrix& result, const Fvector& additional)
{
    IKinematics* kinematics = smart_cast<IKinematics*>(m_object->Visual());
    VERIFY(kinematics);
    u16 bone_count = kinematics->LL_BoneCount();
    VERIFY(bone_count);
    u16 visible_bone_count = kinematics->LL_VisibleBoneCount();
    if (!visible_bone_count)
    {
        result.scale(0.f, 0.f, 0.f);
        return;
    }

    Fvector last_half_size = Fvector().set(flt_max, flt_max, flt_max);
    Fmatrix before_scale_matrix = Fidentity;
    Fmatrix xform = m_object->XFORM();
    const ScratchScope scratch;
    ScratchVector<Fvector> points(scratch, size_t(visible_bone_count) * 8);
    for (u16 i = 0; i < bone_count; ++i)
    {
        if (!kinematics->LL_GetBoneVisible(i))
            continue;

        const Fobb& obb = kinematics->LL_GetData(i).obb;
        if (fis_zero(obb.m_halfsize.square_magnitude()))
        {
            --visible_bone_count;
            continue;
        }

        Fmatrix Mbox;
        obb.xform_get(Mbox);

        const Fmatrix& Mbone = kinematics->LL_GetBoneInstance(i).mTransform;
        Fmatrix X;
        result.mul_43(xform, X.mul_43(Mbone, Mbox));

        before_scale_matrix = result;
        last_half_size = obb.m_halfsize;
        result.mulB_43(Fmatrix().scale(obb.m_halfsize));

        for (const Fvector& point : local_points)
            result.transform_tiny(points.emplace_back(), point);
    }

    if (!visible_bone_count)
    {
        result.scale(0.f, 0.f, 0.f);
        return;
    }
    if (visible_bone_count == 1)
    {
        result.mul_43(before_scale_matrix, Fmatrix().scale(last_half_size.add(additional)));
        return;
    }

    VERIFY(points.size() == size_t(visible_bone_count) * 8);
    MagicBox3 min_box = MagicMinBox(int(points.size()), points.data());
    Fvector corners[8];
    min_box.ComputeVertices(corners);

    result.identity();

    result.c = min_box.Center();

    result.i.sub(corners[3], corners[2]).normalize();
    result.j.sub(corners[2], corners[1]).normalize();
    result.k.sub(corners[2], corners[6]).normalize();

    Fvector scale;
    scale.x = corners[3].distance_to(corners[2]) * .5f + additional.x;
    scale.y = corners[2].distance_to(corners[1]) * .5f + additional.y;
    scale.z = corners[2].distance_to(corners[6]) * .5f + additional.z;
    result.mulB_43(Fmatrix().scale(scale));
}

void ai_obstacle::prepare_inside(const Fmatrix& matrix, Fvector& min, Fvector& max)
{
    min = Fvector().set(flt_max, flt_max, flt_max);
    max = Fvector().set(flt_min, flt_min, flt_min);

    Fvector points[8];
    for (int i = 0; i < 8; ++i)
    {
        matrix.transform_tiny(points[i], local_points[i]);

        min.x = std::min(min.x, points[i].x);
        min.y = std::min(min.y, points[i].y);
        min.z = std::min(min.z, points[i].z);

        max.x = std::max(max.x, points[i].x);
        max.y = std::max(max.y, points[i].y);
        max.z = std::max(max.z, points[i].z);
    }

    m_box.m_planes[0].build(points[0], points[3], points[5]);
    m_box.m_planes[1].build(points[1], points[2], points[3]);
    m_box.m_planes[2].build(points[6], points[5], points[4]);
    m_box.m_planes[3].build(points[4], points[2], points[1]);
    m_box.m_planes[4].build(points[3], points[2], points[4]);
    m_box.m_planes[5].build(points[1], points[0], points[6]);
}

void ai_obstacle::correct_position(Fvector& position)
{
    const Fbox& box = ai().level_graph().header().box();
    position.x = std::max(position.x, box.vMin.x);
    position.y = std::max(position.y, box.vMin.y);
    position.z = std::max(position.z, box.vMin.z);
    position.x = std::min(position.x, box.vMax.x);
    position.y = std::min(position.y, box.vMax.y);
    position.z = std::min(position.z, box.vMax.z);
}

void ai_obstacle::compute_impl()
{
    const float grown = (use_additional_radius ? 1.f : 0.f) * ai().level_graph().header().cell_size() * .5f;
    const Fvector half_size = Fvector().set(grown, grown, grown);
    m_area.clear();
    const CPhysicObject* physic_object = smart_cast<const CPhysicObject*>(m_object);
    if (physic_object && physic_object->mover())
    {
        // The parts of a mover go ways of their own: one box around them all would shut a gate that stands open.
        IKinematics& kinematics = *m_object->Visual()->dcast_PKinematics();
        for (u16 i = 0; i < kinematics.LL_BoneCount(); ++i)
        {
            const Fobb& obb = kinematics.LL_GetData(i).obb;
            if (!kinematics.LL_GetBoneVisible(i) || fis_zero(obb.m_halfsize.square_magnitude()))
                continue;
            Fmatrix box;
            obb.xform_get(box);
            box.mulA_43(kinematics.LL_GetBoneInstance(i).mTransform);
            box.mulA_43(m_object->XFORM());
            add_area(box.mulB_43(Fmatrix().scale(Fvector(obb.m_halfsize).add(half_size))));
        }
        std::sort(m_area.begin(), m_area.end());
        m_area.erase(std::unique(m_area.begin(), m_area.end()), m_area.end());
    }
    else
    {
        Fmatrix box;
        compute_matrix(box, half_size);
        add_area(box);
    }
    m_crc = m_area.empty() ? 0 : crc32(m_area.data(), u32(m_area.size() * sizeof(m_area[0])));
}

void ai_obstacle::add_area(const Fmatrix& box)
{
    using CPosition = CLevelGraph::CPosition;

    Fvector min_position;
    Fvector max_position;
    prepare_inside(box, min_position, max_position);

    correct_position(min_position);
    correct_position(max_position);

    const CLevelGraph& level_graph = ai().level_graph();
    const CPosition& min_vertex_position = level_graph.vertex_position(min_position);
    const CPosition& max_vertex_position = level_graph.vertex_position(max_position);

    u32 x_min, z_min;
    level_graph.unpack_xz(min_vertex_position, x_min, z_min);

    u32 x_max, z_max;
    level_graph.unpack_xz(max_vertex_position, x_max, z_max);

    for (u32 x = x_min; x <= x_max; ++x)
        for (u32 z = z_min; z <= z_max; ++z)
            for (const u32 vertex_id : level_graph.cell_vertices(int(x), int(z)))
                if (inside(vertex_id))
                    m_area.emplace_back(vertex_id);
}

void ai_obstacle::compute_locked()
{
    std::lock_guard lock(g_obstacle_compute_lock);
    // Another task built it while this one waited: the overlap that used to tear the area.
    if (m_actual.load(std::memory_order_relaxed))
    {
        static std::atomic<u32> overlaps{};
        if (overlaps.fetch_add(1, std::memory_order_relaxed) < 4)
            Msg("~ ai_obstacle: parallel rebuild of [%s] serialized", m_object->cName().c_str());
        return;
    }

    compute_impl();
    m_actual.store(true, std::memory_order_release);
}

// Only UpdateCL and the pass of the movers invalidate, on the main thread, never while the parallel frame tasks read the area.
void ai_obstacle::on_move() { m_actual.store(false, std::memory_order_relaxed); }
float ai_obstacle::distance_to(const Fvector& position) const { return (position.distance_to(m_object->Position())); }
