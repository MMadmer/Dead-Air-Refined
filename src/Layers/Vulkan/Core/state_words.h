// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The description of a fixed state as a few words: descriptions with the same words are the same state.
#pragma once

#include "gvk_types.h"

#include <array>
#include <bit>
#include <cstdint>

namespace gvk
{
// A word a target, then the switches of them all.
inline std::array<std::uint32_t, 9> WordsOf(const BlendDesc& d)
{
    std::array<std::uint32_t, 9> words{};
    for (std::uint32_t i = 0; i < 8; ++i)
    {
        const RenderTargetBlendDesc& t = d.RenderTarget[i];
        words[i] = std::uint32_t(t.BlendEnable != 0) | std::uint32_t(t.SrcBlend) << 1 | std::uint32_t(t.DestBlend) << 6 |
            std::uint32_t(t.BlendOp) << 11 | std::uint32_t(t.SrcBlendAlpha) << 14 | std::uint32_t(t.DestBlendAlpha) << 19 |
            std::uint32_t(t.BlendOpAlpha) << 24 | (t.RenderTargetWriteMask & 0xFu) << 27;
    }
    words[8] = std::uint32_t(d.AlphaToCoverageEnable != 0) | std::uint32_t(d.IndependentBlendEnable != 0) << 1;
    return words;
}

inline std::array<std::uint32_t, 2> WordsOf(const DepthStencilDesc& d)
{
    const auto face = [](const DepthStencilOpDesc& f) {
        return std::uint32_t(f.StencilFailOp) | std::uint32_t(f.StencilDepthFailOp) << 4 |
            std::uint32_t(f.StencilPassOp) << 8 | std::uint32_t(f.StencilFunc) << 12;
    };
    return {std::uint32_t(d.DepthEnable != 0) | std::uint32_t(d.StencilEnable != 0) << 1 |
            std::uint32_t(d.DepthWriteMask) << 2 | std::uint32_t(d.DepthFunc) << 3 |
            std::uint32_t(d.StencilReadMask) << 8 | std::uint32_t(d.StencilWriteMask) << 16,
        face(d.FrontFace) | face(d.BackFace) << 16};
}

inline std::array<std::uint32_t, 4> WordsOf(const RasterizerDesc& d)
{
    return {std::uint32_t(d.FillMode) | std::uint32_t(d.CullMode) << 2 |
            std::uint32_t(d.FrontCounterClockwise != 0) << 4 | std::uint32_t(d.DepthClipEnable != 0) << 5 |
            std::uint32_t(d.ScissorEnable != 0) << 6 | std::uint32_t(d.MultisampleEnable != 0) << 7 |
            std::uint32_t(d.AntialiasedLineEnable != 0) << 8,
        std::uint32_t(d.DepthBias), std::bit_cast<std::uint32_t>(d.DepthBiasClamp),
        std::bit_cast<std::uint32_t>(d.SlopeScaledDepthBias)};
}

inline std::array<std::uint32_t, 13> WordsOf(const SamplerDesc& d)
{
    const auto bits = [](float value) { return std::bit_cast<std::uint32_t>(value); };
    return {std::uint32_t(d.Filter), std::uint32_t(d.AddressU), std::uint32_t(d.AddressV), std::uint32_t(d.AddressW),
        bits(d.MipLODBias), d.MaxAnisotropy, std::uint32_t(d.ComparisonFunc), bits(d.BorderColor[0]),
        bits(d.BorderColor[1]), bits(d.BorderColor[2]), bits(d.BorderColor[3]), bits(d.MinLOD), bits(d.MaxLOD)};
}
} // namespace gvk
