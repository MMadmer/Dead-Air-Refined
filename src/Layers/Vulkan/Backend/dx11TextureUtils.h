#pragma once

namespace xray::render::RENDER_NAMESPACE
{
// hack for dx9... That's it. I don't know if there's already DS64 format.
// If true, then replace with another 4 chars
constexpr auto FMT_D32S8X24 = static_cast<gvk::LegacyFormat>(gvk::FourCC('D', 'S', '6', '4'));

namespace dx11TextureUtils
{
gvk::Format ConvertTextureFormat(gvk::LegacyFormat dx9FMT);
gvk::LegacyFormat ConvertTextureFormat(gvk::Format dx11FMT);
} // namespace dx11TextureUtils
} // namespace xray::render::RENDER_NAMESPACE
