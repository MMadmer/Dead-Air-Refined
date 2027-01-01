// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "object/BlastWave.h"

#include "object/Level.h"
#include "object/PhysicsShellHolder.h"
#include "object/frame_systems.h"

#include "Include/xrRender/FactoryPtr.h"
#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/WallMarkArray.h"
#include "xrCore/Tuning.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "xrPhysics/PhysicsShell.h"
#include "object/GameObject.h"
#include "xrCDB/xr_area.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/Frame/WorkQueue.h"
#include "xrEngine/IGame_Level.h"

namespace
{
// configs\engine\explosions.ltx
struct BlastWave
{
    float spent_under;
    u32 fewest_parts, marks_a_frame;

    void Read(const Tuning::Section& in)
    {
        in(spent_under, "spent_under");
        in(fewest_parts, "fewest_parts", 1);
        in(marks_a_frame, "marks_a_frame", 1);
    }
};
const Tuning::Table<BlastWave> g_blast_wave{"engine_blast_wave"};

// Every face on the way lets through what its material does. What has no material stops the blast.
bool PassThrough(collide::rq_result& result, void* params)
{
    u16 material = GAMEMTL_NONE_IDX;
    if (result.O)
    {
        if (IRenderVisual* visual = result.O->Visual())
            if (IKinematics* skeleton = visual->dcast_PKinematics())
                material = skeleton->LL_GetData(u16(result.element)).game_mtl_idx;
    }
    else
        material = u16(Level().ObjectSpace.GetStaticTris()[result.element].face.material);

    float& share = *static_cast<float*>(params);
    const SGameMtl* mtl = GMLib.GetMaterialByIdx(material);
    share *= mtl ? 1.f - mtl->fShootFactor : 0.f;
    return share > g_blast_wave->spent_under;
}

void AddParts(IKinematics& skeleton, const Fmatrix& place, xr_vector<combat::BlastPart>& parts)
{
    skeleton.CalculateBones(TRUE);
    for (u16 bone = 0; bone < skeleton.LL_BoneCount(); ++bone)
    {
        if (!skeleton.LL_GetBoneVisible(bone))
            continue;
        const SBoneShape& shape = skeleton.LL_GetData(bone).shape;
        combat::BlastPart part;
        switch (shape.type)
        {
        case SBoneShape::stBox:
            part = {shape.box.m_translate, 8.f * shape.box.m_halfsize.x * shape.box.m_halfsize.y * shape.box.m_halfsize.z};
            break;
        case SBoneShape::stSphere:
            part = {shape.sphere.P, PI * 4.f / 3.f * shape.sphere.R * shape.sphere.R * shape.sphere.R};
            break;
        case SBoneShape::stCylinder:
            part = {shape.cylinder.m_center,
                PI * shape.cylinder.m_radius * shape.cylinder.m_radius * shape.cylinder.m_height};
            break;
        default: continue;
        }
        skeleton.LL_GetTransform(bone).transform_tiny(part.centre);
        place.transform_tiny(part.centre);
        parts.push_back(part);
    }
}
} // namespace

// Section [explosion_marks], one for all that explodes.
struct CBlastWave::Marks
{
    FactoryPtr<IWallMarkArray> pictures;
    float reach{};
    float size{};
    size_t most{};

    Marks()
    {
        constexpr pcstr section = "explosion_marks";
        if (!pSettings->section_exist(section))
            return;
        reach = pSettings->r_float(section, "dist");
        size = pSettings->r_float(section, "size");
        most = pSettings->r_u32(section, "max_count");
        string256 name;
        pcstr names = pSettings->r_string(section, "wallmarks");
        for (int i = 0, count = _GetItemCount(names); i < count; ++i)
            pictures->AppendMark(_GetItem(names, i, name));
    }
};

combat::BlastSource BlastFromBoxOf(IGameObject& object)
{
    Fvector centre, half;
    object.BoundingBox().get_CD(centre, half);
    return combat::BlastSource::box(object.XFORM(), centre, half);
}

void CBlastWave::Load()
{
    static std::weak_ptr<const Marks> shared;
    m_marks = shared.lock();
    if (!m_marks)
        shared = m_marks = std::make_shared<const Marks>();
}

void CBlastWave::Start(IGameObject& what_explodes, const combat::BlastSource& source, const float radius)
{
    Cancel();
    m_exploding = &what_explodes;
    m_source = source;
    m_radius = radius;

    xr_vector<ISpatial*> near_by;
    g_pGamePersistent->SpatialSpace.q_sphere(near_by, STYPE_COLLIDEABLE, source.centre, radius);
    xr_vector<combat::BlastPart> parts;
    for (ISpatial* spatial : near_by)
    {
        auto* object = smart_cast<CPhysicsShellHolder*>(spatial->dcast_GameObject());
        // The wave takes what can be seen.
        if (!object || !object->Visual() || object->ID() == what_explodes.ID())
            continue;

        Fvector centre, half;
        object->BoundingBox().get_CD(centre, half);
        CPhysicsShell* shell = object->PPhysicsShell();
        Victim& victim = m_victims.emplace_back(object,
            combat::BlastBody(object->XFORM(), centre, half, shell && shell->isActive() ? shell->getVolume() : 0.f), 0.f);

        if (IKinematics* skeleton = object->Visual()->dcast_PKinematics())
        {
            parts.clear();
            AddParts(*skeleton, object->XFORM(), parts);
            if (parts.size() >= g_blast_wave->fewest_parts)
                victim.body.look_at(parts);
        }
    }
    GameFrame::bullets.add<&CBlastWave::Measure>(this);
}

