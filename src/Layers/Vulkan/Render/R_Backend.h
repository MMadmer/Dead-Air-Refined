#pragma once

//#define RBackend_PGO

#ifdef RBackend_PGO
#define PGO(a) a
#else
#define PGO(a)
#endif

#include "Layers/Vulkan/Render/BufferUtils.h"
#include "R_DStreams.h"
#include "r_constants_cache.h"
#include "R_Backend_xform.h"
#include "R_Backend_hemi.h"
#include "R_Backend_tree.h"

#include "Layers/Vulkan/Deferred/R_Backend_LOD.h"
#include "Layers/Vulkan/Backend/StateManager/StateManager.h"
#include "Layers/Vulkan/Backend/StateManager/ShaderResourceStateCache.h"
#include "Layers/Vulkan/Backend/StateManager/StateCache.h"

#include "FVF.h"

namespace xray::render::RENDER_NAMESPACE
{
const u32 CULL_CCW = gvk::LEGACY_CULL_CCW;
const u32 CULL_CW = gvk::LEGACY_CULL_CW;
const u32 CULL_NONE = gvk::LEGACY_CULL_NONE;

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
    R_LOD LOD;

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

    gvk::PrimitiveTopology m_PrimitiveTopology;
    gvk::InputLayout* m_pInputLayout;
    SDeclaration* m_pInputLayoutDecl;
    const xr_vector<u8>* m_pInputLayoutSignature;
    u32 texture_slice_epoch{};
    u32 dummy1; // Padding to avoid warning
    u32 dummy2; // Padding to avoid warning
private:
    // The pass of the draws that follow: four colour targets, the depth and the rate.
    gvk::PassDesc m_pass;
    gvk::DepthStencilView* depth_dimensions_zb{};
    u32 depth_dimensions_width{};
    u32 depth_dimensions_height{};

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
    CRenderState* state;
    gvk::PixelShader* ps;
    gvk::VertexShader* vs;
    gvk::GeometryShader* gs;
    gvk::HullShader* hs;
    gvk::DomainShader* ds;
    gvk::ComputeShader* cs;

    // The vertex shader name is needed in RELEASE too: a failed input-layout creation
    // makes an object invisible silently, and without the culprit's name the failure has
    // to be hunted by elimination. Costs one pointer assignment per shader change.
    LPCSTR vs_name{ nullptr };

#ifdef DEBUG
    LPCSTR ps_name;
    LPCSTR gs_name;
    LPCSTR hs_name;
    LPCSTR ds_name;
    LPCSTR cs_name;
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
    u32 z_enable;
    u32 z_func;
    u32 alpha_ref;
    mutable RenderViewport viewport_cache{};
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
    CTexture* textures_hs[CTexture::mtMaxHullShaderTextures]; // 4 vs
    CTexture* textures_ds[CTexture::mtMaxDomainShaderTextures]; // 4 vs
    CTexture* textures_cs[CTexture::mtMaxComputeShaderTextures]; // 4 vs
    s8 last_texture_hs;
    s8 last_texture_ds;
    s8 last_texture_cs;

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
        if (stage < CTexture::rstHull)
            return textures_gs[stage - CTexture::rstGeometry];

        if (stage < CTexture::rstDomain)
            return textures_hs[stage - CTexture::rstHull];

        if (stage < CTexture::rstCompute)
            return textures_ds[stage - CTexture::rstDomain];

