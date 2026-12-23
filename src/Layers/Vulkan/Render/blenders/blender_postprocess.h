#pragma once

namespace xray::render
{
class CBlender_postprocess_msaa : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: postprocess msaa"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;

    CBlender_postprocess_msaa();
    ~CBlender_postprocess_msaa() override;
};
} // namespace xray::render
