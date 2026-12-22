#pragma once

namespace xray::render::RENDER_NAMESPACE
{
class CBlender_accum_direct : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: accumulate direct light"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;

    CBlender_accum_direct();
    ~CBlender_accum_direct() override;
};

class CBlender_accum_direct_msaa final : public IBlender
{
    pcstr Name{};
    pcstr Definition{};

public:
    CBlender_accum_direct_msaa() = default;
    CBlender_accum_direct_msaa(pcstr name, pcstr definition)
        : Name(name), Definition(definition) {}

    LPCSTR getComment() override { return "INTERNAL: accumulate direct light"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
};

} // namespace xray::render::RENDER_NAMESPACE