        if (stage < CTexture::rstInvalid)
            return textures_cs[stage - CTexture::rstCompute];
        VERIFY(!"Invalid texture stage");
        return nullptr;
    }

    float o_hemi;
    float o_hemi_cube[/*CROS_impl::NUM_FACES*/6];
    float o_sun;

    void apply_lmaterial();

    IC void get_ConstantDirect(const shared_str& n, size_t DataSize, void** pVData, void** pGData, void** pPData);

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

    IC void set_RT(gvk::RenderTargetView* RT, u32 ID = 0);
    IC void set_ZB(gvk::DepthStencilView* ZB);
    IC void get_ZB_dimensions(gvk::DepthStencilView* ZB, bool msaa, u32& width, u32& height);
    IC gvk::RenderTargetView* get_RT(u32 ID = 0);
    IC gvk::DepthStencilView* get_ZB();

    IC void ClearRT(gvk::RenderTargetView* rt, const Fcolor& color);

    IC void ClearZB(gvk::DepthStencilView* zb, float depth);
    IC void ClearZB(gvk::DepthStencilView* zb, float depth, u8 stencil);

    IC bool ClearRTRect(gvk::RenderTargetView* rt, const Fcolor& color, size_t numRects, const Irect* rects);
    IC bool ClearZBRect(gvk::DepthStencilView* zb, float depth, size_t numRects, const Irect* rects);

    ICF void ClearRT(ref_rt& rt, const Fcolor& color) { ClearRT(rt->pRT, color); }
    ICF bool ClearRTRect(ref_rt& rt, const Fcolor& color, size_t numRects, const Irect* rects)
    {
        return ClearRTRect(rt->pRT, color, numRects, rects);
    }

    ICF void ClearZB(ref_rt& zb, float depth) { ClearZB(zb->pZRT[context_id], depth); }
    ICF void ClearZB(ref_rt& zb, float depth, u8 stencil) { ClearZB(zb->pZRT[context_id], depth, stencil); }
    ICF bool ClearZBRect(ref_rt& zb, float depth, size_t numRects, const Irect* rects)
    {
        return ClearZBRect(zb->pZRT[context_id], depth, numRects, rects);
    }

    IC void set_Constants(R_constant_table* C);
    void set_Constants(ref_ctable& C) { set_Constants(&*C); }

    void set_Textures(STextureList* T);
    void set_Textures(ref_texture_list& T) { set_Textures(&*T); }
    void clear_CS_resources();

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
    ICF void set_PS(gvk::PixelShader* _ps, LPCSTR _n = nullptr);
    // True once after Invalidate for this stage bit: the set binds even when the cache matches.
    ICF bool stage_forced(u8 stage);

    ICF void set_PS(ref_ps& _ps) { set_PS(_ps->sh, _ps->cName.c_str()); }

    ICF void set_GS(ref_gs& _gs) { set_GS(_gs->sh, _gs->cName.c_str()); }

    ICF void set_GS(gvk::GeometryShader* _gs, LPCSTR _n = nullptr);

    ICF void set_HS(gvk::HullShader* _hs, LPCSTR _n = nullptr);
    ICF void set_HS(ref_hs& _hs) { set_HS(_hs->sh, _hs->cName.c_str()); }

    ICF void set_DS(gvk::DomainShader* _ds, LPCSTR _n = nullptr);
    ICF void set_DS(ref_ds& _ds) { set_DS(_ds->sh, _ds->cName.c_str()); }

    ICF void set_VS(ref_vs& _vs);

    ICF void set_VS(SVS* _vs);

    ICF void set_VS(gvk::VertexShader* _vs, LPCSTR _n = nullptr);

public:
    ICF void set_CS(gvk::ComputeShader* _cs, LPCSTR _n = nullptr);
    ICF void set_CS(ref_cs& _cs) { set_CS(_cs->sh, _cs->cName.c_str()); }
    ICF void Compute(u32 ThreadGroupCountX, u32 ThreadGroupCountY, u32 ThreadGroupCountZ);
    // A dispatch whose group counts a compute pass wrote (three u32 at offset in args).
    ICF void ComputeIndirect(gvk::Buffer* args, u32 offset);

