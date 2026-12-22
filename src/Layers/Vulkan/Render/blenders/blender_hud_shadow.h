// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

namespace xray::render::RENDER_NAMESPACE
{
// Applies the first-person self-shadow map to the HUD pixels of the accumulator.
class CBlender_hud_shadow : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: first-person self-shadow"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
};
} // namespace xray::render::RENDER_NAMESPACE
