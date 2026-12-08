// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Ray tracing device part (docs/dead-air/dx12-features/dxr.md 3.2, PLAN.md C8): availability, the
// RT root signature (DirectX 12) or the samplers, constants and stand-ins of the D3D11-path dispatches
// (Vulkan), pipelines, the sections of the passes with their per-pass bindings and constants, and
// the probe that proves the chain at start.

#include "stdafx.h"

#include "da_rt_device.h"
#include "da_dxc.h"
#include "da_native_caps.h"

namespace xray::render::RENDER_NAMESPACE
{
namespace
{
struct DaRtDevice
{
    bool ready{};
    string256 reason{};
    // The root signature's static samplers and constant buffer, as D3D11 objects of the layer.
    ID3D11SamplerState* samplers[4]{};
    ID3D11Buffer* constants{};
    // Bound where a pass has no scene: a built top level without instances (every ray misses).
    DaRtAccel* empty_tlas{};
    ID3D11ShaderResourceView* empty_scene{};
    // Read where a pass has no table, written where it has no raw output (zeros).
    DaRtBuffer* empty_table{};
    DaRtBuffer* empty_uav{};
#if defined(DA_RT_LANE)
    struct Pipeline
    {
        xr_string key;
        DaRtPipeline state{}; // DX12: device-owned; Vulkan: released with the device; null = failed
    };
    xr_vector<Pipeline> pipelines;
#endif
};
DaRtDevice g_rt_device;

void da_rt_refuse(pcstr format, ...)
{
    va_list args;
    va_start(args, format);
    vsnprintf(g_rt_device.reason, sizeof(g_rt_device.reason), format, args);
    va_end(args);
    g_rt_device.ready = false;
}

#if defined(DA_RT_LANE)
// What the probe writes where its ray misses the empty scene, plus the input texel.
constexpr u32 da_rt_probe_magic = 0x52540000u;
constexpr u32 da_rt_probe_size = 8;
#endif

// The root signature's static samplers (rt/rt_common.hlsli s0-s3), the constants' buffer, the empty
// scene and the stand-ins.
bool da_rt_create_bindings()
{
    D3D11_SAMPLER_DESC s{};
    s.MipLODBias = 0.f;
    s.MaxAnisotropy = 1;
    s.ComparisonFunc = D3D11_COMPARISON_NEVER;
    s.BorderColor[0] = s.BorderColor[1] = s.BorderColor[2] = s.BorderColor[3] = 1.f;
    s.MinLOD = 0.f;
    s.MaxLOD = D3D11_FLOAT32_MAX;
    const auto sampler = [&](u32 reg, D3D11_FILTER filter, D3D11_TEXTURE_ADDRESS_MODE address, u32 anisotropy,
                             D3D11_COMPARISON_FUNC compare) {
        s.Filter = filter;
        s.AddressU = s.AddressV = s.AddressW = address;
        s.MaxAnisotropy = anisotropy;
        s.ComparisonFunc = compare;
        return SUCCEEDED(HW.pDevice->CreateSamplerState(&s, &g_rt_device.samplers[reg]));
    };
    if (!sampler(0, D3D11_FILTER_ANISOTROPIC, D3D11_TEXTURE_ADDRESS_WRAP, 4, D3D11_COMPARISON_NEVER) ||
        !sampler(1, D3D11_FILTER_MIN_MAG_MIP_POINT, D3D11_TEXTURE_ADDRESS_CLAMP, 1, D3D11_COMPARISON_NEVER) ||
        !sampler(2, D3D11_FILTER_MIN_MAG_MIP_LINEAR, D3D11_TEXTURE_ADDRESS_CLAMP, 1, D3D11_COMPARISON_NEVER) ||
        !sampler(3, D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT, D3D11_TEXTURE_ADDRESS_CLAMP, 1,
            D3D11_COMPARISON_LESS_EQUAL))
        return false;
    D3D11_BUFFER_DESC cb{};
    cb.ByteWidth = da_rt_max_constants;
    cb.Usage = D3D11_USAGE_DYNAMIC;
    cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(HW.pDevice->CreateBuffer(&cb, nullptr, &g_rt_device.constants)))
        return false;
    // 4 KB of zeros: a table a pass does not read, a raw output it does not write.
    g_rt_device.empty_table = da_rt_buffer_create(4096, "rt empty table");
    g_rt_device.empty_uav = da_rt_buffer_create(4096, "rt empty raw output");
    DaRtSizes sizes;
    if (!g_rt_device.empty_table || !g_rt_device.empty_uav || !da_rt_sizes(nullptr, 0, DaRtBuildFastTrace, sizes) ||
        !(g_rt_device.empty_tlas = da_rt_accel_create(sizes.result, true, "rt empty scene")) ||
        !(g_rt_device.empty_scene = da_rt_accel_view(g_rt_device.empty_tlas)))
        return false;
    DaRtBuffer* scratch = da_rt_buffer_create(std::max<u64>(sizes.build, 256), "rt empty scene scratch");
    if (!scratch)
        return false;
    {
        DaRtSection section;
        DaRtBuild build;
        build.dst = g_rt_device.empty_tlas;
        build.instances = da_rt_address(g_rt_device.empty_table);
        build.flags = DaRtBuildFastTrace;
        build.scratch = da_rt_address(scratch);
        section.build(build);
        section.accel_barrier();
    }
    da_rt_release(scratch);
    return true;
}

#if defined(DA_RT_LANE)
// The whole chain once at start: the probe traces the empty scene from a native section with every
// kind of binding and adds the input texel to its miss value; the result is read back.
bool da_rt_probe()
{
    const DaRtPipeline pipeline = da_rt_pipeline("rt/rt_probe.hlsl", "main");
    if (!pipeline)
    {
        da_rt_refuse("the probe pipeline rt/rt_probe.hlsl could not be built");
        return false;
    }
    constexpr u32 texel_count = da_rt_probe_size * da_rt_probe_size;
    u32 texels[texel_count];
    for (u32 i = 0; i < texel_count; ++i)
        texels[i] = i;
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = desc.Height = da_rt_probe_size;
    desc.MipLevels = desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R32_UINT;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    const D3D11_SUBRESOURCE_DATA data{texels, da_rt_probe_size * 4, 0};
    ID3D11Texture2D* input = nullptr;
    ID3D11Texture2D* output = nullptr;
    ID3D11Texture2D* staging = nullptr;
    ID3D11ShaderResourceView* input_view = nullptr;
    ID3D11UnorderedAccessView* output_view = nullptr;
    const auto release = [&] {
        for (IUnknown* object : std::initializer_list<IUnknown*>{input_view, output_view, input, output, staging})
        {
            if (object)
                object->Release();
        }
    };
    bool created = SUCCEEDED(HW.pDevice->CreateTexture2D(&desc, &data, &input)) &&
        SUCCEEDED(HW.pDevice->CreateShaderResourceView(input, nullptr, &input_view));
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
    created = created && SUCCEEDED(HW.pDevice->CreateTexture2D(&desc, nullptr, &output)) &&
        SUCCEEDED(HW.pDevice->CreateUnorderedAccessView(output, nullptr, &output_view));
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    created = created && SUCCEEDED(HW.pDevice->CreateTexture2D(&desc, nullptr, &staging));
    if (!created)
    {
        release();
        da_rt_refuse("the probe's textures could not be created");
        return false;
    }

    // x: miss value, y: a bindless index the probe reads only when it is valid (never here).
    const u32 constants[4] = {da_rt_probe_magic, da_rt_bindless_invalid, 0, 0};
    DaRtDispatch dispatch;
    dispatch.pipeline = pipeline;
    dispatch.constants = constants;
    dispatch.constants_size = sizeof(constants);
    dispatch.inputs = &input_view;
    dispatch.input_count = 1;
    dispatch.outputs = &output_view;
    dispatch.output_count = 1;
    bool dispatched;
    {
        DaRtSection section;
        dispatched = section && section.dispatch(dispatch);
    }
    ID3D11DeviceContext* context = HW.get_context(CHW::IMM_CTX_ID);
    u32 wrong = texel_count, first_wrong = 0;
    if (dispatched)
    {
        context->CopyResource(staging, output);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (SUCCEEDED(context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped)))
        {
            wrong = 0;
            for (u32 y = 0; y < da_rt_probe_size; ++y)
            {
                const u32* row = reinterpret_cast<const u32*>(static_cast<const u8*>(mapped.pData) + y * mapped.RowPitch);
                for (u32 x = 0; x < da_rt_probe_size; ++x)
                {
                    const u32 expected = da_rt_probe_magic + texels[y * da_rt_probe_size + x];
                    if (row[x] != expected && !wrong++)
                        first_wrong = row[x];
                }
            }
            context->Unmap(staging, 0);
        }
    }
    release();
    if (!dispatched)
    {
        da_rt_refuse("the probe could not be dispatched");
        return false;
    }
    if (wrong)
    {
        da_rt_refuse("the probe read back %u wrong texels of %u (first 0x%08X)", wrong, texel_count, first_wrong);
        return false;
    }
    return true;
}
#endif
} // namespace