public:
    ICF bool is_TessEnabled();
    ICF bool vs_position_only() const { return m_bVSPositionOnly; }

    ICF void set_Vertices(VertexBufferHandle _vb, u32 _vb_stride);
    ICF void set_Indices(IndexBufferHandle _ib);
    ICF void set_Geometry(SGeometry* _geom);
    ICF void set_Geometry(ref_geom& _geom) { set_Geometry(&*_geom); }
    IC void set_Stencil(u32 _enable, u32 _func = gvk::CMP_ALWAYS, u32 _ref = 0x00, u32 _mask = 0x00,
                        u32 _writemask = 0x00, u32 _fail = gvk::LEGACY_STENCILOP_KEEP, u32 _pass = gvk::LEGACY_STENCILOP_KEEP,
                        u32 _zfail = gvk::LEGACY_STENCILOP_KEEP);
    IC void set_Z(u32 _enable);
    IC void set_ZFunc(u32 _func);
    IC void set_AlphaRef(u32 _value);
    IC void set_ColorWriteEnable(
        u32 _mask = gvk::COLORWRITEENABLE_RED | gvk::COLORWRITEENABLE_GREEN | gvk::COLORWRITEENABLE_BLUE |
            gvk::COLORWRITEENABLE_ALPHA);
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
    IC void SetViewport(const RenderViewport& viewport) const;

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
        constants.set(C, std::forward<Args>(args)...);
    }

    template<typename... Args>
    ICF void set_ca(R_constant* C, Args&&... args)
    {
        if (!C)
            return;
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
    ICF void Render(gvk::PrimitiveType T, u32 baseV, u32 startV, u32 countV, u32 startI, u32 PC);
    ICF void RenderInstanced(
        gvk::PrimitiveType T, u32 baseV, u32 startV, u32 countV, u32 startI, u32 PC,
        u32 instanceCount);
    ICF void Render(gvk::PrimitiveType T, u32 startV, u32 PC);

    // DirectX 12 features (docs/dead-air/dx12-features/PLAN.md 2.2).
    // The per-instance stream in IA slot 1 (null unbinds): cached like slot 0, forgotten by Invalidate.
    void set_InstanceStream(gvk::Buffer* buffer, u32 stride);
    // maxCount indexed instanced triangle-list draws, 20-byte records of args from offset, with the
    // draw prologue of RenderInstanced.
    void RenderIndirect(gvk::Buffer* args, u32 offset, u32 maxCount);
    // The shading rate of the draws that follow: a gvk::ShadingRate, the image combiner and the
    // rate image (null = none). Cached per context, forgotten by Invalidate.
    void set_ShadingRate(u8 base, u8 combiner, gvk::Texture2D* image);
    // Ends the context's pass now, so that its targets can be read before the next draw begins it again.
    IC void end_pass();
    // The rate set last; false while none is known.
    bool get_ShadingRate(u8& base, u8& combiner, gvk::Texture2D*& image) const
    {
        base = m_shadingRateBase;
        combiner = m_shadingRateCombiner;
        image = m_shadingRateImage;
        return m_shadingRateValid;
    }
    // A mesh-shader dispatch with the bound mesh (VS slot), amplification (GS slot) and pixel
    // shaders; false = the layer refused the pipeline and the caller draws its vertex path.
    bool RenderMesh(u32 x, u32 y, u32 z);
    // The same with the group counts read from `args` at `offset` (three words).
    bool RenderMeshIndirect(gvk::Buffer* args, u32 offset);

    ICF void submit()
    {
        VERIFY(context_id != CHW::IMM_CTX_ID);
        gvk::CommandList* pCommandList{ nullptr };
        CHK_DX(HW.get_context(context_id)->FinishCommandList(false, &pCommandList));
        forget_pass();
        HW.get_context(CHW::IMM_CTX_ID)->ExecuteCommandList(pCommandList, false);
        _RELEASE(pCommandList);
    }

    // submit() in two halves: the thread that recorded the list closes it, the immediate context's thread executes it.
    ICF gvk::CommandList* finish()
    {
        VERIFY(context_id != CHW::IMM_CTX_ID);
        gvk::CommandList* list{ nullptr };
        CHK_DX(HW.get_context(context_id)->FinishCommandList(false, &list));
        forget_pass();
        return list;
    }

    // A lost device finishes no list: there is nothing to execute then.
    static ICF void execute(gvk::CommandList* list)
    {
        if (!list)
            return;
        HW.get_context(CHW::IMM_CTX_ID)->ExecuteCommandList(list, false);
        list->Release();
    }

    void gpu_mark_begin(const wchar_t* name);
    void gpu_mark_end();

    // Device create / destroy / frame signaling
    void OnFrameBegin();
    void OnFrameEnd();
    void OnDeviceCreate();
    void OnDeviceDestroy();
    void SetupStates();

    // Debug render
    void dbg_DP(gvk::PrimitiveType pt, ref_geom geom, u32 vBase, u32 pc);
    void dbg_DIP(gvk::PrimitiveType pt, ref_geom geom, u32 baseV, u32 startV, u32 countV, u32 startI, u32 PC);
    void dbg_SetRS(gvk::RenderStateType p1, u32 p2);
    void dbg_SetSS(u32 sampler, gvk::SamplerStateType type, u32 value);
#ifdef DEBUG
    void dbg_Draw(gvk::PrimitiveType T, FVF::L* pVerts, u32 vcnt, u16* pIdx, int pcnt);
    void dbg_Draw(gvk::PrimitiveType T, FVF::L* pVerts, int pcnt);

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
        , LOD(*this)
        , constants(*this)
        , StateManager(*this)
    {
        Invalidate();
    }

private:
    // Debug Draw
    void InitializeDebugDraw();
    void DestroyDebugDraw();

    ref_geom vs_L;
    ref_geom vs_TL;

private:
    //	DirectX 11+ internal functionality
    // void CreateConstantBuffers();
    // void DestroyConstantBuffers();
    // false = no input layout could be created for the bound declaration and vertex shader;
    // the caller must not issue the draw (a null layout is not a legal draw state)
    bool ApplyVertexLayout();
    void ApplyRTandZB();
    // Hands the pass to the context; its load operations apply to that begin only.
    IC void begin_pass();
    // The context ended the pass with its command list: the next pass is said anew.
    void forget_pass()
    {
        m_pass = {};
        m_pass.colorCount = 4;
        m_passOpen = false;
        m_bChangedRTorZB = false;
        m_shadingRateValid = false;
    }
    void ApplyPrimitieTopology(gvk::PrimitiveTopology Topology);
    bool UpdateConstantBuffers(ref_cbuffer current[MaxCBuffers], u32& currentCount,
        const R_constant_table::cb_stage_binding& desired, u32& uiMin, u32& uiMax);

private:
    const xr_vector<u8>* m_pInputSignature{ nullptr };
    bool m_bVSPositionOnly{ false };
    gvk::Buffer* m_instanceStream{};
    u32 m_instanceStride{};
    gvk::Texture2D* m_shadingRateImage{};
    u8 m_shadingRateBase{};
    u8 m_shadingRateCombiner{};
    bool m_shadingRateValid{};
    // Shader stages Invalidate left unknown: another backend (a pooled one recording on the immediate
    // context) may have bound anything there, and the next set of a stage must reach the context.
    u8 m_stagesUnknown{};
    // The context pAnnotation marks: a pooled backend recording on the immediate context re-points it.
    u32 m_annotationContext{ u32(-1) };
    void rebind_annotation();
    gvk::UserDefinedAnnotation* pAnnotation{ nullptr };

    // The pass differs from the one the context has.
    bool m_bChangedRTorZB;
    // The context may hold a pass of this backend: a change of a target ends it, so a former target can be read.
    bool m_passOpen{};

public:
    CStateManager StateManager;
    CShaderResourceStateCache SRVSManager;
};
#pragma warning(pop)

#define RCache RImplementation.get_imm_context().cmd_list
} // namespace xray::render::RENDER_NAMESPACE
