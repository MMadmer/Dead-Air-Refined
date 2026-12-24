#pragma once

#include "FHierrarhyVisual.h"
#include "BoneSet.h"
#include "SkinVertex.h"
#include "Skinning.h"
#include "xrCore/Animation/Bone.hpp"
#include "xrCore/Animation/PosePhase.h"
#include "xrCore/Threading/Lock.hpp"
#include "Include/xrRender/Kinematics.h"

#include <atomic>

class CInifile;
class CBoneData;
struct SEnumVerticesCallback;

namespace xray::render
{
// refs
class CKinematics;
class CSkeletonX;

#pragma warning(push)
#pragma warning(disable : 4275)
class CSkeletonWallmark : public intrusive_base // 4+4+4+12+4+16+16 = 60 + 4 = 64
{
#pragma warning(pop)
    CKinematics* m_Parent; // 4
    const Fmatrix* m_XForm; // 4
    ref_shader m_Shader; // 4
    Fvector3 m_ContactPoint; // 12      model space
    float m_fTimeStart; // 4
public:
#ifdef DEBUG
    u32 used_in_render;
#endif
    Fsphere m_LocalBounds; // 16        model space
    struct WMFace
    {
        SkinVertex vert[3];
        Fvector2 uv[3];
    };
    using WMFacesVec = xr_vector<WMFace>;
    WMFacesVec m_Faces; // 16
public:
    Fsphere m_Bounds; // 16     world space
public:
    CSkeletonWallmark(CKinematics* p, const Fmatrix* m, ref_shader s, const Fvector& cp, float ts)
        : m_Parent(p), m_XForm(m), m_Shader(s), m_ContactPoint(cp), m_fTimeStart(ts)
    {
#ifdef DEBUG
        used_in_render = u32(-1);
#endif
    }
    ~CSkeletonWallmark()
#ifdef DEBUG
    ;
#else
    {
    }
#endif

    CKinematics* Parent() { return m_Parent; }
    u32 VCount() { return m_Faces.size() * 3; }

    bool Similar(ref_shader& sh, const Fvector& cp, float eps)
    {
        return (m_Shader == sh) && m_ContactPoint.similar(cp, eps);
    }

    float TimeStart() { return m_fTimeStart; }
    const Fmatrix* XFORM() { return m_XForm; }
    const Fvector3& ContactPoint() { return m_ContactPoint; }
    ref_shader Shader() { return m_Shader; }
};
using SkeletonWMVec = xr_vector<intrusive_ptr<CSkeletonWallmark>>;

// sanity check
#ifdef DEBUG
struct dbg_marker
{
    BOOL* lock;
    dbg_marker(BOOL* b)
    {
        lock = b;
        VERIFY(*lock == FALSE);
        *lock = TRUE;
    }
    ~dbg_marker() { *lock = FALSE; }
};
#define _DBG_SINGLE_USE_MARKER dbg_marker _dbg_marker(&dbg_single_use_marker)
#else
#define _DBG_SINGLE_USE_MARKER
#endif

//////////////////////////////////////////////////////////////////

class CKinematics : public FHierrarhyVisual, public IKinematics, public poses::Posed
{
    using inherited = FHierrarhyVisual;
    friend class CBoneData;
    friend class CSkeletonX;

protected: //--#SM+#--
    DEFINE_VECTOR(KinematicsABT::additional_bone_transform, BONE_TRANSFORM_VECTOR, BONE_TRANSFORM_VECTOR_IT)
    BONE_TRANSFORM_VECTOR m_bones_offsets;

public:
#ifdef DEBUG
    BOOL dbg_single_use_marker;
#endif
    void Bone_Calculate(CBoneData* bd, Fmatrix* parent) override;
    void Bone_GetAnimPos(Fmatrix& pos, u16 id, u8 channel_mask, bool bare, std::span<const poses::Layer> over = {},
        float ahead = 0.f) override;

    virtual void BuildBoneMatrix(const CBoneData* bd, CBoneInstance& bi, const Fmatrix* parent, u8 mask_channel,
        std::span<const poses::Layer> layers, float ahead);
    virtual void OnCalculateBones() {}

    virtual void CalculateBonesAdditionalTransforms(
        const CBoneData* bd, CBoneInstance& bi, const Fmatrix* parent, u8 mask_channel = (1 << 0)); //--#SM+#--
    void LL_AddTransformToBone(KinematicsABT::additional_bone_transform& offset) override; //--#SM+#--
    void LL_ClearAdditionalTransform(u16 bone_id = BI_NONE) override; //--#SM+#--
public:
    dxRender_Visual* m_lod;

protected:
    SkeletonWMVec wallmarks;
    u32 wm_frame;

    xr_vector<dxRender_Visual*> children_invisible;

    // Globals
    CInifile* pUserData;
    CBoneInstance* bone_instances; // bone instances
    vecBones* bones; // all bones (shared)
    u16 iRoot; // Root bone index

