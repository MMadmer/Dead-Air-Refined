// TextureManager.cpp: implementation of the CResourceManager class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#pragma hdrstop

#include "xrCore/Threading/ParallelForEach.hpp"

#include "ResourceManager.h"
#include "tss.h"
#include "Blender.h"
#include "Blender_Recorder.h"

#include "Layers/Vulkan/Deferred/da_texload.h"
#include "Layers/Vulkan/Deferred/da_rt.h"
#include "da_temporal.h"

#include "xrEngine/da_season.h"

#include <chrono>
#include <condition_variable>
#include <optional>
#include "da_texture_stream.h"

namespace xray::render::RENDER_NAMESPACE
{
namespace texture_residency
{
using ExclusionMap = xr_flat_hash_map<const CTexture*, u8>;

std::optional<ExclusionMap>& deferred_upload_exclusions()
{
    static std::optional<ExclusionMap> exclusions;
    return exclusions;
}

void mark_requested(const CTexture* texture)
{
    if (auto& exclusions = deferred_upload_exclusions())
        exclusions->erase(texture);
}

void forget(const CTexture* texture)
{
    mark_requested(texture);
}

void exclude(const CTexture* texture)
{
    auto& exclusions = deferred_upload_exclusions();
    if (!exclusions)
    {
        exclusions.emplace();
        exclusions->reserve(2048);
    }
    exclusions->try_emplace(texture, 0);
}

bool is_excluded(const CTexture* texture)
{
    const auto& exclusions = deferred_upload_exclusions();
    return exclusions && exclusions->contains(texture);
}

void clear()
{
    deferred_upload_exclusions().reset();
}
}

namespace
{
class TextureUploadPool final
{
public:
    TextureUploadPool()
    {
        workers.reserve(maximumWorkers);
        for (size_t workerIndex = 0; workerIndex < maximumWorkers; ++workerIndex)
            workers.emplace_back(&TextureUploadPool::WorkerMain, this, workerIndex);
    }

    ~TextureUploadPool()
    {
        {
            std::lock_guard lock(mutex);
            stopping = true;
        }
        workAvailable.notify_all();

        for (auto& worker : workers)
            worker.join();
    }

    void Start(xr_vector<CTexture*>&& batch, size_t requestedWorkers, pcstr label)
    {
        std::unique_lock lock(mutex);
        VERIFY(!workersRemaining);

        textures = std::move(batch);
        workerLimit = std::min(requestedWorkers, maximumWorkers);
        workersRemaining = workerLimit;
        nextTexture.store(0, std::memory_order_relaxed);
        da_texload_batch_begin(label, textures.size(), workerLimit);
        ++generation;
        workAvailable.notify_all();
    }

    // The joining thread reports the batch ([texload] line) with how long it was blocked.
    void Wait()
    {
        float waitedMs = 0.f;
        {
            std::unique_lock lock(mutex);
            if (workersRemaining)
            {
                const auto started = std::chrono::steady_clock::now();
                completed.wait(lock, [this] { return !workersRemaining; });
                textures.clear();
                waitedMs = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - started).count();
            }
        }
        da_texload_batch_joined(waitedMs);
    }

    bool IsRunning()
    {
        std::lock_guard lock(mutex);
        return workersRemaining != 0;
    }

    void Run(xr_vector<CTexture*>&& batch, size_t requestedWorkers, pcstr label)
    {
        Start(std::move(batch), requestedWorkers, label);
        Wait();
    }

private:
    void WorkerMain(size_t workerIndex)
    {
        da_texload_batch_worker();
        size_t observedGeneration{};
        for (;;)
        {
            std::unique_lock lock(mutex);
            workAvailable.wait(lock, [this, observedGeneration]
            {
                return stopping || generation != observedGeneration;
            });

            if (stopping)
                return;

            observedGeneration = generation;
            if (workerIndex >= workerLimit)
                continue;

            const auto* batch = &textures;
            lock.unlock();

            for (size_t index = nextTexture.fetch_add(1, std::memory_order_relaxed);
                 index < batch->size();
                 index = nextTexture.fetch_add(1, std::memory_order_relaxed))
            {
                (*batch)[index]->Load();
            }

            lock.lock();
            if (!--workersRemaining)
            {
                da_texload_batch_end();
                completed.notify_one();
            }
        }
    }

private:
    static constexpr size_t maximumWorkers = 4;

