#pragma once

//#define RBackend_PGO

#ifdef RBackend_PGO
#define PGO(a) a
#else
#define PGO(a)
#endif

#include "Layers/xrRender/BufferUtils.h"
#include "R_DStreams.h"
#include "r_constants_cache.h"
#include "R_Backend_xform.h"
#include "R_Backend_hemi.h"
#include "R_Backend_tree.h"

#ifdef USE_DX11
#include "Layers/xrRenderPC_R4/r_backend_lod.h"
#include "Layers/xrRenderDX11/StateManager/dx11StateManager.h"
#include "Layers/xrRenderDX11/StateManager/dx11ShaderResourceStateCache.h"
#include "Layers/xrRenderDX11/StateManager/dx11StateCache.h"
#endif

#include "FVF.h"

namespace xray::render::RENDER_NAMESPACE
{
const u32 CULL_CCW = D3DCULL_CCW;
const u32 CULL_CW = D3DCULL_CW;
const u32 CULL_NONE = D3DCULL_NONE;

///		detailed statistic
struct R_statistics_element
{
    u32 verts, dips;
    ICF void add(u32 _verts)
    {
        verts += _verts;
        dips++;
    }
};

struct R_statistics
{
    R_statistics_element s_static;
    R_statistics_element s_flora;
    R_statistics_element s_flora_lods;
    R_statistics_element s_details;
    R_statistics_element s_ui;
    R_statistics_element s_dynamic;
    R_statistics_element s_dynamic_sw;
    R_statistics_element s_dynamic_inst;
    R_statistics_element s_dynamic_1B;
    R_statistics_element s_dynamic_2B;
    R_statistics_element s_dynamic_3B;
    R_statistics_element s_dynamic_4B;
};

#pragma warning(push)
#pragma warning(disable:4324)
class ECORE_API CBackend
{
public:
    enum
    {
        MaxCBuffers = 14
    };

public:
    R_xforms xforms;
    R_hemi hemi;
    R_tree tree;
#ifdef USE_DX11
    R_LOD LOD;
#endif

#if defined(USE_DX11)
    ref_cbuffer m_aVertexConstants[MaxCBuffers];
    ref_cbuffer m_aPixelConstants[MaxCBuffers];

    ref_cbuffer m_aGeometryConstants[MaxCBuffers];
    ref_cbuffer m_aComputeConstants[MaxCBuffers];

    ref_cbuffer m_aHullConstants[MaxCBuffers];
    ref_cbuffer m_aDomainConstants[MaxCBuffers];

    // One past the highest slot each array has ever had bound. The desired layout knows
    // its own extent; this is what the previous table left behind and still has to be
    // unbound, so the union of the two is all set_Constants needs to walk.
    u32 m_aVertexConstantsCount{};
    u32 m_aPixelConstantsCount{};
    u32 m_aGeometryConstantsCount{};
    u32 m_aComputeConstantsCount{};
    u32 m_aHullConstantsCount{};
    u32 m_aDomainConstantsCount{};

    D3D_PRIMITIVE_TOPOLOGY m_PrimitiveTopology;
    ID3DInputLayout* m_pInputLayout;
    SDeclaration* m_pInputLayoutDecl;
    ID3DBlob* m_pInputLayoutSignature;
    u32 texture_slice_epoch{};
    u32 dummy1; // Padding to avoid warning
    u32 dummy2; // Padding to avoid warning
#endif
private:
    // Render-targets
#if defined (USE_DX11)
    ID3DRenderTargetView* pRT[4];
    ID3DDepthStencilView* pZB;
    ID3DDepthStencilView* depth_dimensions_zb{};
    u32 depth_dimensions_width{};
    u32 depth_dimensions_height{};
#elif defined(USE_OGL)
    GLuint pFB;
    GLuint pRT[4];
    GLuint pZB;
#else
#   error No graphics API selected or enabled!
#endif

    // Vertices/Indices/etc
    SDeclaration* decl;
    VertexBufferHandle vb;
    IndexBufferHandle ib;
    u32 vb_stride;

