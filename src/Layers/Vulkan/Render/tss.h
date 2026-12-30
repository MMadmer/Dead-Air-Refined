#pragma once

#include "tss_def.h"

namespace xray::render
{
enum XRSAMPLERSTATETYPE
{
    XRSAMP_ANISOTROPICFILTER = 256,
    XRSAMP_COMPARISONFILTER,
    XRSAMP_COMPARISONFUNC,
    XRSAMP_MINLOD //	integer value. 0 - the most detailed level
};
enum XRRENDERSTATETYPE
{
    XRRS_ALPHATOCOVERAGE = 1024,
    XRRS_INDEPENDENTBLEND,
    XRRS_ALPHABLENDENABLE1,
    XRRS_SRCBLEND1,
    XRRS_DESTBLEND1,
    XRRS_SRCBLENDALPHA1,
    XRRS_DESTBLENDALPHA1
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