    xr_vector<std::thread> workers;
    std::mutex mutex;
    std::condition_variable workAvailable;
    std::condition_variable completed;
    xr_vector<CTexture*> textures;
    std::atomic_size_t nextTexture{};
    size_t workerLimit{};
    size_t workersRemaining{};
    size_t generation{};
    bool stopping{};
};

TextureUploadPool*& texture_upload_pool()
{
    static TextureUploadPool* pool{};
    return pool;
}

size_t texture_upload_worker_count(size_t textureCount)
{
    constexpr size_t taskMemoryBudget = 128 * 1024 * 1024;
    constexpr size_t maximumLoaderBudget = 512 * 1024 * 1024;
    const auto memory = Memory.statistics();
    const size_t availableBudget = std::min(memory.largestFreeBlock / 8, maximumLoaderBudget);
    const size_t budgetedWorkers = std::clamp(availableBudget / taskMemoryBudget, size_t{2}, size_t{4});
    return std::min(budgetedWorkers, textureCount);
}

xr_vector<CTexture*> collect_unloaded_textures(const CResourceManager::map_Texture& resources)
{
    xr_vector<CTexture*> textures;
    textures.reserve(resources.size());
    for (const auto& [name, texture] : resources)
    {
        UNUSED(name);
        // Unloaded wrappers from prior levels stay cold until a new texture request revives them.
        if (!texture->flags.bLoaded && !texture_residency::is_excluded(texture))
            textures.push_back(texture);
    }
    return textures;
}

// The season folders the resolver serves; null until the first sync, when only base textures resolve.
// Moved by SyncTextureSeason with the upload pool idle; read by every texture load, the upload workers'
// included.
std::atomic<const DaSeasonLatch*> textureSeason{};

// The current level's folder name, "" before one is set: the last component of the $level$ alias.
void season_level_name(string_path& level)
{
    level[0] = 0;
    FS_Path* path = nullptr;
    if (!FS.get_path("$level$", &path) || !path->m_Add)
        return;
    xr_strcpy(level, path->m_Add);
    size_t length = xr_strlen(level);
    while (length && (level[length - 1] == _DELIMITER || level[length - 1] == '/'))
        level[--length] = 0;
    if (pcstr last = strrchr(level, _DELIMITER))
        memmove(level, last + 1, xr_strlen(last + 1) + 1);
}
}

const DaSeasonLatch* texture_season() { return textureSeason.load(std::memory_order_acquire); }

bool texture_season_overlay(pcstr name, const DaSeasonLatch* latch, string_path& fn)
{
    if (!name || !name[0])
        return false;
    // The category of the name picks the folder; null = its base texture.
    pcstr const season = da_season_latch_folder(latch, name);
    if (!season)
        return false;
    string_path level;
    season_level_name(level);
    // The folders in front of the name and the textures root must still fit a path.
    if (xr_strlen(name) + xr_strlen(level) > sizeof(string_path) / 2)
        return false;
    string_path overlay;
    // Lightmaps, LOD atlases and the other level folder textures repeat their names from level to level.
    if (level[0] && texture_file(fn, "$level$", name))
    {
        strconcat(overlay, "seasons" DELIMITER, season, DELIMITER "levels" DELIMITER, level, DELIMITER, name);
        if (texture_file(fn, "$game_textures$", overlay))
            return true;
    }
    strconcat(overlay, "seasons" DELIMITER, season, DELIMITER, name);
    return texture_file(fn, "$game_textures$", overlay);
}

//	Already defined in Texture.cpp
void fix_texture_name(pstr fn);
/*
void fix_texture_name(LPSTR fn)
{
    LPSTR _ext = strext(fn);
    if (_ext &&
        (0==xr_stricmp(_ext, ".tga") ||
        0==xr_stricmp(_ext, ".dds") ||
        0==xr_stricmp(_ext, ".bmp") ||
        0==xr_stricmp(_ext, ".ogm")))
        *_ext = 0;
}
*/

//--------------------------------------------------------------------------------------------------------------
IBlender* CResourceManager::_GetBlender(LPCSTR Name)
{
    R_ASSERT(Name && Name[0]);

    pstr N = pstr(Name);
    map_Blender::iterator I = m_blenders.find(N);

    if (I == m_blenders.end())
    {
        Msg("! Shader '%s' not found in library.", Name);
        return nullptr;
    }

    return I->second;
}

