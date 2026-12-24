#pragma once

namespace xray::render
{
// Ground-truth based ambient occlusion (ported from IX-Ray):
// E[0] renders view-z + raw AO into $user$gtao_0, E[1] guided-filters it into $user$gtao_cur,
// E[2] and E[3] accumulate it over the frames into $user$ssao_temp for combine_1.
class CBlender_gtao : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: ground-truth ambient occlusion"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
};
} // namespace xray::render