    // Pixel/Vertex constants
    alignas(16) R_constants constants;
    R_constant_table* ctable;
    R_constant* lmaterial_base_constant;

    // Shaders/State
    ID3DState* state;
#if defined(USE_DX11)
    ID3DPixelShader* ps;
    ID3DVertexShader* vs;
    ID3DGeometryShader* gs;
    ID3D11HullShader* hs;
    ID3D11DomainShader* ds;
    ID3D11ComputeShader* cs;
#elif defined(USE_OGL)
    GLuint ps;
    GLuint vs;
    GLuint gs;
    GLuint pp;
#else
#   error No graphics API selected or enabled!
#endif

    // The vertex shader name is needed in RELEASE too: a failed input-layout creation
    // makes an object invisible silently, and without the culprit's name the failure has
    // to be hunted by elimination. Costs one pointer assignment per shader change.
    LPCSTR vs_name{ nullptr };

#ifdef DEBUG
    LPCSTR ps_name;
    LPCSTR gs_name;
#   if defined(USE_DX11)
    LPCSTR hs_name;
    LPCSTR ds_name;
    LPCSTR cs_name;
#   endif
#   ifdef USE_OGL
    pcstr pp_name;
#   endif
#endif // DEBUG

    u32 stencil_enable;
    u32 stencil_func;
    u32 stencil_ref;
    u32 stencil_mask;
    u32 stencil_writemask;
    u32 stencil_fail;
    u32 stencil_pass;
    u32 stencil_zfail;
    u32 colorwrite_mask;
    u32 fill_mode;
    u32 cull_mode;
#if defined(USE_OGL)
    u32 winding_flip;
#endif
    u32 z_enable;
    u32 z_func;
    u32 alpha_ref;
    mutable D3D_VIEWPORT viewport_cache{};
    mutable bool viewport_valid{};
    Irect scissor_cache{};
    bool scissor_enabled{};
    bool scissor_valid{};

    // Lists
    STextureList* T;
    SMatrixList* M;
    SConstantList* C;

    // Lists-expanded
    CTexture* textures_ps[CTexture::mtMaxPixelShaderTextures]; // stages
    //CTexture* textures_vs[5]; // dmap + 4 vs
    CTexture* textures_vs[CTexture::mtMaxVertexShaderTextures]; // vs (and the mesh shaders)
    CTexture* textures_gs[CTexture::mtMaxGeometryShaderTextures]; // 4 vs
    s8 last_texture_ps;
    s8 last_texture_vs;
    s8 last_texture_gs;
#if defined(USE_DX11)
    CTexture* textures_hs[CTexture::mtMaxHullShaderTextures]; // 4 vs
    CTexture* textures_ds[CTexture::mtMaxDomainShaderTextures]; // 4 vs
    CTexture* textures_cs[CTexture::mtMaxComputeShaderTextures]; // 4 vs
    s8 last_texture_hs;
    s8 last_texture_ds;
    s8 last_texture_cs;
#endif

    CMatrix* matrices[8]{}; // matrices are supported only for FFP

public:
    struct _stats
    {
        struct
        {
            u32 calls;
            u32 verts;
            u32 polys;
        } render;
        struct
        {
            u32 calls;
            u32 groups_x;
            u32 groups_y;
            u32 groups_z;
        } compute;
        u32 vs;
        u32 ps;
        u32 gs;
        u32 hs;
        u32 ds;
        u32 cs;
        u32 pp;
        u32 decl;
        u32 vb;
        u32 ib;
        u32 states; // Number of times the shader-state changes
        u32 textures; // Number of times the shader-tex changes
        u32 matrices; // Number of times the shader-xform changes
        u32 constants; // Number of times the shader-consts changes
        u32 xforms;
        u32 target_rt;
        u32 target_zb;

        R_statistics r;
    } stat;

