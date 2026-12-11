// TextureManager.h: interface for the CTextureManager class.
//
//////////////////////////////////////////////////////////////////////

#pragma once

#include "Shader.h"
#include "tss_def.h"
#include "TextureDescrManager.h"

#include "xrCommon/xr_hash_map.h"
#include "xrScriptEngine/script_engine.hpp"

struct DaSeasonLatch;
namespace gvk::shader
{
struct ConstantBuffer;
}

namespace xray::render::RENDER_NAMESPACE
{
class CConstantBuffer;

// Engine-private shader flag (never reaches the compiler): compile with FXC even in a DXC session
// (DXBC twins, dxc.md 3.6). The shader maps key such a shader with a "|fxc" suffix.
constexpr u32 RSC_FXC = 1u << 31;

// Texture seasons (r__season, xrEngine/da_season.h). The latched overlay folders (one per texture
// category) textures resolve against now, null until the first sync; it moves only in
// CResourceManager::SyncTextureSeason.
const DaSeasonLatch* texture_season();
// The overlay file of texture `name` (no extension) in the folder `latch` gives its category: for a
// texture of the level folder the level's own copy (seasons\<folder>\levels\<level>\<name>.dds) first,
// then the common one (seasons\<folder>\<name>.dds). False when the category wears the base set or
// there is no overlay; `fn` is scratch then.
bool texture_season_overlay(pcstr name, const DaSeasonLatch* latch, string_path& fn);

// defs
class ECORE_API CResourceManager
{
private:
    struct str_pred
    {
        bool operator()(LPCSTR x, LPCSTR y) const { return xr_strcmp(x, y) < 0; }
    };
    struct str_hash
    {
        size_t operator()(LPCSTR value) const noexcept
        {
            size_t hash = sizeof(size_t) == 8 ? size_t{14695981039346656037ull} : size_t{2166136261u};
            const size_t prime = sizeof(size_t) == 8 ? size_t{1099511628211ull} : size_t{16777619u};
            while (*value)
            {
                hash ^= static_cast<u8>(*value++);
                hash *= prime;
            }
            return hash;
        }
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
    using map_Blender = xr_map<const char*, IBlender*, str_pred>;
    using map_Texture = xr_flat_hash_map<const char*, CTexture*, str_hash, str_equal>;
    using map_Matrix = xr_map<const char*, CMatrix*, str_pred>;
    using map_Constant = xr_map<const char*, CConstant*, str_pred>;
    using map_RT = xr_map<const char*, CRT*, str_pred>;
    //	DX10 cut DEFINE_MAP_PRED(const char*,CRTC*,			map_RTC,		map_RTCIt,			str_pred);
    using map_VS = xr_map<const char*, SVS*, str_pred>;
    using map_GS = xr_map<const char*, SGS*, str_pred>;
    using map_HS = xr_map<const char*, SHS*, str_pred>;
    using map_DS = xr_map<const char*, SDS*, str_pred>;
    using map_CS = xr_map<const char*, SCS*, str_pred>;
    using map_PS = xr_map<const char*, SPS*, str_pred>;
    using map_TD = xr_map<const char*, texture_detail, str_pred>;

private:
    // data
    map_Blender m_blenders;
    map_Texture m_textures;
    map_Matrix m_matrices;
    map_Constant m_constants;
    map_RT m_rtargets;
    //	DX10 cut map_RTC												m_rtargets_c;
    map_VS m_vs;
    map_PS m_ps;
    map_GS m_gs;
    map_DS m_ds;
    map_HS m_hs;
    map_CS m_cs;

    map_TD m_td;

    xr_vector<SState*> v_states;
    xr_vector<SDeclaration*> v_declarations;
    // [dx12:gd] begin members
    // [dx12:gd] end members
    xr_vector<SGeometry*> v_geoms;
    xr_vector<R_constant_table*> v_constant_tables;

    xr_vector<CConstantBuffer*> v_constant_buffer[R__NUM_CONTEXTS];
    xr_vector<SInputSignature*> v_input_signature;

    // lists
    xr_vector<STextureList*> lst_textures;
    xr_vector<SMatrixList*> lst_matrices;
    xr_vector<SConstantList*> lst_constants;

    // main shader-array
    xr_vector<SPass*> v_passes;
    xr_vector<ShaderElement*> v_elements;
    xr_vector<Shader*> v_shaders;
    Lock v_shaders_lock;

