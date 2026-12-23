#include "stdafx.h"
#include <atomic>

#include "ModelPool.h"

#include "xrCore/Hitches.h"
#include "xrMaterialSystem/GameMtlLib.h"

#include "xrEngine/IGame_Persistent.h"
#include "xrCore/FMesh.hpp"
#include "FHierrarhyVisual.h"
#include "SkeletonAnimated.h"
#include "FVisual.h"
#include "FProgressive.h"
#include "FSkinned.h"
#include "FLOD.h"
#include "FTreeVisual.h"
#include "ParticleGroup.h"
#include "da_fire.h"
#include "ParticleEffect.h"

extern std::atomic<bool> g_bRendering;

namespace xray::render
{
dxRender_Visual* CModelPool::Instance_Create(u32 type)
{
    dxRender_Visual* V = nullptr;

    // Check types
    switch (type)
    {
    case MT_NORMAL: // our base visual
        V = xr_new<Fvisual>();
        break;
    case MT_HIERRARHY: V = xr_new<FHierrarhyVisual>(); break;
    case MT_PROGRESSIVE: // dynamic-resolution visual
        V = xr_new<FProgressive>();
        break;
    case MT_SKELETON_ANIM: V = xr_new<CKinematicsAnimated>(); break;
    case MT_SKELETON_RIGID: V = xr_new<CKinematics>(); break;
    case MT_SKELETON_GEOMDEF_PM: V = xr_new<CSkeletonX_PM>(); break;
    case MT_SKELETON_GEOMDEF_ST: V = xr_new<CSkeletonX_ST>(); break;
    case MT_PARTICLE_EFFECT: V = xr_new<PS::CParticleEffect>(); break;
    case MT_PARTICLE_GROUP: V = xr_new<PS::CParticleGroup>(); break;
    case MT_LOD: V = xr_new<FLOD>(); break;
    case MT_TREE_ST: V = xr_new<FTreeVisual_ST>(); break;
    case MT_TREE_PM: V = xr_new<FTreeVisual_PM>(); break;
    default: FATAL("Unknown visual type"); break;
    }
    R_ASSERT(V);
    V->Type = type;
    return V;
}

dxRender_Visual* CModelPool::Instance_Duplicate(dxRender_Visual* V)
{
    R_ASSERT(V);
    dxRender_Visual* N = Instance_Create(V->Type);
    N->Copy(V);
    N->Spawn();
    // inc ref counter
    for (xr_vector<ModelDef>::iterator I = Models.begin(); I != Models.end(); ++I)
        if (I->model == V)
        {
            I->refs++;
            break;
        }
    return N;
}

dxRender_Visual* CModelPool::Instance_Load(const char* N, BOOL allow_register)
{
    const Hitches::Scope work(Hitches::Work::Model, N);
    string_path fn;
    string_path name;

    // Add default ext if no ext at all
    if (nullptr == strext(N))
        strconcat(sizeof(name), name, N, ".ogf");
    else
        xr_strcpy(name, sizeof(name), N);

    // Load data from MESHES or LEVEL
    if (!FS.exist(N))
    {
        if (!FS.exist(fn, "$level$", name))
            if (!FS.exist(fn, "$game_meshes$", name))
            {
                xrDebug::Fatal(DEBUG_INFO, "Can't find model file '%s'.", name);
            }
    }
    else
    {
        xr_strcpy(fn, N);
    }

    static const bool extraLog = strstr(Core.Params, "-extralog");
#ifdef DEBUG
    if (bLogging || extraLog)
#else
    if (extraLog)
#endif
        Msg("- Uncached model loading: %s", fn);

    IReader* data = FS.r_open(fn);
    ogf_header H;
    data->r_chunk_safe(OGF_HEADER, &H, sizeof(H));
    dxRender_Visual* V = Instance_Create(H.type);
    {
        const TexturesAhead ahead;
        V->Load(N, data, 0);
    }
    FS.r_close(data);

    // Register material
    switch (H.type)
    {
    case MT_SKELETON_ANIM:
    case MT_SKELETON_RIGID:
    {
        const u16 def_idx = GMLib.GetMaterialIdx("default_object");
        const SGameMtl* def_mtl = GMLib.GetMaterialByIdx(def_idx);
        R_ASSERT2(def_mtl && def_mtl->Flags.is(SGameMtl::flDynamic), "'default_object' - must be dynamic");
        auto* K = static_cast<CKinematics*>(V);
        VERIFY(K);
        const u16 cnt = K->LL_BoneCount();
        for (u16 k = 0; k < cnt; k++)
        {
            CBoneData& bd = K->LL_GetData(k);
            if (bd.game_mtl_name.c_str())
            {
                bd.game_mtl_idx = GMLib.GetMaterialIdx(bd.game_mtl_name.c_str());
                const SGameMtl* bone_mtl = GMLib.GetMaterialByIdx(bd.game_mtl_idx);
                if (!bone_mtl)
                {
                    // unknown bone material name in a mod model - fall back to default
                    Msg("! Model '%s': bone material is unknown, default_object taken", N);
                    bd.game_mtl_idx = def_idx;
                }
                else
                {
                    R_ASSERT2(bone_mtl->Flags.is(SGameMtl::flDynamic), "Required dynamic game material");
                }
            }
            else
            {
                bd.game_mtl_idx = def_idx;
            }
        }
    }
    break;
    } // switch (V->getType())

    // Registration
    if (allow_register)
        Instance_Register(N, V);

    return V;
}

dxRender_Visual* CModelPool::Instance_Load(LPCSTR name, IReader* data, BOOL allow_register)
{
    dxRender_Visual* V;

    ogf_header H;
    data->r_chunk_safe(OGF_HEADER, &H, sizeof(H));
    V = Instance_Create(H.type);
    V->Load(name, data, 0);

    // Registration
    if (allow_register)
        Instance_Register(name, V);
    return V;
}

void CModelPool::Instance_Register(LPCSTR N, dxRender_Visual* V)
{
    // Registration
    ModelDef M;
    M.name = N;
    M.model = V;
    Models.push_back(M);
}

void CModelPool::Destroy()
{
    // Pool
    Pool.clear();

    // Registry
    while (!Registry.empty())
    {
        REGISTRY_IT it = Registry.begin();
        dxRender_Visual* V = (dxRender_Visual*)it->first;
#ifdef _DEBUG
        Msg("ModelPool: Destroy object: '%s'", V->dbg_name.c_str());
#endif
        DeleteInternal(V, TRUE);
    }

    // Base/Reference
    for (auto& md : Models)
    {
        md.model->Release();
        xr_delete(md.model);
    }

    Models.clear();

    // cleanup motions container
    g_pMotionsContainer->clean(false);
}

CModelPool::CModelPool()
{
    bLogging = TRUE;
    bForceDiscard = FALSE;
    bAllowChildrenDuplicate = TRUE;
    g_pMotionsContainer = xr_new<motions_container>();
}

CModelPool::~CModelPool()
{
    Destroy();
    xr_delete(g_pMotionsContainer);
}

dxRender_Visual* CModelPool::Instance_Find(LPCSTR N)
{
    dxRender_Visual* Model = nullptr;
    xr_vector<ModelDef>::iterator I;
    for (I = Models.begin(); I != Models.end(); ++I)
    {
        if (I->name[0] && 0 == xr_strcmp(I->name.c_str(), N))
        {
            Model = I->model;
            break;
        }
    }
    return Model;
}

dxRender_Visual* CModelPool::Create(const char* name, IReader* data)
{
    string_path low_name;
    VERIFY(xr_strlen(name) < sizeof(low_name));
    xr_strcpy(low_name, name);
    xr_strlwr(low_name);
    if (strext(low_name))
        *strext(low_name) = 0;
    //	Msg						("-CREATE %s",low_name);

    // 0. Search POOL
    POOL_IT it = Pool.find(low_name);
    if (it != Pool.end())
    {
        // 1. Instance found
        dxRender_Visual* Model = it->second;
        Model->Spawn();
        Pool.erase(it);
        return Model;
    }
    else
    {
        // 1. Search for already loaded model (reference, base model)
        dxRender_Visual* Base = Instance_Find(low_name);

        if (nullptr == Base)
        {
            // 2. If not found
            bAllowChildrenDuplicate = FALSE;
            if (data)
                Base = Instance_Load(low_name, data, TRUE);
            else
                Base = Instance_Load(low_name, TRUE);
            bAllowChildrenDuplicate = TRUE;
        }
        // 3. If found - return (cloned) reference
        dxRender_Visual* Model = Instance_Duplicate(Base);
        Registry.emplace(Model, low_name);
        return Model;
    }
}

dxRender_Visual* CModelPool::CreateChild(LPCSTR name, IReader* data)
{
    string256 low_name;
    VERIFY(xr_strlen(name) < 256);
    xr_strcpy(low_name, name);
    xr_strlwr(low_name);
    if (strext(low_name))
        *strext(low_name) = 0;

    // 1. Search for already loaded model
    dxRender_Visual* Base = Instance_Find(low_name);
    if (nullptr == Base)
    {
        if (data)
            Base = Instance_Load(low_name, data, FALSE);
        else
            Base = Instance_Load(low_name, FALSE);
    }

    dxRender_Visual* Model = bAllowChildrenDuplicate ? Instance_Duplicate(Base) : Base;
    return Model;
}

void CModelPool::DeleteInternal(dxRender_Visual*& V, BOOL bDiscard)
{
    VERIFY(!g_bRendering);
    if (!V)
        return;
    V->Depart();
    if (bDiscard || bForceDiscard)
    {
        Discard(V, TRUE);
    }
    else
    {
        //
        REGISTRY_IT it = Registry.find(V);
        if (it != Registry.end())
        {
            // Registry entry found - move it to pool
            Pool.emplace(it->second, V);
        }
        else
        {
            // Registry entry not-found - just special type of visual / particles / etc.
            xr_delete(V);
        }
    }
    V = nullptr;
}

void CModelPool::Delete(dxRender_Visual*& V, BOOL bDiscard)
{
    if (nullptr == V)
        return;
    if (g_bRendering)
    {
        VERIFY(!bDiscard);
        DeleteLater(V);
    }
    else
    {
        DeleteInternal(V, bDiscard);
    }
    V = nullptr;
}

void CModelPool::DeleteLater(dxRender_Visual*& V)
{
    ScopeLock lock{ &ModelsToDeleteLock };
    ModelsToDelete.push_back(V);
    V = nullptr;
}

void CModelPool::DeleteQueue()
{
    VERIFY(!g_bRendering);
    ScopeLock lock{ &ModelsToDeleteLock };
    for (u32 it = 0; it < ModelsToDelete.size(); it++)
    {
        // DeleteInternal takes a dxRender_Visual*& and can push_back into this very
        // vector; a reallocation left the reference dangling and the final null-write
        // corrupted the heap - hand it a copy
        dxRender_Visual* victim = ModelsToDelete[it];
        DeleteInternal(victim);
    }
    ModelsToDelete.clear();
}

void CModelPool::Discard(dxRender_Visual*& V, BOOL b_complete)
{
    //
    REGISTRY_IT it = Registry.find(V);
    if (it != Registry.end())
    {
        // Pool - OK

        // Base
        const shared_str& name = it->second;
        xr_vector<ModelDef>::iterator I = Models.begin();
        xr_vector<ModelDef>::iterator I_e = Models.end();

        for (; I != I_e; ++I)
        {
            if (I->name == name)
            {
                if (b_complete || strchr(name.c_str(), '#'))
                {
                    VERIFY(I->refs > 0);
                    I->refs--;
                    if (0 == I->refs)
                    {
                        bForceDiscard = TRUE;
                        I->model->Release();
                        xr_delete(I->model);
                        Models.erase(I);
                        bForceDiscard = FALSE;
                    }
                    break;
                }
                else
                {
                    if (I->refs > 0)
                        I->refs--;
                    break;
                }
            }
        }
        // Registry
        xr_delete(V);
        //.		xr_free			(name);
        Registry.erase(it);
    }
    else
    {
        // Registry entry not-found - just special type of visual / particles / etc.
        xr_delete(V);
    }
    V = nullptr;
}

void CModelPool::Prefetch()
{
    Logging(FALSE);
    // prefetch visuals
    string256 section;
    strconcat(sizeof(section), section, "prefetch_visuals_", g_pGamePersistent->m_game_params.m_game_type);
    const CInifile::Sect& sect = pSettings->r_section(section);
    for (auto I = sect.Data.cbegin(); I != sect.Data.cend(); ++I)
    {
        const CInifile::Item& item = *I;
        dxRender_Visual* V = Create(item.first.c_str());
        Delete(V, FALSE);
    }
    Logging(TRUE);
}

void CModelPool::ClearPool(BOOL b_complete)
{
    for (auto& v : Pool)
        Discard(v.second, b_complete);
    Pool.clear();
}

// A particle group spawns its child effects from OnFrame, which the parallel graph-build
// tasks drive; two groups doing it at once would share the geometry registry and the
// definition's cached shader reference count unguarded. Creation is rare (explosions),
// deletion already runs on the main thread only.
dxRender_Visual* CModelPool::CreatePE(PS::CPEDef* source)
{
    ScopeLock lock{ &ParticleCreateLock };
    PS::CParticleEffect* V;
    // An effect [shader_fire] names is drawn as a shader flame with a smoke plume, in the same
    // slot, with the same interface, so groups and objects never know the difference.
    if (source && source->m_DaFire.size())
    {
        V = xr_new<PS::CDaFireEffect>();
        V->Type = MT_PARTICLE_EFFECT;
    }
    else
        V = (PS::CParticleEffect*)Instance_Create(MT_PARTICLE_EFFECT);
    V->Compile(source);
    return V;
}

dxRender_Visual* CModelPool::CreatePG(PS::CPGDef* source)
{
    ScopeLock lock{ &ParticleCreateLock };
    PS::CParticleGroup* V = (PS::CParticleGroup*)Instance_Create(MT_PARTICLE_GROUP);
    V->Compile(source);
    return V;
}

void CModelPool::dump()
{
    Log("--- model pool --- begin:");
    u32 sz = 0;
    u32 k = 0;
    for (xr_vector<ModelDef>::iterator I = Models.begin(); I != Models.end(); ++I)
    {
        CKinematics* K = PCKinematics(I->model);
        if (K)
        {
            u32 cur = K->mem_usage(false);
            sz += cur;
            Msg("#%3d: [%3d/%5d Kb] - %s", k++, I->refs, cur / 1024, I->name.c_str());
        }
    }
    Msg("--- models: %d, mem usage: %d Kb ", k, sz / 1024);
    sz = 0;
    k = 0;
    int free_cnt = 0;
    for (REGISTRY_IT it = Registry.begin(); it != Registry.end(); ++it)
    {
        CKinematics* K = PCKinematics((dxRender_Visual*)it->first);
        VERIFY(K);
        if (K)
        {
            u32 cur = K->mem_usage(true);
            sz += cur;
            bool b_free = (Pool.find(it->second) != Pool.end());
            if (b_free)
                ++free_cnt;
            Msg("#%3d: [%s] [%5d Kb] - %s", k++, (b_free) ? "free" : "used", cur / 1024, it->second.c_str());
        }
    }
    Msg("--- instances: %d, free %d, mem usage: %d Kb ", k, free_cnt, sz / 1024);
    Log("--- model pool --- end.");
}

void CModelPool::memory_stats(u32& vb_mem_video, u32& vb_mem_system, u32& ib_mem_video, u32& ib_mem_system)
{
    vb_mem_video = 0;
    vb_mem_system = 0;
    ib_mem_video = 0;
    ib_mem_system = 0;

    for (auto& md : Models)
    {
        dxRender_Visual* ptr = md.model;
        Fvisual* vis_ptr = smart_cast<Fvisual*>(ptr);

        if (!vis_ptr || !vis_ptr->m_fast || !vis_ptr->m_fast->p_rm_Indices || !vis_ptr->m_fast->p_rm_Vertices)
            continue;

        ib_mem_video += vis_ptr->m_fast->p_rm_Indices->GetVideoMemoryUsage();
        ib_mem_system += vis_ptr->m_fast->p_rm_Indices->GetSystemMemoryUsage();
        vb_mem_video += vis_ptr->m_fast->p_rm_Vertices->GetVideoMemoryUsage();
        vb_mem_system += vis_ptr->m_fast->p_rm_Vertices->GetSystemMemoryUsage();
    }
}

size_t CModelPool::memory_usage()
{
    size_t result = 0;
    for (const auto& model : Models)
    {
        if (CKinematics* kinematics = PCKinematics(model.model))
            result += kinematics->mem_usage(false);
    }
    for (const auto& instance : Registry)
    {
        if (CKinematics* kinematics = PCKinematics(instance.first))
            result += kinematics->mem_usage(true);
    }

    u32 vertexVideo = 0;
    u32 vertexSystem = 0;
    u32 indexVideo = 0;
    u32 indexSystem = 0;
    memory_stats(vertexVideo, vertexSystem, indexVideo, indexSystem);
    result += vertexVideo + vertexSystem + indexVideo + indexSystem;
    return result;
}

} // namespace xray::render