IBlender* CResourceManager::_FindBlender(LPCSTR Name)
{
    if (!(Name && Name[0]))
        return nullptr;

    pstr N = pstr(Name);
    map_Blender::iterator I = m_blenders.find(N);
    if (I == m_blenders.end())
        return nullptr;
    else
        return I->second;
}

void CResourceManager::ED_UpdateBlender(LPCSTR Name, IBlender* data)
{
    pstr N = pstr(Name);
    map_Blender::iterator I = m_blenders.find(N);
    if (I != m_blenders.end())
    {
        R_ASSERT(data->getDescription().CLS == I->second->getDescription().CLS);
        xr_delete(I->second);
        I->second = data;
    }
    else
    {
        m_blenders.emplace(xr_strdup(Name), data);
    }
}

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////
void CResourceManager::_ParseList(sh_list& dest, LPCSTR names)
{
    if (nullptr == names || 0 == names[0])
        names = "$null";

    dest.clear();
    char* P = (char*)names;
    svector<char, 128> N;

    while (*P)
    {
        if (*P == ',')
        {
            // flush
            N.push_back(0);
            xr_strlwr(N.begin());

            fix_texture_name(N.begin());
            //. andy			if (strext(N.begin())) *strext(N.begin())=0;
            dest.push_back(N.begin());
            N.clear();
        }
        else
        {
            N.push_back(*P);
        }
        P++;
    }
    if (N.size())
    {
        // flush
        N.push_back(0);
        xr_strlwr(N.begin());

        fix_texture_name(N.begin());
        //. andy		if (strext(N.begin())) *strext(N.begin())=0;
        dest.push_back(N.begin());
    }
}

ShaderElement* CResourceManager::_CreateElement(ShaderElement&& S)
{
    if (S.passes.empty())
        return nullptr;

    // Search equal in shaders array
    for (ShaderElement* elem : v_elements)
        if (S.equal(*elem))
            return elem;

    // Create _new_ entry
    ShaderElement* N = v_elements.emplace_back(xr_new<ShaderElement>(std::move(S)));
    N->dwFlags |= xr_resource_flagged::RF_REGISTERED;
    return N;
}

void CResourceManager::_DeleteElement(const ShaderElement* S)
{
    if (0 == (S->dwFlags & xr_resource_flagged::RF_REGISTERED))
        return;
    if (reclaim(v_elements, S))
        return;
    Msg("! ERROR: Failed to find compiled 'shader-element'");
}

Shader* CResourceManager::_cpp_Create(
    IBlender* B, LPCSTR s_shader, LPCSTR s_textures, LPCSTR s_constants, LPCSTR s_matrices)
{
    CBlender_Compile C;
    Shader S;

    //.
    // if (strstr(s_shader,"transparent"))	__asm int 3;

    // Access to template
    C.BT = B;
    C.bFFP = RImplementation.o.ffp;
    C.bDetail = FALSE;
#ifdef _EDITOR
    if (!C.BT)
    {
        ELog.Msg(mtError, "Can't find shader '%s'", s_shader);
        return 0;
    }
    C.bFFP = true;
#else
    UNUSED(s_shader);
#endif

    // Parse names
    _ParseList(C.L_textures, s_textures);
    _ParseList(C.L_constants, s_constants);
    _ParseList(C.L_matrices, s_matrices);

    // Compile element	(LOD0 - HQ)
    {
        C.iElement = SE_R1_NORMAL_HQ;
        C.bDetail = m_textures_description.GetDetailTexture(C.L_textures[0], C.detail_texture, C.detail_scaler);
        ShaderElement E;
        C._cpp_Compile(&E);
        S.E[SE_R1_NORMAL_HQ] = _CreateElement(std::move(E));
    }

    // Compile element	(LOD1)
    {
        C.iElement = SE_R1_NORMAL_LQ;
        C.bDetail = m_textures_description.GetDetailTexture(C.L_textures[0], C.detail_texture, C.detail_scaler);
        ShaderElement E;
        C._cpp_Compile(&E);
        S.E[SE_R1_NORMAL_LQ] = _CreateElement(std::move(E));
    }

    // Compile element
    {
        C.iElement = SE_R1_LPOINT;
        C.bDetail = m_textures_description.GetDetailTexture(C.L_textures[0], C.detail_texture, C.detail_scaler);
        ShaderElement E;
        C._cpp_Compile(&E);
        S.E[SE_R1_LPOINT] = _CreateElement(std::move(E));
    }

    // Compile element
    {
        C.iElement = SE_R1_LSPOT;
        C.bDetail = m_textures_description.GetDetailTexture(C.L_textures[0], C.detail_texture, C.detail_scaler);
        ShaderElement E;
        C._cpp_Compile(&E);
        S.E[SE_R1_LSPOT] = _CreateElement(std::move(E));
    }

    // Compile element
    {
        C.iElement = SE_R1_LMODELS;
        C.bDetail = TRUE; //.$$$ HACK :)
        ShaderElement E;
        C._cpp_Compile(&E);
        S.E[SE_R1_LMODELS] = _CreateElement(std::move(E));
    }

    // Compile element
    {
        C.iElement = 5;
        C.bDetail = FALSE;
        ShaderElement E;
        C._cpp_Compile(&E);
        S.E[5] = _CreateElement(std::move(E));
    }

    // Search equal in shaders array
    for (u32 it = 0; it < v_shaders.size(); it++)
        if (S.equal(v_shaders[it]))
            return v_shaders[it];

    // Create _new_ entry
    Shader* N = v_shaders.emplace_back(xr_new<Shader>(std::move(S)));
    N->dwFlags |= xr_resource_flagged::RF_REGISTERED;
    return N;
}

