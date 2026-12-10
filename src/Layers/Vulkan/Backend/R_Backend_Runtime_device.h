#pragma once

#include "StateManager/ShaderResourceStateCache.h"

namespace xray::render::RENDER_NAMESPACE
{
IC void CBackend::set_xform(u32 ID, const Fmatrix& M)
{
    stat.xforms++;
    //  TODO: DX11: Implement CBackend::set_xform
    // VERIFY(!"Implement CBackend::set_xform");
}

IC void CBackend::set_RT(gvk::RenderTargetView* RT, u32 ID)
{
    if (RT != m_pass.color[ID].view)
    {
        PGO(Msg("PGO:setRT"));
        stat.target_rt++;
        m_pass.color[ID] = gvk::PassColor{RT};
        //  End the pass here to allow RT to be bounded as input
        if (m_passOpen)
            end_pass();
        m_bChangedRTorZB = true;
    }
}

IC void CBackend::set_ZB(gvk::DepthStencilView* ZB)
{
    if (ZB != m_pass.depth.view)
    {
        PGO(Msg("PGO:setZB"));
        stat.target_zb++;
        m_pass.depth = gvk::PassDepth{ZB};
        //  End the pass here to allow RT to be bounded as input
        if (m_passOpen)
            end_pass();
        m_bChangedRTorZB = true;
    }
}

IC void CBackend::end_pass()
{
    HW.get_context(context_id)->EndPass();
    m_passOpen = false;
    m_bChangedRTorZB = true;
}

IC void CBackend::begin_pass()
{
    m_bChangedRTorZB = false;
    m_passOpen = true;
    HW.get_context(context_id)->BeginPass(m_pass);
    for (gvk::PassColor& color : m_pass.color)
        color.load = gvk::LoadOp::Load;
    m_pass.depth.depthLoad = m_pass.depth.stencilLoad = gvk::LoadOp::Load;
}

IC void CBackend::get_ZB_dimensions(gvk::DepthStencilView* ZB, bool msaa, u32& width, u32& height)
{
    VERIFY(ZB);
    if (depth_dimensions_zb != ZB)
    {
        gvk::DepthStencilViewDesc viewDescription;
        ZB->GetDesc(&viewDescription);
        if (!msaa)
        {
            VERIFY(viewDescription.ViewDimension == gvk::DSV_DIMENSION_TEXTURE2D ||
                viewDescription.ViewDimension == gvk::DSV_DIMENSION_TEXTURE2DARRAY);
        }

        gvk::Resource* resource;
        ZB->GetResource(&resource);
        auto* texture = static_cast<gvk::Texture2D*>(resource);
        gvk::Texture2DDesc textureDescription;
        texture->GetDesc(&textureDescription);
        _RELEASE(resource);

        depth_dimensions_zb = ZB;
        depth_dimensions_width = textureDescription.Width;
        depth_dimensions_height = textureDescription.Height;
    }

    width = depth_dimensions_width;
    height = depth_dimensions_height;
}

// A clear of a target of the pass is the load operation of the pass begun at once: before its draws the context
// folds it into their rendering, after them it clears in the rendering it continues. The context keeps it, so a
// clear is never lost and never moves past a command recorded around the backend. Any other view is cleared on
// its own.
IC void CBackend::ClearRT(gvk::RenderTargetView* rt, const Fcolor& color)
{
    if (!rt)
        return;
    bool attachment = false;
    for (gvk::PassColor& target : m_pass.color)
    {
        if (target.view != rt)
            continue;
        target.load = gvk::LoadOp::Clear;
        std::memcpy(target.clear, &color, sizeof(target.clear));
        attachment = true;
    }
    if (attachment)
        begin_pass();
    else
        HW.get_context(context_id)->ClearView(rt, reinterpret_cast<const FLOAT*>(&color));
}

IC void CBackend::ClearZB(gvk::DepthStencilView* zb, float depth)
{
    if (zb && zb == m_pass.depth.view)
    {
        m_pass.depth.depthLoad = gvk::LoadOp::Clear;
        m_pass.depth.clearDepth = depth;
        begin_pass();
    }
    else
        HW.get_context(context_id)->ClearView(zb, gvk::CLEAR_DEPTH, depth, 0);
}

IC void CBackend::ClearZB(gvk::DepthStencilView* zb, float depth, u8 stencil)
{
    if (zb && zb == m_pass.depth.view)
    {
        m_pass.depth.depthLoad = m_pass.depth.stencilLoad = gvk::LoadOp::Clear;
        m_pass.depth.clearDepth = depth;
        m_pass.depth.clearStencil = stencil;
        begin_pass();
    }
    else
        HW.get_context(context_id)->ClearView(zb, gvk::CLEAR_DEPTH | gvk::CLEAR_STENCIL, depth, stencil);
}

// The Vulkan device has no ClearView: the callers clear the rectangles by a draw.
IC bool CBackend::ClearRTRect(gvk::RenderTargetView*, const Fcolor&, size_t, const Irect*) { return false; }

IC bool CBackend::ClearZBRect(gvk::DepthStencilView*, float, size_t, const Irect*) { return false; }

ICF void CBackend::set_Format(SDeclaration* _decl)
{
    if (decl != _decl)
    {
        PGO(Msg("PGO:v_format:%x", _decl));
        stat.decl++;
        decl = _decl;
    }
}

ICF bool CBackend::stage_forced([[maybe_unused]] u8 stage)
{
    const bool forced = m_stagesUnknown & stage;
    m_stagesUnknown &= ~stage;
    return forced;
}

ICF void CBackend::set_PS(gvk::PixelShader* _ps, LPCSTR _n)
{
    if (stage_forced(1u << 0) || ps != _ps)
    {
        PGO(Msg("PGO:Pshader:%x", _ps));
        stat.ps++;
        ps = _ps;
        HW.get_context(context_id)->PSSetShader(ps, 0, 0);

#ifdef DEBUG
        ps_name = _n;
#endif
    }
}

ICF void CBackend::set_GS(gvk::GeometryShader* _gs, LPCSTR _n)
{
    if (stage_forced(1u << 1) || gs != _gs)
    {
        PGO(Msg("PGO:Gshader:%x", _ps));
        stat.gs++;
        gs = _gs;
        HW.get_context(context_id)->GSSetShader(gs, 0, 0);

#ifdef DEBUG
        gs_name = _n;
#endif
    }
}

ICF void CBackend::set_HS(gvk::HullShader* _hs, LPCSTR _n)
{
    if (stage_forced(1u << 2) || hs != _hs)
    {
        PGO(Msg("PGO:Hshader:%x", _ps));
        stat.hs++;
        hs = _hs;
        HW.get_context(context_id)->HSSetShader(hs, 0, 0);

#ifdef DEBUG
        hs_name = _n;
#endif
    }
}

ICF void CBackend::set_DS(gvk::DomainShader* _ds, LPCSTR _n)
{
    if (stage_forced(1u << 3) || ds != _ds)
    {
        PGO(Msg("PGO:Dshader:%x", _ps));
        stat.ds++;
        ds = _ds;
        HW.get_context(context_id)->DSSetShader(ds, 0, 0);

#ifdef DEBUG
        ds_name = _n;
#endif
    }
}

ICF void CBackend::set_CS(gvk::ComputeShader* _cs, LPCSTR _n)
{
    if (stage_forced(1u << 4) || cs != _cs)
    {
        PGO(Msg("PGO:Cshader:%x", _ps));
        stat.cs++;
        cs = _cs;
        HW.get_context(context_id)->CSSetShader(cs, 0, 0);

#ifdef DEBUG
        cs_name = _n;
#endif
    }
}

ICF bool CBackend::is_TessEnabled() { return HW.FeatureLevel >= gvk::FEATURE_LEVEL_11_0 && (ds != 0 || hs != 0); }

ICF void CBackend::set_VS(gvk::VertexShader* _vs, LPCSTR _n)
{
    if (stage_forced(1u << 5) || vs != _vs)
    {
        PGO(Msg("PGO:Vshader:%x", _vs));
        stat.vs++;
        vs = _vs;
        HW.get_context(context_id)->VSSetShader(vs, 0, 0);

        vs_name = _n; // release too - the input-layout failure report needs the culprit
    }
}

ICF void CBackend::set_Vertices(gvk::Buffer* _vb, u32 _vb_stride)
{
    if ((vb != _vb) || (vb_stride != _vb_stride))
    {
        PGO(Msg("PGO:VB:%x,%d", _vb, _vb_stride));
        stat.vb++;
        vb = _vb;
        vb_stride = _vb_stride;
        // CHK_DX           (HW.pDevice->SetStreamSource(0,vb,0,vb_stride));
        // UINT StreamNumber,
        // gvk::Buffer * pStreamData,
        // UINT OffsetInBytes,
        // UINT Stride

        // UINT StartSlot,
        // UINT NumBuffers,
        // gvk::Buffer *const *ppVertexBuffers,
        // const UINT *pStrides,
        // const UINT *pOffsets
        u32 iOffset = 0;
        HW.get_context(context_id)->IASetVertexBuffers(0, 1, &vb, &_vb_stride, &iOffset);
    }
}

ICF void CBackend::set_Indices(gvk::Buffer* _ib)
{
    if (ib != _ib)
    {
        PGO(Msg("PGO:IB:%x", _ib));
        stat.ib++;
        ib = _ib;
        HW.get_context(context_id)->IASetIndexBuffer(ib, gvk::FORMAT_R16_UINT, 0);
    }
}

IC gvk::PrimitiveTopology TranslateTopology(gvk::PrimitiveType T)
{
    static gvk::PrimitiveTopology translateTable[] = {
        gvk::PRIMITIVE_TOPOLOGY_UNDEFINED, // None
        gvk::PRIMITIVE_TOPOLOGY_POINTLIST, // gvk::PT_POINTLIST = 1,
        gvk::PRIMITIVE_TOPOLOGY_LINELIST, // gvk::PT_LINELIST = 2,
        gvk::PRIMITIVE_TOPOLOGY_LINESTRIP, // gvk::PT_LINESTRIP = 3,
        gvk::PRIMITIVE_TOPOLOGY_TRIANGLELIST, // gvk::PT_TRIANGLELIST = 4,
        gvk::PRIMITIVE_TOPOLOGY_TRIANGLESTRIP, // gvk::PT_TRIANGLESTRIP = 5,
        gvk::PRIMITIVE_TOPOLOGY_UNDEFINED, // gvk::PT_TRIANGLEFAN = 6,
    };

    VERIFY(T < sizeof(translateTable) / sizeof(translateTable[0]));
    VERIFY(T >= 0);

    gvk::PrimitiveTopology result = translateTable[T];

    VERIFY(result != gvk::PRIMITIVE_TOPOLOGY_UNDEFINED);

    return result;
}

IC u32 GetIndexCount(gvk::PrimitiveType T, u32 iPrimitiveCount)
{
    switch (T)
    {
    case gvk::PT_POINTLIST: return iPrimitiveCount;
    case gvk::PT_LINELIST: return iPrimitiveCount * 2;
    case gvk::PT_LINESTRIP: return iPrimitiveCount + 1;
    case gvk::PT_TRIANGLELIST: return iPrimitiveCount * 3;
    case gvk::PT_TRIANGLESTRIP: return iPrimitiveCount + 2;
    default: NODEFAULT;
#ifdef DEBUG
        return 0;
#endif // #ifdef DEBUG
    }
}

IC void CBackend::ApplyPrimitieTopology(gvk::PrimitiveTopology Topology)
{
    if (m_PrimitiveTopology != Topology)
    {
        m_PrimitiveTopology = Topology;
        HW.get_context(context_id)->IASetPrimitiveTopology(m_PrimitiveTopology);
    }
}

IC void CBackend::Compute(u32 ThreadGroupCountX, u32 ThreadGroupCountY, u32 ThreadGroupCountZ)
{
    stat.compute.calls++;
    stat.compute.groups_x = ThreadGroupCountX;
    stat.compute.groups_y = ThreadGroupCountY;
    stat.compute.groups_z = ThreadGroupCountZ;

    SRVSManager.Apply(context_id);
    StateManager.Apply();
    //  State manager may alter constants
    constants.flush();
    HW.get_context(context_id)->Dispatch(ThreadGroupCountX, ThreadGroupCountY, ThreadGroupCountZ);
}

IC void CBackend::ComputeIndirect(gvk::Buffer* args, u32 offset)
{
    stat.compute.calls++;

    SRVSManager.Apply(context_id);
    StateManager.Apply();
    //  State manager may alter constants
    constants.flush();
    HW.get_context(context_id)->DispatchIndirect(args, offset);
}

IC void CBackend::Render(gvk::PrimitiveType T, u32 baseV, u32 startV, u32 countV, u32 startI, u32 PC)
{
    // VERIFY(vs);
    // HW.pDevice->VSSetShader(vs);
    // HW.pDevice->GSSetShader(0);

    gvk::PrimitiveTopology Topology = TranslateTopology(T);
    u32 iIndexCount = GetIndexCount(T, PC);

//!!! HACK !!!
    if (hs != 0 || ds != 0)
    {
        R_ASSERT(Topology == gvk::PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        Topology = gvk::PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST;
    }

    stat.render.calls++;
    stat.render.verts += countV;
    stat.render.polys += PC;

    ApplyPrimitieTopology(Topology);

    // CHK_DX(HW.pDevice->DrawIndexedPrimitive(T,baseV, startV, countV,startI,PC));
    // gvk::PrimitiveType Type,
    // INT BaseVertexIndex,
    // UINT MinIndex,
    // UINT NumVertices,
    // UINT StartIndex,
    // UINT PriResmitiveCount

    // UINT IndexCount,
    // UINT StartIndexLocation,
    // INT BaseVertexLocation
    SRVSManager.Apply(context_id);
    ApplyRTandZB();
    if (!ApplyVertexLayout())
        return;
    StateManager.Apply();
    //  State manager may alter constants
    constants.flush();
    //  Msg("DrawIndexed: Start");
    //  Msg("iIndexCount=%d, startI=%d, baseV=%d", iIndexCount, startI, baseV);
    HW.get_context(context_id)->DrawIndexed(iIndexCount, startI, baseV);
    //  Msg("DrawIndexed: End\n");

    PGO(Msg("PGO:DIP:%dv/%df", countV, PC));
}

IC void CBackend::RenderInstanced(
    gvk::PrimitiveType T, u32 baseV, u32 /*startV*/, u32 countV, u32 startI, u32 PC,
    u32 instanceCount)
{
    VERIFY(instanceCount);

    gvk::PrimitiveTopology topology = TranslateTopology(T);
    const u32 indexCount = GetIndexCount(T, PC);

    if (hs || ds)
    {
        R_ASSERT(topology == gvk::PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        topology = gvk::PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST;
    }

    stat.render.calls++;
    stat.render.verts += countV * instanceCount;
    stat.render.polys += PC * instanceCount;

    ApplyPrimitieTopology(topology);
    SRVSManager.Apply(context_id);
    ApplyRTandZB();
    if (!ApplyVertexLayout())
        return;
    StateManager.Apply();
    constants.flush();
    HW.get_context(context_id)->DrawIndexedInstanced(
        indexCount, instanceCount, startI, baseV, 0);

    PGO(Msg("PGO:DIP:%dv/%df", countV * instanceCount, PC * instanceCount));
}

IC void CBackend::Render(gvk::PrimitiveType T, u32 startV, u32 PC)
{
    //  TODO: DX11: Remove triangle fan usage from the engine
    if (T == gvk::PT_TRIANGLEFAN)
        return;

    // VERIFY(vs);
    // HW.pDevice->VSSetShader(vs);

    gvk::PrimitiveTopology Topology = TranslateTopology(T);
    u32 iVertexCount = GetIndexCount(T, PC);

    stat.render.calls++;
    stat.render.verts += 3 * PC;
    stat.render.polys += PC;

    ApplyPrimitieTopology(Topology);
    SRVSManager.Apply(context_id);
    ApplyRTandZB();
    if (!ApplyVertexLayout())
        return;
    StateManager.Apply();
    //  State manager may alter constants
    constants.flush();
    //  Msg("Draw: Start");
    //  Msg("iVertexCount=%d, startV=%d", iVertexCount, startV);
    // CHK_DX               (HW.pDevice->DrawPrimitive(T, startV, PC));
    HW.get_context(context_id)->Draw(iVertexCount, startV);
    //  Msg("Draw: End\n");
    PGO(Msg("PGO:DIP:%dv/%df", 3 * PC, PC));
}

IC void CBackend::set_Geometry(SGeometry* _geom)
{
    set_Format(&*_geom->dcl);

    set_Vertices(_geom->vb, _geom->vb_stride);
    set_Indices(_geom->ib);
}

IC void CBackend::set_Scissor(const Irect* R)
{
    if (R)
    {
        // A pass's own rasterizer state takes the test off again (CStateManager::SetRasterizerState), so the test is
        // asked for on every call and only the rectangle is cached: the same rectangle set again after another
        // pass left its draw without the test.
        StateManager.EnableScissoring();
        if (scissor_valid && scissor_enabled &&
            scissor_cache.left == R->left && scissor_cache.top == R->top &&
            scissor_cache.right == R->right && scissor_cache.bottom == R->bottom)
        {
            return;
        }

        const RECT* clip = reinterpret_cast<const RECT*>(R);
        HW.get_context(context_id)->RSSetScissorRects(1, clip);
        scissor_cache = *R;
        scissor_enabled = true;
        scissor_valid = true;
    }
    else
    {
        if (scissor_valid && !scissor_enabled)
            return;

        // CHK_DX       (HW.pDevice->SetRenderState(gvk::RS_SCISSORTESTENABLE,FALSE));
        StateManager.EnableScissoring(FALSE);
        HW.get_context(context_id)->RSSetScissorRects(0, 0);
        scissor_enabled = false;
        scissor_valid = true;
    }
}

IC void CBackend::SetViewport(const RenderViewport& viewport) const
{
    if (viewport_valid &&
        viewport_cache.TopLeftX == viewport.TopLeftX && viewport_cache.TopLeftY == viewport.TopLeftY &&
        viewport_cache.Width == viewport.Width && viewport_cache.Height == viewport.Height &&
        viewport_cache.MinDepth == viewport.MinDepth && viewport_cache.MaxDepth == viewport.MaxDepth)
    {
        return;
    }

    HW.get_context(context_id)->RSSetViewports(1, &viewport);
    viewport_cache = viewport;
    viewport_valid = true;
}

IC void CBackend::set_Stencil(
    u32 _enable, u32 _func, u32 _ref, u32 _mask, u32 _writemask, u32 _fail, u32 _pass, u32 _zfail)
{
    StateManager.SetStencil(_enable, _func, _ref, _mask, _writemask, _fail, _pass, _zfail);
    // Simple filter
    // if (stencil_enable       != _enable)     { stencil_enable=_enable;       CHK_DX(HW.pDevice->SetRenderState   (
    // gvk::RS_STENCILENABLE,     _enable             )); }
    // if (!stencil_enable)                 return;
    // if (stencil_func     != _func)       { stencil_func=_func;           CHK_DX(HW.pDevice->SetRenderState   (
    // gvk::RS_STENCILFUNC,
    // _func                )); }
    // if (stencil_ref          != _ref)        { stencil_ref=_ref;             CHK_DX(HW.pDevice->SetRenderState   (
    // gvk::RS_STENCILREF,
    // _ref
    // )); }
    // if (stencil_mask     != _mask)       { stencil_mask=_mask;           CHK_DX(HW.pDevice->SetRenderState   (
    // gvk::RS_STENCILMASK,
    // _mask                )); }
    // if (stencil_writemask    != _writemask)  { stencil_writemask=_writemask; CHK_DX(HW.pDevice->SetRenderState   (
    // gvk::RS_STENCILWRITEMASK,  _writemask          )); }
    // if (stencil_fail     != _fail)       { stencil_fail=_fail;           CHK_DX(HW.pDevice->SetRenderState   (
    // gvk::RS_STENCILFAIL,
    // _fail                )); }
    // if (stencil_pass     != _pass)       { stencil_pass=_pass;           CHK_DX(HW.pDevice->SetRenderState   (
    // gvk::RS_STENCILPASS,
    // _pass                )); }
    // if (stencil_zfail        != _zfail)      { stencil_zfail=_zfail;         CHK_DX(HW.pDevice->SetRenderState   (
    // gvk::RS_STENCILZFAIL,
    // _zfail               )); }
}

IC void CBackend::set_Z(u32 _enable)
{
    StateManager.SetDepthEnable(_enable);
    // if (z_enable != _enable)
    //{
    //  z_enable=_enable;
    //  CHK_DX(HW.pDevice->SetRenderState   ( gvk::RS_ZENABLE, _enable ));
    //}
}

IC void CBackend::set_ZFunc(u32 _func)
{
    StateManager.SetDepthFunc(_func);
    // if (z_func!=_func)
    //{
    //  z_func = _func;
    //  CHK_DX(HW.pDevice->SetRenderState( gvk::RS_ZFUNC, _func));
    //}
}

IC void CBackend::set_AlphaRef(u32 _value)
{
    //  TODO: DX11: Implement rasterizer state update to support alpha ref
    VERIFY(!"Not implemented.");
    // if (alpha_ref != _value)
    //{
    //  alpha_ref = _value;
    //  CHK_DX(HW.pDevice->SetRenderState(gvk::RS_ALPHAREF,_value));
    //}
}

IC void CBackend::set_ColorWriteEnable(u32 _rt, u32 _mask)
{
    StateManager.SetColorWriteEnable(_rt, _mask);
}

IC void CBackend::set_ColorWriteEnable(u32 _mask)
{
    StateManager.SetColorWriteEnable(_mask);
    // if (colorwrite_mask      != _mask)       {
    //  colorwrite_mask=_mask;
    //  CHK_DX(HW.pDevice->SetRenderState   ( gvk::RS_COLORWRITEENABLE,   _mask   ));
    //  CHK_DX(HW.pDevice->SetRenderState   ( gvk::RS_COLORWRITEENABLE1,  _mask   ));
    //  CHK_DX(HW.pDevice->SetRenderState   ( gvk::RS_COLORWRITEENABLE2,  _mask   ));
    //  CHK_DX(HW.pDevice->SetRenderState   ( gvk::RS_COLORWRITEENABLE3,  _mask   ));
    //}
}
ICF void CBackend::set_CullMode(u32 _mode)
{
    StateManager.SetCullMode(_mode);
    cull_mode = _mode;
}

ICF void CBackend::set_WindingFlip(bool flip)
{
    StateManager.OverrideFrontCCW(flip);
}

ICF void CBackend::set_FillMode(u32 _mode)
{
    StateManager.SetFillMode(_mode);
}

ICF void CBackend::SetTextureFactor(u32 /*factor*/) const
{
    // Not supported
}

ICF void CBackend::SetAmbient(u32 /*factor*/) const
{
    // Not supported
}

IC bool CBackend::ApplyVertexLayout()
{
    VERIFY(vs);
    VERIFY(decl);
    VERIFY(m_pInputSignature);

    if (m_pInputLayout && m_pInputLayoutDecl == decl && m_pInputLayoutSignature == m_pInputSignature)
        return true;

    // This backend's own cache: inserting into a tree shared between contexts races the
    // other worker backends walking it (see vs_to_layout).
    auto& layouts = decl->vs_to_layout[context_id];
    auto it = layouts.find(m_pInputSignature);

    if (it == layouts.end())
    {
        // A failed layout creation used to be INVISIBLE: CHK_DX expands to a bare call in
        // release, the pointer stayed uninitialized and was cached UNCONDITIONALLY - so a
        // null settled in forever for this declaration+signature pair, and every following
        // frame bound an empty layout and drew nothing. DX9 read missing shader inputs as
        // zeros; DX11 demands an exact match and refuses, which is why the same level data
        // rendered fine on the original 32-bit engine (the Cordon mast case).
        gvk::InputLayout* pLayout = nullptr;

        const HRESULT hr = HW.pDevice->CreateInputLayout(&decl->dx11_dcl_code[0],
            decl->dx11_dcl_code.size() - 1, m_pInputSignature->data(),
            m_pInputSignature->size(), &pLayout);

        // Repairing the missing uv set - ONLY for the _lmh family: the material declares a
        // lightmap so the blender picks the _lmh variant, but the geometry arrives in the
        // vertex-lit format (COLOR0 + a single uv set), and the -hq close-range variant
        // reads TEXCOORD1 which that format does not have. The shader choice matches the
        // original sources verbatim - the LEVEL DATA is inconsistent, so the binding is
        // repaired, not the choice. These calls drew nothing at all, so it cannot get
        // worse; the lightmap ends up sampled by the base uv, meaningless for vertex-lit
        // geometry, but the shape and placement come back.
        if ((FAILED(hr) || !pLayout) && vs_name && strstr(vs_name, "_lmh"))
        {
            xr_vector<gvk::InputElementDesc> patched;
            patched.reserve(decl->dx11_dcl_code.size() + 1);

            bool has_tc1 = false;
            const gvk::InputElementDesc* tc0 = nullptr;
            for (size_t i = 0; i + 1 < decl->dx11_dcl_code.size(); ++i)
            {
                const auto& e = decl->dx11_dcl_code[i];
                patched.push_back(e);
                if (!e.SemanticName || xr_strcmp(e.SemanticName, "TEXCOORD") != 0)
                    continue;
                if (e.SemanticIndex == 0)
                    tc0 = &decl->dx11_dcl_code[i];
                else if (e.SemanticIndex == 1)
                    has_tc1 = true;
            }

            if (!has_tc1 && tc0)
            {
                gvk::InputElementDesc extra = *tc0;
                extra.SemanticIndex = 1;
                patched.push_back(extra);

                gvk::InputLayout* patched_layout = nullptr;
                if (SUCCEEDED(HW.pDevice->CreateInputLayout(&patched[0], (UINT)patched.size(),
                        m_pInputSignature->data(), m_pInputSignature->size(),
                        &patched_layout)) &&
                    patched_layout)
                {
                    static u32 fixed_count = 0;
                    if (++fixed_count <= 3)
                        Msg("* [layout] shader '%s': TEXCOORD1 backfilled from the base uv, "
                            "vertex-lit geometry draws again (case %u)",
                            vs_name, fixed_count);
                    pLayout = patched_layout;
                }
            }
        }

        if (FAILED(hr) && !pLayout)
        {
            // The refusal is cached too - retrying a hopeless call every frame costs more
            // than remembering it. But now it is NAMED, with the semantics the declaration
            // provides: the list shows what is MISSING, the shader name shows WHO demands it.
            static u32 fail_count = 0;
            ++fail_count;
            if (fail_count <= 10)
            {
                string512 semantics{};
                for (size_t i = 0; i + 1 < decl->dx11_dcl_code.size(); ++i)
                {
                    const auto& e = decl->dx11_dcl_code[i];
                    if (!e.SemanticName)
                        continue;
                    string64 one;
                    xr_sprintf(one, "%s%u ", e.SemanticName, e.SemanticIndex);
                    xr_strcat(semantics, one);
                }
                Msg("! [layout] input layout NOT created (0x%08x): draws of shader '%s' "
                    "produce nothing. Declaration provides: %s(case %u)",
                    (u32)hr, vs_name ? vs_name : "(unnamed)", semantics, fail_count);
            }
            pLayout = nullptr;
        }

        it = layouts.insert(std::pair<const xr_vector<u8>*, gvk::InputLayout*>(m_pInputSignature, pLayout)).first;
    }

    m_pInputLayoutDecl = decl;
    m_pInputLayoutSignature = m_pInputSignature;
    if (m_pInputLayout != it->second)
    {
        m_pInputLayout = it->second;
        HW.get_context(context_id)->IASetInputLayout(m_pInputLayout);
    }
    // A draw with no input layout while the vertex shader declares inputs is undefined for
    // the driver, not merely empty - it has to be dropped here, once, by the one who knows.
    return !!m_pInputLayout;
}

ICF void CBackend::set_VS(ref_vs& _vs)
{
    m_pInputSignature = &_vs->signature->signature;
    m_bVSPositionOnly = _vs->signature->position_only;
    set_VS(_vs->sh, _vs->cName.c_str());
}

ICF void CBackend::set_VS(SVS* _vs)
{
    m_pInputSignature = &_vs->signature->signature;
    m_bVSPositionOnly = _vs->signature->position_only;
    set_VS(_vs->sh, _vs->cName.c_str());
}

IC bool CBackend::UpdateConstantBuffers(ref_cbuffer current[MaxCBuffers], u32& currentCount,
    const R_constant_table::cb_stage_binding& desired, u32& uiMin, u32& uiMax)
{
    // Past the union of the two extents both sides are null and the loop was comparing
    // nothing with nothing - fourteen slots per stage, six stages, on the hottest state
    // change the backend has.
    const u32 span = _max(currentCount, desired.count);
    currentCount = desired.count;

    bool changed = false;
    for (u32 i = 0; i < span; ++i)
    {
        if (desired.buffers[i])
            constants.queue_for_flush(*desired.buffers[i]);

        if (current[i]._get() == desired.buffers[i])
            continue;

        if (!changed)
            uiMin = i;
        uiMax = i;
        current[i]._set(desired.buffers[i]);
        changed = true;
    }

    return changed;
}

IC void CBackend::set_Constants(R_constant_table* C)
{
    // caching
    if (ctable == C)
        return;
    ctable = C;
    lmaterial_base_constant = C ? C->get_base_constant() : nullptr;
    xforms.unmap();
    hemi.unmap();
    tree.unmap();
    LOD.unmap();
    StateManager.UnmapConstants();
    if (!C)
        return;

    PGO(Msg("PGO:c-table"));

    //  Setup constant tables
    {
        static_assert(MaxCBuffers == R_constant_table::ConstantBufferCount);
        const R_constant_table::cb_binding_layout& bindings = C->getConstantBufferBindings(context_id);

        gvk::Buffer* tempBuffer[MaxCBuffers];

        u32 uiMin;
        u32 uiMax;

        if (UpdateConstantBuffers(m_aPixelConstants, m_aPixelConstantsCount, bindings.pixel, uiMin, uiMax))
        {
            ++uiMax;

            for (u32 i = uiMin; i < uiMax; ++i)
            {
                if (m_aPixelConstants[i])
                    tempBuffer[i] = m_aPixelConstants[i]->GetBuffer();
                else
                    tempBuffer[i] = 0;
            }

            HW.get_context(context_id)->PSSetConstantBuffers(uiMin, uiMax - uiMin, &tempBuffer[uiMin]);
        }

        if (UpdateConstantBuffers(m_aVertexConstants, m_aVertexConstantsCount, bindings.vertex, uiMin, uiMax))
        {
            ++uiMax;

            for (u32 i = uiMin; i < uiMax; ++i)
            {
                if (m_aVertexConstants[i])
                    tempBuffer[i] = m_aVertexConstants[i]->GetBuffer();
                else
                    tempBuffer[i] = 0;
            }
            HW.get_context(context_id)->VSSetConstantBuffers(uiMin, uiMax - uiMin, &tempBuffer[uiMin]);
        }

        if (UpdateConstantBuffers(m_aGeometryConstants, m_aGeometryConstantsCount, bindings.geometry, uiMin, uiMax))
        {
            ++uiMax;

            for (u32 i = uiMin; i < uiMax; ++i)
            {
                if (m_aGeometryConstants[i])
                    tempBuffer[i] = m_aGeometryConstants[i]->GetBuffer();
                else
                    tempBuffer[i] = 0;
            }
            HW.get_context(context_id)->GSSetConstantBuffers(uiMin, uiMax - uiMin, &tempBuffer[uiMin]);
        }

        if (UpdateConstantBuffers(m_aHullConstants, m_aHullConstantsCount, bindings.hull, uiMin, uiMax))
        {
            ++uiMax;

            for (u32 i = uiMin; i < uiMax; ++i)
            {
                if (m_aHullConstants[i])
                    tempBuffer[i] = m_aHullConstants[i]->GetBuffer();
                else
                    tempBuffer[i] = 0;
            }
            HW.get_context(context_id)->HSSetConstantBuffers(uiMin, uiMax - uiMin, &tempBuffer[uiMin]);
        }

        if (UpdateConstantBuffers(m_aDomainConstants, m_aDomainConstantsCount, bindings.domain, uiMin, uiMax))
        {
            ++uiMax;

            for (u32 i = uiMin; i < uiMax; ++i)
            {
                if (m_aDomainConstants[i])
                    tempBuffer[i] = m_aDomainConstants[i]->GetBuffer();
                else
                    tempBuffer[i] = 0;
            }
            HW.get_context(context_id)->DSSetConstantBuffers(uiMin, uiMax - uiMin, &tempBuffer[uiMin]);
        }

        if (UpdateConstantBuffers(m_aComputeConstants, m_aComputeConstantsCount, bindings.compute, uiMin, uiMax))
        {
            ++uiMax;

            for (u32 i = uiMin; i < uiMax; ++i)
            {
                if (m_aComputeConstants[i])
                    tempBuffer[i] = m_aComputeConstants[i]->GetBuffer();
                else
                    tempBuffer[i] = 0;
            }
            HW.get_context(context_id)->CSSetConstantBuffers(uiMin, uiMax - uiMin, &tempBuffer[uiMin]);
        }
        /*
        for (int i=0; i<MaxCBuffers; ++i)
        {
            if (m_aPixelConstants[i])
                tempBuffer[i] = m_aPixelConstants[i]->GetBuffer();
            else
                tempBuffer[i] = 0;
        }
        HW.pDevice->PSSetConstantBuffers(0, MaxCBuffers, tempBuffer);

        for (int i=0; i<MaxCBuffers; ++i)
        {
            if (m_aVertexConstants[i])
                tempBuffer[i] = m_aVertexConstants[i]->GetBuffer();
            else
                tempBuffer[i] = 0;
        }
        HW.pDevice->VSSetConstantBuffers(0, MaxCBuffers, tempBuffer);

        for (int i=0; i<MaxCBuffers; ++i)
        {
            if (m_aGeometryConstants[i])
                tempBuffer[i] = m_aGeometryConstants[i]->GetBuffer();
            else
                tempBuffer[i] = 0;
        }
        HW.pDevice->GSSetConstantBuffers(0, MaxCBuffers, tempBuffer);
        */
    }

    // process constant-loaders
    // The table knows which of its constants carry one; this used to read the handler
    // field of every constant in it, through a refcounted handle each, to find out.
    for (R_constant* Cs : C->get_handlers())
        Cs->handler->setup(*this, Cs);
}

ICF void CBackend::ApplyRTandZB()
{
    if (m_bChangedRTorZB)
        begin_pass();
}

IC void CBackend::get_ConstantDirect(const shared_str& n, size_t DataSize, void** pVData, void** pGData, void** pPData)
{
    ref_constant C = get_c(n);

    if (C)
        constants.access_direct(&*C, DataSize, pVData, pGData, pPData);
    else
    {
        if (pVData)
            *pVData = 0;
        if (pGData)
            *pGData = 0;
        if (pPData)
            *pPData = 0;
    }
}

IC void CBackend::gpu_mark_begin(const wchar_t* name)
{
    if (m_annotationContext != context_id)
        rebind_annotation();
    pAnnotation->BeginEvent(name);
}

IC void CBackend::gpu_mark_end()
{
    if (m_annotationContext != context_id)
        rebind_annotation();
    pAnnotation->EndEvent();
}

IC void CBackend::set_pass_targets(const ref_rt& _1, const ref_rt& _2, const ref_rt& _3, const ref_rt& zb)
{
    if (_1)
    {
        curr_rt_width = _1->dwWidth;
        curr_rt_height = _1->dwHeight;
    }
    else
    {
        VERIFY(zb);
        curr_rt_width = zb->dwWidth;
        curr_rt_height = zb->dwHeight;
    }

    set_RT(_1 ? _1->pRT : nullptr, 0);
    set_RT(_2 ? _2->pRT : nullptr, 1);
    set_RT(_3 ? _3->pRT : nullptr, 2);
    set_ZB(zb ? zb->pZRT[context_id] : nullptr);

    const RenderViewport viewport = { 0, 0, curr_rt_width, curr_rt_height, 0.f, 1.f };
    SetViewport(viewport);
}
} // namespace xray::render::RENDER_NAMESPACE
