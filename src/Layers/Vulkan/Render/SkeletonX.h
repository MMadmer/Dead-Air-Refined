// SkeletonX.h: a part of a skeleton's mesh.
//
//////////////////////////////////////////////////////////////////////
#pragma once

#include "SkeletonCustom.h"
#include "SkinVertex.h"
#include "Skinning.h"

#include <span>

struct SEnumVerticesCallback;

namespace xray::render
{
struct DaAutoLod;

class CKinematics;
class Fvisual;
class SkinCut;
class StrandBones;
struct SkinMesh;

// The vertices of a model file (OGF_VERTICES) in whichever of its four link formats.
struct SkeletonFileVertices
{
    struct Vertex
    {
        Fvector P;
        Fvector frame[3]; // the normal, the tangent, the binormal
        Fvector2 tc;
        u16 bone[kSkinLinks];
        float weight[kSkinLinks];
    };

    const void* data{};
    u32 links{};
    u32 count{};

    Vertex operator[](u32 i) const;
};

// The vertices in the bind pose are kept for what the processor asks of them: bullets, marks, the bones' boxes. The
// screen, the shadow maps and the rays take a part that rides one bone as it is, with that bone's matrix, and any other
// one from the frame's skinned vertices (Skinning.h).
class CSkeletonX
{
protected:
    struct Faces
    {
        Fvisual& mesh;
        u32 first_index; // in the host's copy of the mesh's indices
        u32 index_count;
    };

    CKinematics* Parent{}; // set by the parent
    u16 ChildIDX{u16(-1)};
    u16 m_rigid_bone{BI_NONE};
    ref_smem<SkinVertex> Vertices; // shared
    ref_smem<u16> BonesUsed; // shared: the bones the vertices hang on
    SkinPart m_skin;
    // The faces of every bone when the part is not one of the model's, whose bones list them (CBoneData::child_faces).
    CBoneData::ChildFacesVec m_own_faces;

    void _Copy(CSkeletonX* V);
    void hold(std::span<const SkinVertex> vertices);
    void list_own_faces(CKinematics& parent, std::span<const u16> indices);
    SkeletonFileVertices _Load(const char* N, IReader* data, u32& vCount);
    void _Load_hw(Fvisual& V);
    void _Render(CBackend& cmd_list, const VisualDraw& draw);

    // The triangles the part draws at its full detail.
    virtual Faces _Faces() = 0;

private:
    // The vertex in the pose the skeleton stands in now.
    Fvector posed(const SkinVertex& v) const;
    const CBoneData::FacesVec& faces_of(u16 bone) const;
    // `list(bone, face)`: a bone's faces in their order, each once.
    template <typename List>
    void each_bone_face(std::span<const u16> indices, const List& list) const;

public:
    virtual ~CSkeletonX() = default;

    bool has_visible_bones() const;
    // Some of the bones it hangs on are of these, some are not.
    bool partly_on(const BoneSet& gone) const;
    bool on_any(const BoneSet& bones) const;
    SkinMesh cut_by(SkinCut& cut, std::span<const StrandBones> strands);
    // The part rides one bone.
    bool rigid() const { return m_rigid_bone != BI_NONE; }
    u16 rigid_bone() const { return m_rigid_bone; }
    const Fmatrix& rigid_place() const; // of its one bone in the model
    // From the model's world to the bone's, this frame's and the one before.
    void set_rigid_world(CBackend& cmd_list) const;
    const SkinPart& skin() const { return m_skin; }
    // The frame's vertices of a part that is not rigid (skinning_place).
    bool skinned_place(SkinPlace& place) { return skinning_place(*Parent, m_skin, place); }
    // A view listed the part: it is skinned with the others, before the frame draws.
    void listed()
    {
        SkinPlace place;
        if (!rigid())
            skinned_place(place);
    }

    // What it keeps for the processor, shared by its instances.
    size_t mem_usage() const { return Vertices.size() * sizeof(SkinVertex) + BonesUsed.size() * sizeof(u16); }

    void SetParent(CKinematics* K) { Parent = K; }
    void AfterLoad(CKinematics* parent, u16 child_idx);
    void EnumBoneVertices(SEnumVerticesCallback& C, u16 bone_id);
    // The corners of all its triangles, three for each.
    void TakeFaces(xr_vector<SkinVertex>& corners);
    // Its levels of detail for many who are drawn at once (da_autolod.h), the caller's; none for a part that is small.
    // The game thread.
    DaAutoLod* chain_of_many();
    BOOL PickBone(IKinematics::pick_result& r, float dist, const Fvector& start, const Fvector& dir, u16 bone_id);

    // A face of the skin a ray met.
    struct PickedFace
    {
        SkinVertex face[3];
        Fvector tri[3]; // in the pose the skeleton stands in now
        float u, v; // the shares of the second and the third vertex
        float range;
    };
    // The nearest of the bone's faces the ray meets, no farther than `nearest.range`: clothes fold over one another.
    bool PickFace(PickedFace& nearest, const Fvector& start, const Fvector& dir, u16 bone_id);
};
} // namespace xray::render
