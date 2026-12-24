#pragma once

#include "xrCommon/xr_string.h"
#include "xrCommon/xr_vector.h"

namespace Platform
{
struct Fault;
struct ThreadState;
} // namespace Platform

// The calling thread's.
xr_vector<xr_string> BuildStackTrace(u16 maxFramesCount = 512);

xr_vector<xr_string> BuildStackTrace(const Platform::Fault& fault, u16 maxFramesCount);
xr_vector<xr_string> BuildStackTrace(const Platform::ThreadState& thread, u16 maxFramesCount);
