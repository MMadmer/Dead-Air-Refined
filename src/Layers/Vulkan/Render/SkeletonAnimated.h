#pragma once

#include "SkeletonCustom.h"
#include "xrCore/Animation/MotionMix.h"
#include "xrCore/Animation/SkeletonMotions.hpp"
#include "xrCore/FixedVector.h"

#include "Include/xrRender/KinematicsAnimated.h"

#include <span>

namespace xray::render
{
//*** The visual itself ***************************************************************************
class CKinematicsAnimated : public CKinematics, public IKinematicsAnimated
{
    using inherited = CKinematics;

public:
    ~CKinematicsAnimated() override;

    void OnCalculateBones() override;
    void pose_settle() override;

private:
    u32 Update_LastTime{};

    // A file of motions as the model uses it.
    struct MotionSlot
    {
        shared_motions motions;
        xr_vector<u16> bones; // of every track of the file, or ClipSet::nobody
        BoneSet untold; // the bones of the model the file has no track for
    };
    // What a model has for its motions. The instances use the one of the model they are copies of.
    struct Rig
    {
        xr_vector<MotionSlot> slots;
        CPartition parts;
        BoneSet part_bones[MAX_PARTS];
        xr_vector<BoneKey> bound; // every bone as the model is bound
        xr_vector<poses::Hinge> hinges; // of every bone
        // The last of all this: its jobs read the rest, and it waits for them before it goes.
        gait::Book gaits;

        void add(pcstr model, shared_motions&& motions, const vecBones& bones);
        poses::PlayedMotion played(MotionID id, float seconds) const;
        // These bones about their parents while nothing but the motion plays. From any thread.
        void motion_alone(MotionID id, float seconds, const BoneSet& bones, Fmatrix* places) const;
    };
    Rig* m_rig{};
    bool m_authored_blends{};
    bool m_tracks_held{};

    IBlendDestroyCallback* m_blend_destroy_callback{};
    // Blending
    xr_vector<BlendRef> m_cycles[MAX_PARTS];
    xr_vector<BlendRef> m_effects;
    float m_channel_shares[MAX_CHANNELS]{};
    // What the game has yet to hear of its motions, in the order it happened. The motion of the end of a fade is no more.
    struct Event
    {
        BlendRef motion;
        bool gone{};
    };
    xr_vector<Event> m_events;
    bool m_telling{};

    // The bones that take part in the same motions. Every bone is in one area.
    struct Area
    {
        BoneSet bones;
        svector<BlendRef, MAX_BLENDED> motions; // the first one began first
    };
    xr_vector<Area> m_areas;

    // What a part was shown in when the cycle that plays on it now took it over, see CarriedPose.h. The cycles from before
    // are kept until they would have faded away, for whoever waits for that, and are read no more.
    poses::GivingWay m_giving_way[MAX_PARTS];
    xr_vector<poses::CarriedJoint> m_carried; // of every bone, from the first such pose on

protected:
    // internal functions
    void motion_places(const BoneSet& moved, const BoneSources& sources, Fmatrix* places) override;
    void tell_motions(poses::PoseStamp& stamp) const override;

    void IBlend_Startup();

private:
    // A cycle that is to begin: what its file or the caller says of it.
    struct CycleOrder
    {
        MotionID motion;
        bool mixed{};
        float accrue{}, falloff{}, speed{};
        bool stops{};
        PlayCallback callback{};
        void* parameter{};
        u8 channel{};
        CycleStart start;
    };
    // Two moments a frame apart, in seconds from now.
    struct Going
    {
        float before{}, after{};
    };

    BlendRef play(u16 part, const CycleOrder& order);
    void begin_on(const BoneSet& bones, const BlendRef& motion);
    void leave(const BlendRef& motion);
    void end(const BlendRef& motion);
    void join_areas();
    void carry(u16 part, const poses::PlayedMotion& comes, float falloff);
    // The cycle a part is shown in, which gives way to none. Null without one.
    const BlendRef* shown_cycle(u16 part) const;
    // Whether the motion is a part of the pose still, and was not carried on from.
    bool is_read(const BlendRef& motion) const;
    // What the first channel shows of these bones of a part, the effects left out. The keys stay when nothing plays there.
    void show(u16 part, const BoneSet& bones, float ahead, BoneKey* keys) const;
    // The moments the speed of the joints of a part is told by.
    Going going(u16 part, float seconds) const;
    void fade(u16 part, float falloff);
    void close(u16 part, u8 channels);
    void catch_up();
    void advance(float seconds);
    void advance(xr_vector<BlendRef>& motions, float seconds);
    void give_back_motions();
    // The end of every call that may end a motion. The game hears of it on its own thread: while poses are read that
    // waits for the end of the reading.
    void tell();
    poses::PlayedMotion played(const BlendRef& motion, float ahead) const;
    poses::CarriedPose carried(u16 part, float ahead) const;
    gait::Book::Source gait_source(MotionID id) const;
    const gait::Gait* gait_of(MotionID id) const;
    // What is taken out of a motion that travels and is played in place on this part.
    poses::GroundWay way_over_ground(MotionID id, float seconds, u16 part) const;

