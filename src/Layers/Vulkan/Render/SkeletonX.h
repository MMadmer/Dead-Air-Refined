// SkeletonX.h: a part of a skeleton's mesh.
//
//////////////////////////////////////////////////////////////////////
#pragma once

#include "SkeletonCustom.h"
#include "SkinVertex.h"
#include "Skinning.h"

struct SEnumVerticesCallback;

namespace xray::render
{
class CKinematics;
class Fvisual;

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

    void _Copy(CSkeletonX* V);
    SkeletonFileVertices _Load(const char* N, IReader* data, u32& vCount);
    void _Load_hw(Fvisual& V);
    void _Render(CBackend& cmd_list, const VisualDraw& draw);

    // The triangles the part draws at its full detail.
    virtual Faces _Faces() = 0;

private:
    // The vertex in the pose the skeleton stands in now.
    Fvector posed(const SkinVertex& v) const;

public:
    virtual ~CSkeletonX() = default;

    bool has_visible_bones() const;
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
