#pragma once

namespace xray::render::RENDER_NAMESPACE
{
class CBlender_SSAO_noMSAA : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: calc SSAO"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;

    CBlender_SSAO_noMSAA();
    ~CBlender_SSAO_noMSAA() override;
};

class CBlender_SSAO_MSAA final : public IBlender
{
    pcstr Name{};
    pcstr Definition{};

public:
    CBlender_SSAO_MSAA() = default;
    CBlender_SSAO_MSAA(pcstr name, pcstr definition)
        : Name(name), Definition(definition) {}

    LPCSTR getComment() override { return "INTERNAL: calc SSAO"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
};
} // namespace xray::render::RENDER_NAMESPACE
