// TextureManager.h: interface for the CTextureManager class.
//
//////////////////////////////////////////////////////////////////////

#pragma once

#include "Shader.h"
#include "tss_def.h"
#include "TextureDescrManager.h"

#include "xrCommon/xr_hash.h"
#include "xrCommon/xr_hash_map.h"
#include "xrScriptEngine/script_engine.hpp"

#include <unordered_map>
#include <utility>

struct DaSeasonLatch;
namespace gvk::shader
{
struct ConstantBuffer;
}

namespace xray::render
{
class CConstantBuffer;

// Texture seasons (r__season, xrEngine/da_season.h). The latched overlay folders (one per texture
// category) textures resolve against now, null until the first sync; it moves only in
// CResourceManager::SyncTextureSeason.
const DaSeasonLatch* texture_season();
// The overlay file of texture `name` (no extension) in the folder `latch` gives its category: for a
// texture of the level folder the level's own copy (seasons\<folder>\levels\<level>\<name>.dds) first,
// then the common one (seasons\<folder>\<name>.dds). False when the category wears the base set or
// there is no overlay; `fn` is scratch then.
bool texture_season_overlay(pcstr name, const DaSeasonLatch* latch, string_path& fn);

// The textures of what the main thread creates meanwhile come over the loaders (docs/dead-air/ASSETS.md): a model whose
// textures are on their way is drawn from the frame they have come (da_texture_stream_there).
class TexturesAhead
{
public:
    TexturesAhead() { ++s_depth; }
    ~TexturesAhead() { --s_depth; }
    TexturesAhead(const TexturesAhead&) = delete;
    TexturesAhead& operator=(const TexturesAhead&) = delete;
    static bool on() { return s_depth != 0; }

private:
    static inline u32 s_depth{};
};

// What is made once per content, a table of any size: found by the hash of the content, which each one keeps.
template <typename T>
class ByContent
{
public:
    template <typename Same>
    T* find(u64 content, Same&& same) const
    {
        for (auto [it, end] = m_all.equal_range(content); it != end; ++it)
            if (same(*it->second))
                return it->second;
        return nullptr;
    }
    T* add(u64 content, T* made)
    {
        made->dwFlags |= xr_resource_flagged::RF_REGISTERED;
        made->content = content;
        m_all.emplace(content, made);
        return made;
    }
    bool remove(const T* gone)
    {
        for (auto [it, end] = m_all.equal_range(gone->content); it != end; ++it)
        {
            if (it->second != gone)
                continue;
            m_all.erase(it);
            return true;
        }
        return false;
    }
    // One more user of each: what nobody else holds stays while they are kept.
    xr_vector<resptr_core<T, resptr_base<T>>> keep() const
    {
        xr_vector<resptr_core<T, resptr_base<T>>> kept;
        kept.reserve(m_all.size());
        for (const auto& [content, one] : m_all)
            kept.emplace_back(one);
        return kept;
    }
    size_t size() const { return m_all.size(); }

private:
    std::unordered_multimap<u64, T*> m_all;
};

// defs
class CResourceManager
{
private:
    struct str_hash
    {
        size_t operator()(LPCSTR value) const noexcept { return xr_hash_string(value); }
    };
    struct str_equal
    {
        bool operator()(LPCSTR left, LPCSTR right) const noexcept { return xr_strcmp(left, right) == 0; }
    };
    struct texture_detail
    {
        const char* T;
        R_constant_setup* cs;
    };

public:
    using map_Blender = xr_flat_hash_map<const char*, IBlender*, str_hash, str_equal>;
    using map_Texture = xr_flat_hash_map<const char*, CTexture*, str_hash, str_equal>;
    using map_RT = xr_flat_hash_map<const char*, CRT*, str_hash, str_equal>;
    using map_VS = xr_flat_hash_map<const char*, SVS*, str_hash, str_equal>;
    using map_GS = xr_flat_hash_map<const char*, SGS*, str_hash, str_equal>;
    using map_HS = xr_flat_hash_map<const char*, SHS*, str_hash, str_equal>;
    using map_DS = xr_flat_hash_map<const char*, SDS*, str_hash, str_equal>;
    using map_CS = xr_flat_hash_map<const char*, SCS*, str_hash, str_equal>;
    using map_PS = xr_flat_hash_map<const char*, SPS*, str_hash, str_equal>;
    using map_TD = xr_flat_hash_map<const char*, texture_detail, str_hash, str_equal>;

private:
    // data
    map_Blender m_blenders;
    map_Texture m_textures;
    map_RT m_rtargets;
    map_VS m_vs;
    map_PS m_ps;
    map_GS m_gs;
    map_DS m_ds;
    map_HS m_hs;
    map_CS m_cs;