    u32 context_id{ CHW::IMM_CTX_ID };
    bool detailRendering{};

public:
    CTexture* get_ActiveTexture(u32 stage)
    {
        if (stage < CTexture::rstVertex)
            return textures_ps[stage];

        if (stage < CTexture::rstGeometry)
            return textures_vs[stage - CTexture::rstVertex];
#if defined(USE_DX11)
        if (stage < CTexture::rstHull)
            return textures_gs[stage - CTexture::rstGeometry];

        if (stage < CTexture::rstDomain)
            return textures_hs[stage - CTexture::rstHull];

        if (stage < CTexture::rstCompute)
            return textures_ds[stage - CTexture::rstDomain];

        if (stage < CTexture::rstInvalid)
            return textures_cs[stage - CTexture::rstCompute];
#endif // USE_DX11
        VERIFY(!"Invalid texture stage");
        return nullptr;
    }

    float o_hemi;
    float o_hemi_cube[/*CROS_impl::NUM_FACES*/6];
    float o_sun;

    void apply_lmaterial();

#if defined(USE_DX11)
    IC void get_ConstantDirect(const shared_str& n, size_t DataSize, void** pVData, void** pGData, void** pPData);
#endif

    void Invalidate();

    // API
    IC void set_xform(u32 ID, const Fmatrix& M);
    IC void set_xform_world(const Fmatrix& M);
    IC void set_xform_view(const Fmatrix& M);
    IC void set_xform_project(const Fmatrix& M);
    IC const Fmatrix& get_xform_world();
    IC const Fmatrix& get_xform_view();
    IC const Fmatrix& get_xform_project();

    u32 curr_rt_width{};
    u32 curr_rt_height{};

    IC void set_pass_targets(const ref_rt& mrt0, const ref_rt& mrt1, const ref_rt& mrt2, const ref_rt& zb);

#if defined(USE_DX11)
    IC void set_RT(ID3DRenderTargetView* RT, u32 ID = 0);
    IC void set_ZB(ID3DDepthStencilView* ZB);
    IC void get_ZB_dimensions(ID3DDepthStencilView* ZB, bool msaa, u32& width, u32& height);
    IC ID3DRenderTargetView* get_RT(u32 ID = 0);
    IC ID3DDepthStencilView* get_ZB();
#elif defined(USE_OGL)
    IC void set_FB(GLuint FB = 0);
    IC void set_RT(GLuint RT, u32 ID = 0);
    IC void set_ZB(GLuint ZB);
    IC GLuint get_FB();
    IC GLuint get_RT(u32 ID = 0);
    IC GLuint get_ZB();
#else
#   error No graphics API selected or enabled!
#endif

#if defined(USE_DX11)
    IC void ClearRT(ID3DRenderTargetView* rt, const Fcolor& color);

    IC void ClearZB(ID3DDepthStencilView* zb, float depth);
    IC void ClearZB(ID3DDepthStencilView* zb, float depth, u8 stencil);

    IC bool ClearRTRect(ID3DRenderTargetView* rt, const Fcolor& color, size_t numRects, const Irect* rects);
    IC bool ClearZBRect(ID3DDepthStencilView* zb, float depth, size_t numRects, const Irect* rects);
#elif defined(USE_OGL)
    IC void ClearRT(GLuint rt, const Fcolor& color);

    IC void ClearZB(GLuint zb, float depth);
    IC void ClearZB(GLuint zb, float depth, u8 stencil);

    IC bool ClearRTRect(GLuint rt, const Fcolor& color, size_t numRects, const Irect* rects);
    IC bool ClearZBRect(GLuint zb, float depth, size_t numRects, const Irect* rects);
#else
#   error No graphics API selected or enabled!
#endif

