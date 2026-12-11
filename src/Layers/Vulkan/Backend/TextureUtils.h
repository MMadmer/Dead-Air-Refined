#pragma once

namespace xray::render::RENDER_NAMESPACE
{
// hack for dx9... That's it. I don't know if there's already DS64 format.
// If true, then replace with another 4 chars
constexpr auto FMT_D32S8X24 = static_cast<gvk::LegacyFormat>(gvk::FourCC('D', 'S', '6', '4'));
// Two 32-bit unsigned words a texel (the traced lamps' visibility, two bits a lamp).
constexpr auto FMT_G32R32UI = static_cast<gvk::LegacyFormat>(gvk::FourCC('G', 'R', '3', '2'));

namespace TextureUtils
{
gvk::Format ConvertTextureFormat(gvk::LegacyFormat dx9FMT);
gvk::LegacyFormat ConvertTextureFormat(gvk::Format dx11FMT);
} // namespace TextureUtils
} // namespace xray::render::RENDER_NAMESPACE
