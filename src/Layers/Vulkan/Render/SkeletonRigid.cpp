//---------------------------------------------------------------------------
#include "stdafx.h"
#pragma hdrstop

#include "SkeletonCustom.h"

#include "xrCore/Threading/ScopeLock.hpp"

namespace xray::render
{
#ifdef DEBUG
void check_kinematics(CKinematics* _k, LPCSTR s);
#endif

namespace
{
constexpr u64 pose_state(const u32 epoch, const u32 time) { return u64(epoch) << 32 | time; }
constexpr u32 pose_epoch(const u64 state) { return u32(state >> 32); }
constexpr u32 pose_time(const u64 state) { return u32(state); }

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

// Before the reading of a frame the pose is made whenever it is asked for and has changed, and one that need not be
// exact may be a little old. In the reading it is made once, exactly, by whoever comes first.
void CKinematics::CalculateBones(BOOL bForceExact)
{
    poses::Phase& phase = poses::phase();
    const u32 reading = phase.reading();
    if (!reading)
    {
        if (pose_is_current())
            return;
        ScopeLock lock(&m_pose_lock);
        if (renew_pose(bForceExact))
            take_bounds();
        return;
    }

    // What follows another skeleton is posed after it, so not by the jobs at the start of the reading.
    if (bForceExact && !m_pose_source)
        phase.ask(*this);
    if (m_pose_reading.load(std::memory_order_acquire) == reading)
        return;
    ScopeLock lock(&m_pose_lock);
    if (m_pose_reading == reading || m_pose_in_progress)
        return;
    if (renew_pose(true))
        phase.settle_later(*this);
    m_pose_reading.store(reading, std::memory_order_release);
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
        renew_pose(true);
        m_pose_reading.store(reading, std::memory_order_release);
    }
    take_bounds();
}

void CKinematics::pose_settle()
{
    ScopeLock lock(&m_pose_lock);
    take_bounds();
}

// Under the lock of the pose, which its thread may take again: a callback that asks for the pose it is part of gets it
// as far as it is made. False when there was nothing to make.
bool CKinematics::renew_pose(bool exact)
{
    if (m_pose_in_progress || pose_is_current())
        return false;
    const CalculationGuard guard(m_pose_in_progress);

    if (m_pose_source)
        m_pose_source->CalculateBones(TRUE);
    OnCalculateBones();
    const u64 made = m_pose_state.load(std::memory_order_acquire);
    if (!exact && pose_epoch(made) == m_pose_epoch.load(std::memory_order_acquire) &&
        Device.dwTimeGlobal < pose_time(made) + UCalc_Interval)
        return false;

    if (Update_Visibility)
        Visibility_Update();

    const u32 epoch = m_pose_epoch.load(std::memory_order_acquire);
    Bone_Calculate(bones->at(iRoot), &Fidentity);
#ifdef DEBUG
    check_kinematics(this, dbg_name.c_str());
#endif
    VERIFY(LL_GetBonesVisible() != 0);
    if (Update_Callback)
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
    if (const u32 turn = poses::phase().turn(); m_pose_turn != turn)
    {
        m_palette ^= 1;
        m_pose_turn = turn;
    }
    xr_vector<Fmatrix>& palette = m_palettes[m_palette];
    for (u16 bone = 0; bone < LL_BoneCount(); ++bone)
    {
        if (LL_GetBoneVisible(bone))
            palette[bone].mul_43(bone_instances[bone].mTransform, (*bones)[bone]->m2b_transform);
        else
            palette[bone].scale(0.f, 0.f, 0.f);
    }
}

void CKinematics::build_bounds()
{
    Fbox bounds;
    bounds.invalidate();
    for (u16 bone = 0; bone < LL_BoneCount(); ++bone)
    {
        if (!LL_GetBoneVisible(bone))
            continue;
        const Fobb& obb = (*bones)[bone]->obb;
        const Fvector& half = obb.m_halfsize;
        Fmatrix box, posed;
        obb.xform_get(box);
        posed.mul_43(bone_instances[bone].mTransform, box);
        const Fvector reach = {_abs(posed.i.x) * half.x + _abs(posed.j.x) * half.y + _abs(posed.k.x) * half.z,
            _abs(posed.i.y) * half.x + _abs(posed.j.y) * half.y + _abs(posed.k.y) * half.z,
            _abs(posed.i.z) * half.x + _abs(posed.j.z) * half.y + _abs(posed.k.z) * half.z};
        bounds.merge(Fbox().setb(posed.c, reach));
    }
    // With every bone hidden the bounds stay where the last one was.
    if (!bounds.is_valid())
        return;
    m_pose_box = bounds;
    m_pose_box.getsphere(m_pose_sphere.P, m_pose_sphere.R);
#ifdef DEBUG
    VERIFY3(_valid(m_pose_box.vMin) && _valid(m_pose_box.vMax), "Invalid bones-xform in model", dbg_name.c_str());
    if (m_pose_sphere.R > 1000.f)
    {
        for (u16 bone = 0; bone < LL_BoneCount(); ++bone)
        {
            Log("bone ", LL_BoneName_dbg(bone));
            Log("bone_matrix", LL_GetTransform(bone));
        }
        Log("end-------");
    }
    VERIFY3(m_pose_sphere.R < 1000.f, "Invalid bones-xform in model", dbg_name.c_str());
#endif
}

// What culls the skeleton: changed only while nobody culls.
void CKinematics::take_bounds()
{
    vis.box = m_pose_box;
    vis.sphere = m_pose_sphere;
}

#ifdef DEBUG
void check_kinematics(CKinematics* _k, LPCSTR s)
{
    CKinematics* K = _k;
    Fmatrix& MrootBone = K->LL_GetBoneInstance(K->LL_GetBoneRoot()).mTransform;
    if (MrootBone.c.y > 10000)
    {
        Msg("all bones transform:--------[%s]", s);

        for (u16 ii = 0; ii < K->LL_BoneCount(); ++ii)
        {
            Fmatrix tr;

            tr = K->LL_GetTransform(ii);
            Log("bone ", K->LL_BoneName_dbg(ii));
            Log("bone_matrix", tr);
        }
        Log("end-------");
        VERIFY3(0, "check_kinematics failed for ", s);
    }
}
#endif

// Добавить скриптовое смещение для кости --#SM+#--
void CKinematics::LL_AddTransformToBone(KinematicsABT::additional_bone_transform& offset)
{
    ScopeLock lock(&m_pose_lock);
    m_bones_offsets.push_back(offset);
}

// Обнулить скриптовое смещение для конкретной кости или всех сразу (bone_id = BI_NONE) --#SM+#--
void CKinematics::LL_ClearAdditionalTransform(u16 bone_id)
{
    ScopeLock lock(&m_pose_lock);
    if (bone_id == BI_NONE)
    {
        m_bones_offsets.clear();
        return;
    }

    BONE_TRANSFORM_VECTOR_IT it = m_bones_offsets.begin();
    while (it != m_bones_offsets.end())
    {
        if (it->m_bone_id == bone_id)
        {
            it = m_bones_offsets.erase(it);
        }
        else
            ++it;
    }
}

void CKinematics::BuildBoneMatrix(
    const CBoneData* bd, CBoneInstance& bi, const Fmatrix* parent, u8 channel_mask /*= (1<<0)*/)
{
    bi.mTransform.mul_43(*parent, bd->bind_transform);
    CalculateBonesAdditionalTransforms(bd, bi, parent, channel_mask); //--#SM+#--
}

// Добавляем константные смещения к нужным костям --#SM+#--
void CKinematics::CalculateBonesAdditionalTransforms(
    const CBoneData* bd, CBoneInstance& bi, const Fmatrix* parent, u8 channel_mask /* = (1<<0)*/)
{
    // bi.mTransform.c - содержит смещение относительно первой кости модели\центра сцены (0, 0, 0)
    for (auto& it : m_bones_offsets)
    {
        if (it.m_bone_id == bd->GetSelfID())
        {
            const Fvector vOldPos = bi.mTransform.c;
            bi.mTransform.mulB_43(it.m_transform); // Rotation
            bi.mTransform.c.add(vOldPos, it.m_transform.c); // Translation
        }
    }
}

void CKinematics::CLBone(const CBoneData* bd, CBoneInstance& bi, const Fmatrix* parent, u8 channel_mask /*= (1<<0)*/)
{
    u16 SelfID = bd->GetSelfID();

    if (!LL_GetBoneVisible(SelfID))
        bi.mTransform.scale(0.f, 0.f, 0.f);
    else
    {
        if (bi.callback_overwrite())
        {
            if (bi.callback())
                bi.callback()(&bi);
        }
        else
        {
            BuildBoneMatrix(bd, bi, parent, channel_mask);
            R_ASSERT2(_valid(bi.mTransform), "anim kils bone matrix");
            if (bi.callback())
            {
                bi.callback()(&bi);
                R_ASSERT2(_valid(bi.mTransform), make_string("callback kils bone matrix bone: %s ", bd->name.c_str()));
            }
        }
    }
}

void CKinematics::Bone_GetAnimPos(Fmatrix& pos, u16 id, u8 mask_channel, bool ignore_callbacks)
{
    R_ASSERT(id < LL_BoneCount());
    // Sight asks this from a worker while the picture poses the same skeleton.
    ScopeLock lock(&m_pose_lock);
    CBoneInstance bi = LL_GetBoneInstance(id);
    BoneChain_Calculate(&LL_GetData(id), bi, mask_channel, ignore_callbacks);
    R_ASSERT(_valid(bi.mTransform));
    pos.set(bi.mTransform);
}

void CKinematics::Bone_Calculate(CBoneData* bd, Fmatrix* parent)
{
    u16 SelfID = bd->GetSelfID();
    CBoneInstance& BONE_INST = LL_GetBoneInstance(SelfID);
    CLBone(bd, BONE_INST, parent, u8(-1));
    // Calculate children
    for (xr_vector<CBoneData*>::iterator C = bd->children.begin(); C != bd->children.end(); ++C)
        Bone_Calculate(*C, &BONE_INST.mTransform);
}

void CKinematics::BoneChain_Calculate(const CBoneData* bd, CBoneInstance& bi, u8 mask_channel, bool ignore_callbacks)
{
    u16 SelfID = bd->GetSelfID();
    BoneCallback bc = bi.callback();
    BOOL ow = bi.callback_overwrite();
    if (ignore_callbacks)
    {
        bi.set_callback(bi.callback_type(), nullptr, bi.callback_param(), 0);
    }
    if (SelfID == LL_GetBoneRoot())
    {
        CLBone(bd, bi, &Fidentity, mask_channel);
        // restore callback
        bi.set_callback(bi.callback_type(), bc, bi.callback_param(), ow);
        return;
    }
    u16 ParentID = bd->GetParentID();
    R_ASSERT(ParentID != BI_NONE);
    CBoneData* ParrentDT = &LL_GetData(ParentID);
    CBoneInstance parrent_bi = LL_GetBoneInstance(ParentID);
    BoneChain_Calculate(ParrentDT, parrent_bi, mask_channel, ignore_callbacks);
    CLBone(bd, bi, &parrent_bi.mTransform, mask_channel);
    // restore callback
    bi.set_callback(bi.callback_type(), bc, bi.callback_param(), ow);
}
} // namespace xray::render
