#pragma once

namespace xray::render::RENDER_NAMESPACE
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

class CBlender_accum_direct_mask_msaa final : public IBlender
{
    pcstr Name{};
    pcstr Definition{};

public:
    CBlender_accum_direct_mask_msaa() = default;
    CBlender_accum_direct_mask_msaa(pcstr name, pcstr definition)
        : Name(name), Definition(definition) {}

    LPCSTR getComment() override { return "INTERNAL: mask direct light msaa"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
};
} // namespace xray::render::RENDER_NAMESPACE