    // Fast search
    accel* bone_map_N; // bones associations (shared) - sorted by name
    accel* bone_map_P; // bones associations (shared) - sorted by name-pointer

    BOOL Update_Visibility;

    // One thread at a time makes the pose or changes what it is made of: the motions, the bones shown.
    Lock m_pose_lock;
    std::atomic<u64> m_pose_state{}; // the epoch and the time the pose was made of
    std::atomic<u32> m_pose_epoch{1};
    std::atomic<u32> m_pose_reading{}; // the last reading the pose stands still in
    bool m_pose_in_progress{};
    bool m_pose_held{};
    IKinematics* m_pose_source{};
    xr_vector<u16> m_source_bones; // of every bone the one it follows, or none
    poses::LayerStack m_layers;

    // From the model's space as it is bound to the model's space as it is posed, a matrix a bone: what is drawn.
    xr_vector<Fmatrix> m_palette;
    Fbox m_pose_box{};
    Fsphere m_pose_sphere{};

    BoneSet m_visible_bones;
    u32 m_visible_stamp{};

    CSkeletonX* LL_GetChild(u32 idx);

    // internal functions
    virtual CBoneData* CreateBoneData(u16 ID) { return xr_new<CBoneData>(ID); }
    virtual void IBoneInstances_Create();
    virtual void IBoneInstances_Destroy();
    // The set of shown bones changed: the drawn parts follow at the next pose, and the stamp, never given twice, says so
    // to whoever keeps something made of the set.
    void Visibility_Invalidate();
    void Visibility_Update();

    void LL_Validate();

private:
    // What a bone is made of: the motions of these channels and what is declared over them, or the bare motions under a
    // list of layers. The motions are taken so many seconds ahead of where they are.
    struct BoneSources
    {
        u8 channels{u8(-1)};
        bool bare{};
        std::span<const poses::Layer> over;
        float ahead{};
    };

    bool pose_is_current() const;
    bool renew_pose();
    void place_bone(const CBoneData& data, CBoneInstance& bone, const Fmatrix& parent, const BoneSources& sources);
    void place_chain(const CBoneData& data, CBoneInstance& bone, const BoneSources& sources);
    void build_palette();
    void build_bounds();
    void take_bounds();
    void hide_bone(u16 bone_id);

public:
    void pose_advance() override;
    void pose_make() override;
    void pose_settle() override;

    UpdateCallback Update_Callback;
    void* Update_Callback_Param;

public:
    // wallmarks
    void AddWallmark(const Fmatrix* parent, const Fvector3& start, const Fvector3& dir, ref_shader shader, float size);
    void CalculateWallmarks(bool hud);
    void RenderWallmark(intrusive_ptr<CSkeletonWallmark> wm, FVF::LIT*& verts);
    void ClearWallmarks();

public:
    bool PickBone(const Fmatrix& parent_xform, IKinematics::pick_result& r, float dist, const Fvector& start,
        const Fvector& dir, u16 bone_id) override;
    void EnumBoneVertices(SEnumVerticesCallback& C, u16 bone_id) override;

public:
    CKinematics();
    ~CKinematics() override;

    // Low level interface
    u16 LL_BoneID(LPCSTR B) override;
    u16 LL_BoneID(const shared_str& B) override;
    LPCSTR LL_BoneName_dbg(u16 ID) override;

    CInifile* LL_UserData() override { return pUserData; }
    accel* LL_Bones() override { return bone_map_N; }
    ICF CBoneInstance& LL_GetBoneInstance(u16 bone_id) override
    {
        VERIFY(bone_id < LL_BoneCount());
        VERIFY(bone_instances);
        return bone_instances[bone_id];
    }
    ICF const CBoneInstance& LL_GetBoneInstance(u16 bone_id) const
    {
        VERIFY(bone_id < LL_BoneCount());
        VERIFY(bone_instances);
        return bone_instances[bone_id];
    }
    CBoneData& LL_GetData(u16 bone_id) override
    {
        VERIFY(bone_id < LL_BoneCount());
        VERIFY(bones);
        CBoneData& bd = *((*bones)[bone_id]);
        return bd;
    }

    const IBoneData& GetBoneData(u16 bone_id) const override
    {
        VERIFY(bone_id < LL_BoneCount());
        VERIFY(bones);
        CBoneData& bd = *((*bones)[bone_id]);
        return bd;
    }
    CBoneData* LL_GetBoneData(u16 bone_id)
    {
        R_ASSERT1_CURE(bones && bone_id < LL_BoneCount(), { return nullptr; });
        CBoneData* bd = ((*bones)[bone_id]);
        return bd;
    }
    u16 LL_BoneCount() const override { return u16(bones->size()); }
    u16 LL_VisibleBoneCount() override { return u16(m_visible_bones.count(LL_BoneCount())); }
    ICF Fmatrix& LL_GetTransform(u16 bone_id) override { return LL_GetBoneInstance(bone_id).mTransform; }
    ICF const Fmatrix& LL_GetTransform(u16 bone_id) const override { return LL_GetBoneInstance(bone_id).mTransform; }
    ICF const Fmatrix& LL_GetTransform_R(u16 bone_id) const override { return m_palette[bone_id]; }
    Fobb& LL_GetBox(u16 bone_id) override
    {
        VERIFY(bone_id < LL_BoneCount());
        return (*bones)[bone_id]->obb;
    }
    const Fbox& GetBox() const override { return m_pose_box; }
    void LL_GetBindTransform(xr_vector<Fmatrix>& matrices) override;
    int LL_GetBoneGroups(xr_vector<xr_vector<u16>>& groups) override;

