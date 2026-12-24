#pragma once

#include "SkeletonCustom.h"
#include "xrCore/Animation/MotionMix.h"
#include "xrCore/Animation/SkeletonMotions.hpp"

#include "Include/xrRender/KinematicsAnimated.h"

namespace xray::render
{
//*** The visual itself ***************************************************************************
class CKinematicsAnimated : public CKinematics, public IKinematicsAnimated
{
    using inherited = CKinematics;

public:
    void OnCalculateBones() override;
    void pose_settle() override;

private:
    u32 Update_LastTime{};

    // A file of motions as the model uses it.
    struct MotionSlot
    {
        shared_motions motions;
        xr_vector<u16> bones; // of every track of the file, or ClipSet::nobody
        bool whole{}; // the file knows every bone of the model
    };
    // What a model has for its motions. The instances use the one of the model they are copies of.
    struct Rig
    {
        xr_vector<MotionSlot> slots;
        CPartition parts;
        BoneSet part_bones[MAX_PARTS];
        xr_vector<BoneKey> bound; // every bone as the model is bound

        void add(shared_motions&& motions, const vecBones& bones);
    };
    Rig* m_rig{};
    bool m_blend_min_time{true};

    IBlendDestroyCallback* m_blend_destroy_callback{};
    IUpdateTracksCallback* m_update_tracks_callback{};
    // Blending
    svector<CBlend, MAX_BLENDED_POOL> blend_pool;
    BlendSVec blend_cycles[MAX_PARTS];
    BlendSVec blend_fx;
    float m_channel_shares[MAX_CHANNELS]{};

    // The bones that take part in the same motions. Every bone is in one area.
    struct Area
    {
        BoneSet bones;
        svector<CBlend*, MAX_BLENDED> motions; // the first one began first
    };
    xr_vector<Area> m_areas;

protected:
    // internal functions
    void motion_places(const BoneSet& moved, const BoneSources& sources, Fmatrix* places) override;

    void IBlend_Startup();
    CBlend* IBlend_Create();

private:
    void begin_on(const BoneSet& bones, CBlend* motion);
    void end_everywhere(CBlend* motion);
    void join_areas();
    poses::PlayedMotion played(MotionID id, float seconds) const;

    void IBlendSetup(CBlend& B, u16 part, u8 channel, MotionID motion_ID, BOOL bMixing, float blendAccrue,
        float blendFalloff, float Speed, BOOL noloop, PlayCallback Callback, LPVOID CallbackParam);
    void IFXBlendSetup(
        CBlend& B, MotionID motion_ID, float blendAccrue, float blendFalloff, float Power, float Speed, u16 bone);
    void check_described_motions(pcstr model_name) const;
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

    u16 LL_MotionsSlotCount() override { return u16(m_rig->slots.size()); }
    const shared_motions& LL_MotionsSlot(u16 idx) override { return m_rig->slots[idx].motions; }

    // Rejects ids that the model has no motions for, with a log line
    // naming the caller; every entry point taking a MotionID from the game layer goes through it.
    bool motion_id_usable(MotionID motion_ID, pcstr caller);

    ICF CMotionDef* LL_GetMotionDef(MotionID id) override
    {
        if (!motion_id_usable(id, "LL_GetMotionDef"))
            return nullptr;
        return m_rig->slots[id.slot].motions.motion_def(id.idx);
    }
    u32 LL_MotionFrames(MotionID id) override;
    void LL_MotionPose(MotionID id, float seconds, xr_vector<Fmatrix>& places) override;
    bool LL_MotionPlace(const CBlend& motion, u16 bone, Fmatrix& place) override;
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

    u32 mem_usage(bool bInstance) override
    {
        return CKinematics::mem_usage(bInstance) + sizeof(*this) + u32(m_areas.capacity() * sizeof(Area));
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
