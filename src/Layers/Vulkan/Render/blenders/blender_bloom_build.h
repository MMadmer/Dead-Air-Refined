#pragma once

namespace xray::render::RENDER_NAMESPACE
{
class CBlender_bloom_build : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: combine to bloom target"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;

    CBlender_bloom_build();
    ~CBlender_bloom_build() override;
};

class CBlender_bloom_build_msaa : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: combine to bloom target msaa"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;

    CBlender_bloom_build_msaa();
    ~CBlender_bloom_build_msaa() override;
};

class CBlender_postprocess_msaa : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: combine to bloom target msaa"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;

    CBlender_postprocess_msaa();
    ~CBlender_postprocess_msaa() override;
};
} // namespace xray::render::RENDER_NAMESPACE