    map_TD m_td;

    xr_vector<SState*> v_states;
    xr_vector<SDeclaration*> v_declarations;
    ByContent<SGeometry> v_geoms;
    xr_vector<R_constant_table*> v_constant_tables;

    xr_vector<CConstantBuffer*> v_constant_buffer;
    xr_vector<SInputSignature*> v_input_signature;

    // lists
    ByContent<STextureList> lst_textures;
    // main shader-array
    ByContent<SProgram> v_programs;
    ByContent<SPass> v_passes;
    ByContent<ShaderElement> v_elements;
    ByContent<Shader> v_shaders;
    Lock v_shaders_lock;

    xr_vector<ref_texture> m_necessary;
    xr_set<shared_str> m_level_persistent_textures;
    bool m_level_textures_tracked{};
    // misc
public:
    CTextureDescrMngr m_textures_description;
    //.	CInifile*											m_textures_description;
    xr_vector<std::pair<shared_str, R_constant_setup*>> v_constant_setup;
    BOOL bDeferredLoad;
    bool m_shader_fallback_allowed;
    CScriptEngine ScriptEngine;
    Lock ScriptEngineLock;

private:
    void LS_Load();
    void LS_Unload();

public:
    // Miscelaneous
    void _ParseList(sh_list& dest, LPCSTR names);
    IBlender* _GetBlender(LPCSTR Name);
    IBlender* _FindBlender(LPCSTR Name);
    void _GetMemoryUsage(u32& m_base, u32& c_base, u32& m_lmaps, u32& c_lmaps);
    void _DumpMemoryUsage();
    //.	BOOL							_GetDetailTexture	(LPCSTR Name, LPCSTR& T, R_constant_setup* &M);

    map_Blender& _GetBlenders() { return m_blenders; }
    // Debug
    void DBG_VerifyTextures();

    // Low level resource creation
    // `load`: a new one is loaded at once, unless the uploads are deferred.
    CTexture* _CreateTexture(LPCSTR Name, bool load = true);
    // The level needs the textures of a shader that was made before it, as if it were made now. Whoever keeps shaders from
    // level to level says so: what a level leaves behind is unloaded and stays so.
    void AskForTextures(const Shader& shader);
    void _DeleteTexture(const CTexture* T);

    R_constant_table* _CreateConstantTable(R_constant_table& C);
    void _DeleteConstantTable(const R_constant_table* C);

    CConstantBuffer* _CreateConstantBuffer(const gvk::shader::ConstantBuffer& table, u32 kind);
    void _DeleteConstantBuffer(const CConstantBuffer* pBuffer);

    // container is a vertex shader's container v2.
    SInputSignature* _CreateInputSignature(const void* container, size_t size);
    void _DeleteInputSignature(const SInputSignature* pSignature);

    CRT* _CreateRT(LPCSTR Name, u32 w, u32 h, gvk::LegacyFormat f, u32 slices_num = 1, Flags32 flags = {},
        const TargetPlace& place = {});
    void _DeleteRT(const CRT* RT);



    SGS* _CreateGS(LPCSTR Name, u32 flags = 0);
    void _DeleteGS(const SGS* GS);

    SHS* _CreateHS(LPCSTR Name, u32 flags = 0);
    void _DeleteHS(const SHS* HS);

    SDS* _CreateDS(LPCSTR Name, u32 flags = 0);
    void _DeleteDS(const SDS* DS);

    SCS* _CreateCS(LPCSTR Name, u32 flags = 0);
    void _DeleteCS(const SCS* CS);

    SPS* _CreatePS(LPCSTR Name, u32 flags = 0);
    void _DeletePS(const SPS* PS);

    SVS* _CreateVS(cpcstr shader, u32 flags = 0);
    void _DeleteVS(const SVS* VS);

    SProgram* _CreateProgram(const SProgram& proto);
    void _DeleteProgram(const SProgram* program);

    SPass* _CreatePass(const SPass& proto);
    void _DeletePass(const SPass* P);

