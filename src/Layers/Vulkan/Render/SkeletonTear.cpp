// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A model that has lost limbs: the parts of its mesh the loss goes through are drawn by cut ones of its own, and flesh
// closes the holes. The parts it was copied with come back when it leaves for the pool or is torn anew.
#include "stdafx.h"

#include "da_decals.h"
#include "FSkinned.h"
#include "ModelRest.h"
#include "SkeletonCustom.h"
#include "SkinStrands.h"
#include "xrCore/FMesh.hpp"

namespace xray::render
{
bool CSkeletonX::partly_on(const BoneSet& gone) const
{
    bool lost = false, left = false;
    for (u32 i = 0; i < BonesUsed.size(); ++i)
        (gone.test(BonesUsed[i]) ? lost : left) = true;
    return lost && left;
}

bool CSkeletonX::on_any(const BoneSet& bones) const
{
    for (u32 i = 0; i < BonesUsed.size(); ++i)
        if (bones.test(BonesUsed[i]))
            return true;
    return false;
}

SkinMesh CSkeletonX::cut_by(SkinCut& cut, const std::span<const StrandBones> strands)
{
    std::span<const SkinVertex> vertices(*Vertices, Vertices.size());
    xr_vector<SkinVertex> parted;
    if (!strands.empty())
    {
        parted.assign(vertices.begin(), vertices.end());
        for (const StrandBones& bones : strands)
            bones.take(parted);
        vertices = parted;
    }
    const Faces faces = _Faces();
    const u16* const indices =
        static_cast<const u16*>(faces.mesh.p_rm_Indices->Map(0, faces.mesh.dwPrimitives * 3, true)) + faces.first_index;
    SkinMesh left = cut.cut(vertices, {indices, faces.index_count});
    faces.mesh.p_rm_Indices->Unmap();
    for (const StrandBones& bones : strands)
        bones.give_back(left.vertices);
    return left;
}

CSkeletonX_ST* CSkeletonX_ST::made_of(
    const SkinMesh& mesh, const ref_shader& surface, const vis_data& bounds, CKinematics& parent)
{
    auto* const part = xr_new<CSkeletonX_ST>();
    part->Type = MT_SKELETON_GEOMDEF_ST;
    part->shader = surface;
    part->vis = bounds;
    part->vCount = u32(mesh.vertices.size());
    part->iCount = u32(mesh.indices.size());
    part->dwPrimitives = part->iCount / 3;
    part->p_rm_Indices = xr_new<IndexStagingBuffer>();
    part->p_rm_Indices->CreateInPool(RImplementation.ModelGeometry, mesh.indices.data(), part->iCount, true);
    part->iBase = part->p_rm_Indices->First();
    part->hold(mesh.vertices);
    part->_Load_hw(*part);
    part->list_own_faces(parent, mesh.indices);
    return part;
}

void CKinematics::make_whole()
{
    if (m_torn_parts.empty() && m_whole_parts.empty())
        return;
    for (xr_vector<CRenderVisual*>* const parts : {&children, &children_invisible})
        std::erase_if(*parts, [&](CRenderVisual* const part) { return std::ranges::contains(m_torn_parts, part); });
    for (CRenderVisual*& part : m_torn_parts)
        RImplementation.model_Delete(reinterpret_cast<IRenderVisual*&>(part), false);
    m_torn_parts.clear();
    children.insert(children.end(), m_whole_parts.begin(), m_whole_parts.end());
    m_whole_parts.clear();
    Visibility_Invalidate();
}

void CKinematics::flesh_surface(ref_shader& into)
{
    ModelRest::skinned(true);
    ModelRest::surface(into, "models\\model", g_torn_limb->flesh.c_str());
    ModelRest::skinned(false);
}

xr_vector<SkinCut::Bone> CKinematics::bind_places() const
{
    xr_vector<SkinCut::Bone> skeleton(LL_BoneCount());
    for (u16 bone = 0; bone < LL_BoneCount(); ++bone)
    {
        const CBoneData& data = *(*bones)[bone];
        skeleton[bone] = {data.GetParentID(), Fmatrix().invert(data.m2b_transform).c,
            &RImplementation.m_flesh_slices.of(data.name.c_str())};
    }
    return skeleton;
}

const CKinematics::Fingers& CKinematics::fingers_of(const u16 bone)
{
    const auto [at, fresh] = m_fingers->try_emplace(bone);
    Fingers& fingers = at->second;
    if (!fresh)
        return fingers;
    xr_vector<SkinVertex> corners;
    for (const auto* const parts : {&children, &children_invisible, &m_whole_parts})
        for (CRenderVisual* const part : *parts)
            if (CSkeletonX* const skin = skeleton_part(part); skin && !std::ranges::contains(m_torn_parts, part))
                skin->TakeFaces(corners);
    fingers.mesh = std::make_unique<SkinStrands>(bind_places(), bone, corners);
    const Fmatrix& to_bone = (*bones)[bone]->m2b_transform;
    for (u32 strand = 0; strand < fingers.mesh->count(); ++strand)
    {
        Strand& told = fingers.told.emplace_back();
        to_bone.transform_tiny(told.root, fingers.mesh->root(strand));
        told.least.set(flt_max, flt_max, flt_max);
        told.most.set(-flt_max, -flt_max, -flt_max);
    }
    fingers.mesh->each_place([&](const u32 strand, const Fvector& place) {
        Fvector own;
        to_bone.transform_tiny(own, place);
        fingers.told[strand].least.min(own);
        fingers.told[strand].most.max(own);
    });
    return fingers;
}

void CKinematics::LL_Tear(const BoneSet& gone, const std::span<const std::pair<u16, u16>> strands)
{
    ScopeLock lock(&m_pose_lock);
    make_whole();

    xr_vector<SkinCut::Bone> skeleton = bind_places();
    BoneSet lost = gone, parted;
    xr_vector<u16> on;
    xr_vector<StrandBones> own_bones;
    for (const auto& [bone, number] : strands)
    {
        if (bone >= LL_BoneCount())
            continue;
        const SkinStrands& mesh = *fingers_of(bone).mesh;
        auto known = std::ranges::find(on, bone);
        if (number >= mesh.count() ||
            (known == on.end() && skeleton.size() + mesh.count() * mesh.branch().size() > BoneSet::capacity))
            continue;
        if (known == on.end())
        {
            known = on.insert(on.end(), bone);
            own_bones.emplace_back(mesh, skeleton);
            for (const u16 below : mesh.branch())
                parted.set(below);
        }
        lost |= own_bones[known - on.begin()].of(number);
    }
    lost |= parted; // the strands stand for them
    // Most models look along Z, and those whose left is where the others have the right look against it.
    const pcstr left_thigh = g_torn_limb->left_thigh.c_str();
    const auto left = std::ranges::find_if(*bones, [&](const CBoneData* bone) { return strstr(bone->name.c_str(), left_thigh); });
    const bool turned = left != bones->end() && skeleton[(*left)->GetSelfID()].place.x > 0.f;
    SkinCut cut(skeleton, lost, {0.f, 0.f, turned ? -1.f : 1.f});
    for (xr_vector<CRenderVisual*>* const parts : {&children, &children_invisible})
    {
        for (CRenderVisual*& part : *parts)
        {
            CSkeletonX* const skin = skeleton_part(part);
            if (!skin || (!skin->partly_on(gone) && !skin->on_any(parted)))
                continue;
            const SkinMesh left = skin->cut_by(cut, own_bones);
            m_whole_parts.push_back(part);
            part = left.indices.empty() ?
                nullptr :
                m_torn_parts.emplace_back(CSkeletonX_ST::made_of(left, part->shader, part->vis, *this));
        }
        std::erase(*parts, nullptr);
    }
    if (SkinMesh flesh = cut.flesh(); !flesh.indices.empty())
    {
        for (const StrandBones& strand : own_bones)
            strand.give_back(flesh.vertices);
        ref_shader meat;
        flesh_surface(meat);
        children.push_back(m_torn_parts.emplace_back(CSkeletonX_ST::made_of(flesh, meat, vis, *this)));
    }
    da_decals_remove(*this, lost);
    Visibility_Invalidate();
    CalculateBones_Invalidate();
}
} // namespace xray::render
