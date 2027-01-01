// SkeletonX.cpp: a part of a skeleton's mesh.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#pragma hdrstop

#include "SkeletonX.h"
#include "FVisual.h"
#include "Layers/Vulkan/Backend/BufferUtils.h"
#include "ModelRest.h"
#include "da_autolod.h"
#include "xrCore/FMesh.hpp"
#include "xrCDB/Intersect.hpp"
#include "xrEngine/EnnumerateVertices.h"

#include <bitset>
#include <memory>

namespace xray::render
{
namespace
{
template <typename T>
void read_vertex(SkeletonFileVertices::Vertex& out, const T& v)
{
    out.P = v.P;
    out.frame[0] = v.N;
    out.frame[1] = v.T;
    out.frame[2] = v.B;
    out.tc = {v.u, v.v};
}

// A rigid part's vertex under a skin.h that unpacks its inputs: the position and the texture coordinates once more, as
// v_model_skinned_0 takes them there.
struct QuantisedVertex : SkinnedVertex
{
    s16 P16[4];
    s16 tc16[2];
};
static_assert(sizeof(QuantisedVertex) == 44);

s16 quantised(float v, float range) { return s16(std::clamp(iFloor(v * (32767.f / range)), -32768, 32767)); }

// POSITION1 and POSITION2 are the previous frame's position and the bind pose's: the bind pose itself in a rigid part,
// whose motion is its bone's matrix.
constexpr VertexElement skin_frame_1 = {0, 12, gvk::DECLTYPE_UDEC3, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_NORMAL, 0};
constexpr VertexElement skin_frame_2 = {0, 16, gvk::DECLTYPE_UDEC3, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_TANGENT, 0};
constexpr VertexElement skin_frame_3 = {0, 20, gvk::DECLTYPE_UDEC3, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_BINORMAL, 0};

constexpr VertexElement skinned_decl[] = {
    {0, 0, gvk::DECLTYPE_FLOAT3, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_POSITION, 0},
    skin_frame_1, skin_frame_2, skin_frame_3,
    {0, 24, gvk::DECLTYPE_FLOAT2, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_TEXCOORD, 0},
    {1, 0, gvk::DECLTYPE_FLOAT3, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_POSITION, 1},
    {1, 12, gvk::DECLTYPE_FLOAT3, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_POSITION, 2},
    gvk::DECL_END()};
constexpr VertexElement skinned_quantised_decl[] = {
    {1, 24, gvk::DECLTYPE_SHORT4, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_POSITION, 0},
    skin_frame_1, skin_frame_2, skin_frame_3,
    {1, 32, gvk::DECLTYPE_SHORT2, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_TEXCOORD, 0},
    {1, 0, gvk::DECLTYPE_FLOAT3, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_POSITION, 1},
    {1, 12, gvk::DECLTYPE_FLOAT3, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_POSITION, 2},
    gvk::DECL_END()};
constexpr VertexElement rigid_decl[] = {
    {0, 0, gvk::DECLTYPE_FLOAT3, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_POSITION, 0},
    skin_frame_1, skin_frame_2, skin_frame_3,
    {0, 24, gvk::DECLTYPE_FLOAT2, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_TEXCOORD, 0},
    {0, 0, gvk::DECLTYPE_FLOAT3, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_POSITION, 1},
    {0, 0, gvk::DECLTYPE_FLOAT3, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_POSITION, 2},
    gvk::DECL_END()};
constexpr VertexElement rigid_quantised_decl[] = {
    {0, 32, gvk::DECLTYPE_SHORT4, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_POSITION, 0},
    skin_frame_1, skin_frame_2, skin_frame_3,
    {0, 40, gvk::DECLTYPE_SHORT2, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_TEXCOORD, 0},
    {0, 0, gvk::DECLTYPE_FLOAT3, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_POSITION, 1},
    {0, 0, gvk::DECLTYPE_FLOAT3, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_POSITION, 2},
    gvk::DECL_END()};

SkinnedVertex rigid_vertex(const SkinVertex& v) { return {v.P, {v.frame[0], v.frame[1], v.frame[2]}, v.tc}; }
} // namespace

SkeletonFileVertices::Vertex SkeletonFileVertices::operator[](u32 i) const
{
    Vertex out{};
    switch (links)
    {
    case 1:
    {
        const vertBoned1W& v = static_cast<const vertBoned1W*>(data)[i];
        read_vertex(out, v);
        out.bone[0] = u16(v.matrix);
        out.weight[0] = 1.f;
        break;
    }
    case 2:
    {
        // The file's weight is the second bone's.
        const vertBoned2W& v = static_cast<const vertBoned2W*>(data)[i];
        read_vertex(out, v);
        out.bone[0] = v.matrix0;
        out.bone[1] = v.matrix1;
        out.weight[0] = 1.f - v.w;
        out.weight[1] = v.w;
        break;
    }
    case 3:
    {
        const vertBoned3W& v = static_cast<const vertBoned3W*>(data)[i];
        read_vertex(out, v);
        std::copy_n(v.m, 3, out.bone);
        std::copy_n(v.w, 2, out.weight);
        out.weight[2] = 1.f - v.w[0] - v.w[1];
        break;
    }
    case 4:
    {
        const vertBoned4W& v = static_cast<const vertBoned4W*>(data)[i];
        read_vertex(out, v);
        std::copy_n(v.m, 4, out.bone);
        std::copy_n(v.w, 3, out.weight);
        out.weight[3] = 1.f - v.w[0] - v.w[1] - v.w[2];
        break;
    }
    default: NODEFAULT;
    }
    return out;
}

//////////////////////////////////////////////////////////////////////
// Body Part
//////////////////////////////////////////////////////////////////////
SkeletonFileVertices CSkeletonX::_Load(const char* N, IReader* data, u32& vCount)
{
    R_ASSERT(data->find_chunk(OGF_VERTICES));
    SkeletonFileVertices file;
    switch (data->r_u32())
    {
    case OGF_VERTEXFORMAT_FVF_1L:
    case 1: file.links = 1; break;
    case OGF_VERTEXFORMAT_FVF_2L:
    case 2: file.links = 2; break;
    case OGF_VERTEXFORMAT_FVF_3L:
    case 3: file.links = 3; break;
    case OGF_VERTEXFORMAT_FVF_4L:
    case 4: file.links = 4; break;
    default: xrDebug::Fatal(DEBUG_INFO, "Invalid vertex type in skinned model '%s'", N);
    }
    constexpr size_t strides[] = {sizeof(vertBoned1W), sizeof(vertBoned2W), sizeof(vertBoned3W), sizeof(vertBoned4W)};
    const u32 count = data->r_u32();
    file.count = vCount = data->whole(count, strides[file.links - 1]);
    file.data = data->pointer();

    xr_vector<SkinVertex> vertices(vCount);
    for (u32 i = 0; i < vCount; ++i)
    {
        const SkeletonFileVertices::Vertex v = file[i];
        SkinVertex& out = vertices[i];
        out.P = v.P;
        out.tc = v.tc;
        skin_pack_frame(v.frame, out.frame);
        skin_set_links(out, v.bone, v.weight, file.links);
    }
    hold(vertices);

    // The shaders see one kind of skeleton part: a vertex in the space of the world matrix.
    ModelRest::skinned(true);
    return file;
}

void CSkeletonX::hold(const std::span<const SkinVertex> vertices)
{
    xr_vector<u16> bones;
    const auto met = std::make_unique<std::bitset<size_t(1) << 16>>();
    for (const SkinVertex& vertex : vertices)
    {
        for (const u16 bone : vertex.bone)
        {
            if (!met->test(bone))
            {
                met->set(bone);
                bones.push_back(bone);
            }
        }
    }
    if (bones.size() == 1)
        m_rigid_bone = bones.front();
    BonesUsed.create(crc32(bones.data(), u32(bones.size() * sizeof(u16))), u32(bones.size()), bones.data());
    Vertices.create(crc32(vertices.data(), u32(vertices.size_bytes())), u32(vertices.size()), vertices.data());
}

void CSkeletonX::_Load_hw(Fvisual& V)
{
    const u32 count = V.vCount;
    const bool quantise = !RImplementation.m_hq_skinning;
    V.p_rm_Vertices = xr_new<VertexStagingBuffer>();
    if (rigid() && quantise)
    {
        xr_vector<QuantisedVertex> vertices(count);
        for (u32 i = 0; i < count; ++i)
        {
            const SkinVertex& v = Vertices[i];
            static_cast<SkinnedVertex&>(vertices[i]) = rigid_vertex(v);
            vertices[i].P16[0] = quantised(v.P.x, 12.f);
            vertices[i].P16[1] = quantised(v.P.y, 12.f);
            vertices[i].P16[2] = quantised(v.P.z, 12.f);
            vertices[i].P16[3] = 1;
            vertices[i].tc16[0] = quantised(v.tc.x, 16.f);
            vertices[i].tc16[1] = quantised(v.tc.y, 16.f);
        }
        V.vStride = sizeof(QuantisedVertex);
        V.p_rm_Vertices->CreateInPool(RImplementation.ModelGeometry, vertices.data(), count, V.vStride);
    }
    else if (rigid())
    {
        xr_vector<SkinnedVertex> vertices(count);
        for (u32 i = 0; i < count; ++i)
            vertices[i] = rigid_vertex(Vertices[i]);
        V.vStride = sizeof(SkinnedVertex);
        V.p_rm_Vertices->CreateInPool(RImplementation.ModelGeometry, vertices.data(), count, V.vStride);
    }
    else
    {
        V.vStride = sizeof(SkinVertex);
        V.p_rm_Vertices->CreateInPool(RImplementation.ModelGeometry, *Vertices, count, V.vStride);
        m_skin.source = *V.p_rm_Vertices;
        m_skin.first = V.p_rm_Vertices->First();
        m_skin.vertices = count;
    }
    V.vBase = V.p_rm_Vertices->First();
    const VertexElement* decl = rigid() ? (quantise ? rigid_quantised_decl : rigid_decl) :
                                          (quantise ? skinned_quantised_decl : skinned_decl);
    ModelRest::geometry(V.rm_geom, decl, *V.p_rm_Vertices, *V.p_rm_Indices);
}

void CSkeletonX::_Copy(CSkeletonX* B)
{
    Parent = nullptr;
    ChildIDX = B->ChildIDX;
    m_rigid_bone = B->m_rigid_bone;
    Vertices = B->Vertices;
    BonesUsed = B->BonesUsed;
    m_skin.source = B->m_skin.source;
    m_skin.first = B->m_skin.first;
    m_skin.vertices = B->m_skin.vertices;
}

void CSkeletonX::AfterLoad(CKinematics* parent, u16 child_idx)
{
    SetParent(parent);
    ChildIDX = child_idx;

    const u16 bone_count = Parent->LL_BoneCount();
    for (u32 i = 0; i < BonesUsed.size(); ++i)
        R_ASSERT2(BonesUsed[i] < bone_count, "A vertex of a model hangs on a bone its skeleton lacks");

    const Faces faces = _Faces();
    const u16* const indices =
        static_cast<const u16*>(faces.mesh.p_rm_Indices->Map(0, faces.mesh.dwPrimitives * 3, true)) + faces.first_index;
    each_bone_face({indices, faces.index_count}, [&](const u16 bone, const u16 face) {
        CBoneData& data = Parent->LL_GetData(bone);
        const CBoneData::FacesVec& listed = data.child_faces[ChildIDX];
        if (listed.empty() || listed.back() != face)
            data.AppendFace(ChildIDX, face);
    });
    faces.mesh.p_rm_Indices->Unmap();
}

void CSkeletonX::list_own_faces(CKinematics& parent, const std::span<const u16> indices)
{
    SetParent(&parent);
    m_own_faces.resize(parent.LL_BoneCount());
    each_bone_face(indices, [&](const u16 bone, const u16 face) {
        CBoneData::FacesVec& listed = m_own_faces[bone];
        if (listed.empty() || listed.back() != face)
            listed.push_back(face);
    });
}

// Another corner or another link that names the bone finds the face last in its list. A face past what the lists number
// has no name in them.
template <typename List>
void CSkeletonX::each_bone_face(const std::span<const u16> indices, const List& list) const
{
    const u32 face_count = std::min(u32(indices.size() / 3), u32(type_max<u16>) + 1);
    for (u32 face = 0; face < face_count; ++face)
        for (u32 corner = 0; corner < 3; ++corner)
            for (const u16 bone : Vertices[indices[face * 3 + corner]].bone)
                list(bone, u16(face));
}

const CBoneData::FacesVec& CSkeletonX::faces_of(const u16 bone) const
{
    return m_own_faces.empty() ? Parent->LL_GetData(bone).child_faces[ChildIDX] : m_own_faces[bone];
}

bool CSkeletonX::has_visible_bones() const
{
    for (u32 i = 0; i < BonesUsed.size(); ++i)
    {
        if (Parent->LL_GetBoneVisible(BonesUsed[i]))
            return true;
    }
    return false;
}

const Fmatrix& CSkeletonX::rigid_place() const { return Parent->LL_GetTransform_R(m_rigid_bone); }

// Motion vectors (shaders/r3/da_velocity.h): a model moves and deforms on its own, so while the main scene draws them it
// reports the world and the pose of its previous frame.
void CSkeletonX::set_rigid_world(CBackend& cmd_list) const
{
    const bool motion = cmd_list.xforms.m_motion_pass;
    if (motion)
        Parent->motion_advance(cmd_list.xforms.m_w);
    cmd_list.xforms.set_W_part(rigid_place());
    if (motion)
    {
        Fmatrix W_prev;
        W_prev.mul_43(Parent->motion_world_prev(), skinning_previous_bones(*Parent)[m_rigid_bone]);
        cmd_list.xforms.set_W_prev(W_prev);
    }
}

void CSkeletonX::_Render(CBackend& cmd_list, const VisualDraw& draw)
{
    if (rigid())
    {
        set_rigid_world(cmd_list);
        cmd_list.set_Geometry(draw.geometry);
        cmd_list.Render(
            gvk::PT_TRIANGLELIST, draw.base_vertex, 0, draw.vertex_count, draw.start_index, draw.primitive_count);
        cmd_list.stat.r.s_dynamic_inst.add(draw.vertex_count);
    }
    else
    {
        if (cmd_list.xforms.m_motion_pass)
        {
            Parent->motion_advance(cmd_list.xforms.m_w);
            cmd_list.xforms.set_W_prev(Parent->motion_world_prev());
        }
        SkinPlace place;
        if (!skinned_place(place))
            return;
        if (cmd_list.context_id == CHW::IMM_CTX_ID)
            skinning_flush();
        cmd_list.set_Format(&*draw.geometry->dcl);
        cmd_list.set_Vertices(place.vertices, sizeof(SkinnedVertex));
        cmd_list.set_SecondStream(place.history, skinning_history_stride());
        cmd_list.set_Indices(draw.geometry->ib);
        cmd_list.Render(gvk::PT_TRIANGLELIST, place.base, 0, draw.vertex_count, draw.start_index, draw.primitive_count);
    }
    cmd_list.stat.r.s_dynamic.add(draw.vertex_count);
}

Fvector CSkeletonX::posed(const SkinVertex& v) const
{
    return skin_position(v, [this](u16 bone) -> const Fmatrix& { return Parent->LL_GetTransform_R(bone); });
}

void CSkeletonX::EnumBoneVertices(SEnumVerticesCallback& C, u16 bone_id)
{
    VERIFY(Parent);
    const Faces faces = _Faces();
    const u16* indices =
        static_cast<const u16*>(faces.mesh.p_rm_Indices->Map(0, faces.mesh.dwPrimitives * 3, true)) + faces.first_index;
    for (const u16 face : faces_of(bone_id))
    {
        for (u32 k = 0; k < 3; ++k)
            C(Vertices[indices[u32(face) * 3 + k]].P);
    }
    faces.mesh.p_rm_Indices->Unmap();
}

void CSkeletonX::TakeFaces(xr_vector<SkinVertex>& corners)
{
    const Faces faces = _Faces();
    const u16* indices =
        static_cast<const u16*>(faces.mesh.p_rm_Indices->Map(0, faces.mesh.dwPrimitives * 3, true)) + faces.first_index;
    corners.reserve(corners.size() + faces.index_count);
    for (u32 i = 0; i < faces.index_count; ++i)
        corners.push_back(Vertices[indices[i]]);
    faces.mesh.p_rm_Indices->Unmap();
}

DaAutoLod* CSkeletonX::chain_of_many()
{
    const Faces faces = _Faces();
    const u16* const indices =
        static_cast<const u16*>(faces.mesh.p_rm_Indices->Map(0, faces.mesh.dwPrimitives * 3, true)) + faces.first_index;
    const u32 count = Vertices.size();
    xr_vector<Fvector> places(count);
    xr_vector<float> attributes;
    xr_vector<u16> bones(count);
    attributes.reserve(size_t(count) * 11);
    for (u32 i = 0; i < count; ++i)
    {
        const SkinVertex& v = Vertices[i];
        places[i] = v.P;
        for (const u32 packed : v.frame)
        {
            const Fvector direction = skin_unpack_direction(packed);
            attributes.insert(attributes.end(), {direction.x, direction.y, direction.z});
        }
        attributes.insert(attributes.end(), {v.tc.x, v.tc.y});
        bones[i] = v.bone[std::max_element(v.weight, v.weight + kSkinLinks) - v.weight];
    }
    DaAutoLod* const chain = count ? da_autolod_request({.positions = &places.data()->x,
        .attributes = attributes.data(),
        .bones = bones.data(),
        .vertex_count = count,
        .indices = indices,
        .index_count = faces.index_count,
        .radius = faces.mesh.vis.sphere.R,
        .levels = g_body_surface->levels}) : nullptr;
    faces.mesh.p_rm_Indices->Unmap();
    if (chain)
        da_autolod_start(chain, *faces.mesh.rm_geom);
    return chain;
}

bool CSkeletonX::PickFace(PickedFace& nearest, const Fvector& start, const Fvector& dir, u16 bone_id)
{
    VERIFY(Parent);
    const Faces faces = _Faces();
    const u16* indices =
        static_cast<const u16*>(faces.mesh.p_rm_Indices->Map(0, faces.mesh.dwPrimitives * 3, true)) + faces.first_index;
    bool met = false;
    for (const u16 face : faces_of(bone_id))
    {
        Fvector tri[3];
        for (u32 k = 0; k < 3; ++k)
            tri[k] = posed(Vertices[indices[u32(face) * 3 + k]]);
        float u, v, range = flt_max;
        if (!CDB::TestRayTri(start, dir, tri, u, v, range, true) || range >= nearest.range)
            continue;
        met = true;
        nearest.range = range;
        nearest.u = u;
        nearest.v = v;
        for (u32 k = 0; k < 3; ++k)
        {
            nearest.tri[k] = tri[k];
            nearest.face[k] = Vertices[indices[u32(face) * 3 + k]];
        }
    }
    faces.mesh.p_rm_Indices->Unmap();
    return met;
}

BOOL CSkeletonX::PickBone(IKinematics::pick_result& r, float dist, const Fvector& start, const Fvector& dir, u16 bone_id)
{
    PickedFace nearest;
    nearest.range = dist;
    if (!PickFace(nearest, start, dir, bone_id))
        return FALSE;
    r.dist = nearest.range;
    std::copy(std::begin(nearest.tri), std::end(nearest.tri), r.tri);
    r.normal.mknormal(r.tri[0], r.tri[1], r.tri[2]);
    return TRUE;
}
} // namespace xray::render
