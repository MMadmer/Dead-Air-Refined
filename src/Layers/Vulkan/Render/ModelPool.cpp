// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The models by their names (ModelPool.h).
#include "stdafx.h"
#include "ModelPool.h"

#include "FHierrarhyVisual.h"
#include "FLOD.h"
#include "FProgressive.h"
#include "FSkinned.h"
#include "FTreeVisual.h"
#include "FVisual.h"
#include "MotionSets.h"
#include "ParticleEffect.h"
#include "ParticleGroup.h"
#include "SkeletonAnimated.h"
#include "da_fire.h"

#include "xrAssets/Lane.h"
#include "xrCore/FMesh.hpp"
#include "xrCore/Hitches.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrMaterialSystem/GameMtlLib.h"

extern std::atomic<bool> g_bRendering;

namespace xray::render
{
namespace
{
// Instances of one model kept for the next who asks.
constexpr size_t IDLE_MOST = 4;
// What the models and the motions may weigh, used or not, before the unused ones go, and how long one stays unused first.
constexpr size_t MODEL_ROOM = size_t(1024) << 20, MOTION_ROOM = size_t(512) << 20;
constexpr u32 KEEP_MS = 60'000, ROOM_PERIOD_MS = 2'000;

// Bones whose material the game does not know take the default one of the moving things.
void find_bone_materials(pcstr name, CKinematics& model)
{
    const u16 def_idx = GMLib.GetMaterialIdx("default_object");
    const SGameMtl* def_mtl = GMLib.GetMaterialByIdx(def_idx);
    R_ASSERT2(def_mtl && def_mtl->Flags.is(SGameMtl::flDynamic), "'default_object' - must be dynamic");
    for (u16 k = 0; k < model.LL_BoneCount(); ++k)
    {
        CBoneData& bone = model.LL_GetData(k);
        bone.game_mtl_idx = def_idx;
        if (!bone.game_mtl_name.c_str())
            continue;
        const u16 idx = GMLib.GetMaterialIdx(bone.game_mtl_name.c_str());
        if (const SGameMtl* material = GMLib.GetMaterialByIdx(idx))
        {
            R_ASSERT2(material->Flags.is(SGameMtl::flDynamic), "Required dynamic game material");
            bone.game_mtl_idx = idx;
        }
        else
            Msg("! Model '%s': bone material is unknown, default_object taken", name);
    }
}

dxRender_Visual* load_visual(pcstr name, IReader& data, std::span<const shared_str> motions = {})
{
    ogf_header header;
    data.r_chunk_safe(OGF_HEADER, &header, sizeof(header));
    dxRender_Visual* const visual = CModelPool::Instance_Create(header.type);
    if (header.type == MT_SKELETON_ANIM)
        static_cast<CKinematicsAnimated*>(visual)->Load(name, &data, 0, motions);
    else
        visual->Load(name, &data, 0);
    return visual;
}

dxRender_Visual* load_file(pcstr name, pcstr file, std::span<const shared_str> motions = {})
{
    static const bool extra_log = strstr(Core.Params, "-extralog");
    if (extra_log)
        Msg("- Uncached model loading: %s", file);

    IReader* data = FS.r_open(file);
    dxRender_Visual* const visual = load_visual(name, *data, motions);
    FS.r_close(data);
    if (CKinematics* skeleton = PCKinematics(visual))
        find_bone_materials(name, *skeleton);
    return visual;
}

// The visual, its parts and the model it draws far away.
template <typename Each>
void each_visual(dxRender_Visual* visual, Each&& each)
{
    each(visual);
    if (auto* parts = smart_cast<FHierrarhyVisual*>(visual))
    {
        for (dxRender_Visual* part : parts->children)
            each_visual(part, each);
    }
    if (CKinematics* skeleton = PCKinematics(visual); skeleton && skeleton->m_lod)
        each_visual(skeleton->m_lod, each);
}

void weigh(dxRender_Visual* visual, ModelBase& base)
{
    if (auto* mesh = smart_cast<Fvisual*>(visual))
    {
        if (mesh->p_rm_Vertices)
        {
            base.system += mesh->p_rm_Vertices->GetSystemMemoryUsage();
            base.video += mesh->p_rm_Vertices->GetVideoMemoryUsage();
        }
        if (mesh->p_rm_Indices)
        {
            base.system += mesh->p_rm_Indices->GetSystemMemoryUsage();
            base.video += mesh->p_rm_Indices->GetVideoMemoryUsage();
        }
    }
    if (const CSkeletonX* skin = skeleton_part(visual))
        base.system += skin->mem_usage();
    if (CKinematics* skeleton = PCKinematics(visual))
        base.system += skeleton->mem_usage(false);
}

// The textures of a whole model that an earlier level took with it. It is drawn from the frame they have come.
void warm(ModelBase& base)
{
    if (!base.cold.load(std::memory_order_relaxed))
        return;
    base.cold = false;
    each_visual(base.visual, [](const dxRender_Visual* visual) {
        if (visual->shader)
            RImplementation.Resources->AskForTextures(*visual->shader);
    });
}

// Beside what it shares with its model.
size_t instance_bytes(const ModelBase& base)
{
    CKinematics* const skeleton = PCKinematics(base.visual);
    return skeleton ? skeleton->mem_usage(true) + skeleton->LL_BoneCount() * (sizeof(CBoneInstance) + sizeof(Fmatrix)) : 0;
}

// The file of a model on its way, and those of the motions it names that no model has.
void read_ahead(Assets::Ticket coming, const xr_string& file)
{
    Assets::lane().read_ahead(coming, [file](ReadAhead::Batch& batch) {
        batch.file(file.c_str(), ReadAhead::Batch::WHOLE, [](ReadAhead::Batch& more, Platform::Bytes bytes) {
            IReader model(const_cast<u8*>(bytes.data()), bytes.size());
            motion_sets::each_named(model, [&more](pcstr name) {
                string_path path;
                if (!motion_sets::here(name) && (FS.exist(path, "$level$", name) || FS.exist(path, "$game_meshes$", name)))
                    more.file(path);
            });
        });
    });
}

// The skins of the models that went, which are shared by their content.
class SkinsGo final : public Assets::Work
{
    void load() override { g_pSharedMemoryContainer->clean(); }
};
} // namespace

void ModelTraits::destroy(ModelBase* base)
{
    for (dxRender_Visual* instance : base->idle)
        xr_delete(instance);
    if (base->visual)
    {
        base->visual->Release();
        xr_delete(base->visual);
    }
    xr_delete(base);
}

// A model on its way over the lane.
class CModelPool::Coming final : public Assets::Work
{
public:
    Coming(CModelPool& pool, std::shared_ptr<const Named> model) : m_pool(pool), m_model(std::move(model)) {}
    ~Coming() override
    {
        if (m_base)
            m_base->users.fetch_sub(1, std::memory_order_release);
    }

