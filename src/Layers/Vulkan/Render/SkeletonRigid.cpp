//---------------------------------------------------------------------------
#include "stdafx.h"
#pragma hdrstop

#include "SkeletonCustom.h"

#include "xrCore/Threading/ScopeLock.hpp"

#include <algorithm>
#include <utility>

namespace xray::render
{
namespace
{
constexpr u64 pose_state(const u32 epoch, const u32 time) { return u64(epoch) << 32 | time; }

class CalculationGuard final
{
    bool& m_in_progress;

public:
    explicit CalculationGuard(bool& in_progress) : m_in_progress(in_progress)
    {
        VERIFY(!m_in_progress);
        m_in_progress = true;
    }

    ~CalculationGuard() { m_in_progress = false; }
};
}

bool CKinematics::pose_is_current() const
{
    return m_pose_state.load(std::memory_order_acquire) ==
        pose_state(m_pose_epoch.load(std::memory_order_acquire), Device.dwTimeGlobal);
}

// Before the reading of a frame the pose is made whenever it is asked for and has changed. In the reading it is made
// once, by whoever comes first.
void CKinematics::CalculateBones(BOOL bForceExact)
{
    poses::Phase& phase = poses::phase();
    const u32 reading = phase.reading();
    if (!reading)
    {
        if (pose_is_current())
            return;
        ScopeLock lock(&m_pose_lock);
        if (renew_pose())
            take_bounds();
        return;
    }

    if (bForceExact)
        AskPose();
    if (m_pose_reading.load(std::memory_order_acquire) == reading)
        return;
    ScopeLock lock(&m_pose_lock);
    if (m_pose_reading == reading || m_pose_in_progress)
        return;
    if (renew_pose())
        phase.settle_later(*this);
    m_pose_reading.store(reading, std::memory_order_release);
}

void CKinematics::AskPose()
{
    // What follows another skeleton is posed after it, so not by the jobs at the start of the reading.
    if (!m_pose_source)
        poses::phase().ask(*this);
}

void CKinematics::pose_advance()
{
    ScopeLock lock(&m_pose_lock);
    if (m_pose_in_progress || pose_is_current())
        return;
    const CalculationGuard guard(m_pose_in_progress);
    OnCalculateBones();
}

void CKinematics::pose_make()
{
    const u32 reading = poses::phase().reading();
    ScopeLock lock(&m_pose_lock);
    if (m_pose_reading != reading && !m_pose_in_progress)
    {
        renew_pose();
        m_pose_reading.store(reading, std::memory_order_release);
    }
}

void CKinematics::pose_bound()
{
    ScopeLock lock(&m_pose_lock);
    take_bounds();
}

void CKinematics::pose_settle()
{
    ScopeLock lock(&m_pose_lock);
    take_bounds();
}

// Everything a pose of this moment is made of. Zero when some of it is not the skeleton's own: a skeleton it follows, a
// body, a callback.
u64 CKinematics::pose_stamp(const u32 epoch) const
{
    if (m_pose_source || (Update_Callback && !m_pose_held))
        return 0;
    const auto moved_by_body = [](const CBoneInstance& bone) { return bone.body_moves_it(); };
    if (std::any_of(bone_instances, bone_instances + LL_BoneCount(), moved_by_body))
        return 0;
    poses::PoseStamp stamp;
    stamp.add(epoch);
    stamp.add(m_visible_stamp);
    stamp.add(iRoot);
    stamp.add(m_pose_held);
    m_layers.tell(stamp);
    tell_motions(stamp);
    return stamp.value();
}

// Under the lock of the pose, which its thread may take again: a callback that asks for the pose it is part of gets it
// as far as it is made. False when there was nothing to make: the pose is of this moment, or this moment changes nothing
// in it.
bool CKinematics::renew_pose()
{
    if (m_pose_in_progress || pose_is_current())
        return false;
    const CalculationGuard guard(m_pose_in_progress);

    if (m_pose_source)
        m_pose_source->CalculateBones(TRUE);
    OnCalculateBones();
    const u32 epoch = m_pose_epoch.load(std::memory_order_acquire);
    const u64 stamp = pose_stamp(epoch), made_of = std::exchange(m_pose_stamp, stamp);
    if (stamp && stamp == made_of)
    {
        m_pose_state.store(pose_state(epoch, Device.dwTimeGlobal), std::memory_order_release);
        return false;
    }
    if (Update_Visibility)
        Visibility_Update();

    place_from(iRoot);
    VERIFY(!m_visible_bones.empty());
    if (Update_Callback && !m_pose_held)
        Update_Callback(this);
    build_palette();
    build_bounds();

    // A callback that changed what the pose is made of asks for another one.
    if (m_pose_epoch.load(std::memory_order_acquire) == epoch)
        m_pose_state.store(pose_state(epoch, Device.dwTimeGlobal), std::memory_order_release);
    return true;
}

void CKinematics::build_palette()
{
    for (u16 bone = 0; bone < LL_BoneCount(); ++bone)
    {
        if (LL_GetBoneVisible(bone))
            m_palette[bone].mul_43(bone_instances[bone].mTransform, (*bones)[bone]->m2b_transform);
        else
            m_palette[bone].scale(0.f, 0.f, 0.f);
    }
    m_skin_pose.invalidate();
}

void CKinematics::build_bounds()
{
    Fbox bounds;
    bounds.invalidate();
    __m128 low = _mm_set1_ps(bounds.vMin.x), high = _mm_set1_ps(bounds.vMax.x);
    const __m128 sign = _mm_set1_ps(-0.f);
    for (u16 bone = 0; bone < LL_BoneCount(); ++bone)
    {
        if (!LL_GetBoneVisible(bone))
            continue;
        const Fobb& obb = (*bones)[bone]->obb;
        const Fvector& half = obb.m_halfsize;
        const Fmatrix& pose = bone_instances[bone].mTransform;
        const __m128 rows[3] = {_mm_loadu_ps(&pose.i.x), _mm_loadu_ps(&pose.j.x), _mm_loadu_ps(&pose.k.x)};
        const auto turned = [&](const Fvector& v) {
            return _mm_add_ps(_mm_add_ps(_mm_mul_ps(rows[0], _mm_set1_ps(v.x)), _mm_mul_ps(rows[1], _mm_set1_ps(v.y))),
                _mm_mul_ps(rows[2], _mm_set1_ps(v.z)));
        };
        const auto along = [&](const Fvector& axis, float size) {
            return _mm_mul_ps(_mm_andnot_ps(sign, turned(axis)), _mm_set1_ps(size));
        };
        const __m128 centre = _mm_add_ps(turned(obb.m_translate), _mm_loadu_ps(&pose.c.x));
        const __m128 reach = _mm_add_ps(_mm_add_ps(along(obb.m_rotate.i, half.x), along(obb.m_rotate.j, half.y)),
            along(obb.m_rotate.k, half.z));
        for (const __m128 corner : {_mm_sub_ps(centre, reach), _mm_add_ps(centre, reach)})
        {
            low = _mm_min_ps(corner, low);
            high = _mm_max_ps(corner, high);
        }
    }
    alignas(16) float ends[2][4];
    _mm_store_ps(ends[0], low);
    _mm_store_ps(ends[1], high);
    bounds.vMin.set(ends[0][0], ends[0][1], ends[0][2]);
    bounds.vMax.set(ends[1][0], ends[1][1], ends[1][2]);
    // With every bone hidden the bounds stay where the last one was.
    if (!bounds.is_valid())
        return;
    m_pose_box = bounds;
    m_pose_box.getsphere(m_pose_sphere.P, m_pose_sphere.R);
}

// What culls the skeleton: changed only while nobody culls.
void CKinematics::take_bounds()
{
    vis.box = m_pose_box;
    vis.sphere = m_pose_sphere;
}

void CKinematics::FollowPose(IKinematics* source)
{
    ScopeLock lock(&m_pose_lock);
    m_pose_source = source;
    m_source_bones.clear();
    if (!source)
        return;
    m_source_bones.resize(LL_BoneCount());
    for (u16 bone = 0; bone < LL_BoneCount(); ++bone)
        m_source_bones[bone] = source->LL_BoneID(LL_BoneName_dbg(bone));
}

void CKinematics::HoldPose(const bool hold)
{
    ScopeLock lock(&m_pose_lock);
    m_pose_held = hold;
}

poses::LayerId CKinematics::AddLayer(const poses::Layer& layer)
{
    ScopeLock lock(&m_pose_lock);
    return m_layers.add(layer, LL_BoneCount());
}

void CKinematics::SetLayer(poses::LayerId id, const Fmatrix& value)
{
    R_ASSERT2(_valid(value), "a layer of the pose is given an invalid value");
    ScopeLock lock(&m_pose_lock);
    m_layers.set(id, value);
}

void CKinematics::WeighLayer(poses::LayerId id, poses::LayerWeight by, const BlendRef& motion)
{
    ScopeLock lock(&m_pose_lock);
    m_layers.weigh(id, by, motion);
}

void CKinematics::WeighLayer(poses::LayerId id, float weight)
{
    ScopeLock lock(&m_pose_lock);
    m_layers.weigh(id, weight);
}

void CKinematics::RemoveLayer(poses::LayerId& id)
{
    if (!id)
        return;
    ScopeLock lock(&m_pose_lock);
    m_layers.remove(id);
}

void CKinematics::ClearLayers()
{
    ScopeLock lock(&m_pose_lock);
    m_layers.clear();
}

void CKinematics::motion_places(const BoneSet& moved, const BoneSources& /*sources*/, Fmatrix* places)
{
    moved.for_each([&](const u16 id) { places[id] = (*bones)[id]->bind_transform; });
}

// Nothing hides what the motions say of the bone.
bool CKinematics::moved_by_motions(const u16 id, const BoneSources& sources) const
{
    if (!m_visible_bones.test(id))
        return false;
    if (sources.bare)
        return !poses::cover(sources.over, id);
    if (m_pose_source && m_source_bones[id] != BI_NONE)
        return false;
    const CBoneInstance& bone = bone_instances[id];
    if (bone.body_moves_it() ? bone.body_hides_motions() : m_pose_held)
        return false;
    return !poses::cover(m_layers.of(id), id);
}

// The bone of this pose, or of a question about it: its parent is made already.
void CKinematics::place_bone(
    const u16 id, CBoneInstance& bone, const Fmatrix& parent, const Fmatrix* by_motions, const BoneSources& sources)
{
    if (!m_visible_bones.test(id))
    {
        bone.mTransform.scale(0.f, 0.f, 0.f);
        return;
    }
    if (!sources.bare && m_pose_source && m_source_bones[id] != BI_NONE)
    {
        bone.mTransform = m_pose_source->LL_GetTransform(m_source_bones[id]);
        return;
    }

    const bool moved_by_body = !sources.bare && bone.body_moves_it();
    if (!sources.bare && m_pose_held && !moved_by_body)
        return;

    if (!moved_by_body || !bone.body_hides_motions())
    {
        if (by_motions)
            bone.mTransform.mul_43(parent, *by_motions);
        poses::apply(sources.bare ? sources.over : m_layers.of(id), id, parent, bone.mTransform);
    }
    if (moved_by_body)
    {
        bone.body()->pose_bone(bone.mTransform);
        if (bone.body_link() == BodyLink::Settling)
            bone.link_body(bone.body(), BodyLink::Driving);
    }
    R_ASSERT2(_valid(bone.mTransform), make_string("the pose breaks at the bone: %s ", (*bones)[id]->name.c_str()));
}

void CKinematics::place_from(const u16 root, const float ahead)
{
    const BoneSources sources{.ahead = ahead};
    const std::span<const BoneTree::Joint> joints = m_tree->from(root);
    BoneSet moved;
    for (const BoneTree::Joint& joint : joints)
        moved.set(joint.bone, moved_by_motions(joint.bone, sources));
    Fmatrix places[BoneSet::capacity];
    motion_places(moved, sources, places);
    for (const auto& [id, parent] : joints)
    {
        place_bone(id, bone_instances[id], id == root ? Fidentity : bone_instances[parent].mTransform,
            moved.test(id) ? &places[id] : nullptr, sources);
    }
}

void CKinematics::PlaceBones(const float ahead)
{
    ScopeLock lock(&m_pose_lock);
    m_pose_stamp = 0;
    place_from(m_tree->root(), ahead);
}

void CKinematics::Bone_GetAnimPos(
    Fmatrix& pos, u16 id, u8 mask_channel, bool bare, std::span<const poses::Layer> over, float ahead)
{
    R_ASSERT(id < LL_BoneCount());
    const BoneSources sources{mask_channel, bare, over, ahead};
    // Sight asks this from a worker while the picture poses the same skeleton.
    ScopeLock lock(&m_pose_lock);
    // The bone and what it hangs on, up to the root the skeleton is posed from.
    u16 chain[BoneSet::capacity];
    u32 count = 0;
    BoneSet moved;
    for (u16 bone = id; bone != BI_NONE; bone = bone == iRoot ? BI_NONE : m_tree->parent(bone))
    {
        chain[count++] = bone;
        moved.set(bone, moved_by_motions(bone, sources));
    }
    Fmatrix places[BoneSet::capacity];
    motion_places(moved, sources, places);
    pos.identity();
    while (count)
    {
        const u16 bone = chain[--count];
        CBoneInstance asked = bone_instances[bone];
        place_bone(bone, asked, pos, moved.test(bone) ? &places[bone] : nullptr, sources);
        pos = asked.mTransform;
    }
}
} // namespace xray::render
