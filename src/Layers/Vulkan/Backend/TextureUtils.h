#pragma once

namespace xray::render
{
// A depth-stencil format the legacy format enumeration lacks: 32-bit depth, 8-bit stencil.
constexpr auto FMT_D32S8X24 = static_cast<gvk::LegacyFormat>(gvk::FourCC('D', 'S', '6', '4'));
// Two 32-bit unsigned words a texel (the traced lamps' visibility, two bits a lamp).
constexpr auto FMT_G32R32UI = static_cast<gvk::LegacyFormat>(gvk::FourCC('G', 'R', '3', '2'));

namespace TextureUtils
{
gvk::Format ConvertTextureFormat(gvk::LegacyFormat legacy_fmt);
gvk::LegacyFormat ConvertTextureFormat(gvk::Format vk_fmt);
} // namespace TextureUtils
} // namespace xray::render
