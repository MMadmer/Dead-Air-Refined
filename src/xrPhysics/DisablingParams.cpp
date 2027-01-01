#include "StdAfx.h"
#include "DisablingParams.h"

void FreeBodiesRest::Read(const Tuning::Section& in)
{
    const auto limits = [&](SOneDDOParams& of, const pcstr key) {
        Fvector2 pair{};
        in(pair, key);
        of = {pair.x, pair.y};
    };
    limits(usual.translational, "going");
    limits(usual.rotational, "turning");
    in(usual.L2frames, "window", 1, 4096); // three doublings of it still fit
    in(wakes, "wakes");
    in(still, "still");
}

void SOneDDOParams::Mul(float v)
{
    velocity *= v;
    acceleration *= v;
}

void SAllDDOParams::Reset() { *this = g_free_bodies_rest->usual; }
void SAllDDOParams::Load(CInifile* ini)
{
    Reset();
    if (!ini)
        return;
    if (!ini->section_exist("disable"))
        return;
    if (ini->line_exist("disable", "linear_factor"))
        translational.Mul(ini->r_float("disable", "linear_factor"));
    if (ini->line_exist("disable", "angular_factor"))
        rotational.Mul(ini->r_float("disable", "angular_factor"));
    if (ini->line_exist("disable", "change_count"))
    {
        int ch_cnt = ini->r_s8("disable", "change_count");
        if (ch_cnt < 0)
            L2frames = L2frames >> u16(-ch_cnt);
        else
            L2frames = L2frames << u16(ch_cnt);
        VERIFY(ch_cnt < 4 && L2frames != 0);
    }
}
