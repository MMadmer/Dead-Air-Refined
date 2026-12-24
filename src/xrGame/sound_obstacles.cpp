// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "sound_obstacles.h"

#include "Car.h"
#include "PhysicObject.h"

#include "Include/xrRender/Kinematics.h"
#include "xrEngine/IGame_Persistent.h"

namespace
{
constexpr float around = 40.f; // metres of the listener
constexpr u32 period = 100;    // milliseconds
constexpr size_t most = 48;
constexpr float smallest = .4f; // half of the middle side of a box: what is smaller sound goes round
} // namespace

void CSoundObstacles::add_box(const Fmatrix& place, const Fobb& box, u16 material)
{
    Fvector half = box.m_halfsize;
    std::sort(&half.x, &half.x + 3);
    if (half.y < smallest)
        return;
    Found found;
    SoundObstacle& obstacle = found.obstacle;
    place.transform_dir(obstacle.box.m_rotate.i, box.m_rotate.i);
    place.transform_dir(obstacle.box.m_rotate.j, box.m_rotate.j);
    place.transform_dir(obstacle.box.m_rotate.k, box.m_rotate.k);
    place.transform_tiny(obstacle.box.m_translate, box.m_translate);
    obstacle.box.m_halfsize = box.m_halfsize;
    obstacle.material = material;
    found.distance = obstacle.box.m_translate.distance_to_sqr(Device.vCameraPosition);
    m_found.push_back(found);
}

void CSoundObstacles::add(IGameObject& object)
{
    IKinematics* skeleton = object.Visual() ? object.Visual()->dcast_PKinematics() : nullptr;
    if (!skeleton)
        return;
    // A car is one hull, whatever it is put together from.
    if (smart_cast<CCar*>(&object))
    {
        Fobb hull;
        hull.m_rotate.identity();
        object.BoundingBox().get_CD(hull.m_translate, hull.m_halfsize);
        add_box(object.XFORM(), hull, skeleton->LL_GetData(skeleton->LL_GetBoneRoot()).game_mtl_idx);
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
        add_box(place, data.shape.box, data.game_mtl_idx);
    }
}

void CSoundObstacles::Update()
{
    if (Device.dwTimeGlobal - m_told_at < period)
        return;
    m_told_at = Device.dwTimeGlobal;

    m_near.clear();
    m_found.clear();
    g_pGamePersistent->SpatialSpace.q_sphere(m_near, STYPE_COLLIDEABLE, Device.vCameraPosition, around);
    for (ISpatial* spatial : m_near)
        if (IGameObject* object = spatial->dcast_GameObject())
            add(*object);

    const size_t count = std::min(m_found.size(), most);
    std::ranges::partial_sort(m_found, m_found.begin() + count, {}, &Found::distance);
    m_told.clear();
    for (const Found& found : std::span(m_found).first(count))
        m_told.push_back(found.obstacle);
    DefaultSoundScene->set_obstacles(m_told);
}
