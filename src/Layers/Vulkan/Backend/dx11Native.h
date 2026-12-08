// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The extensions both native renderers offer behind their D3D11 device (xrD3D12 for R5, xrVulkan for R6)
// under one name: render code written against xrnative:: runs on DirectX 12 and Vulkan alike. Everything
// that needs the API's own objects (DXR, the SDK integrations, DirectStorage) keeps code of its own.
#pragma once

// The Vulkan module uses xrD3D12's DXC service and reflection as well.
#include "Layers/xrRenderDX12/d12_api.h"
#include "Layers/xrRenderVK/vk_api.h"

namespace xrnative
{
// D3D12_SHADING_RATE_COMBINER values; the Vulkan layer takes the same numbers.
enum ShadingRateCombiner : unsigned
{
    CombinerPassthrough = 0,
    CombinerOverride = 1,
    CombinerMin = 2,
    CombinerMax = 3,
    CombinerSum = 4,
};

struct Caps
{
    bool vrs = false;              // per-draw rate and a rate image
    unsigned vrsTile = 0;          // pixels per rate image texel
    bool meshShaders = false;
    bool rayQuery = false;
    bool asyncCompute = false;
    bool waveOps = false;
    unsigned waveLanesMin = 0, waveLanesMax = 0;
    bool float16 = false;
};

inline bool GetCaps(ID3D11Device* device, Caps& out)
{
    out = Caps{};
    const xrvk::NativeCaps* caps = xrvk::GetNativeCaps(device);
    if (!caps)
        return false;
    out.vrs = caps->shadingRate;
    out.vrsTile = caps->shadingRateTexel;
    out.meshShaders = caps->meshShaders;
    out.rayQuery = caps->rayQuery;
    out.asyncCompute = caps->asyncCompute;
    out.waveOps = caps->subgroupSize != 0;
    out.waveLanesMin = caps->subgroupSizeMin ? caps->subgroupSizeMin : caps->subgroupSize;
    out.waveLanesMax = caps->subgroupSizeMax ? caps->subgroupSizeMax : caps->subgroupSize;
    out.float16 = caps->float16;
    return true;
}

inline void DrawIndexedIndirectCount(ID3D11DeviceContext* context, ID3D11Buffer* args, UINT offset, UINT maxCount,
    ID3D11Buffer* count = nullptr, UINT countOffset = 0)
{
    xrvk::DrawIndexedIndirectCount(context, args, offset, maxCount, count, countOffset);
}

inline void DrawInstancedIndirectCount(ID3D11DeviceContext* context, ID3D11Buffer* args, UINT offset, UINT maxCount,
    ID3D11Buffer* count = nullptr, UINT countOffset = 0)
{
    xrvk::DrawInstancedIndirectCount(context, args, offset, maxCount, count, countOffset);
}

inline bool DispatchMesh(ID3D11DeviceContext* context, UINT x, UINT y, UINT z)
{
    return xrvk::DispatchMesh(context, x, y, z);
}

// `base` is a D3D12_SHADING_RATE value, `combiner` how the rate image (null = none) combines with it.
inline void SetShadingRate(ID3D11DeviceContext* context, unsigned base, unsigned combiner, ID3D11Resource* image)
{
    xrvk::SetShadingRate(context, base, image ? combiner : CombinerPassthrough, image);
}

inline void UavBarrier(ID3D11DeviceContext* context, ID3D11Resource* resource = nullptr)
{
    xrvk::UavBarrier(context, resource);
}

inline bool QueryVideoMemory(ID3D11Device* device, UINT64& budget, UINT64& usage)
{
    return xrvk::QueryVideoMemory(device, budget, usage);
}

// The reflection of an engine shader object (DXBC, DXIL or the Vulkan container's DXIL twin).
inline HRESULT Reflect(const void* bytecode, size_t size, REFIID riid, void** reflection)
{
    xrvk::ShaderContainerView view;
    if (xrvk::ParseShaderContainer(bytecode, size, view) && view.dxil)
        return xrd3d12::Reflect(view.dxil, view.dxilSize, riid, reflection);
    return xrd3d12::Reflect(bytecode, size, riid, reflection);
}

// The DXIL (or DXBC) inside an engine shader object: the input signature and disassembly read it.
inline void ShaderBytecode(const void*& bytecode, size_t& size)
{
    xrvk::ShaderContainerView view;
    if (xrvk::ParseShaderContainer(bytecode, size, view) && view.dxil)
    {
        bytecode = view.dxil;
        size = view.dxilSize;
    }
}
} // namespace xrnative
