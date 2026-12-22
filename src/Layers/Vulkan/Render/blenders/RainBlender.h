#pragma once

namespace xray::render::RENDER_NAMESPACE
{
class CBlender_rain : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: rain blender"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
};

class CBlender_rain_msaa final : public IBlender
{
    pcstr Name{};
    pcstr Definition{};

public:
    CBlender_rain_msaa() = default;
    CBlender_rain_msaa(pcstr name, pcstr definition)
        : Name(name), Definition(definition) {}

    LPCSTR getComment() override { return "INTERNAL: MSAA rain blender"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
};
} // namespace xray::render::RENDER_NAMESPACE
