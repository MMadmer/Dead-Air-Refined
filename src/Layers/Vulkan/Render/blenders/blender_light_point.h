#pragma once

namespace xray::render::RENDER_NAMESPACE
{
class CBlender_accum_point : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: accumulate point light"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;

    CBlender_accum_point();
    ~CBlender_accum_point() override;
};

class CBlender_accum_point_msaa final : public IBlender
{
    pcstr Name{};
    pcstr Definition{};

public:
    CBlender_accum_point_msaa() = default;
    CBlender_accum_point_msaa(pcstr name, pcstr definition)
        : Name(name), Definition(definition) {}

    LPCSTR getComment() override { return "INTERNAL: accumulate point light msaa"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
};
} // namespace xray::render::RENDER_NAMESPACE