    void IBlendSetup(CBlend& B, u16 part, const CycleOrder& order, float begins, float accrue);
    void IFXBlendSetup(
        CBlend& B, MotionID motion_ID, float blendAccrue, float blendFalloff, float Power, float Speed, u16 bone);
    void check_described_motions(pcstr model_name) const;
public:
    u32 LL_PartBlendsCount(u32 bone_part_id) override;
    BlendRef LL_PartBlend(u32 bone_part_id, u32 n) override;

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
    void LL_MotionPose(MotionID id, float seconds, std::span<Fmatrix> places, u16 partition = BI_NONE,
        std::span<const poses::Layer> over = {}) override;
    void LL_MotionPlace(MotionID id, float seconds, u16 bone, Fmatrix& place) override;
    void LL_TellLegs(gait::Legs legs) override;
    const gait::Legs* LL_Legs() const override { return m_rig ? m_rig->gaits.legs() : nullptr; }
    const gait::Gait* LL_Gait(MotionID id) override;
    float LL_NearestMoment(
        MotionID id, u16 partition, const BoneSet& counted, float from, float to, float* cost = nullptr) override;
    void SetBlendDestroyCallback(IBlendDestroyCallback* cb) override;
    // Low level interface
    MotionID LL_MotionID(LPCSTR B) override;
    u16 LL_PartID(LPCSTR B) override;

    BlendRef LL_PlayFX(u16 bone, MotionID motion, float blendAccrue, float blendFalloff, float Speed, float Power);
    BlendRef LL_PlayCycle(u16 partition, MotionID motion, BOOL bMixing, float blendAccrue, float blendFalloff,
        float Speed, BOOL noloop, PlayCallback Callback, void* CallbackParam, u8 channel = 0) override;
    BlendRef LL_PlayCycle(
        u16 partition, MotionID motion, BOOL bMixIn, PlayCallback Callback, void* CallbackParam, u8 channel = 0) override;
    void LL_CloseCycle(u16 partition, u8 mask_channel = (1 << 0)) override;
    void LL_SetChannelFactor(u16 channel, float factor) override;
    void LL_KeepAuthoredBlends() override { m_authored_blends = true; }
    // Main functionality
    void UpdateTracks() override;
    void LL_HoldTracks(bool hold) override;
    void LL_AdvanceTracks(float seconds) override;

    // cycles
    MotionID ID_Cycle(LPCSTR N) override;
    MotionID ID_Cycle_Safe(LPCSTR N) override;
    MotionID ID_Cycle(shared_str N) override;
    MotionID ID_Cycle_Safe(shared_str N) override;
    BlendRef PlayCycle(
        LPCSTR N, BOOL bMixIn = TRUE, PlayCallback Callback = nullptr, void* CallbackParam = nullptr, u8 channel = 0) override;
    BlendRef PlayCycle(
        MotionID M, BOOL bMixIn = TRUE, PlayCallback Callback = nullptr, void* CallbackParam = nullptr, u8 channel = 0) override;
    BlendRef PlayCycle(u16 partition, MotionID M, BOOL bMixIn = TRUE, PlayCallback Callback = nullptr,
        void* CallbackParam = nullptr, u8 channel = 0) override;
    BlendRef PlayCycle(u16 partition, MotionID M, const CycleStart& start, PlayCallback Callback = nullptr,
        void* CallbackParam = nullptr, u8 channel = 0) override;
    // fx'es
    MotionID ID_FX(LPCSTR N) override;
    MotionID ID_FX_Safe(LPCSTR N) override;

    BlendRef PlayFX(LPCSTR N, float power_scale) override;
    BlendRef PlayFX(MotionID M, float power_scale) override;

    const CPartition& partitions() const override { return m_rig->parts; }
    // General "Visual" stuff
    void Copy(dxRender_Visual* pFrom) override;
    void Load(const char* N, IReader* data, u32 dwFlags) override { Load(N, data, dwFlags, {}); }
    // With files of motions beside those the model names.
    void Load(const char* N, IReader* data, u32 dwFlags, std::span<const shared_str> motions);
    void Release() override;
    void Spawn() override;
    void Depart() override;
    IKinematicsAnimated* dcast_PKinematicsAnimated() override { return this; }
    IRenderVisual* dcast_RenderVisual() override { return this; }
    IKinematics* dcast_PKinematics() override { return this; }

    u32 mem_usage(bool bInstance) override
    {
        size_t motions = m_effects.capacity();
        for (const xr_vector<BlendRef>& cycles : m_cycles)
            motions += cycles.capacity();
        return CKinematics::mem_usage(bInstance) + sizeof(*this) +
            u32(m_areas.capacity() * sizeof(Area) + motions * sizeof(BlendRef) +
                m_carried.capacity() * sizeof(poses::CarriedJoint));
    }

    float get_animation_length(MotionID motion_ID) override;
};

// IC CKinematicsAnimated* PKinematicsAnimated(IRender_Visual* V) { return V?V->dcast_PKinematicsAnimated():0; }
IC CKinematicsAnimated* PKinematicsAnimated(IRenderVisual* V)
{
    return V ? (CKinematicsAnimated*)V->dcast_PKinematicsAnimated() : nullptr;
}
} // namespace xray::render