Shader* CResourceManager::_cpp_Create(LPCSTR s_shader, LPCSTR s_textures, LPCSTR s_constants, LPCSTR s_matrices)
{
    if (!GEnv.isDedicatedServer)
    {
        IBlender* pBlender = _GetBlender(s_shader ? s_shader : "null");
        if (!pBlender)
            return nullptr;
        return _cpp_Create(pBlender, s_shader, s_textures, s_constants, s_matrices);
    }
    return nullptr;
}

IReader* open_shader(pcstr shader)
{
    string_path shaderPath;

    FS.update_path(shaderPath, "$game_shaders$", RImplementation.getShaderPath());
    xr_strcat(shaderPath, shader);

    return FS.r_open(shaderPath);
}

void CResourceManager::CompatibilityCheck()
{
    ZoneScoped;

    // Check Shoker HQ Geometry Fix support
    {
        IReader* skinh = open_shader("skin.h");
        R_ASSERT3(skinh, "Can't open shader", "skin.h");
        xr_string str(static_cast<pcstr>(skinh->pointer()), skinh->length());

        bool hq_skinning = true;
        // search for (12.f / 32768.f)
        const auto check = [&](cpcstr searchBegin, cpcstr searchEnd) -> bool
        {
            cpcstr begin = strstr(str.c_str(), searchBegin);
            if (!begin)
                return false;

            cpcstr end = strstr(begin, searchEnd);
            if (!end)
                return false;

            str.assign(begin, end);
            pcstr ptr = str.data();

            if ((ptr = strstr(ptr, "12.")))     // 12.f or 12.0
            {
                if ((ptr = strstr(ptr, "/")))   // /
                    if (strstr(ptr, "32768."))  // 32768.f or 32768.0
                    {
                        hq_skinning = false;    // found
                        return true;
                    }
            }
            return false;
        };
        if (!check("u_position", "sbones_array"))
        {
            check("skinning_pos", "skinning_0");
        }
        RImplementation.m_hq_skinning = hq_skinning;
        FS.r_close(skinh);
    }
}

Shader* CResourceManager::Create(IBlender* B, LPCSTR s_shader, LPCSTR s_textures, LPCSTR s_constants, LPCSTR s_matrices)
{
    if (GEnv.isDedicatedServer)
        return nullptr;

    return _cpp_Create(B, s_shader, s_textures, s_constants, s_matrices);
}

Shader* CResourceManager::Create(LPCSTR s_shader, LPCSTR s_textures, LPCSTR s_constants, LPCSTR s_matrices)
{
    if (!GEnv.isDedicatedServer)
    {
        if (_lua_HasShader(s_shader))
            return _lua_Create(s_shader, s_textures);
        else
        {
            Shader* pShader = _cpp_Create(s_shader, s_textures, s_constants, s_matrices);
            if (pShader)
                return pShader;
            else
            {
                if (_lua_HasShader("stub_default"))
                    return _lua_Create("stub_default", s_textures);
                else
                {
                    FATAL("Can't find stub_default.s");
                    return 0;
                }
            }
        }
    }
    return nullptr;
}

