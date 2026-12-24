// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The pictures of the scene as a display shows them (da_scene_shown.ps), for the pixel shaders of the original game and of
// mods that expect one where the scene is linear light (SceneOutput.h, Picture). A picture is drawn right before what reads
// it, and has a target from the first time on.

#include "stdafx.h"

#include <algorithm>

namespace xray::render
{
namespace
{
// An element a picture.
class CBlender_da_scene_shown final : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: the scene as a display shows it"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override
    {
        IBlender::Compile(C);
        if (C.iElement < 0 || u32(C.iElement) >= u32(scene_output::Picture::Count))
            return;
        // The input of da_fullscreen is the FVF::F_TL quad drawn below.
        C.r_Pass("da_fullscreen", "da_scene_shown", FALSE, FALSE, FALSE);
        C.r_dx11Texture("s_image", scene_output::light_name(scene_output::Picture(C.iElement)));
        C.r_End();
    }
};
} // namespace

void CRenderTarget::show_scene(scene_output::Picture picture)
{
    PIX_EVENT(scene_shown);

    if (!s_scene_shown)
    {
        CBlender_da_scene_shown blender;
        s_scene_shown.create(&blender, "r2" DELIMITER "da_scene_shown");
    }
    ref_rt& target = rt_scene_shown[u32(picture)];
    if (!target)
    {
        const bool upscaled = picture == scene_output::Picture::Upscaled;
        target.create(scene_output::shown_name(picture), upscaled ? Device.dwWidth : Device.dwRenderWidth,
            upscaled ? Device.dwHeight : Device.dwRenderHeight, kSceneFormat);
    }

    u_setrt(RCache, target, nullptr, nullptr, static_cast<gvk::DepthStencilView*>(nullptr));
    RCache.SetViewport({0.f, 0.f, float(target->dwWidth), float(target->dwHeight), 0.f, 1.f});
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);
    RCache.set_ColorWriteEnable();

    u32 offset = 0;
    FVF::TL* pv = (FVF::TL*)RImplementation.Vertex.Lock(4, g_combine->vb_stride, offset);
    pv->set(-1.f, 1.f, 0.f, 1.f, 0u, 0.f, 0.f); pv++;
    pv->set(-1.f, -1.f, 0.f, 0.f, 0u, 0.f, 0.f); pv++;
    pv->set(1.f, 1.f, 1.f, 1.f, 0u, 0.f, 0.f); pv++;
    pv->set(1.f, -1.f, 1.f, 0.f, 0u, 0.f, 0.f); pv++;
    RImplementation.Vertex.Unlock(4, g_combine->vb_stride);

    RCache.set_Element(&*s_scene_shown->E[u32(picture)]);
    RCache.set_c("da_scene_shown", picture == scene_output::Picture::Traced ? 1.f : 0.f, 0.f, 0.f, 0.f);
    RCache.set_Geometry(g_combine);
    RCache.Render(gvk::PT_TRIANGLELIST, offset, 0, 4, 0, 2);
}

void CRenderTarget::show_scene_to(scene_output::Picture picture, std::initializer_list<const ShaderElement*> passes)
{
    if (std::ranges::any_of(passes, [](const ShaderElement* pass) { return pass->passes[0]->program->ps->display; }))
        show_scene(picture);
}
} // namespace xray::render
