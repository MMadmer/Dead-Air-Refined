// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

namespace xray::render
{
// The scene for a shader that states no light (CRenderTarget::scene_for):
// 0 - generic0 in the colours of a display;
// 1 - generic0 back as light;
// 2 - the upscaler's output in the colours of a display;
// 3 - the traced reflections in the colours of a display.
class CBlender_da_scene_display final : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: Dead Air scene in display colours"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
};
} // namespace xray::render