    ICF void ClearRT(ref_rt& rt, const Fcolor& color) { ClearRT(rt->pRT, color); }
    ICF bool ClearRTRect(ref_rt& rt, const Fcolor& color, size_t numRects, const Irect* rects)
    {
        return ClearRTRect(rt->pRT, color, numRects, rects);
    }

#if defined(USE_OGL)
    ICF void ClearZB(ref_rt& zb, float depth) { ClearZB(zb->pRT, depth);}
    ICF void ClearZB(ref_rt& zb, float depth, u8 stencil) { ClearZB(zb->pRT, depth, stencil);}
    ICF bool ClearZBRect(ref_rt& zb, float depth, size_t numRects, const Irect* rects)
    {
        return ClearZBRect(zb->pRT, depth, numRects, rects);
    }
#elif defined(USE_DX11)
    ICF void ClearZB(ref_rt& zb, float depth) { ClearZB(zb->pZRT[context_id], depth); }
    ICF void ClearZB(ref_rt& zb, float depth, u8 stencil) { ClearZB(zb->pZRT[context_id], depth, stencil); }
    ICF bool ClearZBRect(ref_rt& zb, float depth, size_t numRects, const Irect* rects)
    {
        return ClearZBRect(zb->pZRT[context_id], depth, numRects, rects);
    }
#else
#   error No graphics API selected or enabled!
#endif

    IC void set_Constants(R_constant_table* C);
    void set_Constants(ref_ctable& C) { set_Constants(&*C); }

    void set_Textures(STextureList* T);
    void set_Textures(ref_texture_list& T) { set_Textures(&*T); }
#if defined(USE_DX11)
    void clear_CS_resources();
#endif

    IC void set_Matrices(SMatrixList* M);
    IC void set_Matrices(ref_matrix_list& M) { set_Matrices(&*M); }

    IC void set_Pass(SPass* P);
    void set_Pass(ref_pass& P) { set_Pass(&*P); }

    ICF void set_Element(ShaderElement* S, u32 pass = 0);
    void set_Element(ref_selement& S, u32 pass = 0) { set_Element(&*S, pass); }

    ICF void set_Shader(Shader* S, u32 pass = 0);
    void set_Shader(ref_shader& S, u32 pass = 0) { set_Shader(&*S, pass); }

    ICF void set_States(SState* _state);
    ICF void set_States(ref_state& _state) { set_States(&*_state); }

    ICF void set_Format(SDeclaration* _decl);

private:
#if defined(USE_DX11)
    ICF void set_PS(ID3DPixelShader* _ps, LPCSTR _n = nullptr);
    // True once after Invalidate for this stage bit: the set binds even when the cache matches.
    ICF bool stage_forced(u8 stage);
#elif defined(USE_OGL)
    ICF void set_PS(GLuint _ps, LPCSTR _n = 0);
#else
#   error No graphics API selected or enabled!
#endif

    ICF void set_PS(ref_ps& _ps) { set_PS(_ps->sh, _ps->cName.c_str()); }

    ICF void set_GS(ref_gs& _gs) { set_GS(_gs->sh, _gs->cName.c_str()); }

#   if defined(USE_DX11)
    ICF void set_GS(ID3DGeometryShader* _gs, LPCSTR _n = nullptr);

    ICF void set_HS(ID3D11HullShader* _hs, LPCSTR _n = nullptr);
    ICF void set_HS(ref_hs& _hs) { set_HS(_hs->sh, _hs->cName.c_str()); }

    ICF void set_DS(ID3D11DomainShader* _ds, LPCSTR _n = nullptr);
    ICF void set_DS(ref_ds& _ds) { set_DS(_ds->sh, _ds->cName.c_str()); }
#   elif defined(USE_OGL)
    ICF void set_GS(GLuint _gs, LPCSTR _n = 0);

    ICF void set_PP(GLuint _pp, pcstr _n = nullptr);
    ICF void set_PP(ref_pp& _pp) { set_PP(_pp->pp, _pp->cName.c_str()); }
#   endif

