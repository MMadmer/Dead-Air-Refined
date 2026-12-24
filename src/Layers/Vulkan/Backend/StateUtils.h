#pragma once

namespace xray::render
{
namespace StateUtils
{
gvk::FillMode ConvertFillMode(gvk::LegacyFillMode Mode);
gvk::CullMode ConvertCullMode(gvk::LegacyCull Mode);
gvk::ComparisonFunc ConvertCmpFunction(gvk::CmpFunc Func);
gvk::StencilOp ConvertStencilOp(gvk::LegacyStencilOp Op);
gvk::Blend ConvertBlendArg(gvk::LegacyBlend Arg);
gvk::BlendOp ConvertBlendOp(gvk::LegacyBlendOp Op);
gvk::TextureAddressMode ConvertTextureAddressMode(gvk::TextureAddress Mode);

//	Set description to default values
void ResetDescription(gvk::RasterizerDesc& desc);
void ResetDescription(gvk::DepthStencilDesc& desc);
void ResetDescription(gvk::BlendDesc& desc);
void ResetDescription(gvk::SamplerDesc& desc);

// The device's object for a description. The device keeps what it made until it goes, so the pointer is not counted.
gvk::RasterizerState* MakeState(gvk::RasterizerDesc desc);
gvk::DepthStencilState* MakeState(gvk::DepthStencilDesc desc);
gvk::BlendState* MakeState(gvk::BlendDesc desc);

//	Modify state to meet the automatic modifications of the pipeline
void ValidateState(gvk::DepthStencilDesc& desc);
void ValidateState(gvk::BlendDesc& desc);
void ValidateState(gvk::SamplerDesc& desc);
} // namespace StateUtils
} // namespace xray::render
