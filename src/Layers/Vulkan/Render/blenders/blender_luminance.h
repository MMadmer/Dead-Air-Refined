#pragma once

namespace xray::render::RENDER_NAMESPACE
{
class CBlender_luminance : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: luminance estimate"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;

    CBlender_luminance();
    ~CBlender_luminance() override;
};
} // namespace xray::render::RENDER_NAMESPACE
