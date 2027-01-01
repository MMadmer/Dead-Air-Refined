// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "level/sound_obstacles.h"

#include "object/PhysicObject.h"
#include "object/vehicles/Chassis.h"

#include "Include/xrRender/Kinematics.h"
#include "xrEngine/IGame_Persistent.h"
#include "object/GameObject.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\sound_obstacles.ltx
struct ObstaclesOfSound
{
    float around;
    u32 every;
    float smallest;

    void Read(const Tuning::Section& in)
    {
        in(around, "around");
        in(every, "every");
        in(smallest, "smallest");
    }
};
const Tuning::Table<ObstaclesOfSound> g_sound_obstacles{"engine_sound_obstacles"};
} // namespace

void CSoundObstacles::add_box(const IGameObject& object, u16 bone, const Fmatrix& place, const Fobb& box, u16 material)
{
    Fvector half = box.m_halfsize;
    std::sort(&half.x, &half.x + 3);
    if (half.y < g_sound_obstacles->smallest)
        return;
    SoundObstacle& obstacle = m_told.emplace_back();
    obstacle.thing = u32(object.ID()) << 16 | bone;
    place.transform_dir(obstacle.box.m_rotate.i, box.m_rotate.i);
    place.transform_dir(obstacle.box.m_rotate.j, box.m_rotate.j);
    place.transform_dir(obstacle.box.m_rotate.k, box.m_rotate.k);
    place.transform_tiny(obstacle.box.m_translate, box.m_translate);
    obstacle.box.m_halfsize = box.m_halfsize;
    obstacle.material = material;
}

void CSoundObstacles::add(IGameObject& object)
{
    IKinematics* skeleton = object.Visual() ? object.Visual()->dcast_PKinematics() : nullptr;
    if (!skeleton)
        return;
    // A vehicle is one hull, whatever it is put together from.
    if (const auto* const vehicle = smart_cast<CGameObject*>(&object); vehicle && vehicle->part<Parts::Chassis>())
    {
        Fobb hull;
        hull.m_rotate.identity();
        object.BoundingBox().get_CD(hull.m_translate, hull.m_halfsize);
        add_box(object, BI_NONE, object.XFORM(), hull, skeleton->LL_GetData(skeleton->LL_GetBoneRoot()).game_mtl_idx);
        return;
    }
    if (!smart_cast<CPhysicObject*>(&object))
        return;
    for (u16 bone = 0; bone < skeleton->LL_BoneCount(); ++bone)
    {
        const CBoneData& data = skeleton->LL_GetData(bone);
        if (data.shape.type != SBoneShape::stBox || data.shape.flags.test(SBoneShape::sfNoPhysics) ||
            !skeleton->LL_GetBoneVisible(bone))
            continue;
        Fmatrix place;
        place.mul_43(object.XFORM(), skeleton->LL_GetTransform(bone));
        add_box(object, bone, place, data.shape.box, data.game_mtl_idx);
    }
}

void CSoundObstacles::Update()
{
    if (Device.dwTimeGlobal - m_told_at < g_sound_obstacles->every)
        return;
    m_told_at = Device.dwTimeGlobal;

    const float around = g_sound_obstacles->around;
    m_near.clear();
    m_told.clear();
    g_pGamePersistent->SpatialSpace.q_sphere(m_near, STYPE_COLLIDEABLE, Device.vCameraPosition, around);
    for (ISpatial* spatial : m_near)
        if (IGameObject* object = spatial->dcast_GameObject())
            add(*object);
    DefaultSoundScene->set_obstacles(m_told, Device.vCameraPosition, around);
}
