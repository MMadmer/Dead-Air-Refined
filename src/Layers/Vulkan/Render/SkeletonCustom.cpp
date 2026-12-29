//---------------------------------------------------------------------------
#include "stdafx.h"
#pragma hdrstop

#include "SkeletonCustom.h"
#include "ModelRest.h"
#include "FSkinned.h"
#include "SkeletonX.h"
#include "SkinVertex.h"
#include "da_decals.h"
#include "da_impostors.h"
#include "xrCore/FMesh.hpp"
#include "xrCore/Math/SurfaceSampler.h"
#include "xrCore/XMS/xms_assets.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "xrCDB/Intersect.hpp"
#include "xrCore/Threading/ScopeLock.hpp"


namespace xray::render
{

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////
u16 CKinematics::LL_BoneID(LPCSTR B)
{
    const auto I = std::lower_bound(bone_map_N->begin(), bone_map_N->end(), B, [](const auto& N, pcstr B)
    {
        return xr_strcmp(N.first.c_str(), B) < 0;
    });
    if (I == bone_map_N->end())
        return BI_NONE;
    if (0 != xr_strcmp(I->first.c_str(), B))
        return BI_NONE;
    return u16(I->second);
}

u16 CKinematics::LL_BoneID(const shared_str& B)
{
    const auto I = std::lower_bound(bone_map_P->begin(), bone_map_P->end(), B, [](const auto& N, const shared_str& B)
    {
        return N.first._get() < B._get();
    });
    if (I == bone_map_P->end())
        return BI_NONE;
    if (I->first._get() != B._get())
        return BI_NONE;
    return u16(I->second);
}

//
LPCSTR CKinematics::LL_BoneName_dbg(u16 ID)
{
    for (const auto& [bone_name, bone_id] : *bone_map_N)
        if (bone_id == ID)
            return bone_name.c_str();
    return nullptr;
}

CKinematics::CKinematics()
{
    m_is_original_lod = false;
}

void CKinematics::motion_advance(const Fmatrix& world)
{
    const u32 frame = Device.dwFrame;
    if (m_motion.frame == frame)
        return;

    // Further than this in one frame is a placement (a teleport, a respawn), not motion.
    constexpr float teleport_distance = 10.f;
    const bool fresh = m_motion.frame + 1 != frame || da_history_reset() ||
        world.c.distance_to_sqr(m_motion.world_cur.c) > _sqr(teleport_distance);
    m_motion.world_prev = fresh ? world : m_motion.world_cur;
    m_motion.world_cur = world;
    m_motion.frame = frame;
}

void CKinematics::delete_impostor_card()
{
    ImpostorCard* card = impostor_card.exchange(nullptr);
    xr_delete(card);
}

CKinematics::~CKinematics()
{
    poses::phase().forget(*this);
    make_whole();
    IBoneInstances_Destroy();
    da_decals_remove(*this);
    delete_impostor_card();

    if (m_lod)
    {
        if (CKinematics* lod_kinematics = smart_cast<CKinematics*>(m_lod))
        {
            if (lod_kinematics->m_is_original_lod)
            {
                lod_kinematics->Release();
            }
        }

        xr_delete(m_lod);
    }
}

void CKinematics::IBoneInstances_Create()
{
    const u32 size = u32(bones->size());
    bone_instances = xr_alloc<CBoneInstance>(size);
    for (u32 i = 0; i < size; i++)
        bone_instances[i].construct();
    m_palette.assign(size, Fidentity);
}

void CKinematics::IBoneInstances_Destroy()
{
    if (bone_instances)
    {
        xr_free(bone_instances);
        bone_instances = nullptr;
    }
}

CSkeletonX* CKinematics::LL_GetChild(u32 idx)
{
    return skeleton_part(children[idx]);
}

namespace
{
// A module's description of the model sets its named bones' physics. A shape is switched only to
// one the bone has dimensions for: the description names the kind, the model holds its size.
void describe_bones(pcstr model_name, vecBones& bones)
{
    const XMS::Assets::Model* described = XMS::Assets::FindModel(model_name);
    if (!described)
        return;
    for (const XMS::Assets::Bone& row : described->bones)
    {
        const auto it = std::ranges::find_if(
            bones, [&row](const CBoneData* b) { return !xr_stricmp(b->name.c_str(), row.name.c_str()); });
        if (it == bones.end())
        {
            Msg("! %s: the model has no bone '%s'", described->file.c_str(), row.name.c_str());
            continue;
        }
        CBoneData& bone = **it;
        if (!row.shape.empty())
        {
            constexpr std::pair<pcstr, u16> shapes[] = {{"none", SBoneShape::stNone}, {"box", SBoneShape::stBox},
                {"sphere", SBoneShape::stSphere}, {"cylinder", SBoneShape::stCylinder}};
            const auto shape = std::ranges::find_if(shapes, [&row](const auto& s) { return row.shape == s.first; });
            const u16 was = bone.shape.type;
            if (shape != std::end(shapes))
                bone.shape.type = shape->second;
            if (shape == std::end(shapes) || !bone.shape.Valid())
            {
                bone.shape.type = was;
                Msg("! %s: bone '%s' has no %s shape in the model - it keeps its own", described->file.c_str(),
                    row.name.c_str(), row.shape.c_str());
            }
        }
        if (row.has_mass)
            bone.mass = row.mass;
        // the model pool stops the game on a bone whose material is not a dynamic one
        if (!row.material.empty())
        {
            const SGameMtl* material = GMLib.GetMaterialByIdx(GMLib.GetMaterialIdx(row.material.c_str()));
            if (material && material->Flags.is(SGameMtl::flDynamic))
                bone.game_mtl_name = row.material.c_str();
            else
                Msg("! %s: bone '%s': '%s' is no dynamic game material - it keeps its own", described->file.c_str(),
                    row.name.c_str(), row.material.c_str());
        }
    }
}
} // namespace

// The bones by their names and what each of them hangs on. False: the model has no skeleton the game can pose.
bool CKinematics::read_bones(const pcstr model, IReader& data)
{
    m_visible_bones.clear();
    const u32 count = data.find_chunk(OGF_S_BONE_NAMES) ? data.r_u32() : 0;
    if (!count || count > BoneSet::capacity)
    {
        ModelRest::fail("model '%s' has %u bones, a skeleton has from one to %u", model, count, BoneSet::capacity);
        return false;
    }
    xr_vector<shared_str> parents;
    string256 text;
    for (u16 id = 0; id < count; ++id)
    {
        CBoneData* const bone = CreateBoneData(id);
        data.r_stringZ(text, sizeof(text));
        bone->name = xr_strlwr(text);
        bone->child_faces.resize(children.size());
        bones->push_back(bone);
        bone_map_N->emplace_back(bone->name, id);
        bone_map_P->emplace_back(bone->name, id);
        data.r_stringZ(text, sizeof(text));
        parents.push_back(xr_strlwr(text));
        data.r(&bone->obb, sizeof(Fobb));
        m_visible_bones.set(id);
    }
    std::sort(bone_map_N->begin(), bone_map_N->end(),
        [](const auto& A, const auto& B) { return xr_strcmp(A.first, B.first) < 0; });
    std::sort(bone_map_P->begin(), bone_map_P->end(),
        [](const auto& A, const auto& B) { return A.first._get() < B.first._get(); });

    const auto rootless = std::ranges::find_if(parents, [](const shared_str& parent) { return !parent || !parent[0]; });
    if (rootless == parents.end())
    {
        ModelRest::fail("model '%s': every bone hangs on another one, there is no root", model);
        return false;
    }
    iRoot = u16(rootless - parents.begin());
    for (u16 id = 0; id < count; ++id)
    {
        if (id == iRoot)
            continue;
        CBoneData* const bone = (*bones)[id];
        u16 parent = parents[id] && parents[id][0] ? LL_BoneID(parents[id]) : BI_NONE;
        if (parent == BI_NONE)
        {
            Msg("! model '%s': its bone '%s' hangs on '%s', which it has not: it hangs on the root '%s'", model,
                bone->name.c_str(), parents[id].c_str(), (*bones)[iRoot]->name.c_str());
            parent = iRoot;
        }
        (*bones)[parent]->children.push_back(bone);
        bone->SetParentID(parent);
    }
    m_tree = xr_new<BoneTree>(*bones, iRoot);
    if (m_tree->from(iRoot).size() != count)
    {
        ModelRest::fail("model '%s': some of its bones hang on each other and not on the root", model);
        return false;
    }
    return true;
}

void CKinematics::Load(const char* N, IReader* data, u32 dwFlags)
{
    // Msg              ("skeleton: %s",N);
    inherited::Load(N, data, dwFlags);

    pUserData = nullptr;
    m_lod = nullptr;
    // loading lods

    IReader* LD = data->open_chunk(OGF_S_LODS);
    if (LD)
    {
        string_path short_name;
        xr_strcpy(short_name, sizeof(short_name), N);

        if (strext(short_name))
            *strext(short_name) = 0;
        // From stream
        {
            string_path lod_name;
            LD->r_string(lod_name, sizeof(lod_name));
            m_lod = CModelPool::LoadLod(lod_name);

            if (CKinematics* lod_kinematics = smart_cast<CKinematics*>(m_lod))
            {
                lod_kinematics->m_is_original_lod = true;
            }
        }
        LD->close();
    }

    // User data
    IReader* UD = data->open_chunk(OGF_S_USERDATA);
    pUserData = UD ? xr_new<CInifile>(UD, FS.get_path("$game_config$")->m_Path) : nullptr;
    if (UD)
        UD->close();
    // a module's description of the model replaces its user data
    if (const XMS::Assets::Model* described = XMS::Assets::FindModel(N); described && described->has_userdata)
    {
        xr_delete(pUserData);
        IReader text(const_cast<char*>(described->userdata.data()), described->userdata.size());
        pUserData = xr_new<CInifile>(&text, FS.get_path("$game_config$")->m_Path);
    }

    // Globals
    bone_map_N = xr_new<accel>();
    bone_map_P = xr_new<accel>();
    bones = xr_new<vecBones>();
    bone_instances = nullptr;

    if (!read_bones(N, *data))
    {
        for (CBoneData* bone : *bones)
            xr_delete(bone);
        bones->clear();
        return;
    }

    // IK data
    IReader* IKD = data->open_chunk(OGF_S_IKDATA);
    if (IKD)
    {
        for (u32 i = 0; i < bones->size(); i++)
        {
            CBoneData* B = (*bones)[i];
            u16 vers = (u16)IKD->r_u32();
            IKD->r_stringZ(B->game_mtl_name);
            IKD->r(&B->shape, sizeof(SBoneShape));
            B->IK_data.Import(*IKD, vers);
            if (B->shape.type > SBoneShape::stCylinder)
            {
                Msg("! model '%s': bone '%s' has a shape of type %u, which there is not: it is left without one", N,
                    B->name.c_str(), u32(B->shape.type));
                B->shape.type = SBoneShape::stNone;
            }
            if (u32(B->IK_data.type) > jtSlider)
            {
                Msg("! model '%s': bone '%s' has a joint of type %u, which there is not: it is taken as rigid", N,
                    B->name.c_str(), u32(B->IK_data.type));
                B->IK_data.type = jtRigid;
            }
            Fvector vXYZ, vT;
            IKD->r_fvector3(vXYZ);
            IKD->r_fvector3(vT);
            B->bind_transform.setXYZi(vXYZ);
            B->bind_transform.translate_over(vT);
            B->mass = IKD->r_float();
            IKD->r_fvector3(B->center_of_mass);
        }
        // calculate model to bone converting matrix
        (*bones)[iRoot]->CalculateM2B(Fidentity);
        IKD->close();
    }
    else
    {
        Msg("! model '%s' does not say where its bones are bound: they all stand at its root", N);
        for (CBoneData* bone : *bones)
        {
            bone->bind_transform.identity();
            bone->m2b_transform.identity();
            bone->center_of_mass.set(0.f, 0.f, 0.f);
        }
    }
    describe_bones(N, *bones);

    // after load process
    {
        for (u16 child_idx = 0; child_idx < (u16)children.size(); child_idx++)
            LL_GetChild(child_idx)->AfterLoad(this, child_idx);
    }

    // reset update_callback
    Update_Callback = nullptr;

    LL_Validate();
}

IC void iBuildGroups(CBoneData* B, xr_vector<u16>& tgt, u16 id, u16& last_id)
{
    if (B->IK_data.ik_flags.is(SJointIKData::flBreakable))
        id = ++last_id;
    tgt[B->GetSelfID()] = id;
    for (xr_vector<CBoneData*>::iterator bone_it = B->children.begin(); bone_it != B->children.end(); ++bone_it)
        iBuildGroups(*bone_it, tgt, id, last_id);
}

void CKinematics::LL_Validate()
{
    // check breakable
    BOOL bCheckBreakable = FALSE;
    for (u16 k = 0; k < LL_BoneCount(); k++)
    {
        if (LL_GetData(k).IK_data.ik_flags.is(SJointIKData::flBreakable) && (LL_GetData(k).IK_data.type != jtNone))
        {
            bCheckBreakable = TRUE;
            break;
        }
    }

    if (bCheckBreakable)
    {
        BOOL bValidBreakable = TRUE;

        xr_vector<xr_vector<u16>> groups;
        LL_GetBoneGroups(groups);

        xr_vector<u16> b_parts(LL_BoneCount(), BI_NONE);
        CBoneData* root = &LL_GetData(LL_GetBoneRoot());
        u16 last_id = 0;
        iBuildGroups(root, b_parts, 0, last_id);

        for (u16 g = 0; g < (u16)groups.size(); ++g)
        {
            xr_vector<u16>& group = groups[g];
            u16 bp_id = b_parts[group[0]];
            for (u32 b = 1; b < groups[g].size(); b++)
                if (bp_id != b_parts[groups[g][b]])
                {
                    bValidBreakable = FALSE;
                    break;
                }
        }

        if (bValidBreakable == FALSE)
        {
            for (u16 k = 0; k < LL_BoneCount(); k++)
            {
                CBoneData& BD = LL_GetData(k);
                if (BD.IK_data.ik_flags.is(SJointIKData::flBreakable))
                    BD.IK_data.ik_flags.set(SJointIKData::flBreakable, FALSE);
            }
        }
    }
}

void CKinematics::Copy(dxRender_Visual* P)
{
    inherited::Copy(P);

    CKinematics* pFrom = smart_cast<CKinematics*>(P);
    VERIFY(pFrom);
    pUserData = pFrom->pUserData;
    bones = pFrom->bones;
    m_tree = pFrom->m_tree;
    m_strewn = pFrom->m_strewn;
    m_fingers = pFrom->m_fingers;
    iRoot = pFrom->iRoot;
    bone_map_N = pFrom->bone_map_N;
    bone_map_P = pFrom->bone_map_P;
    m_visible_bones = pFrom->m_visible_bones;
    eyes = pFrom->eyes;
    Visibility_Invalidate();

    IBoneInstances_Create();
    m_pose_box = vis.box;
    m_pose_sphere = vis.sphere;

    for (u32 i = 0; i < children.size(); i++)
        LL_GetChild(i)->SetParent(this);

    CalculateBones_Invalidate();

    m_lod = pFrom->m_lod ? CModelPool::Instance_Duplicate(pFrom->m_lod) : nullptr;
}

void CKinematics::CalculateBones_Invalidate() { m_pose_epoch.fetch_add(1, std::memory_order_release); }

void CKinematics::Spawn()
{
    inherited::Spawn();
    // bones
    for (u32 i = 0; i < bones->size(); i++)
        bone_instances[i].construct();
    std::fill(m_palette.begin(), m_palette.end(), Fidentity);
    Update_Callback = nullptr;
    m_layers.clear();
    m_pose_held = false;
    m_pose_source = nullptr;
    m_pose_reading = 0;
    CalculateBones_Invalidate();
    da_decals_remove(*this);
    delete_impostor_card();
    shown_frame = u32(-1);
    Visibility_Invalidate();
    iRoot = m_tree->root();
    // A pooled instance starts a new life: whatever it drew last is not its previous frame.
    m_motion.frame = u32(-1);
    m_skin_pose.frame = u32(-1);
    m_skin_pose.invalidate();
}

void CKinematics::Depart()
{
    inherited::Depart();
    poses::phase().forget(*this);
    da_decals_remove(*this);

    make_whole();
    // unmask all bones
    for (u32 b = 0; b < bones->size(); b++)
        m_visible_bones.set(b);
    // visibility
    children.insert(children.end(), children_invisible.begin(), children_invisible.end());
    children_invisible.clear();
}

void CKinematics::Release()
{
    // xr_free bones
    for (u32 i = 0; i < bones->size(); i++)
    {
        CBoneData*& B = (*bones)[i];
        xr_delete(B);
    }

    // destroy shared data
    xr_delete(pUserData);
    xr_delete(bones);
    xr_delete(m_tree);
    xr_delete(bone_map_N);
    xr_delete(bone_map_P);

    inherited::Release();
}

void CKinematics::LL_SetBoneVisible(u16 bone_id, BOOL val, BOOL bRecursive)
{
    R_ASSERT1_CURE(bone_id < LL_BoneCount(), { return; });

    ScopeLock lock(&m_pose_lock);
    m_visible_bones.set(bone_id, val);
    if (!m_visible_bones.test(bone_id))
    {
        hide_bone(bone_id);
    }
    else
    {
        CalculateBones_Invalidate();
    }
    if (bRecursive)
    {
        for (xr_vector<CBoneData*>::iterator C = (*bones)[bone_id]->children.begin();
             C != (*bones)[bone_id]->children.end(); ++C)
            LL_SetBoneVisible((*C)->GetSelfID(), val, bRecursive);
    }
    Visibility_Invalidate();
}

void CKinematics::hide_bone(u16 bone_id)
{
    // What is being read stands still: there the bone goes with the next pose.
    if (poses::phase().reading())
    {
        CalculateBones_Invalidate();
        return;
    }
    bone_instances[bone_id].mTransform.scale(0.f, 0.f, 0.f);
    m_palette[bone_id].scale(0.f, 0.f, 0.f);
    m_skin_pose.invalidate();
}

void CKinematics::LL_SetBonesVisible(const BoneSet& shown)
{
    ScopeLock lock(&m_pose_lock);
    for (u16 b = 0; b < LL_BoneCount(); ++b)
    {
        m_visible_bones.set(b, shown.test(b));
        if (!shown.test(b))
            hide_bone(b);
    }
    CalculateBones_Invalidate();
    Visibility_Invalidate();
}

void CKinematics::LL_LoadBonesVisible(const u64 saved)
{
    BoneSet shown;
    shown.set_word(0, saved);
    for (const auto& [bone, parent] : m_tree->from(m_tree->root()))
    {
        if (bone >= 64)
            shown.set(bone, parent == BI_NONE || shown.test(parent));
    }
    LL_SetBonesVisible(shown);
}

void CKinematics::Visibility_Invalidate()
{
    static std::atomic<u32> last{};
    m_visible_stamp = last.fetch_add(1, std::memory_order_relaxed) + 1;
    Update_Visibility = TRUE;
}

void CKinematics::Visibility_Update()
{
    Update_Visibility = FALSE;
    const auto shown = [](dxRender_Visual* child) { return skeleton_part(child)->has_visible_bones(); };
    const auto hidden = std::stable_partition(children.begin(), children.end(), shown);
    const auto returned = std::stable_partition(children_invisible.begin(), children_invisible.end(), std::not_fn(shown));
    const xr_vector<dxRender_Visual*> leaving(hidden, children.end());
    children.erase(hidden, children.end());
    children.insert(children.end(), returned, children_invisible.end());
    children_invisible.erase(returned, children_invisible.end());
    children_invisible.insert(children_invisible.end(), leaving.begin(), leaving.end());
}

IC static void RecursiveBindTransform(CKinematics* K, xr_vector<Fmatrix>& matrices, u16 bone_id, const Fmatrix& parent)
{
    CBoneData& BD = K->LL_GetData(bone_id);
    Fmatrix& BM = matrices[bone_id];
    // Build matrix
    BM.mul_43(parent, BD.bind_transform);
    for (xr_vector<CBoneData*>::iterator C = BD.children.begin(); C != BD.children.end(); ++C)
        RecursiveBindTransform(K, matrices, (*C)->GetSelfID(), BM);
}

void CKinematics::LL_GetBindTransform(xr_vector<Fmatrix>& matrices)
{
    matrices.resize(LL_BoneCount());
    RecursiveBindTransform(this, matrices, iRoot, Fidentity);
}

void CKinematics::EnumBoneVertices(SEnumVerticesCallback& C, u16 bone_id)
{
    for (u32 i = 0; i < children.size(); i++)
        LL_GetChild(i)->EnumBoneVertices(C, bone_id);
}

std::shared_ptr<const xr_vector<IKinematics::SkinPoint>> CKinematics::SkinPoints()
{
    std::call_once(m_strewn->once, [this] {
        constexpr u32 count = 4096;
        SurfaceSampler sampler;
        xr_vector<SkinVertex> corners;
        // Whole, whoever asks first: the points are the model's.
        for (const auto* const parts : {&children, &children_invisible, &m_whole_parts})
            for (dxRender_Visual* const part : *parts)
                if (CSkeletonX* const skin = skeleton_part(part); skin && !std::ranges::contains(m_torn_parts, part))
                    skin->TakeFaces(corners);
        for (size_t i = 0; i < corners.size(); i += 3)
            sampler.add(corners[i].P, corners[i + 1].P, corners[i + 2].P);
        if (!(sampler.area_of_all() > 0))
            return;
        m_strewn->points.resize(count);
        for (u32 i = 0; i < count; ++i)
        {
            const SurfaceSampler::Point point = sampler[i];
            const SkinVertex* const of = &corners[size_t(point.triangle) * 3];
            SkinPoint& made = m_strewn->points[i];
            made.place = point.between(of[0].P, of[1].P, of[2].P);
            made.normal = point.between(skin_normal(of[0]), skin_normal(of[1]), skin_normal(of[2])).normalize_safe();
            // It hangs on what its three corners do, as far as four bones hold it.
            std::array<std::pair<float, u16>, 3 * kSkinLinks> links{};
            u32 known = 0;
            for (u32 corner = 0; corner < 3; ++corner)
            {
                const float share = corner == 0 ? 1 - point.u - point.v : corner == 1 ? point.u : point.v;
                for (u32 link = 0; link < kSkinLinks; ++link)
                {
                    const auto to = std::find_if(links.begin(), links.begin() + known, [&](const auto& one) { return one.second == of[corner].bone[link]; });
                    known += to == links.begin() + known;
                    to->first += share * skin_weight(of[corner], link);
                    to->second = of[corner].bone[link];
                }
            }
            std::partial_sort(links.begin(), links.begin() + kSkinLinks, links.end(), std::greater());
            float all = 0;
            for (u32 link = 0; link < kSkinLinks; ++link)
                all += links[link].first;
            for (u32 link = 0; link < kSkinLinks; ++link)
            {
                made.weights[link] = links[link].first / all;
                made.bones[link] = links[link].second;
            }
        }
    });
    return {m_strewn, &m_strewn->points};
}

bool CKinematics::PickBone(const Fmatrix& parent_xform, IKinematics::pick_result& r, float dist, const Fvector& start,
    const Fvector& dir, u16 bone_id)
{
    Fvector S, D; // normal     = {0,0,0}
    // transform ray from world to model
    Fmatrix P;
    P.invert(parent_xform);
    P.transform_tiny(S, start);
    P.transform_dir(D, dir);
    bool picked = false;
    for (u32 i = 0; i < children.size(); i++)
        if (LL_GetChild(i)->PickBone(r, dist, S, D, bone_id))
        {
            picked = true;
            dist = r.dist;
        }
    if (picked)
    {
        parent_xform.transform_dir(r.normal);
        for (Fvector& vertex : r.tri)
            parent_xform.transform_tiny(vertex);
    }
    return picked;
}

bool CKinematics::PickSkin(const Fmatrix& parent_xform, const Fvector& start, const Fvector& dir, SkinHit& hit)
{
    Fmatrix to_model;
    to_model.invert(parent_xform);
    Fvector from;
    to_model.transform_tiny(from, start);
    to_model.transform_dir(hit.direction, dir);
    hit.direction.normalize();

    CSkeletonX::PickedFace nearest;
    nearest.range = flt_max;
    for (u16 k = 0; k < LL_BoneCount(); ++k)
    {
        const CBoneData& bone = LL_GetData(k);
        if (!LL_GetBoneVisible(k) || bone.shape.flags.is(SBoneShape::sfNoPickable))
            continue;
        Fobb box;
        box.transform(bone.obb, LL_GetBoneInstance(k).mTransform);
        if (!CDB::TestRayOBB(from, hit.direction, box))
            continue;
        for (u32 i = 0; i < children.size(); ++i)
        {
            if (LL_GetChild(i)->PickFace(nearest, from, hit.direction, k))
                hit.child = i;
        }
    }
    if (nearest.range == flt_max)
        return false;
    hit.range = nearest.range;
    hit.point.mad(from, hit.direction, nearest.range);
    hit.normal.mknormal(nearest.tri[0], nearest.tri[1], nearest.tri[2]);
    hit.hold = DecalHold::of(nearest.face, {1.f - nearest.u - nearest.v, nearest.u, nearest.v});
    return true;
}

int CKinematics::LL_GetBoneGroups(xr_vector<xr_vector<u16>>& groups)
{
    groups.resize(children.size());
    for (u16 bone_idx = 0; bone_idx < (u16)bones->size(); bone_idx++)
    {
        CBoneData* B = (*bones)[bone_idx];
        for (u32 child_idx = 0; child_idx < children.size(); child_idx++)
        {
            if (!B->child_faces[child_idx].empty())
            {
                groups[child_idx].push_back(bone_idx);
            }
        }
    }
    return int(groups.size());
}
} // namespace xray::render