    // Shader compiling / optimizing
    SState* _CreateState(SimulatorStates& Code);
    void _DeleteState(const SState* SB);

    SDeclaration* _CreateDecl(const VertexElement* dcl);
    void _DeleteDecl(const SDeclaration* dcl);

    STextureList* _CreateTextureList(STextureList& L);
    void _DeleteTextureList(const STextureList* L);

    ShaderElement* _CreateElement(ShaderElement&& L);
    void _DeleteElement(const ShaderElement* L);

    Shader* _CreateShader(Shader&& S);
    Shader* _cpp_Create(LPCSTR s_shader, LPCSTR s_textures = nullptr);
    Shader* _cpp_Create(
        IBlender* B, LPCSTR s_shader = nullptr, LPCSTR s_textures = nullptr);
    Shader* _lua_Create(LPCSTR s_shader, LPCSTR s_textures);
    BOOL _lua_HasShader(LPCSTR s_shader);

    CResourceManager() : bDeferredLoad(TRUE)
    {
        m_textures.reserve(2048);
        m_shader_fallback_allowed = true;
    }

    ~CResourceManager();

    void OnDeviceCreate(IReader* F);
    void OnDeviceCreate(LPCSTR name);
    void OnDeviceDestroy(BOOL bKeepTextures);

    // The passes there are, with their shaders, pipelines and textures.
    xr_vector<ref_pass> KeepPasses() const { return v_passes.keep(); }
    // These settings (xr_resource_shader::settings) are others now: the shaders that read them are found no more.
    void ForgetShadersOf(u32 settings);

    void CompatibilityCheck();

    // Creation/Destroying
    Shader* Create(LPCSTR s_shader = nullptr, LPCSTR s_textures = nullptr);
    Shader* Create(
        IBlender* B, LPCSTR s_shader = nullptr, LPCSTR s_textures = nullptr);
    void Delete(const Shader* S);
    void RegisterConstantSetup(LPCSTR name, R_constant_setup* s)
    {
        v_constant_setup.emplace_back(shared_str(name), s);
    }

    SGeometry* CreateGeom(SDeclaration* dcl, VertexBufferHandle vb, IndexBufferHandle ib, u32 vb_stride);
    SGeometry* CreateGeom(const VertexElement* decl, VertexBufferHandle vb, IndexBufferHandle ib);
    SGeometry* CreateGeom(u32 FVF, VertexBufferHandle vb, IndexBufferHandle ib);

    void DeleteGeom(const SGeometry* VS);
    void DeferredLoad(BOOL E) { bDeferredLoad = E; }
    void BeginDeferredUpload();
    void DeferredUpload();
    void DeferredUnload();
    // Writes into the log the textures loaded for drawing, those no pass bound for the last ten seconds and, by folder,
    // those no pass bound since they were loaded.
    void LogTextureUse() const;
    void BeginLevelTextureTracking();
    void UnloadLevelTextures();
    // The season latched other texture folders since the textures were resolved: switches the resolver
    // over and reloads every loaded texture whose category changed folder and that has an overlay in
    // either. Main thread, between frames.
    void SyncTextureSeason();
    // Every texture held (the main thread's, between frames: da_texture_stream.cpp).
    template <typename F>
    void ForEachTexture(F&& f) const
    {
        for (const auto& [name, texture] : m_textures)
            f(texture);
    }
    void StoreNecessaryTextures();
    void DestroyNecessaryTextures();
    void Dump(bool bBrief);

private:
    template <typename T>
    T& GetShaderMap();

    template <typename T>
    T* CreateShader(cpcstr name, pcstr filename = nullptr, u32 flags = 0);

    template <typename T>
    bool DestroyShader(const T* sh);

    template <typename T>
    void ForgetShaders(u32 settings);

    template <typename T>
    bool reclaim(xr_vector<T*>& vec, const T* ptr)
    {
        auto it = vec.begin();
        const auto end = vec.cend();

        for (; it != end; ++it)
        {
            if (*it == ptr)
            {
                vec.erase(it);
                return true;
            }
        }
        return false;
    }
};

// The shaders ship with the content, which may be older than the program: a missing file is fatal to compile, so a pass
// that can stay off asks first.
IReader* open_shader(pcstr shader);
bool shader_file_exists(pcstr shader);
} // namespace xray::render