bool da_rt_device_ready() { return g_rt_device.ready; }

pcstr da_rt_device_reason() { return g_rt_device.ready ? "" : g_rt_device.reason; }


#if defined(DA_RT_LANE)
DaRtPipeline da_rt_pipeline(pcstr file, pcstr entry, const DaDxcDefine* defines, u32 define_count)
{
    if (!g_rt_device.constants)
        return nullptr;
    xr_string key = xr_string(file) + ":" + entry;
    for (u32 i = 0; i < define_count; ++i)
        key += xr_string(" ") + defines[i].name + "=" + (defines[i].value ? defines[i].value : "1");
    for (const DaRtDevice::Pipeline& p : g_rt_device.pipelines)
    {
        if (p.key == key)
            return p.state;
    }
    DaRtDevice::Pipeline& pipeline = g_rt_device.pipelines.emplace_back();
    pipeline.key = key;
    DaDxcNative request;
    request.path = file;
    request.entry = entry;
    request.target = "cs_6_5";
    request.defines = defines;
    request.define_count = define_count;
    xr_vector<u8> code;
    if (!da_dxc_compile_native(request, code))
    {
        Msg("! [rt] %s does not compile", key.c_str());
        return nullptr;
    }
    // The container of the SPIR-V and its DXIL twin; the layer gives the bindless arrays and the push
    // constants their places in the pipeline layout.
    if (FAILED(HW.pDevice->CreateComputeShader(code.data(), code.size(), nullptr, &pipeline.state)))
        pipeline.state = nullptr;
    if (!pipeline.state)
        Msg("! [rt] the pipeline of %s was refused", key.c_str());
    return pipeline.state;
}
#endif

