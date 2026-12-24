#pragma once

namespace xray::render
{
class CBlender_accum_reflected : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: accumulate reflected light"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;

    CBlender_accum_reflected();
    ~CBlender_accum_reflected() override;
};
} // namespace xray::render
