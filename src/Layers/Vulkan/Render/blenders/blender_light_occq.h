#pragma once

namespace xray::render::RENDER_NAMESPACE
{
class CBlender_light_occq : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: occlusion testing"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;

    CBlender_light_occq();
    ~CBlender_light_occq() override;
};
} // namespace xray::render::RENDER_NAMESPACE
