#pragma once

namespace xray::render
{
class CBlender_accum_direct_mask : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: mask direct light"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;

    CBlender_accum_direct_mask();
    ~CBlender_accum_direct_mask() override;
};
} // namespace xray::render