    ICF void set_VS(ref_vs& _vs);

#if defined(USE_DX11)
    ICF void set_VS(SVS* _vs);
#endif

#if defined(USE_DX11)
    ICF void set_VS(ID3DVertexShader* _vs, LPCSTR _n = nullptr);
#elif defined(USE_OGL)
    ICF void set_VS(GLuint _vs, LPCSTR _n = 0);
#else
#   error No graphics API selected or enabled!
#endif

public:
#if defined(USE_DX11)
    ICF void set_CS(ID3D11ComputeShader* _cs, LPCSTR _n = nullptr);
    ICF void set_CS(ref_cs& _cs) { set_CS(_cs->sh, _cs->cName.c_str()); }
    ICF void Compute(u32 ThreadGroupCountX, u32 ThreadGroupCountY, u32 ThreadGroupCountZ);
    // A dispatch whose group counts a compute pass wrote (three u32 at offset in args).
    ICF void ComputeIndirect(ID3D11Buffer* args, u32 offset);
#endif

public:
#if defined(USE_OGL)
    ICF bool is_TessEnabled() { return false; }
    // Position-only vertex formats (the level's fast shadow geometry) feed the bound vertex
    // shader only when it reads nothing else; GL keeps the reference behaviour.
    ICF bool vs_position_only() const { return true; }
#elif defined(USE_DX11)
    ICF bool is_TessEnabled();
    ICF bool vs_position_only() const { return m_bVSPositionOnly; }
#else
#   error No graphics API selected or enabled!
#endif

    ICF void set_Vertices(VertexBufferHandle _vb, u32 _vb_stride);
    ICF void set_Indices(IndexBufferHandle _ib);
    ICF void set_Geometry(SGeometry* _geom);
    ICF void set_Geometry(ref_geom& _geom) { set_Geometry(&*_geom); }
    IC void set_Stencil(u32 _enable, u32 _func = D3DCMP_ALWAYS, u32 _ref = 0x00, u32 _mask = 0x00,
                        u32 _writemask = 0x00, u32 _fail = D3DSTENCILOP_KEEP, u32 _pass = D3DSTENCILOP_KEEP,
                        u32 _zfail = D3DSTENCILOP_KEEP);
    IC void set_Z(u32 _enable);
    IC void set_ZFunc(u32 _func);
    IC void set_AlphaRef(u32 _value);
    IC void set_ColorWriteEnable(
        u32 _mask = D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE |
            D3DCOLORWRITEENABLE_ALPHA);
    IC void set_ColorWriteEnable(u32 _rt, u32 _mask);
    IC void set_CullMode(u32 _mode);
    u32 get_CullMode() { return cull_mode; }
    // The other winding faces front from here on, every pass's own cull mode kept: a world matrix with a negative
    // determinant turns its triangles over.
    IC void set_WindingFlip(bool flip);
    IC void set_FillMode(u32 _mode);
    void set_ClipPlanes(u32 _enable, Fplane* _planes = nullptr, u32 count = 0);
    void set_ClipPlanes(u32 _enable, Fmatrix* _xform = nullptr, u32 fmask = 0xff);
    IC void set_Scissor(const Irect* rect = nullptr);
    IC void SetViewport(const D3D_VIEWPORT& viewport) const;

    IC void SetTextureFactor(u32 factor) const;
    IC void SetAmbient(u32 ambient) const;

    // Which table set_Constants last bound. A caller that resolves the same handful of
    // constants for every element can tell from this when its answers went stale.
    ICF const R_constant_table* get_ctable() const { return ctable; }

    // constants
    ICF ref_constant get_c(LPCSTR n)
    {
        if (ctable)
            return ctable->get(n);
        return nullptr;
    }

    ICF ref_constant get_c(const shared_str& n)
    {
        if (ctable)
            return ctable->get(n);
        return nullptr;
    }

    // constants - direct (fast)
    template<typename... Args>
    ICF void set_c(R_constant* C, Args&&... args)
    {
        if (!C)
            return;
#ifdef USE_OGL
        if (!GLAD_GL_ARB_separate_shader_objects)
            VERIFY(C->pp.program == pp);
#endif
        constants.set(C, std::forward<Args>(args)...);
    }

    template<typename... Args>
    ICF void set_ca(R_constant* C, Args&&... args)
    {
        if (!C)
            return;
#ifdef USE_OGL
        if (!GLAD_GL_ARB_separate_shader_objects)
            VERIFY(C->pp.program == pp);
#endif
        constants.seta(C, std::forward<Args>(args)...);
    }

    // constants - raw string (slow)
    template<typename... Args>
    ICF void set_c(cpcstr name, Args&&... args)
    {
        if (!ctable)
            return;
        set_c(ctable->get(name)._get(), std::forward<Args>(args)...);
    }