    u16 LL_GetBoneRoot() override { return iRoot; }
    void LL_SetBoneRoot(u16 bone_id) override
    {
        R_ASSERT1_CURE(bone_id < LL_BoneCount(), { return; });
        iRoot = bone_id;
    }

    BOOL LL_GetBoneVisible(u16 bone_id) override
    {
        R_ASSERT1_CURE(bone_id < LL_BoneCount(), { return false; });
        return m_visible_bones.test(bone_id);
    }
    void LL_SetBoneVisible(u16 bone_id, BOOL val, BOOL bRecursive) override;
    u64 LL_GetBonesVisible() override { return m_visible_bones.low(); }
    u32 LL_GetBonesVisibleStamp() const override { return m_visible_stamp; }
    void LL_SetBonesVisible(u64 mask) override;

    // Main functionality
    void CalculateBones(BOOL bForceExact = FALSE) override; // Recalculate skeleton
    void CalculateBones_Invalidate() override;
    void FollowPose(IKinematics* source) override;
    void HoldPose(bool hold) override;
    poses::LayerId AddLayer(const poses::Layer& layer) override;
    void SetLayer(poses::LayerId id, const Fmatrix& value) override;
    void WeighLayer(poses::LayerId id, poses::LayerWeight by, const CBlend* motion) override;
    void RemoveLayer(poses::LayerId& id) override;
    void ClearLayers() override;
    void Callback(UpdateCallback C, void* Param) override
    {
        Update_Callback = C;
        Update_Callback_Param = Param;
    }

    // Callback: data manipulation
    void SetUpdateCallback(UpdateCallback pCallback) override { Update_Callback = pCallback; }
    void SetUpdateCallbackParam(void* pCallbackParam) override { Update_Callback_Param = pCallbackParam; }
    UpdateCallback GetUpdateCallback() override { return Update_Callback; }
    void* GetUpdateCallbackParam() override { return Update_Callback_Param; }
// debug
#ifdef DEBUG
    void DebugRender(Fmatrix& XFORM) override;

protected:
    shared_str getDebugName() override { return dbg_name; }

public:
#endif

    // General "Visual" stuff
    void Copy(dxRender_Visual* pFrom) override;
    void Load(const char* N, IReader* data, u32 dwFlags) override;
    void Spawn() override;
    void Depart() override;
    void Release() override;

    IKinematicsAnimated* dcast_PKinematicsAnimated() override { return nullptr; }
    IRenderVisual* dcast_RenderVisual() override { return this; }
    IKinematics* dcast_PKinematics() override { return this; }
    //virtual CKinematics* dcast_PKinematics() { return this; }

    virtual u32 mem_usage(bool bInstance)
    {
        u32 sz = sizeof(*this);
        sz += bone_instances ? bone_instances->mem_usage() : 0;
        sz += u32(m_palette.capacity() * sizeof(Fmatrix));
        if (!bInstance)
        {
            for (vecBonesIt b_it = bones->begin(); b_it != bones->end(); ++b_it)
                sz += sizeof(vecBones::value_type) + (*b_it)->mem_usage();
        }
        return sz;
    }

    // The bones of the frame and of the previous one (Skinning.cpp).
    SkinPose& skin_pose() { return m_skin_pose; }
    // Motion vectors (shaders/r3/da_velocity.h): the world matrix this instance was drawn with on
    // the previous frame. Advanced once a frame by its first draw in the main scene pass
    // (CSkeletonX::_Render). After a gap in drawing, a history reset or a jump the previous world
    // is the current one: no motion is a few pixels wrong, a stale world is half a screen wrong.
    void motion_advance(const Fmatrix& world);
    const Fmatrix& motion_world_prev() const { return m_motion.world_prev; }

private:
    bool m_is_original_lod;

    struct motion_history
    {
        u32 frame{ u32(-1) }; // the frame world_cur was taken on; -1: never
        Fmatrix world_prev{ Fidentity };
        Fmatrix world_cur{ Fidentity };
    };
    motion_history m_motion;
    SkinPose m_skin_pose;
};

IC CKinematics* PCKinematics(dxRender_Visual* V) { return V ? (CKinematics*)V->dcast_PKinematics() : nullptr; }
} // namespace xray::render
