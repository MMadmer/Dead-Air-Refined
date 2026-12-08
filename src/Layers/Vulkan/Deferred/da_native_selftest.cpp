// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// r__native_selftest (da_native_selftest.h, docs/dead-air/dx12-features/infra.md 3.7). The command asks
// for the test; it runs at the start of the next rendered frame on the render thread, before the level
// renders, with embedded shaders (DXC through da_dxc_compile_native) and small resources of its own. It
// logs one line with every part ok, failed or skipped, and a line with the reason for every failure.
#include "stdafx.h"

#include "da_native_selftest.h"


namespace xray::render::RENDER_NAMESPACE
{

void da_native_selftest_run()
{
    Msg("! r__native_selftest: DirectX 12 only");
}
} // namespace xray::render::RENDER_NAMESPACE
