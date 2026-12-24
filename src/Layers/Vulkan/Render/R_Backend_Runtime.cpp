#include "stdafx.h"
#pragma hdrstop

#include "LightTrack.h"
#include "Skinning.h"
#include "xrEngine/IRenderable.h"

#include "Layers/Vulkan/Core/vk_api.h"

namespace xray::render
{
void CBackend::OnFrameEnd()
{
    HW.get_context(context_id)->ClearState();
    Invalidate();
}

void CBackend::OnFrameBegin()
{
    PGO(Msg("PGO:*****frame[%d]*****", Device.dwFrame));

    Invalidate();
    // DX9 sets base rt and base zb by default
    // XXX: Getting broken HUD hands for OpenGL after calling rmNormal()
    RImplementation.rmNormal(*this);
    set_RT(RImplementation.Target->get_base_rt());
    set_ZB(RImplementation.Target->get_base_zb());

    ZeroMemory(&stat, sizeof(stat));
    set_Stencil(FALSE);
}

void CBackend::Invalidate()
{
    detailRendering = false;
    constants.forget();

    m_pass = {};
    m_pass.colorCount = 4;
    // Unknown until set again: the first change of a target ends whatever pass the context has.
    m_passOpen = true;
    depth_dimensions_zb = nullptr;

    decl = nullptr;
    vb = nullptr;
    ib = nullptr;
    vb_stride = 0;

    state = nullptr;
    ps = nullptr;
    vs = nullptr;
    gs = nullptr;
    hs = nullptr;
    ds = nullptr;
    cs = nullptr;
    // A pipeline whose stages do not link is refused, so a stage is never left to a stale bind.
    m_stagesUnknown = 0x3f;
    ctable = nullptr;
    ctable_id = 0;
    lmaterial_base_constant = nullptr;

    T = nullptr;

    stencil_enable = u32(-1);
    stencil_func = u32(-1);
    stencil_ref = u32(-1);
    stencil_mask = u32(-1);
    stencil_writemask = u32(-1);
    stencil_fail = u32(-1);
    stencil_pass = u32(-1);
    stencil_zfail = u32(-1);
    cull_mode = u32(-1);
    fill_mode = u32(-1);
    z_enable = u32(-1);
    z_func = u32(-1);
    colorwrite_mask = u32(-1);

    // Where the transforms go is the table's.
    xforms.unmap();
    draws.unmap();

    m_pInputLayout = nullptr;
    m_pInputLayoutDecl = nullptr;
    m_pInputLayoutSignature = nullptr;
    m_PrimitiveTopology = gvk::PRIMITIVE_TOPOLOGY_UNDEFINED;
    m_bChangedRTorZB = false;
    m_pInputSignature = nullptr;
    StateManager.Reset();
    resources.forget();
    samplers.forget();
    ZeroMemory(textures, sizeof(textures));
    ZeroMemory(textures_bound, sizeof(textures_bound));
    // Unknown until set again: the next set_SecondStream / set_ShadingRate always reaches the context.
    m_secondStream = nullptr;
    m_secondStride = u32(-1);
    m_shadingRateValid = false;

    viewport_valid = false;
    scissor_valid = false;
}

void CBackend::execute(gvk::CommandList* list)
{
    if (!list)
        return;
    skinning_flush();
    HW.get_context(CHW::IMM_CTX_ID)->ExecuteCommandList(list, false);
    list->Release();
}

void CBackend::set_SecondStream(gvk::Buffer* buffer, u32 stride)
{
    if (buffer == m_secondStream && stride == m_secondStride)
        return;
    draws.flush();
    m_secondStream = buffer;
    m_secondStride = stride;
    const UINT offset = 0;
    HW.get_context(context_id)->IASetVertexBuffers(1, 1, &buffer, &stride, &offset);
}

void CBackend::RenderIndirect(gvk::Buffer* args, u32 offset, u32 maxCount)
{
    if (!args || !maxCount)
        return;
    draws.one_record();

    gvk::PrimitiveTopology topology = gvk::PRIMITIVE_TOPOLOGY_TRIANGLELIST;
    if (hs || ds)
        topology = gvk::PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST;

    stat.render.calls += maxCount;

    ApplyPrimitieTopology(topology);
    ApplyRTandZB();
    if (!ApplyVertexLayout())
        return;
    StateManager.Apply();
    gvk::Context* context = HW.get_context(context_id);
    commit_bindings(*context);
    gvk::DrawIndexedIndirectCount(context, args, offset, maxCount, nullptr, 0);
}

void CBackend::RenderRanges(const gvk::DrawRange* ranges, u32 count, u32 vertices, u32 triangles)
{
    stat.render.calls += count;
    stat.render.verts += vertices;
    stat.render.polys += triangles;

    ApplyPrimitieTopology(
        hs || ds ? gvk::PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST : gvk::PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ApplyRTandZB();
    if (!ApplyVertexLayout())
        return;
    StateManager.Apply();
    gvk::Context* context = HW.get_context(context_id);
    commit_bindings(*context);
    gvk::DrawIndexedRanges(context, ranges, count);
}

void CBackend::set_ShadingRate(u8 base, u8 combiner, gvk::Texture2D* image)
{
    if (m_shadingRateValid && base == m_shadingRateBase && combiner == m_shadingRateCombiner &&
        image == m_shadingRateImage)
    {
        return;
    }
    draws.flush();
    m_shadingRateValid = true;
    m_shadingRateBase = base;
    m_shadingRateCombiner = combiner;
    m_shadingRateImage = image;
    // The rate belongs to the pass: a change begins it again at the next draw, loading what it holds.
    m_pass.rate = {image, base, image ? u32(combiner) : 0u};
    m_bChangedRTorZB = true;
}

void CBackend::set_Resource(gvk::Stage stage, u32 slot, gvk::ShaderResourceView* view)
{
    VERIFY(slot < resources.kSlots);
    T = nullptr;
    textures[u32(stage)][slot] = nullptr;
    textures_bound[u32(stage)] &= ~(1u << slot);
    if (resources.holds(stage, slot, view))
        return;
    draws.flush();
    resources.set(stage, slot, view);
}

void CBackend::set_Resources(gvk::Stage stage, u32 first, u32 count, gvk::ShaderResourceView* const* views)
{
    for (u32 i = 0; i < count; ++i)
        set_Resource(stage, first + i, views[i]);
}

void CBackend::set_Samplers(gvk::Stage stage, const CSamplerStateCache::HArray& handles)
{
    VERIFY(handles.size() <= samplers.kSlots);
    const auto set = [&](u32 slot, gvk::SamplerState* sampler) {
        if (samplers.holds(stage, slot, sampler))
            return;
        draws.flush();
        samplers.set(stage, slot, sampler);
    };
    u32 rest = samplers.bound(stage);
    for (u32 slot = 0; slot < handles.size(); ++slot)
    {
        set(slot, SSManager.state(context_id, handles[slot]));
        rest &= ~(1u << slot);
    }
    for (; rest; rest &= rest - 1)
        set(u32(std::countr_zero(rest)), nullptr);
}

void CBackend::set_Textures(STextureList* list)
{
    const u32 epoch = CTexture::view_epoch();
    if (T == list && (!list || texture_view_epoch == epoch))
        return;

    u32 named[u32(gvk::Stage::Count)]{};
    if (list)
    {
        for (const auto& [id, reference] : *list)
        {
            CTexture* texture = reference._get();
            const auto [stage, slot] = CTexture::slot_of(id);
            if (!texture || slot >= resources.kSlots)
                continue;
            named[u32(stage)] |= 1u << slot;
            if (textures[u32(stage)][slot] == texture && resources.holds(stage, slot, texture->get_SRView()))
                continue;

            PGO(Msg("PGO:tex%d:%s", id, texture->cName.c_str()));
            // Binding a texture may load it or write a video's frame into it.
            draws.flush();
            stat.textures++;
            texture->bind(*this, id);
            textures[u32(stage)][slot] = texture;
            textures_bound[u32(stage)] |= 1u << slot;
        }
    }

    for (u32 stage = 0; stage < u32(gvk::Stage::Count); ++stage)
    {
        for (u32 rest = textures_bound[stage] & ~named[stage]; rest; rest &= rest - 1)
            set_Resource(gvk::Stage(stage), u32(std::countr_zero(rest)), nullptr);
    }
    T = list;
    texture_view_epoch = epoch;
}

void CBackend::SetupStates()
{
    set_CullMode(CULL_CCW);
    SSManager.SetMaxAnisotropy(ps_r__tf_Anisotropic);
    SSManager.SetMipLODBias(ps_r__tf_Mipbias);
}

// Device dependance
void CBackend::OnDeviceCreate()
{
    pAnnotation = HW.get_context(context_id)->Annotation();
    m_annotationContext = context_id;

    // Debug Draw
    InitializeDebugDraw();

    // invalidate caching
    Invalidate();
}

// A pooled backend drawing on the immediate context (alloc_context(false)) marks that context: markers left
// on its own deferred context would sit in a list nobody executes (and block an async job's recording).
void CBackend::rebind_annotation()
{
    pAnnotation = nullptr;
    pAnnotation = HW.get_context(context_id)->Annotation();
    m_annotationContext = context_id;
}

void CBackend::OnDeviceDestroy()
{
    // Debug Draw
    DestroyDebugDraw();

    //  Destroy state managers
    StateManager.Reset();

    pAnnotation = nullptr;
}

void CBackend::apply_lmaterial()
{
    R_constant* C = lmaterial_base_constant;
    if (!C)
        return;

    VERIFY(RC_dest_sampler == C->destination);
    VERIFY(RC_dx11texture == C->type);

    CTexture* T = get_ActiveTexture(u32(C->samp.index));
    VERIFY(T);
    float mtl = T->m_material;
#ifdef DEBUG
    if (ps_r2_ls_flags.test(R2FLAG_GLOBALMATERIAL))
        mtl = ps_r2_gmaterial;
#endif
    pass_material = (mtl + .5f) / 4.f;
    hemi.set_pass_material(pass_material);
    hemi.set_material(o_hemi, o_sun, o_wet, pass_material);
    hemi.set_pos_faces(o_hemi_cube[CROS_impl::CUBE_FACE_POS_X],
                                o_hemi_cube[CROS_impl::CUBE_FACE_POS_Y],
                                o_hemi_cube[CROS_impl::CUBE_FACE_POS_Z]);
    hemi.set_neg_faces(o_hemi_cube[CROS_impl::CUBE_FACE_NEG_X],
                                o_hemi_cube[CROS_impl::CUBE_FACE_NEG_Y],
                                o_hemi_cube[CROS_impl::CUBE_FACE_NEG_Z]);
}
} // namespace xray::render
