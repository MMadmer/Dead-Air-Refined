#pragma once

namespace xray::render::RENDER_NAMESPACE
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

//	State comparison (memcmp doesn't work due to padding bytes in structure)
bool operator==(const gvk::RasterizerDesc& desc1, const gvk::RasterizerDesc& desc2);
bool operator==(const gvk::DepthStencilDesc& desc1, const gvk::DepthStencilDesc& desc2);
bool operator==(const gvk::BlendDesc& desc1, const gvk::BlendDesc& desc2);
bool operator==(const gvk::SamplerDesc& desc1, const gvk::SamplerDesc& desc2);

//	Calculate hash values
u32 GetHash(const gvk::RasterizerDesc& desc);
u32 GetHash(const gvk::DepthStencilDesc& desc);
u32 GetHash(const gvk::BlendDesc& desc);
u32 GetHash(const gvk::SamplerDesc& desc);

//	Modify state to meet the automatic modifications of the pipeline
void ValidateState(gvk::RasterizerDesc& desc);
void ValidateState(gvk::DepthStencilDesc& desc);
void ValidateState(gvk::BlendDesc& desc);
void ValidateState(gvk::SamplerDesc& desc);
} // namespace StateUtils
} // namespace xray::render::RENDER_NAMESPACE