DaRtSection::DaRtSection()
{
    m_context = HW.get_context(CHW::IMM_CTX_ID);
    if (!g_rt_device.constants || !m_context)
        return;
    m_open = true;
    // The layer keeps the compute bindings and the targets until the section closes: reading them back here would
    // wait for its recording thread every frame.
    xrvk::SaveComputeSection(m_context, da_rt_max_inputs + 1, da_rt_max_outputs);
    m_context->CSSetSamplers(0, 4, g_rt_device.samplers);
    // The passes read the depth and targets the frame still has bound for output: D3D11 would read such an input as
    // null (the native DX12 section never sees the rule). The outputs come back when the section closes.
    m_context->OMSetRenderTargets(0, nullptr, nullptr);
}

DaRtSection::~DaRtSection()
{
    if (m_open)
        xrvk::RestoreComputeSection(m_context);
}

bool DaRtSection::dispatch(const DaRtDispatch& d)
{
    if (!m_open || !d.pipeline || d.input_count > da_rt_max_inputs || d.output_count > da_rt_max_outputs ||
        d.constants_size > da_rt_max_constants)
        return false;
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(m_context->Map(g_rt_device.constants, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
        return false;
    const u32 constants_size = (std::max(d.constants_size, 16u) + 255u) & ~255u;
    std::memset(mapped.pData, 0, constants_size);
    if (d.constants_size)
        std::memcpy(mapped.pData, d.constants, d.constants_size);
    m_context->Unmap(g_rt_device.constants, 0);

    // Outputs before inputs (D3D11 unbinds the input of a resource bound as an output); the scene
    // follows the inputs at t16 (rt/rt_common.hlsli).
    ID3D11UnorderedAccessView* outputs[da_rt_max_outputs]{};
    for (u32 i = 0; i < d.output_count; ++i)
        outputs[i] = d.outputs[i];
    ID3D11ShaderResourceView* inputs[da_rt_max_inputs + 1]{};
    for (u32 i = 0; i < d.input_count; ++i)
        inputs[i] = d.inputs[i];
    inputs[da_rt_max_inputs] = d.scene ? d.scene : g_rt_device.empty_scene;
    // The tables and the raw output by address (the push constants of rt/rt_common.hlsli).
    struct
    {
        DaRtAddress tables[da_rt_max_tables];
        DaRtAddress raw_output;
    } push;
    const DaRtAddress empty = da_rt_address(g_rt_device.empty_table);
    for (u32 i = 0; i < da_rt_max_tables; ++i)
        push.tables[i] = d.tables[i] ? d.tables[i] : empty;
    push.raw_output = d.raw_output ? d.raw_output : da_rt_address(g_rt_device.empty_uav);
    m_context->CSSetShader(d.pipeline, nullptr, 0);
    m_context->CSSetConstantBuffers(0, 1, &g_rt_device.constants);
    m_context->CSSetUnorderedAccessViews(0, da_rt_max_outputs, outputs, nullptr);
    m_context->CSSetShaderResources(0, da_rt_max_inputs + 1, inputs);
    xrvk::SetComputePushConstants(m_context, &push, sizeof(push));
    m_context->Dispatch(d.groups_x, d.groups_y, d.groups_z);
    return true;
}

void DaRtSection::uav_barrier(ID3D11Resource* resource)
{
    if (m_open)
        xrvk::UavBarrier(m_context, resource);
}

void da_rt_device_create()
{
    da_rt_device_destroy();
#if defined(DA_RT_LANE)
    const CHWNativeCaps& caps = HW.native;
    const u32 model = da_dxc_native_model();
    CTimer timer;
    timer.Start();
    g_rt_device.ready = true;
    if (da_native_disabled_features() & DaNativeDisableRT)
        da_rt_refuse("switched off by -dx12_no_rt");
    else if (caps.raytracingTier < 11)
        da_rt_refuse("the GPU or its driver has no Vulkan ray queries (VK_KHR_ray_query with acceleration structures and "
                     "descriptor indexing)");
    else if (!model)
        da_rt_refuse("no shader model 6 compiler (DXC)%s", da_native_disabled_features() & DaNativeDisableSM6 ? ": -dx12_no_sm6" : "");
    else if (model < 0x65)
        da_rt_refuse("native passes reach shader model %x.%x only, 6.5 needed", model >> 4, model & 0xF);
    else if (!da_rt_create_bindings())
        da_rt_refuse("the samplers, constants or the empty scene could not be created");
    // The pass pipelines come with the targets of the first effect switched on (da_rt_targets_create).
    else
        da_rt_probe();

    if (g_rt_device.ready)
    {
        Msg("* [rt] ready: Vulkan ray queries, passes at cs_6_5 through DXC (SPIR-V), probe ok (%.1f ms)",
            timer.GetElapsed_sec() * 1000.f);
        if (RImplementation.o.msaa)
            Msg("* [rt] inactive with MSAA: the passes read single-sampled depth");
    }
    else
    {
        // Capability gaps are no errors; a chain that should have worked is.
        const bool expected = caps.raytracingTier < 11 || model < 0x65 || (da_native_disabled_features() & DaNativeDisableRT);
        Msg("%c [rt] unavailable: %s", expected ? '*' : '!', g_rt_device.reason);
        if (ps_r__rt_reflections || ps_r__rt_shadows || ps_r__rtao || ps_r__rt_gi)
        {
            Msg("! [rt] r__rt_reflections, r__rt_shadows, r__rtao and r__rt_gi are switched off");
            ps_r__rt_reflections = ps_r__rt_shadows = ps_r__rtao = ps_r__rt_gi = 0;
        }
    }
#else
    da_rt_refuse("ray tracing needs DirectX 12 or Vulkan");
    static bool reported = false;
    if (!reported && (ps_r__rt_reflections || ps_r__rt_shadows || ps_r__rtao))
    {
        Msg("~ [rt] ray tracing needs DirectX 12 or Vulkan: the RTX settings are kept for them");
        reported = true;
    }
#endif
}

void da_rt_device_destroy()
{
    da_rt_scene_release();
    da_rt_passes_destroy();
    for (DaRtDevice::Pipeline& pipeline : g_rt_device.pipelines)
    {
        if (pipeline.state)
            pipeline.state->Release();
    }
    if (g_rt_device.empty_scene)
        g_rt_device.empty_scene->Release();
    da_rt_release(g_rt_device.empty_tlas);
    da_rt_release(g_rt_device.empty_table);
    da_rt_release(g_rt_device.empty_uav);
    for (ID3D11SamplerState* sampler : g_rt_device.samplers)
    {
        if (sampler)
            sampler->Release();
    }
    if (g_rt_device.constants)
        g_rt_device.constants->Release();
    g_rt_device = {};
}
} // namespace xray::render::RENDER_NAMESPACE
