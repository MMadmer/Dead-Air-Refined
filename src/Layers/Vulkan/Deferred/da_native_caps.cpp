// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// CHW::native and the native keys of r__caps (da_native_caps.h). One caps hook fills every new
// UpscalerCaps field from the lanes' query functions: no feature registers its own.

#include "stdafx.h"

#include "da_native_caps.h"
#include "da_upscaler.h"
#include "da_dxc.h"
#include "da_vrs.h"
#include "da_gpu_trees.h"
#include "da_rt.h"

#include "Layers/Vulkan/Core/vk_api.h"

namespace xray::render
{
namespace
{

// gvk::ShaderModel (0x60..0x69) as the two digits r__caps prints.
u32 da_shader_model_digits(u32 model) { return model >= 0x60 ? 60 + (model - 0x60) : 50; }

void da_native_caps_hook(UpscalerCaps& caps)
{
    const CHWNativeCaps& n = HW.native;
    const u32 model = n.shaderModel && n.dxcShaderModel ? std::min(n.shaderModel, n.dxcShaderModel) : 0;
    caps.sm = da_shader_model_digits(model);
    caps.rt_tier = n.raytracingTier;
    caps.vrs_tier = n.vrsTier;
    caps.vrs_tile = n.vrsTier >= 2 ? n.vrsTileSize : 0;
    caps.ms = n.meshShaderTier >= 10 && caps.sm >= 65;
    caps.wave = n.waveOps && caps.sm >= 60 ? n.waveLanesMax : 0;
    caps.fp16 = n.native16Bit && caps.sm >= 62;
    caps.acq = n.asyncCompute;
    caps.rt = da_rt_available();
    caps.vrs = da_vrs_supported();
    caps.dxc = da_dxc_active();
    caps.gd = da_gpu_trees_live();
}

const struct da_native_caps_registrar
{
    da_native_caps_registrar() { da_upscaler_register_caps_hook(&da_native_caps_hook); }
} s_da_native_caps;

} // namespace

void da_native_caps_on_device(gvk::Device* device)
{
    CHWNativeCaps caps{};
    // The Vulkan device in the tiers the render code reads: attachment and pipeline rates are VRS tier 2,
    // VK_EXT_mesh_shader is mesh tier 1.0, ray queries are ray tracing tier 1.1 (inline only).
    if (const gvk::NativeCaps* native = device ? gvk::GetNativeCaps(device) : nullptr)
    {
        caps.raytracingTier = native->rayQuery ? 11 : 0;
        caps.vrsTier = native->shadingRate ? 2 : 0;
        caps.vrsTileSize = native->shadingRateTexel;
        caps.vrsAdditionalRates = native->shadingRateLarge;
        caps.meshShaderTier = native->meshShaders ? 10 : 0;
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
