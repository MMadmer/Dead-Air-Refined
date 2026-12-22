#pragma once

namespace xray::render::RENDER_NAMESPACE
{
class CBlender_deffer_model : public IBlender
{
public:
    xrP_Integer oAREF;
    xrP_BOOL oBlend;

public:
    LPCSTR getComment() override { return "LEVEL: deffer-model-flat"; }
    BOOL canBeDetailed() override { return TRUE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Save(IWriter& fs) override;
    void Load(IReader& fs, u16 version) override;
    void Compile(CBlender_Compile& C) override;

    CBlender_deffer_model();
    ~CBlender_deffer_model() override;

private:
    xrP_TOKEN oTessellation;
};
} // namespace xray::render::RENDER_NAMESPACE
