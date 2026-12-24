// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the renderer tells the core beyond the SDK's descriptions: a pass, a program, a range of a draw. Written by hand;
// gvk.h, which includes it, is written by tools/vulkan_native/gen_gvk.py.
#pragma once

#include "gvk_constants.h"
#include "gvk_types.h"

namespace gvk
{
class Resource;
class RenderTargetView;
class DepthStencilView;
class VertexShader;
class PixelShader;
class GeometryShader;
class HullShader;
class DomainShader;

// A pass said outright (Context::BeginPass): its attachments, what each holds when the pass begins and whether
// its contents are kept when the pass ends. Load operations and clear values apply when the pass first begins.
enum class LoadOp : UINT8
{
    Load,
    Clear,
    Discard,
};

enum class StoreOp : UINT8
{
    Store,
    Discard,
};

struct PassColor
{
    gvk::RenderTargetView* view = nullptr;
    LoadOp load = LoadOp::Load;
    StoreOp store = StoreOp::Store;
    FLOAT clear[4]{};
};

struct PassDepth
{
    gvk::DepthStencilView* view = nullptr;
    LoadOp depthLoad = LoadOp::Load;
    LoadOp stencilLoad = LoadOp::Load;
    StoreOp depthStore = StoreOp::Store;
    StoreOp stencilStore = StoreOp::Store;
    FLOAT clearDepth = 0.f;
    UINT8 clearStencil = 0;
};

// The shading rate of the pass's draws: a gvk::ShadingRate base (0x0 1x1, 0x1 1x2, 0x4 2x1, 0x5 2x2, 0x6 2x4,
// 0x9 4x2, 0xA 4x4) and a rate image (R8_UINT, one texel per shading rate tile, the same values) combined with it
// by a gvk::ShadingRateCombiner (0 passthrough, 1 override, 2 min, 3 max, 4 sum). Image null: the base alone; all
// zero: none. A rate image made for targets of another size is not attached. Ignored without the feature.
struct PassRate
{
    gvk::Resource* image = nullptr;
    UINT base = 0;
    UINT combiner = 0;
};

struct PassDesc
{
    UINT colorCount = 0;
    PassColor color[SIMULTANEOUS_RENDER_TARGET_COUNT];
    PassDepth depth;
    PassRate rate;
};

// Triangles of the geometry that is bound (DrawIndexedRanges).
struct DrawRange
{
    UINT firstIndex = 0;
    UINT indexCount = 0;
    INT baseVertex = 0;
};

// The stages of a program made at once.
struct ProgramDesc
{
    gvk::VertexShader* vs = nullptr;
    gvk::PixelShader* ps = nullptr;
    gvk::GeometryShader* gs = nullptr;
    gvk::HullShader* hs = nullptr;
    gvk::DomainShader* ds = nullptr;
};
} // namespace gvk
