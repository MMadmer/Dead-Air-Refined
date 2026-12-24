// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

namespace xray::render
{
// The light of a lightning discharge, added to the accumulator over the whole picture (accum_flash.ps).
class CBlender_da_flash : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: lightning flash"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
};
} // namespace xray::render
