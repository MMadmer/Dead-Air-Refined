#pragma once

namespace xray::render
{
class CBlender_light_marker : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: light marker clear"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;

    CBlender_light_marker();
    ~CBlender_light_marker() override;
};
} // namespace xray::render
