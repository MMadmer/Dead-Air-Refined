// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The object interfaces of the core: each with the methods the renderer calls.
// Written by tools/vulkan_native/gen_gvk.py; signatures and orders are the Windows SDK's.
#pragma once

#include "gvk_vertex.h"

namespace gvk
{
class DeviceChild;
class Resource;
class Buffer;
class Texture1D;
class Texture2D;
class Texture3D;
class View;
class ShaderResourceView;
class RenderTargetView;
class DepthStencilView;
class UnorderedAccessView;
class BlendState;
class DepthStencilState;
class RasterizerState;
class SamplerState;
class InputLayout;
class VertexShader;
class HullShader;
class DomainShader;
class GeometryShader;
class PixelShader;
class ComputeShader;
class Asynchronous;
class Query;
class CommandList;
class UserDefinedAnnotation;
class Context;
class Device;
class SwapChain;
class ClassLinkage;
class ClassInstance;
class Output;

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

// The root of the core's objects: a count of references kept in the object; the last Release destroys it.
class Object
{
public:
    virtual ULONG AddRef() = 0;
    virtual ULONG Release() = 0;

protected:
    ~Object() = default;
};

class DeviceChild : public Object
{
public:
    // The object's name in debugging tools (a copy is kept).
    virtual void SetDebugName(const char* name) = 0;

protected:
    ~DeviceChild() = default;
};

class Resource : public DeviceChild
{
public:
    virtual void GetType(gvk::ResourceDimension* pResourceDimension) = 0;
    // The texture this resource is, or null (no reference is added).
    virtual Texture2D* AsTexture2D() = 0;

protected:
    ~Resource() = default;
};

class Buffer : public Resource
{
public:
    virtual void GetDesc(gvk::BufferDesc* pDesc) = 0;

protected:
    ~Buffer() = default;
};

class Texture1D : public Resource
{
public:
    virtual void GetDesc(gvk::Texture1DDesc* pDesc) = 0;

protected:
    ~Texture1D() = default;
};

class Texture2D : public Resource
{
public:
    virtual void GetDesc(gvk::Texture2DDesc* pDesc) = 0;

protected:
    ~Texture2D() = default;
};

class Texture3D : public Resource
{
public:
    virtual void GetDesc(gvk::Texture3DDesc* pDesc) = 0;

protected:
    ~Texture3D() = default;
};

class View : public DeviceChild
{
public:
    virtual void GetResource(gvk::Resource** ppResource) = 0;

protected:
    ~View() = default;
};

class ShaderResourceView : public View
{
public:
    virtual void GetDesc(gvk::ShaderResourceViewDesc* pDesc) = 0;

protected:
    ~ShaderResourceView() = default;
};

class RenderTargetView : public View
{
public:
    virtual void GetDesc(gvk::RenderTargetViewDesc* pDesc) = 0;

protected:
    ~RenderTargetView() = default;
};

class DepthStencilView : public View
{
public:
    virtual void GetDesc(gvk::DepthStencilViewDesc* pDesc) = 0;

protected:
    ~DepthStencilView() = default;
};

class UnorderedAccessView : public View
{
public:
    virtual void GetDesc(gvk::UnorderedAccessViewDesc* pDesc) = 0;

protected:
    ~UnorderedAccessView() = default;
};

class BlendState : public DeviceChild
{
public:
    virtual void GetDesc(gvk::BlendDesc* pDesc) = 0;

protected:
    ~BlendState() = default;
};

class DepthStencilState : public DeviceChild
{
public:
    virtual void GetDesc(gvk::DepthStencilDesc* pDesc) = 0;

protected:
    ~DepthStencilState() = default;
};

class RasterizerState : public DeviceChild
{
public:
    virtual void GetDesc(gvk::RasterizerDesc* pDesc) = 0;

protected:
    ~RasterizerState() = default;
};

class SamplerState : public DeviceChild
{
public:
    virtual void GetDesc(gvk::SamplerDesc* pDesc) = 0;

protected:
    ~SamplerState() = default;
};

class InputLayout : public DeviceChild
{
public:

protected:
    ~InputLayout() = default;
};

class VertexShader : public DeviceChild
{
public:

protected:
    ~VertexShader() = default;
};

class HullShader : public DeviceChild
{
public:

protected:
    ~HullShader() = default;
};

class DomainShader : public DeviceChild
{
public:

protected:
    ~DomainShader() = default;
};

class GeometryShader : public DeviceChild
{
public:

protected:
    ~GeometryShader() = default;
};

class PixelShader : public DeviceChild
{
public:

protected:
    ~PixelShader() = default;
};

class ComputeShader : public DeviceChild
{
public:

protected:
    ~ComputeShader() = default;
};

class Asynchronous : public DeviceChild
{
public:

protected:
    ~Asynchronous() = default;
};

class Query : public Asynchronous
{
public:
    virtual void GetDesc(gvk::QueryDesc* pDesc) = 0;

protected:
    ~Query() = default;
};

class CommandList : public DeviceChild
{
public:

protected:
    ~CommandList() = default;
};

class UserDefinedAnnotation
{
public:
    // The engine's scopes on the card, one inside another: labels for capture tools, the lines of -vkstats and the
    // passes the account of a hanging card names. A name lives as long as the program.
    virtual void BeginEvent(const char* name) = 0;
    virtual void EndEvent() = 0;

protected:
    ~UserDefinedAnnotation() = default;
};

class Context : public DeviceChild
{
public:
    virtual void VSSetConstantBuffers(UINT StartSlot, UINT NumBuffers, gvk::Buffer* const* ppConstantBuffers) = 0;
    virtual void PSSetShaderResources(UINT StartSlot, UINT NumViews, gvk::ShaderResourceView* const* ppShaderResourceViews) = 0;
    virtual void PSSetShader(gvk::PixelShader* pPixelShader, gvk::ClassInstance* const* ppClassInstances, UINT NumClassInstances) = 0;
    virtual void PSSetSamplers(UINT StartSlot, UINT NumSamplers, gvk::SamplerState* const* ppSamplers) = 0;
    virtual void VSSetShader(gvk::VertexShader* pVertexShader, gvk::ClassInstance* const* ppClassInstances, UINT NumClassInstances) = 0;
    virtual void DrawIndexed(UINT IndexCount, UINT StartIndexLocation, INT BaseVertexLocation) = 0;
    virtual void Draw(UINT VertexCount, UINT StartVertexLocation) = 0;
    virtual HRESULT Map(gvk::Resource* pResource, UINT Subresource, gvk::Map MapType, UINT MapFlags, gvk::MappedSubresource* pMappedResource) = 0;
    virtual void Unmap(gvk::Resource* pResource, UINT Subresource) = 0;
    virtual void PSSetConstantBuffers(UINT StartSlot, UINT NumBuffers, gvk::Buffer* const* ppConstantBuffers) = 0;
    virtual void IASetInputLayout(gvk::InputLayout* pInputLayout) = 0;
    virtual void IASetVertexBuffers(UINT StartSlot, UINT NumBuffers, gvk::Buffer* const* ppVertexBuffers, const UINT* pStrides, const UINT* pOffsets) = 0;
    virtual void IASetIndexBuffer(gvk::Buffer* pIndexBuffer, gvk::Format Format, UINT Offset) = 0;
    virtual void DrawIndexedInstanced(UINT IndexCountPerInstance, UINT InstanceCount, UINT StartIndexLocation, INT BaseVertexLocation, UINT StartInstanceLocation) = 0;
    virtual void GSSetConstantBuffers(UINT StartSlot, UINT NumBuffers, gvk::Buffer* const* ppConstantBuffers) = 0;
    virtual void GSSetShader(gvk::GeometryShader* pShader, gvk::ClassInstance* const* ppClassInstances, UINT NumClassInstances) = 0;
    virtual void IASetPrimitiveTopology(gvk::PrimitiveTopology Topology) = 0;
    virtual void VSSetShaderResources(UINT StartSlot, UINT NumViews, gvk::ShaderResourceView* const* ppShaderResourceViews) = 0;
    virtual void VSSetSamplers(UINT StartSlot, UINT NumSamplers, gvk::SamplerState* const* ppSamplers) = 0;
    virtual void Begin(gvk::Asynchronous* pAsync) = 0;
    virtual void End(gvk::Asynchronous* pAsync) = 0;
    virtual HRESULT GetData(gvk::Asynchronous* pAsync, void* pData, UINT DataSize, UINT GetDataFlags) = 0;
    virtual void GSSetShaderResources(UINT StartSlot, UINT NumViews, gvk::ShaderResourceView* const* ppShaderResourceViews) = 0;
    virtual void GSSetSamplers(UINT StartSlot, UINT NumSamplers, gvk::SamplerState* const* ppSamplers) = 0;
    // Ends the open pass and makes `desc` the attachments of the draws that follow.
    virtual void BeginPass(const gvk::PassDesc& desc) = 0;
    // Ends the open pass: its clears are carried out and its attachments unbound, so they can be read.
    virtual void EndPass() = 0;
    virtual void OMSetBlendState(gvk::BlendState* pBlendState, const FLOAT BlendFactor[4], UINT SampleMask) = 0;
    virtual void OMSetDepthStencilState(gvk::DepthStencilState* pDepthStencilState, UINT StencilRef) = 0;
    virtual void Dispatch(UINT ThreadGroupCountX, UINT ThreadGroupCountY, UINT ThreadGroupCountZ) = 0;
    virtual void DispatchIndirect(gvk::Buffer* pBufferForArgs, UINT AlignedByteOffsetForArgs) = 0;
    virtual void RSSetState(gvk::RasterizerState* pRasterizerState) = 0;
    virtual void RSSetViewports(UINT NumViewports, const gvk::Viewport* pViewports) = 0;
    virtual void RSSetScissorRects(UINT NumRects, const gvk::Rect* pRects) = 0;
    virtual void CopySubresourceRegion(gvk::Resource* pDstResource, UINT DstSubresource, UINT DstX, UINT DstY, UINT DstZ, gvk::Resource* pSrcResource, UINT SrcSubresource, const gvk::Box* pSrcBox) = 0;
    virtual void CopyResource(gvk::Resource* pDstResource, gvk::Resource* pSrcResource) = 0;
    virtual void UpdateSubresource(gvk::Resource* pDstResource, UINT DstSubresource, const gvk::Box* pDstBox, const void* pSrcData, UINT SrcRowPitch, UINT SrcDepthPitch) = 0;
    // Clears a view at once; a view that is an attachment of the open pass is cleared in its pass.
    virtual void ClearView(gvk::RenderTargetView* pRenderTargetView, const FLOAT ColorRGBA[4]) = 0;
    virtual void ClearUnorderedAccessViewUint(gvk::UnorderedAccessView* pUnorderedAccessView, const UINT Values[4]) = 0;
    virtual void ClearUnorderedAccessViewFloat(gvk::UnorderedAccessView* pUnorderedAccessView, const FLOAT Values[4]) = 0;
    virtual void ClearView(gvk::DepthStencilView* pDepthStencilView, UINT ClearFlags, FLOAT Depth, UINT8 Stencil) = 0;
    virtual void ResolveSubresource(gvk::Resource* pDstResource, UINT DstSubresource, gvk::Resource* pSrcResource, UINT SrcSubresource, gvk::Format Format) = 0;
    virtual void ExecuteCommandList(gvk::CommandList* pCommandList, BOOL RestoreContextState) = 0;
    virtual void HSSetShaderResources(UINT StartSlot, UINT NumViews, gvk::ShaderResourceView* const* ppShaderResourceViews) = 0;
    virtual void HSSetShader(gvk::HullShader* pHullShader, gvk::ClassInstance* const* ppClassInstances, UINT NumClassInstances) = 0;
    virtual void HSSetSamplers(UINT StartSlot, UINT NumSamplers, gvk::SamplerState* const* ppSamplers) = 0;
    virtual void HSSetConstantBuffers(UINT StartSlot, UINT NumBuffers, gvk::Buffer* const* ppConstantBuffers) = 0;
    virtual void DSSetShaderResources(UINT StartSlot, UINT NumViews, gvk::ShaderResourceView* const* ppShaderResourceViews) = 0;
    virtual void DSSetShader(gvk::DomainShader* pDomainShader, gvk::ClassInstance* const* ppClassInstances, UINT NumClassInstances) = 0;
    virtual void DSSetSamplers(UINT StartSlot, UINT NumSamplers, gvk::SamplerState* const* ppSamplers) = 0;
    virtual void DSSetConstantBuffers(UINT StartSlot, UINT NumBuffers, gvk::Buffer* const* ppConstantBuffers) = 0;
    virtual void CSSetShaderResources(UINT StartSlot, UINT NumViews, gvk::ShaderResourceView* const* ppShaderResourceViews) = 0;
    virtual void CSSetUnorderedAccessViews(UINT StartSlot, UINT NumUAVs, gvk::UnorderedAccessView* const* ppUnorderedAccessViews, const UINT* pUAVInitialCounts) = 0;
    virtual void CSSetShader(gvk::ComputeShader* pComputeShader, gvk::ClassInstance* const* ppClassInstances, UINT NumClassInstances) = 0;
    virtual void CSSetSamplers(UINT StartSlot, UINT NumSamplers, gvk::SamplerState* const* ppSamplers) = 0;
    virtual void CSSetConstantBuffers(UINT StartSlot, UINT NumBuffers, gvk::Buffer* const* ppConstantBuffers) = 0;
    virtual void VSGetConstantBuffers(UINT StartSlot, UINT NumBuffers, gvk::Buffer** ppConstantBuffers) = 0;
    virtual void PSGetShaderResources(UINT StartSlot, UINT NumViews, gvk::ShaderResourceView** ppShaderResourceViews) = 0;
    virtual void PSGetShader(gvk::PixelShader** ppPixelShader, gvk::ClassInstance** ppClassInstances, UINT* pNumClassInstances) = 0;
    virtual void PSGetSamplers(UINT StartSlot, UINT NumSamplers, gvk::SamplerState** ppSamplers) = 0;
    virtual void VSGetShader(gvk::VertexShader** ppVertexShader, gvk::ClassInstance** ppClassInstances, UINT* pNumClassInstances) = 0;
    virtual void IAGetInputLayout(gvk::InputLayout** ppInputLayout) = 0;
    virtual void IAGetVertexBuffers(UINT StartSlot, UINT NumBuffers, gvk::Buffer** ppVertexBuffers, UINT* pStrides, UINT* pOffsets) = 0;
    virtual void IAGetIndexBuffer(gvk::Buffer** pIndexBuffer, gvk::Format* Format, UINT* Offset) = 0;
    virtual void GSGetShader(gvk::GeometryShader** ppGeometryShader, gvk::ClassInstance** ppClassInstances, UINT* pNumClassInstances) = 0;
    virtual void IAGetPrimitiveTopology(gvk::PrimitiveTopology* pTopology) = 0;
    virtual void OMGetBlendState(gvk::BlendState** ppBlendState, FLOAT BlendFactor[4], UINT* pSampleMask) = 0;
    virtual void OMGetDepthStencilState(gvk::DepthStencilState** ppDepthStencilState, UINT* pStencilRef) = 0;
    virtual void RSGetState(gvk::RasterizerState** ppRasterizerState) = 0;
    virtual void RSGetViewports(UINT* pNumViewports, gvk::Viewport* pViewports) = 0;
    virtual void RSGetScissorRects(UINT* pNumRects, gvk::Rect* pRects) = 0;
    virtual void HSGetShader(gvk::HullShader** ppHullShader, gvk::ClassInstance** ppClassInstances, UINT* pNumClassInstances) = 0;
    virtual void DSGetShader(gvk::DomainShader** ppDomainShader, gvk::ClassInstance** ppClassInstances, UINT* pNumClassInstances) = 0;
    virtual void ClearState() = 0;
    virtual void Flush() = 0;
    virtual gvk::DeviceContextType GetType() = 0;
    virtual HRESULT FinishCommandList(BOOL RestoreDeferredContextState, gvk::CommandList** ppCommandList) = 0;
    // The context's debug events (no reference is added; null when the context has none).
    virtual UserDefinedAnnotation* Annotation() = 0;

protected:
    ~Context() = default;
};

class Device : public Object
{
public:
    virtual HRESULT CreateBuffer(const gvk::BufferDesc* pDesc, const gvk::SubresourceData* pInitialData, gvk::Buffer** ppBuffer) = 0;
    virtual HRESULT CreateTexture1D(const gvk::Texture1DDesc* pDesc, const gvk::SubresourceData* pInitialData, gvk::Texture1D** ppTexture1D) = 0;
    virtual HRESULT CreateTexture2D(const gvk::Texture2DDesc* pDesc, const gvk::SubresourceData* pInitialData, gvk::Texture2D** ppTexture2D) = 0;
    virtual HRESULT CreateTexture3D(const gvk::Texture3DDesc* pDesc, const gvk::SubresourceData* pInitialData, gvk::Texture3D** ppTexture3D) = 0;
    virtual HRESULT CreateShaderResourceView(gvk::Resource* pResource, const gvk::ShaderResourceViewDesc* pDesc, gvk::ShaderResourceView** ppSRView) = 0;
    virtual HRESULT CreateUnorderedAccessView(gvk::Resource* pResource, const gvk::UnorderedAccessViewDesc* pDesc, gvk::UnorderedAccessView** ppUAView) = 0;
    virtual HRESULT CreateRenderTargetView(gvk::Resource* pResource, const gvk::RenderTargetViewDesc* pDesc, gvk::RenderTargetView** ppRTView) = 0;
    virtual HRESULT CreateDepthStencilView(gvk::Resource* pResource, const gvk::DepthStencilViewDesc* pDesc, gvk::DepthStencilView** ppDepthStencilView) = 0;
    virtual HRESULT CreateInputLayout(const gvk::InputElementDesc* pInputElementDescs, UINT NumElements, const void* pShaderBytecodeWithInputSignature, SIZE_T BytecodeLength, gvk::InputLayout** ppInputLayout) = 0;
    virtual HRESULT CreateVertexShader(const void* pShaderBytecode, SIZE_T BytecodeLength, gvk::ClassLinkage* pClassLinkage, gvk::VertexShader** ppVertexShader) = 0;
    virtual HRESULT CreateGeometryShader(const void* pShaderBytecode, SIZE_T BytecodeLength, gvk::ClassLinkage* pClassLinkage, gvk::GeometryShader** ppGeometryShader) = 0;
    virtual HRESULT CreatePixelShader(const void* pShaderBytecode, SIZE_T BytecodeLength, gvk::ClassLinkage* pClassLinkage, gvk::PixelShader** ppPixelShader) = 0;
    virtual HRESULT CreateHullShader(const void* pShaderBytecode, SIZE_T BytecodeLength, gvk::ClassLinkage* pClassLinkage, gvk::HullShader** ppHullShader) = 0;
    virtual HRESULT CreateDomainShader(const void* pShaderBytecode, SIZE_T BytecodeLength, gvk::ClassLinkage* pClassLinkage, gvk::DomainShader** ppDomainShader) = 0;
    virtual HRESULT CreateComputeShader(const void* pShaderBytecode, SIZE_T BytecodeLength, gvk::ClassLinkage* pClassLinkage, gvk::ComputeShader** ppComputeShader) = 0;
    virtual HRESULT CreateBlendState(const gvk::BlendDesc* pBlendStateDesc, gvk::BlendState** ppBlendState) = 0;
    virtual HRESULT CreateDepthStencilState(const gvk::DepthStencilDesc* pDepthStencilDesc, gvk::DepthStencilState** ppDepthStencilState) = 0;
    virtual HRESULT CreateRasterizerState(const gvk::RasterizerDesc* pRasterizerDesc, gvk::RasterizerState** ppRasterizerState) = 0;
    virtual HRESULT CreateSamplerState(const gvk::SamplerDesc* pSamplerDesc, gvk::SamplerState** ppSamplerState) = 0;
    virtual HRESULT CreateQuery(const gvk::QueryDesc* pQueryDesc, gvk::Query** ppQuery) = 0;
    virtual HRESULT CreateDeferredContext(UINT ContextFlags, gvk::Context** ppDeferredContext) = 0;
    virtual HRESULT CheckFormatSupport(gvk::Format Format, UINT* pFormatSupport) = 0;
    virtual HRESULT CheckFeatureSupport(gvk::Feature Feature, void* pFeatureSupportData, UINT FeatureSupportDataSize) = 0;
    virtual HRESULT GetDeviceRemovedReason() = 0;

protected:
    ~Device() = default;
};

class SwapChain : public Object
{
public:
    virtual HRESULT Present(UINT SyncInterval, UINT Flags) = 0;
    virtual HRESULT GetDesc(gvk::SwapChainDesc* pDesc) = 0;
    virtual HRESULT ResizeBuffers(UINT BufferCount, UINT Width, UINT Height, gvk::Format NewFormat, UINT SwapChainFlags) = 0;
    virtual HRESULT ResizeTarget(const gvk::ModeDesc* pNewTargetParameters) = 0;
    virtual HRESULT GetDesc1(gvk::SwapChainDesc1* pDesc) = 0;
    // A buffer of the chain (0: the current back buffer), with a reference added.
    virtual HRESULT GetBuffer(UINT Buffer, gvk::Texture2D** ppSurface) = 0;

protected:
    ~SwapChain() = default;
};

} // namespace gvk