    void load() override { m_base = m_pool.take(*m_model); }
    bool finish() override
    {
        if (m_base->whole)
        {
            warm(*m_base);
            return true;
        }
        if (!m_base->rest.failure().empty())
        {
            Msg("! %s", m_base->rest.failure().c_str());
            return true;
        }
        const Hitches::Scope work(Hitches::Work::Model, m_model->name.c_str());
        if (!m_base->rest.step())
            return false;
        m_base->whole = true;
        warm(*m_base);
        return true;
    }

private:
    CModelPool& m_pool;
    std::shared_ptr<const Named> m_model;
    ModelBase* m_base{};
};

CModelPool::Named::Named(pcstr given, std::span<const shared_str> added) : motions(added.begin(), added.end())
{
    string_path low, file_name, found;
    VERIFY(xr_strlen(given) < sizeof(low));
    xr_strcpy(low, given);
    xr_strlwr(low);
    if (pstr extension = strext(low))
        *extension = 0;
    name = low;
    strconcat(sizeof(file_name), file_name, low, ".ogf");
    if (FS.exist(given))
        file = given;
    else if ((of_level = FS.exist(found, "$level$", file_name)) || FS.exist(found, "$game_meshes$", file_name))
        file = found;
    // Two levels may have different models of one name, and with other motions it is another model.
    xr_string known_by = of_level ? file : name;
    if (!motions.empty())
    {
        u32 list = 0;
        for (const shared_str& motion : motions)
            list = crc32(motion.c_str(), u32(motion.size()) + 1, list);
        string32 mark;
        xr_sprintf(mark, "+%08x", list);
        known_by += mark;
    }
    key = known_by.c_str();
}

std::shared_ptr<const CModelPool::Named> CModelPool::named(pcstr given, std::span<const shared_str> motions)
{
    if (!motions.empty())
        return std::make_shared<const Named>(given, motions);
    {
        const pcstr level = FS.get_path("$level$")->m_Add;
        const std::string_view folder = level ? level : "";
        const std::lock_guard guard(m_names_lock);
        if (m_names_level != folder)
        {
            m_names.clear();
            m_names_level = folder;
        }
        if (const auto it = m_names.find(std::string_view(given)); it != m_names.end())
            return it->second;
    }
    auto found = std::make_shared<const Named>(given);
    // One without a file is said so each time.
    if (!found->file.empty())
    {
        const std::lock_guard guard(m_names_lock);
        m_names.try_emplace(given, found);
    }
    return found;
}

void CModelPool::ForgetNames()
{
    const std::lock_guard guard(m_names_lock);
    m_names.clear();
}

CModelPool::CModelPool() : m_shaders_made_for(RImplementation.shader_settings()) {}

CModelPool::~CModelPool()
{
    DeleteQueue();
    ClearPool(true);
    m_bases.for_each([](const shared_str& name, const ModelBase& base) {
        Msg("! The game left %u instances of the model '%s'", base.users.load(), name.c_str());
    });
    motion_sets::clear();
}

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
    return N;
}