void CBlastWave::Cancel()
{
    GameFrame::bullets.cancel<&CBlastWave::Measure>(this);
    m_victims.clear();
    m_scorched.clear();
    m_scorched_things.clear();
    m_measured = false;
}

void CBlastWave::Measure()
{
    xray::frame::WorkQueue::ForEachPart("blast: victims", m_victims.size(), [this](const size_t index) {
        Victim& victim = m_victims[index];
        collide::rq_results on_the_way;
        const auto passage = [&](const Fvector& from, const Fvector& direction, const float range)
        {
            float share = 1.f;
            const collide::ray_defs ray(from, direction, range, CDB::OPT_CULL, collide::rqtBoth);
            Level().ObjectSpace.RayQuery(on_the_way, ray, PassThrough, &share, nullptr, victim.object);
            return share;
        };
        victim.share = combat::blast_share(m_source, m_radius, victim.body, passage);
    });
    std::ranges::sort(m_victims, std::greater{}, &Victim::share);
    if (m_marks && m_marks->most && !m_marks->pictures->empty())
    {
        MeasureLevelMarks();
        MeasureThingMarks();
    }
    m_measured = true;
}

// The nearest faces of the level the blast stands over and sees.
void CBlastWave::MeasureLevelMarks()
{
    const Fvector& centre = m_source.centre;
    CObjectSpace& space = Level().ObjectSpace;
    CDB::COLLIDER around;
    around.box_query(0, space.GetStaticModel(), centre, Fvector().set(m_marks->reach, m_marks->reach, m_marks->reach));

    const Fvector* vertices = space.GetStaticVerts();
    for (const CDB::RESULT& face : *around.r_get())
    {
        const CDB::TRI& triangle = space.GetStaticTris()[face.id];
        const Fvector corners[3]{vertices[triangle.verts[0]], vertices[triangle.verts[1]], vertices[triangle.verts[2]]};
        Scorched place;
        place.triangle = face.id;
        if (combat::foot_on(centre, corners, place.point, place.distance) && place.distance <= m_marks->reach)
            m_scorched.push_back(place);
    }
    std::ranges::sort(m_scorched, {}, &Scorched::distance);

    size_t seen = 0;
    for (const Scorched& place : m_scorched)
    {
        if (seen == m_marks->most)
            break;
        const float range = place.distance - EPS_L;
        const Fvector direction = Fvector().sub(place.point, centre).normalize_safe();
        if (range <= 0.f || !space.RayTest(centre, direction, range, collide::rqtStatic, nullptr, nullptr))
            m_scorched[seen++] = place;
    }
    m_scorched.resize(seen);
}

// Everything the blast sees as near as it scorches, creatures aside: at the nearest place of its box, or, where nothing of
// it is met on that way, on the way to its middle.
void CBlastWave::MeasureThingMarks()
{
    const Fvector& centre = m_source.centre;
    for (const Victim& victim : m_victims)
    {
        CPhysicsShellHolder* thing = victim.object;
        const Fvector nearest = victim.body.nearest(centre);
        if (!thing || thing->cast_entity_alive() || centre.distance_to(nearest) > m_marks->reach)
            continue;
        for (const Fvector& place : {nearest, victim.body.middle()})
        {
            Fvector way = Fvector().sub(place, centre);
            if (way.magnitude() <= EPS_L)
                continue;
            way.normalize();
            collide::rq_result met;
            if (Level().ObjectSpace.RayPick(centre, way, m_marks->reach, collide::rqtBoth, met, m_exploding) && met.O == thing)
            {
                m_scorched_things.emplace_back(victim.object, way);
                break;
            }
        }
    }
}

void CBlastWave::LeaveMarks()
{
    if (!m_measured)
        return;
    size_t most = g_blast_wave->marks_a_frame;
    for (; most && !m_scorched_things.empty(); m_scorched_things.pop_back(), --most)
    {
        const ScorchedThing& place = m_scorched_things.back();
        CPhysicsShellHolder* thing = place.object;
        if (thing && !thing->getDestroy() && thing->Visual())
            GEnv.Render->add_SkeletonWallmark(&thing->XFORM(), PKinematics(thing->Visual()), &*m_marks->pictures,
                m_source.centre, place.way, std::min(m_marks->size, thing->Radius()));
    }

    if (m_scorched.empty())
        return;
    CObjectSpace& space = Level().ObjectSpace;
    const size_t left = m_scorched.size() - std::min(m_scorched.size(), most);
    for (size_t i = left; i < m_scorched.size(); ++i)
        GEnv.Render->add_StaticWallmark(&*m_marks->pictures, m_scorched[i].point, m_marks->size,
            space.GetStaticTris() + m_scorched[i].triangle, space.GetStaticVerts());
    m_scorched.resize(left);
}
