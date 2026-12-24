#ifndef KinematicsAnimated_included
#define KinematicsAnimated_included
#pragma once

#include "xrCore/Animation/SkeletonMotions.hpp"
#include "animation_blend.h"
#include "Include/xrRender/KinematicAnimatedDefs.h"
#include "xrCore/Animation/PoseLayers.h"

#include <span>

class IKinematics;
class CKinematicsAnimated;
class CInifile;
class IKinematicsAnimated;
class IRenderVisual;

class XR_NOVTABLE IKinematicsAnimated
{
public:
    virtual ~IKinematicsAnimated() = 0;

    // Calculation
public:
    virtual void OnCalculateBones() = 0;

#ifdef DEBUG
    virtual std::pair<pcstr, pcstr> LL_MotionDefName_dbg(MotionID ID) = 0;
    virtual void LL_DumpBlends_dbg() = 0;
#endif

    virtual u32 LL_PartBlendsCount(u32 bone_part_id) = 0;
    virtual BlendRef LL_PartBlend(u32 bone_part_id, u32 n) = 0;

    virtual u16 LL_MotionsSlotCount() = 0;
    virtual const shared_motions& LL_MotionsSlot(u16 idx) = 0;

    virtual CMotionDef* LL_GetMotionDef(MotionID id) = 0;
    // How many frames the motion has, SAMPLE_FPS of them a second: none when the model has no such motion.
    virtual u32 LL_MotionFrames(MotionID id) = 0;
    // What a motion is at a moment of its own time, whether or not it plays now.
    // Where it has every bone of the model when it plays alone: on the whole body, or on one part of it while the others
    // stand as the model is bound. The layers come over it, those of the skeleton do not.
    virtual void LL_MotionPose(MotionID id, float seconds, std::span<Fmatrix> places, u16 partition = BI_NONE,
        std::span<const poses::Layer> over = {}) = 0;
    // Where it has the bone about its parent: the way of the root of the model is the way of the body.
    virtual void LL_MotionPlace(MotionID id, float seconds, u16 bone, Fmatrix& place) = 0;

    virtual IBlendDestroyCallback* GetBlendDestroyCallback() = 0;
    virtual void SetBlendDestroyCallback(IBlendDestroyCallback* cb) = 0;

    // Low level interface
    virtual MotionID LL_MotionID(pcstr B) = 0;
    virtual u16 LL_PartID(pcstr B) = 0;

    // The callback hears of the end of the motion on the thread of the game, once and while the motion still plays.
    virtual BlendRef LL_PlayCycle(u16 partition, MotionID motion, BOOL bMixing, float blendAccrue, float blendFalloff,
        float Speed, BOOL noloop, PlayCallback Callback, void* CallbackParam, u8 channel = 0) = 0;
    virtual BlendRef LL_PlayCycle(
        u16 partition, MotionID motion, BOOL bMixIn, PlayCallback Callback, void* CallbackParam, u8 channel = 0) = 0;
    virtual void LL_CloseCycle(u16 partition, u8 mask_channel = (1 << 0)) = 0;
    virtual void LL_SetChannelFactor(u16 channel, float factor) = 0;
    // The cycles give way to one another as long as their file says and both go on meanwhile: so it is with the hands of
    // the player, whose cycles are timed by it (a shot snaps in). Everywhere else the least time of the settings holds
    // (animation_blend_min_time), and what was shown goes on by itself for a moment while the next cycle comes in.
    virtual void LL_KeepAuthoredBlends() = 0;

    // Main functionality
    virtual void UpdateTracks() = 0; // the motions come to the moment of this frame
    // The motions stand until they are let go: who moves the body step by step tells them itself how far they go.
    virtual void LL_HoldTracks(bool hold) = 0;
    virtual void LL_AdvanceTracks(float seconds) = 0;

    // cycles
    virtual MotionID ID_Cycle(pcstr N) = 0;
    virtual MotionID ID_Cycle_Safe(pcstr N) = 0;
    virtual MotionID ID_Cycle(shared_str N) = 0;
    virtual MotionID ID_Cycle_Safe(shared_str N) = 0;
    virtual BlendRef PlayCycle(
        pcstr N, BOOL bMixIn = true, PlayCallback Callback = nullptr, void* CallbackParam = nullptr, u8 channel = 0) = 0;
    virtual BlendRef PlayCycle(
        MotionID M, BOOL bMixIn = true, PlayCallback Callback = nullptr, void* CallbackParam = nullptr, u8 channel = 0) = 0;
    virtual BlendRef PlayCycle(u16 partition, MotionID M, BOOL bMixIn = true, PlayCallback Callback = nullptr,
        void* CallbackParam = nullptr, u8 channel = 0) = 0;

    // fx'es
    virtual MotionID ID_FX(pcstr N) = 0;
    virtual MotionID ID_FX_Safe(pcstr N) = 0;

    virtual BlendRef PlayFX(pcstr N, float power_scale) = 0;
    virtual BlendRef PlayFX(MotionID M, float power_scale) = 0;

    virtual BlendRef PlayFX_Safe(cpcstr N, float power_scale) = 0;

    virtual const CPartition& partitions() const = 0;

    virtual IRenderVisual* dcast_RenderVisual() = 0;
    virtual IKinematics* dcast_PKinematics() = 0;

    virtual float get_animation_length(MotionID motion_ID) = 0;
};

inline IKinematicsAnimated::~IKinematicsAnimated() = default;

#endif // KinematicsAnimated_included
