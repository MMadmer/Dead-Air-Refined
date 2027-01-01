#pragma once

#include "FHierrarhyVisual.h"
#include "RetroLight.h"
#include "da_decal_marks.h"
#include "SkinStrands.h"
#include "SkinVertex.h"
#include "Skinning.h"
#include "xrCore/Animation/Bone.hpp"
#include "xrCore/Animation/BoneTree.h"
#include "xrCore/Animation/PosePhase.h"
#include "xrCore/Animation/PoseStamp.h"
#include "xrCore/Tuning.h"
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
class ImpostorCard;

// configs\engine\body_surface.ltx.
struct BodySurface
{
    u32 points, levels;
    float placed;

    void Read(const Tuning::Section& in)
    {
        in(points, "points", 1);
        in(levels, "levels", 1, 8);
        in(placed, "placed");
    }
};
inline const Tuning::Table<BodySurface> g_body_surface{"engine_body_surface"};

//////////////////////////////////////////////////////////////////

class CKinematics : public FHierrarhyVisual, public IKinematics, public poses::Posed
{
    using inherited = FHierrarhyVisual;
    friend class CBoneData;
    friend class CSkeletonX;

public:
    void PlaceBones(float ahead = 0.f) override;
    void Bone_GetAnimPos(Fmatrix& pos, u16 id, u8 channel_mask, bool bare, std::span<const poses::Layer> over = {},
        float ahead = 0.f) override;

    virtual void OnCalculateBones() {}

public:
    CRenderVisual* m_lod;

protected:
    xr_vector<CRenderVisual*> children_invisible;
    // Of a torn model (SkeletonTear.cpp): the parts cut for it, which are among its children, and those they stand for.
    xr_vector<CRenderVisual*> m_torn_parts, m_whole_parts;

    // Globals
    CInifile* pUserData;
    CBoneInstance* bone_instances; // bone instances
    vecBones* bones; // all bones (shared)
    BoneTree* m_tree{}; // the order they are placed in (shared)
    struct Strewn
    {
        std::once_flag once;
        xr_vector<SkinPoint> points;
    };
    std::shared_ptr<Strewn> m_strewn = std::make_shared<Strewn>(); // SkinPoints, made for the first who asks (shared)
    // Of the bones somebody asked about: LL_Strands (shared).
    struct Fingers
    {
        std::unique_ptr<SkinStrands> mesh;
        xr_vector<Strand> told;
    };
    std::shared_ptr<xr_map<u16, Fingers>> m_fingers = std::make_shared<xr_map<u16, Fingers>>();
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
    u64 m_pose_stamp{}; // what the pose was made of, zero when that cannot be told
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
    void make_whole();
    xr_vector<SkinCut::Bone> bind_places() const; // of the bones in the model
    const Fingers& fingers_of(u16 bone);

    void LL_Validate();

    // What a bone is made of: the motions of these channels and what is declared over them, or the bare motions under a
    // list of layers. The motions are taken so many seconds ahead of where they are.
    struct BoneSources
    {
        u8 channels{u8(-1)};
        bool bare{};
        std::span<const poses::Layer> over;
        float ahead{};
    };
    // Where the motions have these bones about their parents.
    virtual void motion_places(const BoneSet& moved, const BoneSources& sources, Fmatrix* places);
    // What the motions give to the pose of this moment.
    virtual void tell_motions(poses::PoseStamp& /*stamp*/) const {}

private:
    bool read_bones(pcstr model, IReader& data);

    bool pose_is_current() const;
    bool renew_pose();
    u64 pose_stamp(u32 epoch) const;
    bool moved_by_motions(u16 id, const BoneSources& sources) const;
    void place_from(u16 root, float ahead = 0.f);
    void place_bone(u16 id, CBoneInstance& bone, const Fmatrix& parent, const Fmatrix* by_motions, const BoneSources& sources);
    void build_palette();
    void build_bounds();
    void take_bounds();
    void hide_bone(u16 bone_id);

public:
    void pose_advance() override;
    void pose_make() override;
    void pose_bound() override;
    void pose_settle() override;

    UpdateCallback Update_Callback;
    void* Update_Callback_Param;

public:
    // The frame the main view last listed it in, not in the hands of anybody: what its marks are drawn by (da_decals.h).
    u32 shown_frame{u32(-1)};
    // It has carried marks since it was spawned (da_decals.cpp).
    bool marked{};
    // Its eyes that return the light of a lamp, in the pose it rests in (da_retro.h).
    xr_vector<retro::Eye> eyes;
    // What stands for it far away (da_impostors.h), none before it was nearly there.
    std::atomic<ImpostorCard*> impostor_card{};

    // Where a ray of the world meets the skin, in the pose it stands in: the place and the way of the ray in the space of
    // the model, and what the place holds on to.
    struct SkinHit
    {
        Fvector point, normal, direction;
        float range;
        u32 child; // of the model
        DecalHold hold;
    };
    bool PickSkin(const Fmatrix& parent_xform, const Fvector& start, const Fvector& dir, SkinHit& hit);

public:
    bool PickBone(const Fmatrix& parent_xform, IKinematics::pick_result& r, float dist, const Fvector& start,
        const Fvector& dir, u16 bone_id) override;
    void EnumBoneVertices(SEnumVerticesCallback& C, u16 bone_id) override;
    std::shared_ptr<const xr_vector<SkinPoint>> SkinPoints() override;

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
    u16 LL_VisibleBoneCount() override { return u16(m_visible_bones.count()); }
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

    BOOL LL_GetBoneVisible(u16 bone_id) const override
    {
        R_ASSERT1_CURE(bone_id < LL_BoneCount(), { return false; });
        return m_visible_bones.test(bone_id);
    }
    void LL_SetBoneVisible(u16 bone_id, BOOL val, BOOL bRecursive) override;
    const BoneSet& LL_GetBonesVisible() const override { return m_visible_bones; }
    u32 LL_GetBonesVisibleStamp() const override { return m_visible_stamp; }
    void LL_SetBonesVisible(const BoneSet& shown) override;
    void LL_LoadBonesVisible(u64 saved) override;
    const xr_vector<Strand>& LL_Strands(u16 bone) override { return fingers_of(bone).told; }
    void LL_Tear(const BoneSet& gone, std::span<const std::pair<u16, u16>> strands = {}) override;
    static void flesh_surface(ref_shader& into);
    // It is not the mesh of its model any more.
    bool torn() const { return !m_whole_parts.empty(); }

    // Main functionality
    void CalculateBones(BOOL bForceExact = FALSE) override; // Recalculate skeleton
    void CalculateBones_Invalidate() override;
    void AskPose() override;
    void FollowPose(IKinematics* source) override;
    void HoldPose(bool hold) override;
    poses::LayerId AddLayer(const poses::Layer& layer) override;
    void SetLayer(poses::LayerId id, const Fmatrix& value) override;
    void WeighLayer(poses::LayerId id, poses::LayerWeight by, const BlendRef& motion) override;
    void WeighLayer(poses::LayerId id, float weight) override;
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

    // General "Visual" stuff
    void Copy(CRenderVisual* pFrom) override;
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
                sz += u32(sizeof(vecBones::value_type) + (*b_it)->mem_usage());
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
    void delete_impostor_card();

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

IC CKinematics* PCKinematics(CRenderVisual* V) { return V ? (CKinematics*)V->dcast_PKinematics() : nullptr; }
} // namespace xray::render
