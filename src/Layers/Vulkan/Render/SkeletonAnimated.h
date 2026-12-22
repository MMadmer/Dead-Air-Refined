#pragma once

#include "SkeletonCustom.h"
#include "Animation.h"
#include "xrCore/Animation/SkeletonMotions.hpp"

#include "Include/xrRender/KinematicsAnimated.h"

namespace xray::render::RENDER_NAMESPACE
{
//*** Bone Instance *******************************************************************************
#pragma pack(push, 8)
class CBlendInstance // Bone Instance Blend List (per-bone data)
{
public:
    using BlendSVec = svector<CBlend*, MAX_BLENDED>;
    using BlendSVecIt = BlendSVec::iterator;
    using BlendSVecCIt = BlendSVec::const_iterator;

private:
    BlendSVec Blend;

public:
    // methods
    BlendSVec& blend_vector() { return Blend; }
    void construct();
    void blend_add(CBlend* H);
    void blend_remove(CBlend* H);

    u32 mem_usage()
    {
        u32 sz = sizeof(*this);
        for (auto &it : Blend)
            sz += it->mem_usage();
        return sz;
    }
};
#pragma pack(pop)

// typedef void	( * MotionMarkCallback)		(CBlend*		P);

//*** The visual itself ***************************************************************************
class ECORE_API CKinematicsAnimated : public CKinematics, public IKinematicsAnimated
{
    using inherited = CKinematics;
    friend class CBoneData;
    friend class CMotionDef;
    friend class CSkeletonX;

private:
    // Motion control
    void Bone_Motion_Start(CBoneData* bd, CBlend* handle); // with recursion
    void Bone_Motion_Stop(CBoneData* bd, CBlend* handle); // with recursion

    void Bone_Motion_Start_IM(CBoneData* bd, CBlend* handle);
    void Bone_Motion_Stop_IM(CBoneData* bd, CBlend* handle);

public:
    // Calculation
private:
    void LL_BuldBoneMatrixDequatize(const CBoneData* bd, u8 channel_mask, SKeyTable& keys) override;
    void LL_BoneMatrixBuild(CBoneInstance& bi, const Fmatrix* parent, const SKeyTable& keys) override;
    void BuildBoneMatrix(
        const CBoneData* bd, CBoneInstance& bi, const Fmatrix* parent, u8 mask_channel = (1 << 0)) override;

public:
    void LL_AddTransformToBone(KinematicsABT::additional_bone_transform& offset) override; //--#SM+#--
    void LL_ClearAdditionalTransform(u16 bone_id = BI_NONE) override; //--#SM+#--

    void OnCalculateBones() override;

public:
#ifdef _EDITOR
public:
#else
private:
#endif
    u32 Update_LastTime{};

    CBlendInstance* blend_instances{};

    struct SMotionsSlot
    {
        shared_motions motions;
        BoneMotionsVec bone_motions;
        bool tracks_refused{}; // a cycle of this set was refused for a missing bone track (said once)
    };
    using MotionsSlotVec = xr_vector<SMotionsSlot>;
    MotionsSlotVec m_Motions;
    bool m_blend_min_time{true};

    CPartition* m_Partition{};

    IBlendDestroyCallback* m_blend_destroy_callback{};
    IUpdateTracksCallback* m_update_tracks_callback{};
    // Blending
    svector<CBlend, MAX_BLENDED_POOL> blend_pool;
    BlendSVec blend_cycles[MAX_PARTS];
    BlendSVec blend_fx;
    animation::channels channels;

protected:
    // internal functions
    void IBoneInstances_Create() override;
    void IBoneInstances_Destroy() override;

    void IBlend_Startup();
    void ChannelFactorsStartup();
    CBlend* IBlend_Create();

private:
    void IBlendSetup(CBlend& B, u16 part, u8 channel, MotionID motion_ID, BOOL bMixing, float blendAccrue,
        float blendFalloff, float Speed, BOOL noloop, PlayCallback Callback, LPVOID CallbackParam);
    void IFXBlendSetup(
        CBlend& B, MotionID motion_ID, float blendAccrue, float blendFalloff, float Power, float Speed, u16 bone);
    void describe_motions(pcstr model_name);
    //.	bool						LoadMotions				(LPCSTR N, IReader *data);
public:
#if (defined DEBUG || defined _EDITOR)
    std::pair<LPCSTR, LPCSTR> LL_MotionDefName_dbg(MotionID ID) override;
    void LL_DumpBlends_dbg() override;
#endif
    u32 LL_PartBlendsCount(u32 bone_part_id) override;
    CBlend* LL_PartBlend(u32 bone_part_id, u32 n) override;
    void LL_IterateBlends(IterateBlendsCallback& callback) override;

    void SetUpdateTracksCalback(IUpdateTracksCallback* callback) override;
    IUpdateTracksCallback* GetUpdateTracksCalback() override { return m_update_tracks_callback; }
//	LPCSTR						LL_MotionDefName_dbg	(LPVOID		ptr);

#ifdef _EDITOR
    u32 LL_CycleCount()
    {
        u32 cnt = 0;
        for (u32 k = 0; k < m_Motions.size(); k++)
            cnt += m_Motions[k].motions.cycle()->size();
        return cnt;
    }
    u32 LL_FXCount()
    {
        u32 cnt = 0;
        for (u32 k = 0; k < m_Motions.size(); k++)
            cnt += m_Motions[k].motions.fx()->size();
        return cnt;
    }
    accel_map* LL_Motions(u32 slot) { return m_Motions[slot].motions.motion_map(); }
    MotionID ID_Motion(LPCSTR N, u16 slot);
#endif
    u16 LL_MotionsSlotCount() override { return (u16)m_Motions.size(); }
    const shared_motions& LL_MotionsSlot(u16 idx) override { return m_Motions[idx].motions; }