    xr_vector<ref_texture> m_necessary;
    xr_set<shared_str> m_level_persistent_textures;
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
    void DBG_VerifyGeoms();
    void DBG_VerifyTextures();

    // Editor cooperation
    void ED_UpdateBlender(LPCSTR Name, IBlender* data);
    void ED_UpdateMatrix(LPCSTR Name, CMatrix* data);
    void ED_UpdateConstant(LPCSTR Name, CConstant* data);
#ifdef _EDITOR
    void ED_UpdateTextures(AStringVec* names);
#endif

    // Low level resource creation
    CTexture* _CreateTexture(LPCSTR Name);
    void _DeleteTexture(const CTexture* T);

    CMatrix* _CreateMatrix(LPCSTR Name);
    void _DeleteMatrix(const CMatrix* M);

    CConstant* _CreateConstant(LPCSTR Name);
    void _DeleteConstant(const CConstant* C);

    R_constant_table* _CreateConstantTable(R_constant_table& C);
    void _DeleteConstantTable(const R_constant_table* C);

    CConstantBuffer* _CreateConstantBuffer(u32 context_id, const gvk::shader::ConstantBuffer& table, u32 kind);
    void _DeleteConstantBuffer(u32 context_id, const CConstantBuffer* pBuffer);

    // container is a vertex shader's container v2.
    SInputSignature* _CreateInputSignature(const void* container, size_t size);
    void _DeleteInputSignature(const SInputSignature* pSignature);

    CRT* _CreateRT(LPCSTR Name, u32 w, u32 h, gvk::LegacyFormat f, u32 SampleCount = 1, u32 slices_num = 1, Flags32 flags = {});
    void _DeleteRT(const CRT* RT);

//	DX10 cut CRTC*							_CreateRTC			(LPCSTR Name, u32 size,	gvk::LegacyFormat f);
//	DX10 cut void							_DeleteRTC			(const CRTC*	RT	);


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

    SPass* _CreatePass(const SPass& proto);
    void _DeletePass(const SPass* P);

    // Shader compiling / optimizing
    SState* _CreateState(SimulatorStates& Code);
    void _DeleteState(const SState* SB);

    SDeclaration* _CreateDecl(const VertexElement* dcl);
    void _DeleteDecl(const SDeclaration* dcl);
    // [dx12:gd] begin api
    // The declaration of base plus one per-instance u32 GDREF in slot 1 (GPU-driven trees), and a
    // geometry over it; cached like their plain counterparts.
    SDeclaration* _CreateDeclGD(const SDeclaration* base);
    SGeometry* CreateGeomGD(SDeclaration* dcl, VertexBufferHandle vb, IndexBufferHandle ib, u32 vb_stride);
    // [dx12:gd] end api

    STextureList* _CreateTextureList(STextureList& L);
    void _DeleteTextureList(const STextureList* L);

    SMatrixList* _CreateMatrixList(SMatrixList& L);
    void _DeleteMatrixList(const SMatrixList* L);

    SConstantList* _CreateConstantList(SConstantList& L);
    void _DeleteConstantList(const SConstantList* L);

    ShaderElement* _CreateElement(ShaderElement&& L);
    void _DeleteElement(const ShaderElement* L);

    Shader* _cpp_Create(LPCSTR s_shader, LPCSTR s_textures = nullptr, LPCSTR s_constants = nullptr, LPCSTR s_matrices = nullptr);
    Shader* _cpp_Create(
        IBlender* B, LPCSTR s_shader = nullptr, LPCSTR s_textures = nullptr, LPCSTR s_constants = nullptr, LPCSTR s_matrices = nullptr);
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

    void reset_begin();
    void reset_end();

    void CompatibilityCheck();

    // Creation/Destroying
    Shader* Create(LPCSTR s_shader = nullptr, LPCSTR s_textures = nullptr, LPCSTR s_constants = nullptr, LPCSTR s_matrices = nullptr);
    Shader* Create(
        IBlender* B, LPCSTR s_shader = nullptr, LPCSTR s_textures = nullptr, LPCSTR s_constants = nullptr, LPCSTR s_matrices = nullptr);
    void Delete(const Shader* S);
    void RegisterConstantSetup(LPCSTR name, R_constant_setup* s)
    {
        v_constant_setup.emplace_back(shared_str(name), s);
    }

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
    static void ShutdownTextureUploadPool();
    void Evict();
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
} // namespace xray::render::RENDER_NAMESPACE
