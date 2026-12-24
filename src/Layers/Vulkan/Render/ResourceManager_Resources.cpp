#include "stdafx.h"

namespace xray::render
{
namespace texture_residency
{
void mark_requested(const CTexture* texture);
void forget(const CTexture* texture);
}

void fix_texture_name(pstr fn);

void simplify_texture(string_path& fn)
{
    static const bool iamGameDesigner = strstr(Core.Params, "-game_designer");
    if (iamGameDesigner)
    {
        if (strstr(fn, "$user"))
            return;
        if (strstr(fn, "ui" DELIMITER))
            return;
        if (strstr(fn, "lmap#"))
            return;
        if (strstr(fn, "act" DELIMITER))
            return;
        if (strstr(fn, "fx" DELIMITER))
            return;
        if (strstr(fn, "glow" DELIMITER))
            return;
        if (strstr(fn, "map" DELIMITER))
            return;
        xr_strcpy(fn, "ed" DELIMITER "ed_not_existing_texture");
    }
}

SState* CResourceManager::_CreateState(SimulatorStates& state_code)
{
    // Search equal state-code
    for (SState* C : v_states)
    {
        SimulatorStates& base = C->state_code;
        if (base.equal(state_code))
            return C;
    }

    // Create New
    SState* S = v_states.emplace_back(xr_new<SState>());
    state_code.record(S->state); // S->state will be assigned here
    S->dwFlags |= xr_resource_flagged::RF_REGISTERED;
    S->state_code = state_code;
    return S;
}

void CResourceManager::_DeleteState(const SState* state)
{
    if (0 == (state->dwFlags & xr_resource_flagged::RF_REGISTERED))
        return;
    if (reclaim(v_states, state))
        return;
    Msg("! ERROR: Failed to find compiled stateblock");
}

void CResourceManager::_DeleteProgram(const SProgram* program)
{
    if (0 == (program->dwFlags & xr_resource_flagged::RF_REGISTERED))
        return;
    if (v_programs.remove(program))
        return;
    Msg("! ERROR: Failed to find compiled program");
}

void CResourceManager::_DeletePass(const SPass* P)
{
    if (0 == (P->dwFlags & xr_resource_flagged::RF_REGISTERED))
        return;
    if (v_passes.remove(P))
        return;
    Msg("! ERROR: Failed to find compiled pass");
}

void CResourceManager::_DeleteDecl(const SDeclaration* dcl)
{
    if (0 == (dcl->dwFlags & xr_resource_flagged::RF_REGISTERED))
        return;
    if (reclaim(v_declarations, dcl))
        return;
    Msg("! ERROR: Failed to find compiled vertex-declarator");
}

R_constant_table* CResourceManager::_CreateConstantTable(R_constant_table& C)
{
    if (C.empty())
        return nullptr;

    for (R_constant_table* table : v_constant_tables)
        if (table->equal(C))
            return table;

    static u32 last_id{};
    R_constant_table* table = v_constant_tables.emplace_back(xr_new<R_constant_table>(C));
    table->collect_setups();
    table->id = ++last_id;
    table->dwFlags |= xr_resource_flagged::RF_REGISTERED;

    return table;
}

void CResourceManager::_DeleteConstantTable(const R_constant_table* C)
{
    if (0 == (C->dwFlags & xr_resource_flagged::RF_REGISTERED))
        return;
    if (reclaim(v_constant_tables, C))
        return;
    Msg("! ERROR: Failed to find compiled constant-table");
}

CRT* CResourceManager::_CreateRT(LPCSTR Name, u32 w, u32 h, gvk::LegacyFormat f, u32 sampleCount /* = 1 */, u32 slices_num /*=1*/,
    Flags32 flags /*= {}*/, const TargetPlace& place /*= {}*/)
{
    R_ASSERT(Name && Name[0] && w && h);

    // ***** first pass - search already created RT
    pstr N = pstr(Name);
    map_RT::iterator I = m_rtargets.find(N);
    if (I != m_rtargets.end())
        return I->second;
    else
    {
        CRT* RT = xr_new<CRT>();
        RT->dwFlags |= xr_resource_flagged::RF_REGISTERED;
        m_rtargets.emplace(RT->set_name(Name), RT);
        if (Device.b_is_Ready)
            RT->create(Name, w, h, f, sampleCount, slices_num, flags, place);
        return RT;
    }
}

void CResourceManager::_DeleteRT(const CRT* RT)
{
    if (0 == (RT->dwFlags & xr_resource_flagged::RF_REGISTERED))
        return;
    pstr N = pstr(RT->cName.c_str());
    map_RT::iterator I = m_rtargets.find(N);
    if (I != m_rtargets.end())
    {
        m_rtargets.erase(I);
        return;
    }
    Msg("! ERROR: Failed to find render-target '%s'", RT->cName.c_str());
}

SGeometry* CResourceManager::CreateGeom(const VertexElement* decl, VertexBufferHandle vb, IndexBufferHandle ib)
{
    R_ASSERT(decl && vb);

    SDeclaration* dcl = _CreateDecl(decl);
    u32 vb_stride = GetDeclVertexSize(decl, 0);

    return CreateGeom(dcl, vb, ib, vb_stride);
}

namespace
{
u64 content_of(const SDeclaration* dcl, VertexBufferHandle vb, IndexBufferHandle ib, u32 vb_stride)
{
    const u64 parts[] = {u64(dcl), u64(vb), u64(ib), vb_stride};
    return xr_hash_bytes(parts, sizeof(parts));
}
} // namespace

SGeometry* CResourceManager::CreateGeom(SDeclaration* dcl, VertexBufferHandle vb, IndexBufferHandle ib, u32 vb_stride)
{
    const u64 content = content_of(dcl, vb, ib, vb_stride);
    if (SGeometry* geom = v_geoms.find(content,
            [&](const SGeometry& G) { return G.dcl == dcl && G.vb == vb && G.ib == ib && G.vb_stride == vb_stride; }))
        return geom;

    SGeometry* Geom = xr_new<SGeometry>();
    Geom->dcl = dcl;
    Geom->vb = vb;
    Geom->vb_stride = vb_stride;
    Geom->ib = ib;
    return v_geoms.add(content, Geom);
}

void CResourceManager::RemarkGeoms()
{
    v_geoms.change_all([](SGeometry& geom) {
        if (geom.vb == RImplementation.Vertex.old_pVB)
            geom.vb = RImplementation.Vertex.Buffer();
        // (Else: with both dynamic index buffers gone their addresses may be equal.)
        if (geom.ib == RImplementation.Index.old_pIB)
            geom.ib = RImplementation.Index.Buffer();
        else if (geom.ib == RImplementation.old_QuadIB)
            geom.ib = RImplementation.QuadIB;
        return content_of(geom.dcl._get(), geom.vb, geom.ib, geom.vb_stride);
    });
}

SGeometry* CResourceManager::CreateGeom(u32 FVF, VertexBufferHandle vb, IndexBufferHandle ib)
{
    thread_local xr_vector<VertexElement> decl;
    // On failure the thread_local still holds the previous call's layout, and that is what used
    // to be cached under this FVF - a foreign vertex format, with no log line. Name it instead.
    if (!gvk::DeclFromFvf(FVF, decl))
    {
        Msg("! CreateGeom: no vertex declaration for FVF 0x%08X", FVF);
        return nullptr;
    }
    SGeometry* g = CreateGeom(decl.data(), vb, ib);
    return g;
}

void CResourceManager::DeleteGeom(const SGeometry* Geom)
{
    if (0 == (Geom->dwFlags & xr_resource_flagged::RF_REGISTERED))
        return;
    if (v_geoms.remove(Geom))
        return;
    Msg("! ERROR: Failed to find compiled geometry-declaration");
}

CTexture* CResourceManager::_CreateTexture(LPCSTR _Name, bool load)
{
    // DBG_VerifyTextures	();
    if (!_Name || !_Name[0])
        return nullptr;
    if (!xr_strcmp(_Name, "null"))
        return nullptr;
    string_path Name;
    xr_strcpy(Name, _Name); //. andy if (strext(Name)) *strext(Name)=0;
    fix_texture_name(Name);

#ifdef DEBUG
    simplify_texture(Name);
#endif //	DEBUG

    // ***** first pass - search already loaded texture
    pstr N = pstr(Name);
    const bool wanted = load && Device.b_is_Ready && !bDeferredLoad;
    // Behind the loading screen nothing is waited for one by one: the next frame begins when all of it has come.
    const bool ahead = TexturesAhead::on() || (g_pWorld && (!g_pWorld->bReady || Device.dwPrecacheFrame));
    auto I = m_textures.find(N);
    if (I != m_textures.end())
    {
        texture_residency::mark_requested(I->second);
        // One of an earlier level, cold since it was left.
        if (wanted && ahead)
            I->second->LoadAhead(Assets::Priority::Visible);
        return I->second;
    }

    CTexture* T = xr_new<CTexture>();
    T->dwFlags |= xr_resource_flagged::RF_REGISTERED;
    m_textures.emplace(T->set_name(Name), T);
    texture_residency::mark_requested(T);
    T->Preload();
    if (wanted)
        ahead ? void(T->LoadAhead(Assets::Priority::Visible)) : T->Load();
    return T;
}

void CResourceManager::AskForTextures(const Shader& shader)
{
    const bool wanted = Device.b_is_Ready && !bDeferredLoad;
    each_texture(shader, [wanted](CTexture& texture) {
        texture_residency::mark_requested(&texture);
        if (wanted)
            texture.LoadAhead(Assets::Priority::Visible);
    });
}

void CResourceManager::_DeleteTexture(const CTexture* T)
{

    if (0 == (T->dwFlags & xr_resource_flagged::RF_REGISTERED))
        return;
    texture_residency::forget(T);
    pstr N = pstr(T->cName.c_str());
    map_Texture::iterator I = m_textures.find(N);
    if (I != m_textures.end())
    {
        m_textures.erase(I);
        return;
    }
    Msg("! ERROR: Failed to find texture surface '%s'", T->cName.c_str());
}

#ifdef DEBUG
void CResourceManager::DBG_VerifyTextures()
{
    map_Texture::iterator I = m_textures.begin();
    map_Texture::iterator E = m_textures.end();
    for (; I != E; ++I)
    {
        R_ASSERT(I->first);
        R_ASSERT(I->second);
        R_ASSERT(I->second->cName);
        R_ASSERT(0 == xr_strcmp(I->first, I->second->cName.c_str()));
    }
}
#endif

bool cmp_tl(const std::pair<u32, ref_texture>& _1, const std::pair<u32, ref_texture>& _2)
{
    return _1.first < _2.first;
}

STextureList* CResourceManager::_CreateTextureList(STextureList& L)
{
    std::sort(L.begin(), L.end(), cmp_tl);
    u64 content = L.size();
    for (const auto& [stage, texture] : L)
    {
        const u64 parts[] = {content, stage, u64(texture._get())};
        content = xr_hash_bytes(parts, sizeof(parts));
    }
    if (STextureList* base = lst_textures.find(content, [&](const STextureList& other) { return L.equal(other); }))
        return base;
    return lst_textures.add(content, xr_new<STextureList>(L));
}

void CResourceManager::_DeleteTextureList(const STextureList* L)
{
    if (0 == (L->dwFlags & xr_resource_flagged::RF_REGISTERED))
        return;
    if (lst_textures.remove(L))
        return;
    Msg("! ERROR: Failed to find compiled list of textures");
}

} // namespace xray::render