    template<typename... Args>
    ICF void set_ca(cpcstr name, Args&&... args)
    {
        if (!ctable)
            return;
        set_ca(ctable->get(name)._get(), std::forward<Args>(args)...);
    }

    // constants - shared_str (average)
    template<typename... Args>
    ICF void set_c(const shared_str& name, Args&& ... args)
    {
        if (!ctable)
            return;
        set_c(ctable->get(name)._get(), std::forward<Args>(args)...);
    }

    template<typename... Args>
    ICF void set_ca(const shared_str& name, Args&& ... args)
    {
        if (!ctable)
            return;
        set_ca(ctable->get(name)._get(), std::forward<Args>(args)...);
    }

    // Rendering
    ICF void Render(D3DPRIMITIVETYPE T, u32 baseV, u32 startV, u32 countV, u32 startI, u32 PC);
#ifdef USE_DX11
    ICF void RenderInstanced(
        D3DPRIMITIVETYPE T, u32 baseV, u32 startV, u32 countV, u32 startI, u32 PC,
        u32 instanceCount);
#endif
    ICF void Render(D3DPRIMITIVETYPE T, u32 startV, u32 PC);

    // DirectX 12 features (docs/dead-air/dx12-features/PLAN.md 2.2).
#ifdef USE_DX11
    // The per-instance stream in IA slot 1 (null unbinds): cached like slot 0, forgotten by Invalidate.
    void set_InstanceStream(ID3D11Buffer* buffer, u32 stride);
    // maxCount indexed instanced triangle-list draws, 20-byte records of args from offset, with the
    // draw prologue of RenderInstanced.
    void RenderIndirect(ID3D11Buffer* args, u32 offset, u32 maxCount);
#endif
#if defined(XR_NATIVE)
    // The shading rate of the draws that follow: a D3D12_SHADING_RATE, the image combiner and the
    // rate image (null = none). Cached per context, forgotten by Invalidate.
    void set_ShadingRate(u8 base, u8 combiner, ID3D11Texture2D* image);
    // The rate set last; false while none is known.
    bool get_ShadingRate(u8& base, u8& combiner, ID3D11Texture2D*& image) const
    {
        base = m_shadingRateBase;
        combiner = m_shadingRateCombiner;
        image = m_shadingRateImage;
        return m_shadingRateValid;
    }
    // A mesh-shader dispatch with the bound mesh (VS slot), amplification (GS slot) and pixel
    // shaders; false = the layer refused the pipeline and the caller draws its vertex path.
    bool RenderMesh(u32 x, u32 y, u32 z);
#endif

    ICF void submit()
    {
#ifdef USE_DX11
        VERIFY(context_id != CHW::IMM_CTX_ID);
        ID3D11CommandList* pCommandList{ nullptr };
        CHK_DX(HW.get_context(context_id)->FinishCommandList(false, &pCommandList));
        HW.get_context(CHW::IMM_CTX_ID)->ExecuteCommandList(pCommandList, false);
        _RELEASE(pCommandList);
#endif
    }

#ifdef USE_DX11
    // submit() in two halves: the thread that recorded the list closes it, the immediate context's thread executes it.
    ICF ID3D11CommandList* finish()
    {
        VERIFY(context_id != CHW::IMM_CTX_ID);
        ID3D11CommandList* list{ nullptr };
        CHK_DX(HW.get_context(context_id)->FinishCommandList(false, &list));
        return list;
    }

    // A lost device finishes no list: there is nothing to execute then.
    static ICF void execute(ID3D11CommandList* list)
    {
        if (!list)
            return;
        HW.get_context(CHW::IMM_CTX_ID)->ExecuteCommandList(list, false);
        list->Release();
    }
#endif

    void gpu_mark_begin(const wchar_t* name);
    void gpu_mark_end();

    // Device create / destroy / frame signaling
    void OnFrameBegin();
    void OnFrameEnd();
    void OnDeviceCreate();
    void OnDeviceDestroy();
    void SetupStates();

