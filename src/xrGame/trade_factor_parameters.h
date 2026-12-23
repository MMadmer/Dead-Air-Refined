////////////////////////////////////////////////////////////////////////////
//	Module 		: trade_factor_parameters.h
//	Created 	: 13.01.2006
//  Modified 	: 13.01.2006
//	Author		: Dmitriy Iassenev
//	Description : trade factor parameters class
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrCommon/xr_flat_map.h"
#include "trade_factors.h"

class CTradeFactorParameters
{
public:
    using FACTORS = xr_flat_map<shared_str, CTradeFactors>;

private:
    FACTORS m_factors;

public:
    IC CTradeFactorParameters();
    IC void clear();
    IC void enable(const shared_str& section, const CTradeFactors& factors);
    IC bool enabled(const shared_str& section) const;
    IC const CTradeFactors& factors(const shared_str& section) const;
};

#include "trade_factor_parameters_inline.h"
