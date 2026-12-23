#pragma once

#include "tss_def.h"

namespace xray::render
{
enum XRDX11SAMPLERSTATETYPE
{
    XRDX11SAMP_ANISOTROPICFILTER = 256,
    XRDX11SAMP_COMPARISONFILTER,
    XRDX11SAMP_COMPARISONFUNC,
    XRDX11SAMP_MINLOD //	integer value. 0 - the most detailed level
};
enum XRDX11RENDERSTATETYPE
{
    XRDX11RS_ALPHATOCOVERAGE = 1024,
    XRDX11RS_INDEPENDENTBLEND,
    XRDX11RS_ALPHABLENDENABLE1,
    XRDX11RS_SRCBLEND1,
    XRDX11RS_DESTBLEND1,
    XRDX11RS_SRCBLENDALPHA1,
    XRDX11RS_DESTBLENDALPHA1
};

class CSimulator
{
public:
    SimulatorStates container;

public:
    CSimulator() { Invalidate(); }
    void Invalidate() { container.clear(); }
    void SetSAMP(u32 S, u32 N, u32 V) { container.set_SAMP(S, N, V); }
    void SetRS(u32 N, u32 V) { container.set_RS(N, V); }
    SimulatorStates& GetContainer() { return container; }
};
} // namespace xray::render