    // Rejects ids that would index m_Motions or its motion defs out of bounds, with a log line
    // naming the caller; every entry point taking a MotionID from the game layer goes through it.
    bool motion_id_usable(MotionID motion_ID, pcstr caller);
    bool motion_tracks_complete(u16 part, MotionID motion_ID);

    ICF CMotionDef* LL_GetMotionDef(MotionID id) override
    {
        if (!motion_id_usable(id, "LL_GetMotionDef"))
            return nullptr;
        return m_Motions[id.slot].motions.motion_def(id.idx);
    }
    ICF CMotion* LL_GetRootMotion(MotionID id) override { return &m_Motions[id.slot].bone_motions[iRoot]->at(id.idx); }
    ICF CMotion* LL_GetMotion(MotionID id, u16 bone_id) override
    {
        // A bone the motion set has no track for (a set made for another rig) is null here.
        MotionVec* track = m_Motions[id.slot].bone_motions[bone_id];
        return track ? &track->at(id.idx) : nullptr;
    }
    IBlendDestroyCallback* GetBlendDestroyCallback() override;
    void SetBlendDestroyCallback(IBlendDestroyCallback* cb) override;
    // Low level interface
    MotionID LL_MotionID(LPCSTR B) override;
    u16 LL_PartID(LPCSTR B) override;

    CBlend* LL_PlayFX(u16 bone, MotionID motion, float blendAccrue, float blendFalloff, float Speed, float Power);
    CBlend* LL_PlayCycle(u16 partition, MotionID motion, BOOL bMixing, float blendAccrue, float blendFalloff,
        float Speed, BOOL noloop, PlayCallback Callback, LPVOID CallbackParam, u8 channel = 0) override;
    CBlend* LL_PlayCycle(
        u16 partition, MotionID motion, BOOL bMixIn, PlayCallback Callback, LPVOID CallbackParam, u8 channel = 0) override;
    void LL_FadeCycle(u16 partition, float falloff, u8 mask_channel = (1 << 0));
    void LL_CloseCycle(u16 partition, u8 mask_channel = (1 << 0)) override;
    void LL_SetChannelFactor(u16 channel, float factor) override;
    void LL_SetBlendMinTimeEnabled(bool enabled) override { m_blend_min_time = enabled; }
    CBlendInstance& LL_GetBlendInstance(u16 bone_id)
    {
        VERIFY(bone_id < LL_BoneCount());
        return blend_instances[bone_id];
    }

    // Main functionality
    void UpdateTracks() override; // Update motions
    void LL_UpdateTracks(float dt, bool b_force, bool leave_blends) override; // Update motions
    void LL_UpdateFxTracks(float dt);
    void DestroyCycle(CBlend& B);

    // cycles
    MotionID ID_Cycle(LPCSTR N) override;
    MotionID ID_Cycle_Safe(LPCSTR N) override;
    MotionID ID_Cycle(shared_str N) override;
    MotionID ID_Cycle_Safe(shared_str N) override;
    CBlend* PlayCycle(
        LPCSTR N, BOOL bMixIn = TRUE, PlayCallback Callback = nullptr, LPVOID CallbackParam = nullptr, u8 channel = 0) override;
    CBlend* PlayCycle(
        MotionID M, BOOL bMixIn = TRUE, PlayCallback Callback = nullptr, LPVOID CallbackParam = nullptr, u8 channel = 0) override;
    CBlend* PlayCycle(u16 partition, MotionID M, BOOL bMixIn = TRUE, PlayCallback Callback = nullptr,
        LPVOID CallbackParam = nullptr, u8 channel = 0) override;
    // fx'es
    MotionID ID_FX(LPCSTR N) override;
    MotionID ID_FX_Safe(LPCSTR N) override;

    CBlend* PlayFX(LPCSTR N, float power_scale) override;
    CBlend* PlayFX(MotionID M, float power_scale) override;

    CBlend* PlayFX_Safe(cpcstr N, float power_scale) override;

    const CPartition& partitions() const override { return *m_Partition; };
    // General "Visual" stuff
    void Copy(dxRender_Visual* pFrom) override;
    void Load(const char* N, IReader* data, u32 dwFlags) override;
    void Release() override;
    void Spawn() override;
    IKinematicsAnimated* dcast_PKinematicsAnimated() override { return this; }
    IRenderVisual* dcast_RenderVisual() override { return this; }
    IKinematics* dcast_PKinematics() override { return this; }
    ~CKinematicsAnimated() override;

    u32 mem_usage(bool bInstance) override
    {
        u32 sz = CKinematics::mem_usage(bInstance) + sizeof(*this) +
            (bInstance && blend_instances ? blend_instances->mem_usage() : 0);
        return sz;
    }

    const BlendSVec& blend_cycle(const u32& bone_part_id) const
    {
        VERIFY(bone_part_id < MAX_PARTS);
        return (blend_cycles[bone_part_id]);
    }

    float get_animation_length(MotionID motion_ID) override;
};

// IC CKinematicsAnimated* PKinematicsAnimated(IRender_Visual* V) { return V?V->dcast_PKinematicsAnimated():0; }
IC CKinematicsAnimated* PKinematicsAnimated(IRenderVisual* V)
{
    return V ? (CKinematicsAnimated*)V->dcast_PKinematicsAnimated() : nullptr;
}
} // namespace xray::render::RENDER_NAMESPACE
