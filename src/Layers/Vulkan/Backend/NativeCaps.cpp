// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "NativeCaps.h"
#include "da_dxc.h"

#include "Layers/Vulkan/Core/gvk_caps.h"

namespace xray::render
{
void da_native_caps_on_device(gvk::Device* device)
{
    CHWNativeCaps caps{};
    // The Vulkan device in the tiers the render code reads: attachment and pipeline rates are VRS tier 2,
    // ray queries are ray tracing tier 1.1 (inline only).
    if (const gvk::NativeCaps* native = device ? gvk::GetNativeCaps(device) : nullptr)
    {
        caps.raytracingTier = native->rayQuery ? 11 : 0;
        caps.vrsTier = native->shadingRate ? 2 : 0;
        caps.vrsTileSize = native->shadingRateTexel;
        caps.vrsAdditionalRates = native->shadingRateLarge;
        // DXC's SPIR-V back end takes SM 6.6 HLSL; the device side is Vulkan 1.3 with the layer's features.
        caps.shaderModel = 0x66;
        caps.dxcShaderModel = da_dxc_compiler_model();
        caps.waveOps = native->subgroupArithmetic;
        caps.waveLanesMin = native->subgroupSizeMin;
        caps.waveLanesMax = native->subgroupSizeMax;
        caps.native16Bit = native->float16 && native->int16;
        caps.asyncCompute = native->asyncCompute;
        caps.antiLag = native->antiLag;
    }
    HW.native = caps;
}
} // namespace xray::render
