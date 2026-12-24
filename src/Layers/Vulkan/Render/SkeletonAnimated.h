#pragma once

#include "SkeletonCustom.h"
#include "Animation.h"
#include "xrCore/Animation/SkeletonMotions.hpp"

#include "Include/xrRender/KinematicsAnimated.h"

namespace xray::render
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

//*** The visual itself ***************************************************************************
class CKinematicsAnimated : public CKinematics, public IKinematicsAnimated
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
    void LL_BuldBoneMatrixDequatize(
        const CBoneData* bd, u8 channel_mask, SKeyTable& keys, float ahead = 0.f) override;
    void LL_BoneMatrixBuild(CBoneInstance& bi, const Fmatrix* parent, const SKeyTable& keys) override;
    void BuildBoneMatrix(
        const CBoneData* bd, CBoneInstance& bi, const Fmatrix* parent, u8 mask_channel,
        std::span<const poses::Layer> layers, float ahead) override;

public:
    void LL_AddTransformToBone(KinematicsABT::additional_bone_transform& offset) override; //--#SM+#--
    void LL_ClearAdditionalTransform(u16 bone_id = BI_NONE) override; //--#SM+#--

    void OnCalculateBones() override;
    void pose_settle() override;

private:
    u32 Update_LastTime{};

    CBlendInstance* blend_instances{};

    struct SMotionsSlot
    {
        shared_motions motions;
        BoneMotionsVec bone_motions; // of every bone of the model
    };
    using MotionsSlotVec = xr_vector<SMotionsSlot>;
    MotionsSlotVec m_Motions;
    bool m_blend_min_time{true};

    // What the model has beside the motions it shares: the parts its cycles play on, and the tracks of the bones that a
    // file of motions does not know - they stand in their bind pose. The instances use the ones of the model they are
    // copies of.
    struct Rig
    {
        CPartition parts;
        xr_vector<xr_unique_ptr<MotionVec>> standing;

        MotionVec* stand(const CBoneData& bone, const xr_vector<u32>& frames);
    };
    Rig* m_rig{};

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
    void check_described_motions(pcstr model_name) const;
    //.	bool						LoadMotions				(LPCSTR N, IReader *data);
public:
#if defined(DEBUG)
    std::pair<LPCSTR, LPCSTR> LL_MotionDefName_dbg(MotionID ID) override;
    void LL_DumpBlends_dbg() override;
#endif
    u32 LL_PartBlendsCount(u32 bone_part_id) override;
    CBlend* LL_PartBlend(u32 bone_part_id, u32 n) override;
    void LL_IterateBlends(IterateBlendsCallback& callback) override;

    void SetUpdateTracksCalback(IUpdateTracksCallback* callback) override;
    IUpdateTracksCallback* GetUpdateTracksCalback() override { return m_update_tracks_callback; }

    u16 LL_MotionsSlotCount() override { return (u16)m_Motions.size(); }
    const shared_motions& LL_MotionsSlot(u16 idx) override { return m_Motions[idx].motions; }

    // Rejects ids that would index m_Motions or its motion defs out of bounds, with a log line
    // naming the caller; every entry point taking a MotionID from the game layer goes through it.
    bool motion_id_usable(MotionID motion_ID, pcstr caller);

    ICF CMotionDef* LL_GetMotionDef(MotionID id) override
    {
        if (!motion_id_usable(id, "LL_GetMotionDef"))
            return nullptr;
        return m_Motions[id.slot].motions.motion_def(id.idx);
    }
    ICF CMotion* LL_GetRootMotion(MotionID id) override { return &m_Motions[id.slot].bone_motions[iRoot]->at(id.idx); }
    ICF CMotion* LL_GetMotion(MotionID id, u16 bone_id) override
    {
        return &m_Motions[id.slot].bone_motions[bone_id]->at(id.idx);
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

    const CPartition& partitions() const override { return m_rig->parts; }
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
} // namespace xray::render
