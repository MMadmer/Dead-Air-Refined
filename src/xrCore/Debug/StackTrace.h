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
// The same for the same way to the caller, in this run alone. Costs nothing next to the names.
size_t StackTraceHash();

xr_vector<xr_string> BuildStackTrace(const Platform::Fault& fault, u16 maxFramesCount);
xr_vector<xr_string> BuildStackTrace(const Platform::ThreadState& thread, u16 maxFramesCount);

// Tells the log what another thread is at. False, and nothing told, when it cannot be looked at.
bool LogStackTrace(u32 thread, pcstr title);