    // Debug render
    void dbg_DP(D3DPRIMITIVETYPE pt, ref_geom geom, u32 vBase, u32 pc);
    void dbg_DIP(D3DPRIMITIVETYPE pt, ref_geom geom, u32 baseV, u32 startV, u32 countV, u32 startI, u32 PC);
    void dbg_SetRS(D3DRENDERSTATETYPE p1, u32 p2);
    void dbg_SetSS(u32 sampler, D3DSAMPLERSTATETYPE type, u32 value);
#ifdef DEBUG
    void dbg_Draw(D3DPRIMITIVETYPE T, FVF::L* pVerts, u32 vcnt, u16* pIdx, int pcnt);
    void dbg_Draw(D3DPRIMITIVETYPE T, FVF::L* pVerts, int pcnt);

    void dbg_DrawAABB(Fvector& T, float sx, float sy, float sz, u32 C)
    {
        Fvector half_dim;
        half_dim.set(sx, sy, sz);
        Fmatrix TM;
        TM.translate(T);
        dbg_DrawOBB(TM, half_dim, C);
    }

    void dbg_DrawOBB(Fmatrix& T, Fvector& half_dim, u32 C);
    void dbg_DrawTRI(Fmatrix& T, Fvector* p, u32 C) { dbg_DrawTRI(T, p[0], p[1], p[2], C); }
    void dbg_DrawTRI(Fmatrix& T, Fvector& p1, Fvector& p2, Fvector& p3, u32 C);
    void dbg_DrawLINE(Fmatrix& T, Fvector& p1, Fvector& p2, u32 C);
    void dbg_DrawEllipse(Fmatrix& T, u32 C);
#endif
    void dbg_OverdrawBegin();
    void dbg_OverdrawEnd();

    CBackend()
        : xforms(*this)
        , tree(*this)
        , hemi(*this)
#if defined(USE_DX11)
        , LOD(*this)
        , constants(*this)
        , StateManager(*this)
#endif
    {
        Invalidate();
    }

private:
    // Debug Draw
    void InitializeDebugDraw();
    void DestroyDebugDraw();

    ref_geom vs_L;
    ref_geom vs_TL;

#if defined(USE_DX11)
private:
    //	DirectX 11+ internal functionality
    // void CreateConstantBuffers();
    // void DestroyConstantBuffers();
    // false = no input layout could be created for the bound declaration and vertex shader;
    // the caller must not issue the draw (a null layout is not a legal draw state)
    bool ApplyVertexLayout();
    void ApplyRTandZB();
    void ApplyPrimitieTopology(D3D_PRIMITIVE_TOPOLOGY Topology);
    bool UpdateConstantBuffers(ref_cbuffer current[MaxCBuffers], u32& currentCount,
        const R_constant_table::cb_stage_binding& desired, u32& uiMin, u32& uiMax);

private:
    ID3DBlob* m_pInputSignature{ nullptr };
    bool m_bVSPositionOnly{ false };
    ID3D11Buffer* m_instanceStream{};
    u32 m_instanceStride{};
#if defined(XR_NATIVE)
    ID3D11Texture2D* m_shadingRateImage{};
    u8 m_shadingRateBase{};
    u8 m_shadingRateCombiner{};
    bool m_shadingRateValid{};
    // Shader stages Invalidate left unknown: another backend (a pooled one recording on the immediate
    // context) may have bound anything there, and the next set of a stage must reach the context.
    u8 m_stagesUnknown{};
    // The context pAnnotation marks: a pooled backend recording on the immediate context re-points it.
    u32 m_annotationContext{ u32(-1) };
    void rebind_annotation();
#endif
    ID3DUserDefinedAnnotation* pAnnotation{ nullptr };

    bool m_bChangedRTorZB;

public:
    dx11StateManager StateManager;
    dx11ShaderResourceStateCache SRVSManager;
#endif // USE_DX11
};
#pragma warning(pop)

#define RCache RImplementation.get_imm_context().cmd_list
} // namespace xray::render::RENDER_NAMESPACE
