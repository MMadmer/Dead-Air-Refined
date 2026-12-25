// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the player chose that the backend goes by; the console sets it (Deferred/xrRender_console.cpp).
#pragma once

#include "xrCore/xr_types.h"

namespace xray::render
{
// The display's output (DisplayOutput.h); the levels in nits, 0 the display's own.
inline u32 ps_r__hdr_output = 0;
inline float ps_r__hdr_paper_white = 0.f;
inline float ps_r__hdr_peak = 0.f;
// Intel XeSS Super Resolution (r__xess) and the frame generation (r__framegen), the value of their token, 0 = off: the
// device and the swap chain are made for them.
inline u32 ps_r__xess = 0;
inline u32 ps_r__framegen = 0;
inline int ps_r__submit_thread = 1; // r__submit_thread: queue submissions and presents off the game thread
// GPU pass timings to the log every N frames (0 = off). A diagnostic, never persisted.
inline int ps_r__gpu_log = 0;
} // namespace xray::render