void CResourceManager::Delete(const Shader* S)
{
    if (0 == (S->dwFlags & xr_resource_flagged::RF_REGISTERED))
        return;
    if (reclaim(v_shaders, S))
        return;
    Msg("! ERROR: Failed to find complete shader");
}

void CResourceManager::BeginDeferredUpload()
{
    if (!Device.b_is_Ready)
        return;

    auto*& uploadPool = texture_upload_pool();
    if (!uploadPool)
        uploadPool = xr_new<TextureUploadPool>();
    if (uploadPool->IsRunning())
        return;

    auto textures = collect_unloaded_textures(m_textures);
    if (textures.empty())
        return;

    const size_t workerCount = texture_upload_worker_count(textures.size());
    Msg("* Early texture upload: %zu textures, %zu workers", textures.size(), workerCount);
    uploadPool->Start(std::move(textures), workerCount, "early");
}

void CResourceManager::DeferredUpload()
{
    if (!Device.b_is_Ready)
        return;

    ZoneScoped;

    const u64 uploadStart = da_texload_ticks();
    auto*& uploadPool = texture_upload_pool();
    if (!uploadPool)
        uploadPool = xr_new<TextureUploadPool>();
    uploadPool->Wait();

    auto textures = collect_unloaded_textures(m_textures);
    if (!textures.empty())
    {
        const size_t workerCount = texture_upload_worker_count(textures.size());
        Msg("* Final texture upload: %zu textures, %zu workers", textures.size(), workerCount);
        uploadPool->Run(std::move(textures), workerCount, "final");
    }
    // The level's batches are resident; later loads are synchronous (the rest of the load, then play).
    if (g_pWorld)
        da_texload_game_begin(da_texload_ms_since(uploadStart));
}

void CResourceManager::ShutdownTextureUploadPool()
{
    da_texload_game_end();
    auto*& uploadPool = texture_upload_pool();
    if (uploadPool)
        uploadPool->Wait();
    xr_delete(uploadPool);
}