dxRender_Visual* CModelPool::LoadPart(pcstr name, IReader* data) { return load_visual(name, *data); }

dxRender_Visual* CModelPool::LoadLod(pcstr name)
{
    const Named model(name);
    if (!model.file.empty())
        return load_file(model.name.c_str(), model.file.c_str());
    Msg("! Can't find model file '%s.ogf'", model.name.c_str());
    return nullptr;
}

ModelBase* CModelPool::read(const Named& model)
{
    const Hitches::Scope work(Hitches::Work::Model, model.name.c_str());
    auto* base = xr_new<ModelBase>();
    base->of_level = model.of_level;
    const ModelRest::Open open(base->rest);
    if (model.file.empty())
        ModelRest::fail("Can't find model file '%s.ogf'.", model.name.c_str());
    else
    {
        base->visual = load_file(model.name.c_str(), model.file.c_str(), model.motions);
        each_visual(base->visual, [base](dxRender_Visual* visual) { weigh(visual, *base); });
    }
    return base;
}

ModelBase* CModelPool::take(const Named& model)
{
    return m_bases.take(model.key, [&model] { return read(model); });
}

dxRender_Visual* CModelPool::Create(pcstr name, std::span<const shared_str> motions)
{
    const std::shared_ptr<const Named> model = named(name, motions);
    ModelBase* const base = take(*model);
    if (!base->whole)
    {
        if (!base->rest.failure().empty())
            xrDebug::Fatal(DEBUG_INFO, "%s", base->rest.failure().c_str());
        const Hitches::Scope work(Hitches::Work::Model, model->name.c_str());
        while (!base->rest.step())
            ;
        base->whole = true;
    }
    warm(*base);
    if (base->idle.empty())
    {
        dxRender_Visual* const instance = Instance_Duplicate(base->visual);
        instance->base = base;
        return instance;
    }
    dxRender_Visual* const instance = base->idle.back();
    base->idle.pop_back();
    instance->Spawn();
    return instance;
}

Assets::Ticket CModelPool::Announce(pcstr name, const Assets::Order& order, std::span<const shared_str> motions)
{
    std::shared_ptr<const Named> model = named(name, motions);
    if (ModelBase* base = m_bases.find(model->key))
    {
        const bool there = base->whole && !base->cold;
        base->users.fetch_sub(1, std::memory_order_release);
        if (there)
            return {};
    }
    const std::lock_guard guard(m_asked_lock);
    Assets::Ticket& ticket = m_asked[model->key];
    if (!Assets::lane().raise(ticket, order))
    {
        ticket = Assets::lane().add(std::make_unique<Coming>(*this, model), order);
        if (!model->file.empty())
            read_ahead(ticket, model->file);
    }
    return ticket;
}

void CModelPool::let_go(dxRender_Visual* V, bool discard)
{
    VERIFY(!g_bRendering);
    V->Depart();
    ModelBase* const base = V->base;
    if (base && !discard && base->idle.size() < IDLE_MOST)
        base->idle.push_back(V);
    else
        xr_delete(V);
    if (base)
    {
        VERIFY(base->users);
        base->users.fetch_sub(1, std::memory_order_release);
    }
}

void CModelPool::Delete(dxRender_Visual*& V, bool discard)
{
    if (!V)
        return;
    if (g_bRendering)
    {
        VERIFY(!discard);
        DeleteLater(V);
    }
    else
        let_go(std::exchange(V, nullptr), discard);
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
    // One that goes may queue more.
    for (size_t i = 0; i < ModelsToDelete.size(); ++i)
    {
        if (dxRender_Visual* const visual = ModelsToDelete[i])
            let_go(visual, false);
    }
    ModelsToDelete.clear();
}

