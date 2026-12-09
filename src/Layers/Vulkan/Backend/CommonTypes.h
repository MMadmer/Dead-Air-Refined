#pragma once

namespace xray::render::RENDER_NAMESPACE
{
class dx11State;













































#define DX11_ONLY(expr) expr

struct RenderViewport : gvk::Viewport
{
    using gvk::Viewport::Viewport;

    // Needed to suppress warnings
    template <typename TopLeftCoords, typename Dimensions>
    RenderViewport(TopLeftCoords x, TopLeftCoords y, Dimensions w, Dimensions h, float minZ, float maxZ)
        : gvk::Viewport{
            static_cast<float>(x), static_cast<float>(y),
            static_cast<float>(w), static_cast<float>(h),
            minZ, maxZ
        }
    {}
};

using VertexBufferHandle    = gvk::Buffer*;
using IndexBufferHandle     = gvk::Buffer*;
using ConstantBufferHandle  = gvk::Buffer*;
using HostBufferHandle      = void*;

using VertexElement         = gvk::VertexElement;
using InputElementDesc      = gvk::InputElementDesc;
} // namespace xray::render::RENDER_NAMESPACE
