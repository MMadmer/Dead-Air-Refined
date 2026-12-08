#pragma once

namespace xray::render::RENDER_NAMESPACE
{
class CBlender_accum_direct : public IBlender
{
public:
    virtual LPCSTR getComment() { return "INTERNAL: accumulate direct light"; }
    virtual BOOL canBeDetailed() { return FALSE; }
    virtual BOOL canBeLMAPped() { return FALSE; }
    virtual void Compile(CBlender_Compile& C);

    CBlender_accum_direct();
    virtual ~CBlender_accum_direct();
};

class CBlender_accum_direct_msaa final : public IBlender
{
    pcstr Name{};
    pcstr Definition{};

public:
    CBlender_accum_direct_msaa() = default;
    CBlender_accum_direct_msaa(pcstr name, pcstr definition)
        : Name(name), Definition(definition) {}

    virtual LPCSTR getComment() { return "INTERNAL: accumulate direct light"; }
    virtual BOOL canBeDetailed() { return FALSE; }
    virtual BOOL canBeLMAPped() { return FALSE; }
    virtual void Compile(CBlender_Compile& C);
};

} // namespace xray::render::RENDER_NAMESPACE
