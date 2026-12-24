// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The picture of a save (r3\da_save_picture.cs): the finished frame reduced where it lies, so that a save reads back
// 64 KB in place of the whole frame.

#include "stdafx.h"

namespace xray::render
{
namespace
{
constexpr u32 kPicture = 128; // DA_SAVE_PICTURE of da_save_picture.cs
constexpr u32 kGroup = 8;

class CBlender_da_save_picture final : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: the picture of a save"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override
    {
        IBlender::Compile(C);
        if (C.iElement > 0)
            return;
        C.r_ComputePass("da_save_picture");
        C.r_End();
    }
};
} // namespace

void CRenderTarget::da_save_picture_create()
{
    rt_Save_Picture.create(r2_RT_save_picture, kPicture, kPicture, HW.Caps.fTarget, 1, { CRT::CreateUAV });
    CBlender_da_save_picture blender;
    s_da_save_picture.create(&blender, "r2" DELIMITER "da_save_picture");
}

gvk::Resource* CRenderTarget::phase_save_picture()
{
    PIX_EVENT(phase_save_picture);
    const ref_rt& frame = sdr_picture();

    // The frame may not stay bound for output while a compute pass reads it; the next one binds its targets anew.
    for (u32 i = 0; i < 4; ++i)
        RCache.set_RT(nullptr, i);
    RCache.set_ZB(nullptr);
    RCache.end_pass();

    SPass& pass = *s_da_save_picture->E[0]->passes[0];
    RCache.set_States(pass.state);
    RCache.set_CS(pass.cs);
    RCache.set_Constants(pass.constants);
    RCache.set_Textures(pass.T);
    RCache.set_Resource(gvk::Stage::CS, 0, frame->pTexture->get_SRView());

    auto* context = HW.get_context(RCache.context_id);
    const UINT count = ~0u;
    context->CSSetUnorderedAccessViews(0, 1, &rt_Save_Picture->pUAView, &count);
    RCache.Compute(kPicture / kGroup, kPicture / kGroup, 1);
    gvk::UnorderedAccessView* none{};
    context->CSSetUnorderedAccessViews(0, 1, &none, &count);
    return rt_Save_Picture->pSurface;
}
} // namespace xray::render
