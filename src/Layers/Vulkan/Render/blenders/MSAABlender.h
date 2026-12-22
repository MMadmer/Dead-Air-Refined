#pragma once

namespace xray::render::RENDER_NAMESPACE
{
class CBlender_msaa : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: msaa blender"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
};
} // namespace xray::render::RENDER_NAMESPACE