void CResourceManager::LogTextureUse() const
{
    constexpr u32 kIdleFrames = 600;
    constexpr double kMB = 1024.0 * 1024.0;
    const u32 frame = Device.dwFrame;
    u64 held = 0, idle = 0, never = 0;
    u32 heldN = 0, idleN = 0, neverN = 0;
    xr_map<xr_string, u64> folders;
    xr_vector<std::pair<u64, pcstr>> largest;
    // The streamed ones (da_texture_stream.h) by what is bound: the tail, a part of the chain, the whole.
    u64 streamBytes[3]{};
    u32 streamN[3]{};
    for (const auto& [name, texture] : m_textures)
    {
        const u64 bytes = texture->flags.bUser || !texture->flags.bLoaded ? 0 : texture->VideoBytes();
        if (!bytes)
            continue;
        if (texture->m_stream.load(std::memory_order_relaxed))
        {
            const u32 top = texture->m_residentTop.load(std::memory_order_relaxed);
            const u32 k = top <= texture->m_tailTop ? 0 : (top < texture->m_fullTop ? 1 : 2);
            streamBytes[k] += bytes;
            ++streamN[k];
        }
        const u32 bound = texture->m_bound_frame.load(std::memory_order_relaxed);
        held += bytes;
        ++heldN;
        if (bound + kIdleFrames > frame)
            continue;
        idle += bytes;
        ++idleN;
        if (bound)
            continue;
        never += bytes;
        ++neverN;
        const pcstr cut = strpbrk(name, "\\/");
        folders[cut ? xr_string(name, cut) : xr_string("(root)")] += bytes;
        largest.emplace_back(bytes, name);
    }
    Msg("* [vram] textures: %.0f MB in %u loaded, %.0f MB in %u not bound for %u frames (%.0f MB in %u never)", held / kMB, heldN,
        idle / kMB, idleN, kIdleFrames, never / kMB, neverN);
    Msg("* [vram] streamed: %.0f MB in %u at the tail, %.0f MB in %u in part, %.0f MB in %u whole", streamBytes[0] / kMB,
        streamN[0], streamBytes[1] / kMB, streamN[1], streamBytes[2] / kMB, streamN[2]);
    xr_vector<std::pair<u64, xr_string>> byFolder;
    for (const auto& [folder, bytes] : folders)
        byFolder.emplace_back(bytes, folder);
    std::sort(byFolder.begin(), byFolder.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (size_t i = 0; i < byFolder.size() && i < 20; ++i)
        Msg("*   never %-24s %7.1f MB", byFolder[i].second.c_str(), byFolder[i].first / kMB);
    std::sort(largest.begin(), largest.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (size_t i = 0; i < largest.size() && i < 40; ++i)
        Msg("*   never %-48s %6.1f MB", largest[i].second, largest[i].first / kMB);
}

void CResourceManager::DeferredUnload()
{
    if (!Device.b_is_Ready)
        return;

    ZoneScoped;

    auto*& uploadPool = texture_upload_pool();
    if (uploadPool)
        uploadPool->Wait();
    for (auto& texture : m_textures)
        texture.second->Unload();
}

void CResourceManager::BeginLevelTextureTracking()
{
    // A level load starts: the previous level's in-game numbers end here if its unload kept the textures.
    da_texload_game_end();
    m_level_persistent_textures.clear();

    for (const auto& texture : m_textures)
    {
        if (texture.second->flags.bLoaded)
            m_level_persistent_textures.emplace(texture.first);
    }
}

void CResourceManager::UnloadLevelTextures()
{
    da_texload_game_end();
    auto*& uploadPool = texture_upload_pool();
    if (uploadPool)
        uploadPool->Wait();

    u32 unloaded_count = 0;
    u64 unloaded_memory = 0;

    for (const auto& texture : m_textures)
    {
        CTexture* resource = texture.second;
        // A render target's texture ($user$...) is the renderer's, whenever a shader first bound it: unloaded, it
        // would lose the target's surface, and the next world would read nothing until a renderer reset.
        if (!strncmp(texture.first, "$user$", sizeof("$user$") - 1))
            continue;
        const bool was_loaded_before_level = m_level_persistent_textures.find(texture.first) !=
            m_level_persistent_textures.end();
        if (was_loaded_before_level)
            continue;

        texture_residency::exclude(resource);
        if (!resource->flags.bLoaded)
            continue;

        unloaded_memory += resource->flags.MemoryUsage;
        resource->Unload();
        ++unloaded_count;
    }

    m_level_persistent_textures.clear();
    Msg("* Level texture unload: %u textures, %llu MiB released", unloaded_count, unloaded_memory / 1048576);
}

void CResourceManager::SyncTextureSeason()
{
    const DaSeasonLatch* const target = da_season_latch();
    const DaSeasonLatch* const current = texture_season();
    // A latch is one immutable combination of folders: another pointer, other folders.
    if (target == current || !Device.b_is_Ready)
        return;

    ZoneScoped;
    CTimer timer;
    timer.Start();

    auto*& uploadPool = texture_upload_pool();
    // Its batch resolves against the old season and completes before the switch.
    if (uploadPool)
        uploadPool->Wait();

    // A loaded texture changes file when its category moved to another folder and either folder has an
    // overlay of it; the categories that kept their folder are not even looked up. $user$ and the other
    // engine-made names have no file: their owners set their surfaces.
    xr_vector<CTexture*> textures, streamed;
    string_path scratch;
    for (const auto& [name, texture] : m_textures)
    {
        if (!texture->flags.bLoaded || name[0] == '$' ||
            da_season_latch_folder(current, name) == da_season_latch_folder(target, name))
        {
            continue;
        }
        if (texture_season_overlay(name, current, scratch) || texture_season_overlay(name, target, scratch))
            (texture->season_streams() ? streamed : textures).push_back(texture);
    }
    // Every load from here on resolves against the new season, the later ones of cold wrappers included.
    textureSeason.store(target, std::memory_order_release);

    // A picture's new file is loaded on the stream's workers and takes the old one's place between frames: the old
    // season is drawn until then, and the change costs the frame nothing. The old file goes as the new one comes.
    for (CTexture* texture : streamed)
        da_texture_stream_season(texture);

    // In chunks, each keeping the views it drops alive until its new ones exist: a new view never takes the
    // address of the one it replaces, which is how the ray tracing tables tell a reloaded texture. They move
    // to the new views before the old ones go (da_rt_textures_replaced): a released view still named by a
    // bindless slot would read null for a frame. The chunk also bounds the memory both copies take at once.
    constexpr size_t chunkSize = 128;
    if (!textures.empty() && !uploadPool)
        uploadPool = xr_new<TextureUploadPool>();
    xr_vector<gvk::ShaderResourceView*> held;
    held.reserve(chunkSize);
    for (size_t first = 0; first < textures.size(); first += chunkSize)
    {
        xr_vector<CTexture*> chunk;
        chunk.reserve(chunkSize);
        for (size_t index = first; index < textures.size() && index < first + chunkSize; ++index)
        {
            CTexture* texture = textures[index];
            if (gvk::ShaderResourceView* view = texture->get_SRView())
            {
                view->AddRef();
                held.push_back(view);
            }
            texture->Unload();
            chunk.push_back(texture);
        }
        const size_t workerCount = texture_upload_worker_count(chunk.size());
        uploadPool->Run(std::move(chunk), workerCount, "season");
        da_rt_textures_replaced();
        for (gvk::ShaderResourceView* view : held)
            view->Release();
        held.clear();
    }
    // TAA and the upscalers would blend the old season into the first frames of the new one.
    if (!textures.empty())
        da_history_request_reset("texture season");

    // The first sync of a session only names the folders; a reload is worth a line either way.
    if (current || !textures.empty() || !streamed.empty())
    {
        Msg("* Texture season #%u -> #%u (%s): %zu textures reloaded in %u ms, %zu on the stream", current ? current->id : 0,
            target->id, target->name, textures.size(), u32(timer.GetElapsed_ms()), streamed.size());
    }
}

#ifdef _EDITOR
void CResourceManager::ED_UpdateTextures(AStringVec* names)
{
    // 1. Unload
    if (names)
    {
        for (u32 nid = 0; nid < names->size(); nid++)
        {
            auto I = m_textures.find((*names)[nid].c_str());
            if (I != m_textures.end())
                I->second->Unload();
        }
    }
    else
    {
        for (auto t = m_textures.begin(); t != m_textures.end(); t++)
            t->second->Unload();
    }

    // 2. Load
    // DeferredUpload	();
}
#endif

void CResourceManager::_GetMemoryUsage(u32& m_base, u32& c_base, u32& m_lmaps, u32& c_lmaps)
{
    m_base = c_base = m_lmaps = c_lmaps = 0;

    map_Texture::iterator I = m_textures.begin();
    map_Texture::iterator E = m_textures.end();
    for (; I != E; ++I)
    {
        u32 m = I->second->flags.MemoryUsage;
        if (strstr(I->first, "lmap"))
        {
            c_lmaps++;
            m_lmaps += m;
        }
        else
        {
            c_base++;
            m_base += m;
        }
    }
}
void CResourceManager::_DumpMemoryUsage()
{
    xr_multimap<u32, std::pair<u32, shared_str>> mtex;

    // sort
    {
        map_Texture::iterator I = m_textures.begin();
        map_Texture::iterator E = m_textures.end();
        for (; I != E; ++I)
        {
            u32 m = I->second->flags.MemoryUsage;
            shared_str n = I->second->cName;
            mtex.emplace(m, std::make_pair(I->second->ref_count.load(), n));
        }
    }

    // dump
    {
        xr_multimap<u32, std::pair<u32, shared_str>>::iterator I = mtex.begin();
        xr_multimap<u32, std::pair<u32, shared_str>>::iterator E = mtex.end();
        for (; I != E; ++I)
            Msg("* %4.1f : [%4d] %s", float(I->first) / 1024.f, I->second.first, I->second.second.c_str());
    }
}

void CResourceManager::Evict()
{
}
/*
BOOL	CResourceManager::_GetDetailTexture(LPCSTR Name,LPCSTR& T, R_constant_setup* &CS)
{
    LPSTR N = LPSTR(Name);
    map_TD::iterator I = m_td.find	(N);
    if (I!=m_td.end())
    {
        T	= I->second.T;
        CS	= I->second.cs;
        return TRUE;
    } else {
        return FALSE;
    }
}*/
} // namespace xray::render::RENDER_NAMESPACE
