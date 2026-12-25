#pragma once

#include "xrCore/xrstring.h"

struct pred_str
{
    bool operator()(const char* x, const char* y) const
    { return xr_strcmp(x, y) < 0; }
};

