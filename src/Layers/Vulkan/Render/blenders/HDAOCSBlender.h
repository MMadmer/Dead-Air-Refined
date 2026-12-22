#pragma once

namespace xray::render::RENDER_NAMESPACE
{
class CBlender_CS_HDAO : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: CS for HDAO"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
};

class CBlender_CS_HDAO_MSAA : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: CS for HDAO"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
};
} // namespace xray::render::RENDER_NAMESPACE
