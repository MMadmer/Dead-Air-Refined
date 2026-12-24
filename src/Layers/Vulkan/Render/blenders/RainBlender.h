#pragma once

namespace xray::render
{
class CBlender_rain : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: rain blender"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
};
} // namespace xray::render
