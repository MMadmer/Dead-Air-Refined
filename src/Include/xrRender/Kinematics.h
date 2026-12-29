#ifndef Kinematics_included
#define Kinematics_included
#pragma once

#include "RenderVisual.h"
#include "xrCore/BoneSet.h"
#include "xrCore/Animation/PoseLayers.h"

using UpdateCallback = void (*)(IKinematics* P);

class CBoneData;
class IBoneData;
class IKinematicsAnimated;
class IRenderVisual;
class CBoneInstance;
struct SEnumVerticesCallback;

struct Fbox3;
using Fbox = Fbox3;

struct Fobb;

class XR_NOVTABLE IKinematics
{
public:
    using accel = xr_vector<std::pair<shared_str, u16>>;
    struct pick_result
    {
        Fvector normal;
        float dist;
        Fvector tri[3];
    };

public:
    // Puts the bones where the motions have them this moment, or will have them so many seconds ahead if they go on as
    // they do, from the root of the whole skeleton down, whether or not the pose of the frame is made. What is drawn
    // follows at the next pose.
    virtual void PlaceBones(float ahead = 0.f) = 0;
    // The place the motions of these channels give the bone now, or will give it so many seconds ahead if they go on as
    // they do. What stands over them counts too: all that is declared, or, on the bare motions, these layers alone.
    virtual void Bone_GetAnimPos(Fmatrix& pos, u16 id, u8 channel_mask, bool bare,
        std::span<const poses::Layer> over = {}, float ahead = 0.f) = 0;

    virtual bool PickBone(const Fmatrix& parent_xform, pick_result& r, float dist, const Fvector& start,
        const Fvector& dir, u16 bone_id) = 0;
    virtual void EnumBoneVertices(SEnumVerticesCallback& C, u16 bone_id) = 0;

    // A point of the skin in the bind pose (LL_GetTransform_R) and the bones it hangs on; the weights are one together.
    struct SkinPoint
    {
        Fvector place, normal;
        u16 bones[4];
        float weights[4];
    };
    // Points strewn evenly over all of the skin, the same for every model of the file. None for a skeleton without a skin.
    virtual std::shared_ptr<const xr_vector<SkinPoint>> SkinPoints() = 0;

    // Low level interface
    virtual u16 LL_BoneID(pcstr B) = 0;
    virtual u16 LL_BoneID(const shared_str& B) = 0;
    virtual pcstr LL_BoneName_dbg(u16 ID) = 0;

    virtual CInifile* LL_UserData() = 0;
    virtual accel* LL_Bones() = 0;

    virtual CBoneInstance& LL_GetBoneInstance(u16 bone_id) = 0;

    virtual CBoneData& LL_GetData(u16 bone_id) = 0;

    virtual const IBoneData& GetBoneData(u16 bone_id) const = 0;

    virtual u16 LL_BoneCount() const = 0;
    virtual u16 LL_VisibleBoneCount() = 0;

    virtual Fmatrix& LL_GetTransform(u16 bone_id) = 0;
    virtual const Fmatrix& LL_GetTransform(u16 bone_id) const = 0;

    // From the bind pose to the pose, for what is drawn on the bone; LL_GetTransform is the place of the bone itself.
    virtual const Fmatrix& LL_GetTransform_R(u16 bone_id) const = 0;
    virtual Fobb& LL_GetBox(u16 bone_id) = 0;
    virtual const Fbox& GetBox() const = 0;
    virtual void LL_GetBindTransform(xr_vector<Fmatrix>& matrices) = 0;
    virtual int LL_GetBoneGroups(xr_vector<xr_vector<u16>>& groups) = 0;

    virtual u16 LL_GetBoneRoot() = 0;
    virtual void LL_SetBoneRoot(u16 bone_id) = 0;

    virtual BOOL LL_GetBoneVisible(u16 bone_id) const = 0;
    virtual void LL_SetBoneVisible(u16 bone_id, BOOL val, BOOL bRecursive) = 0;
    virtual const BoneSet& LL_GetBonesVisible() const = 0;
    virtual void LL_SetBonesVisible(const BoneSet& shown) = 0;
    // From a save, which holds the first word of the set: a bone past it is shown as its nearest parent in it is.
    virtual void LL_LoadBonesVisible(u64 saved) = 0;
    // One of the fingers that a bone moves together with others: where it begins and what it takes up, in the space of the
    // bone.
    struct Strand
    {
        Fvector root;
        Fvector least, most;
    };
    // Told apart by the mesh; none for a bone that moves a single thing.
    virtual const xr_vector<Strand>& LL_Strands(u16 bone) = 0;
    // The mesh is cut where these bones have come off, and these strands, each by its bone and its number there; the cuts
    // are closed with flesh. With none of either it is whole again. What is hidden is said apart.
    virtual void LL_Tear(const BoneSet& gone, std::span<const std::pair<u16, u16>> strands = {}) = 0;
    // Another number after every change of the shown bones, never one another model had.
    virtual u32 LL_GetBonesVisibleStamp() const = 0;

    // Main functionality
    // The pose of this moment. It is asked for exactly by who draws it: then the next frame has it made ahead by jobs.
    virtual void CalculateBones(BOOL bForceExact = false) = 0;
    virtual void CalculateBones_Invalidate() = 0;
    // The jobs of this frame make its pose, whether or not somebody draws it. Whoever can do with the last pose until then
    // reads that one and asks for the next here. A skeleton that follows another one is posed only when it is asked for.
    virtual void AskPose() = 0;
    // The bones take their places from the bones of the same names of another skeleton, which is posed first whenever
    // this one is.
    virtual void FollowPose(IKinematics* source) = 0;
    // The bones no body moves stand as they are until they are let go.
    virtual void HoldPose(bool hold) = 0;

    // What stands over the motions, see PoseLayers.h.
    virtual poses::LayerId AddLayer(const poses::Layer& layer) = 0;
    virtual void SetLayer(poses::LayerId id, const Fmatrix& value) = 0;
    virtual void WeighLayer(poses::LayerId id, poses::LayerWeight by, const BlendRef& motion) = 0;
    virtual void WeighLayer(poses::LayerId id, float weight) = 0;
    virtual void RemoveLayer(poses::LayerId& id) = 0;
    virtual void ClearLayers() = 0;

    virtual void Callback(UpdateCallback C, void* Param) = 0;

    //	Callback: data manipulation
    virtual void SetUpdateCallback(UpdateCallback pCallback) = 0;
    virtual void SetUpdateCallbackParam(void* pCallbackParam) = 0;

    virtual UpdateCallback GetUpdateCallback() = 0;
    virtual void* GetUpdateCallbackParam() = 0;
    virtual IRenderVisual* dcast_RenderVisual() = 0;
    virtual IKinematicsAnimated* dcast_PKinematicsAnimated() = 0;

// debug
};

IC IKinematics* PKinematics(IRenderVisual* V) { return V ? V->dcast_PKinematics() : nullptr; }
#endif //	Kinematics_included