void CModelPool::Prefetch()
{
    string256 section;
    strconcat(sizeof(section), section, "prefetch_visuals_", g_pGamePersistent->m_game_params.m_game_type);
    const CInifile::Sect& sect = pSettings->r_section(section);
    for (const CInifile::Item& item : sect.Data)
        Announce(item.first.c_str(), {Assets::Priority::Prefetch, 0.f, this});
    Assets::lane().finish_all_of(this);
    for (const CInifile::Item& item : sect.Data)
    {
        if (ModelBase* base = m_bases.find(named(item.first.c_str())->key))
            m_kept.push_back(base);
    }
}

void CModelPool::drop_idle()
{
    m_bases.for_each([](const shared_str&, ModelBase& base) {
        for (dxRender_Visual* instance : base.idle)
            xr_delete(instance);
        base.idle.clear();
    });
}

void CModelPool::ClearPool(bool complete)
{
    drop_idle();
    if (complete)
    {
        for (ModelBase* base : m_kept)
            base->users.fetch_sub(1, std::memory_order_release);
        m_kept.clear();
    }
    m_bases.drop_unused([complete](const shared_str&, const ModelBase& base) { return complete || base.of_level; });
}

// A shader is made for the settings of its time: the models kept from before a change of them are read again.
void CModelPool::OnLevelLoad()
{
    const u64 settings = RImplementation.shader_settings();
    if (m_shaders_made_for == settings)
        return;
    const bool kept = !m_kept.empty();
    ClearPool(true);
    m_shaders_made_for = settings;
    if (kept)
        Prefetch();
}

void CModelPool::make_room(u32 keep_ms)
{
    const u32 now = Device.dwTimeContinual;
    if (m_bases.sweep(now, MODEL_ROOM, keep_ms))
        Assets::lane().add(std::make_unique<SkinsGo>(), {Assets::Priority::Announced});
    motion_sets::sweep(now, MOTION_ROOM, keep_ms);
    m_room_made_ms = now;

    const std::lock_guard guard(m_asked_lock);
    for (auto it = m_asked.begin(); it != m_asked.end();)
    {
        const auto one = it++;
        if (!Assets::lane().pending(one->second))
            m_asked.erase(one);
    }
}

void CModelPool::OnFrame()
{
    DeleteQueue();
    if (Device.dwTimeContinual - m_room_made_ms >= ROOM_PERIOD_MS)
        make_room(KEEP_MS);
}

void CModelPool::OnLevelUnload()
{
    DeleteQueue();
    ClearPool(false);
    // The first call finds what is unused now, the second lets go of it.
    make_room(0);
    make_room(0);
    m_bases.for_each([](const shared_str&, ModelBase& base) { base.cold = true; });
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
    u32 count = 0;
    Log("--- model pool --- begin:");
    m_bases.for_each([&count](const shared_str& name, const ModelBase& base) {
        Msg("#%3u: [%3u used, %zu idle] [%5zu + %5zu Kb] - %s", count++, base.users.load(), base.idle.size(),
            base.system / 1024, base.video / 1024, name.c_str());
    });
    Log("--- model pool --- end.");
    report();
}

void CModelPool::report()
{
    u32 models = 0, unused = 0, coming = 0, users = 0;
    size_t idle = 0, system = 0, video = 0, unused_bytes = 0;
    m_bases.for_each([&](const shared_str&, const ModelBase& base) {
        const u32 now = base.users;
        ++models;
        coming += !base.whole;
        users += now;
        idle += base.idle.size();
        system += base.system;
        video += base.video;
        if (!now)
        {
            ++unused;
            unused_bytes += ModelTraits::bytes(base);
        }
    });
    constexpr size_t MB = size_t(1) << 20;
    Msg("* models: %u, %zu MB in memory and %zu MB on the card (room %zu MB); %u references, %zu idle instances", models,
        system / MB, video / MB, MODEL_ROOM / MB, users, idle);
    Msg("* models: %u unreferenced, %zu MB; %u not whole yet; %zu kept by the settings", unused, unused_bytes / MB, coming,
        m_kept.size());
    Msg("* motions: %zu MB (room %zu MB)", motion_sets::bytes() / MB, MOTION_ROOM / MB);
}

size_t CModelPool::memory_usage()
{
    size_t instances = 0;
    m_bases.for_each([&instances](const shared_str&, const ModelBase& base) {
        instances += (base.users + base.idle.size()) * instance_bytes(base);
    });
    return m_bases.bytes() + instances;
}
} // namespace xray::render
