#pragma once

namespace xray::render::RENDER_NAMESPACE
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

class CBlender_accum_reflected_msaa final : public IBlender
{
    pcstr Name{};
    pcstr Definition{};

public:
    CBlender_accum_reflected_msaa() = default;
    CBlender_accum_reflected_msaa(pcstr name, pcstr definition)
        : Name(name), Definition(definition) {}

    LPCSTR getComment() override { return "INTERNAL: accumulate reflected light"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
};
} // namespace xray::render::RENDER_NAMESPACE
