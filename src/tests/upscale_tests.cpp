// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The upscalers under test on a device of this machine without a window: a still picture known to the last pixel is
// rendered small and jittered, and what comes out is compared with the picture at the size of the display.
#include "Layers/Vulkan/Render/stdafx.h"

#include "Layers/Vulkan/Core/gvk_simd.h"
#include "Layers/Vulkan/Deferred/da_upscaler.h"
#include "Layers/Vulkan/Image/gvk_pixels.h"

#include "check.h"
#include "render_device.h"

#include <array>
#include <cmath>
#include <vector>

using namespace xray::render;

namespace
{
constexpr u32 display_width = 384, display_height = 216;

struct Pixel
{
    float r, g, b;
};
using Halves = std::array<gvk::simd::Half, 4>;

// The picture at a point of the display, in its pixels: slopes, a round edge, slanted stripes three pixels wide.
Pixel picture(const float x, const float y)
{
    const float slope = 0.15f + 0.3f * x / display_width;
    if (std::hypot(x - 110.f, y - 100.f) < 60.f)
        return { 0.8f, slope, 0.1f };
    if (x > 200.f && std::fmod(x * 0.9f + y * 0.43f, 6.f) < 3.f)
        return { 0.05f, 0.1f, 0.6f };
    return { slope, 0.4f * y / display_height + 0.1f, 0.3f };
}

// What a renderer without anti-aliasing puts into a picture of this size whose projection carries the offset.
std::vector<Halves> rendered(const u32 width, const u32 height, const float jitter_x, const float jitter_y)
{
    std::vector<Halves> halves;
    halves.reserve(size_t(width) * height);
    for (u32 y = 0; y < height; ++y)
    {
        for (u32 x = 0; x < width; ++x)
        {
            const Pixel p = picture((float(x) + 0.5f - jitter_x) * display_width / float(width),
                (float(y) + 0.5f - jitter_y) * display_height / float(height));
            using gvk::simd::FloatToHalf;
            halves.push_back({ FloatToHalf(p.r), FloatToHalf(p.g), FloatToHalf(p.b), FloatToHalf(1.f) });
        }
    }
    return halves;
}

float halton(u32 index, const u32 base)
{
    float result = 0.f, fraction = 1.f;
    for (; index; index /= base)
    {
        fraction /= float(base);
        result += fraction * float(index % base);
    }
    return result;
}

struct Texture
{
    gvk::Texture2D* texture = nullptr;

    Texture(const u32 width, const u32 height, const gvk::Format format, const u32 bind, const gvk::Usage usage = gvk::USAGE_DEFAULT)
    {
        gvk::Texture2DDesc desc{};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = desc.ArraySize = 1;
        desc.Format = format;
        desc.SampleDesc.Count = 1;
        desc.Usage = usage;
        desc.BindFlags = bind;
        desc.CPUAccessFlags = usage == gvk::USAGE_STAGING ? gvk::CPU_ACCESS_READ : 0;
        CHECK(gvk::Succeeded(HW.pDevice->CreateTexture2D(&desc, nullptr, &texture)), "%ux%u", width, height);
    }
    ~Texture() { _RELEASE(texture); }
    Texture(const Texture&) = delete;
    Texture& operator=(const Texture&) = delete;
};

// The mean square of the distance to the picture, without the border a history cannot fill.
struct Error
{
    double sum = 0;
    u32 count = 0;

    void add(const Pixel& p, const u32 x, const u32 y)
    {
        // The true picture has every pixel covered, not sampled once.
        Pixel is{};
        for (u32 s = 0; s < 16; ++s)
        {
            const Pixel at = picture(float(x) + (float(s % 4) + 0.5f) / 4.f, float(y) + (float(s / 4) + 0.5f) / 4.f);
            is = { is.r + at.r / 16.f, is.g + at.g / 16.f, is.b + at.b / 16.f };
        }
        for (const float d : { p.r - is.r, p.g - is.g, p.b - is.b })
            sum += double(d) * d;
        count += 3;
    }
    double psnr() const { return -10. * std::log10(sum / count); }
};

Pixel unpacked(const Halves& half)
{
    using gvk::image::detail::half_to_float;
    return { half_to_float(half[0]), half_to_float(half[1]), half_to_float(half[2]) };
}

// The quality of one upscaler over the still picture, in decibels; the same of the small picture stretched.
void upscale_still_picture(double& upscaled, double& stretched)
{
    IUpscaler* upscaler = da_upscaler_current();
    const u32 width = Device.dwRenderWidth, height = Device.dwRenderHeight;
    if (!upscaler->Init(display_width, display_height, 4))
        return tests::fail(__FILE__, __LINE__, "Init");

    const Texture color(width, height, gvk::FORMAT_R16G16B16A16_FLOAT, gvk::BIND_SHADER_RESOURCE | gvk::BIND_RENDER_TARGET);
    const Texture depth(width, height, gvk::FORMAT_R24G8_TYPELESS, gvk::BIND_SHADER_RESOURCE | gvk::BIND_DEPTH_STENCIL);
    const Texture velocity(width, height, gvk::FORMAT_R16G16_FLOAT, gvk::BIND_SHADER_RESOURCE | gvk::BIND_RENDER_TARGET);
    const Texture output(display_width, display_height, gvk::FORMAT_R16G16B16A16_FLOAT,
        gvk::BIND_SHADER_RESOURCE | gvk::BIND_RENDER_TARGET | gvk::BIND_UNORDERED_ACCESS);
    const Texture staging(display_width, display_height, gvk::FORMAT_R16G16B16A16_FLOAT, 0, gvk::USAGE_STAGING);
    gvk::Context* context = HW.get_context(CHW::IMM_CTX_ID);

    gvk::DepthStencilViewDesc depth_view{};
    depth_view.Format = gvk::FORMAT_D24_UNORM_S8_UINT;
    depth_view.ViewDimension = gvk::DSV_DIMENSION_TEXTURE2D;
    gvk::DepthStencilView* depth_target = nullptr;
    gvk::RenderTargetView* velocity_target = nullptr;
    CHECK(gvk::Succeeded(HW.pDevice->CreateDepthStencilView(depth.texture, &depth_view, &depth_target)));
    CHECK(gvk::Succeeded(HW.pDevice->CreateRenderTargetView(velocity.texture, nullptr, &velocity_target)));
    constexpr float still[4] = {};
    context->ClearView(depth_target, gvk::CLEAR_DEPTH, 0.9f, 0);
    context->ClearView(velocity_target, still);

    std::vector<Halves> small;
    for (u32 frame = 0; frame < 48; ++frame)
    {
        UpscaleFrame f;
        f.color = color.texture;
        f.depth = depth.texture;
        f.velocity = velocity.texture;
        f.output = output.texture;
        f.renderW = width;
        f.renderH = height;
        f.displayW = display_width;
        f.displayH = display_height;
        f.jitterX = halton(frame % 32 + 1, 2) - 0.5f;
        f.jitterY = halton(frame % 32 + 1, 3) - 0.5f;
        f.frameTimeMs = 16.f;
        f.nearZ = 0.2f;
        f.farZ = 300.f;
        f.fovY = 1.f;
        f.reset = !frame;

        small = rendered(width, height, f.jitterX, f.jitterY);
        context->UpdateSubresource(color.texture, 0, nullptr, small.data(), width * sizeof(Halves), 0);
        if (!upscaler->Dispatch(f))
            return tests::fail(__FILE__, __LINE__, "Dispatch", "frame %u", frame);
        gvk::Flush(context, true);
    }
    _RELEASE(depth_target);
    _RELEASE(velocity_target);

    context->CopyResource(staging.texture, output.texture);
    gvk::MappedSubresource map{};
    CHECK(gvk::Succeeded(context->Map(staging.texture, 0, gvk::MAP_READ, 0, &map)));
    if (!map.pData)
        return;
    Error error, stretch;
    small = rendered(width, height, 0.f, 0.f);
    for (u32 y = 8; y < display_height - 8; ++y)
    {
        const auto* row = reinterpret_cast<const Halves*>(static_cast<const u8*>(map.pData) + size_t(y) * map.RowPitch);
        for (u32 x = 8; x < display_width - 8; ++x)
        {
            error.add(unpacked(row[x]), x, y);

            const float sx = (float(x) + 0.5f) * float(width) / display_width - 0.5f;
            const float sy = (float(y) + 0.5f) * float(height) / display_height - 0.5f;
            const u32 left = u32(sx), top = u32(sy);
            const float fx = sx - float(left), fy = sy - float(top);
            Pixel p{};
            for (u32 corner = 0; corner < 4; ++corner)
            {
                const Pixel c = unpacked(small[size_t(top + corner / 2) * width + left + corner % 2]);
                const float weight = (corner % 2 ? fx : 1.f - fx) * (corner / 2 ? fy : 1.f - fy);
                p = { p.r + c.r * weight, p.g + c.g * weight, p.b + c.b * weight };
            }
            stretch.add(p, x, y);
        }
    }
    context->Unmap(staging.texture, 0);
    upscaled = error.psnr();
    stretched = stretch.psnr();
}
} // namespace

TEST(upscale, fsr_restores_a_still_picture)
{
    const tests::RenderDevice device;
    if (!HW.pDevice)
        return tests::skip("no adapter here runs the renderer");
    if (da_upscaler_support(UpscalerKind::FSR) != 1)
        return tests::skip("AMD FSR does not lie beside this program");

    Device.dwWidth = display_width;
    Device.dwHeight = display_height;
    ps_r__fsr = 4; // Performance: half of each side
    da_update_render_size();
    CHECK(Device.dwRenderWidth == display_width / 2 && Device.dwRenderHeight == display_height / 2, "%ux%u",
        Device.dwRenderWidth, Device.dwRenderHeight);
    if (!da_upscaler_current())
        return tests::fail(__FILE__, __LINE__, "da_upscaler_current()");

    double upscaled = 0, stretched = 0;
    upscale_still_picture(upscaled, stretched);
    printf("    %s: %.1f dB, stretched %.1f dB\n", da_upscaler_current()->Name(), upscaled, stretched);
    CHECK(upscaled > stretched + 3., "%.2f dB against %.2f dB", upscaled, stretched);
    da_upscaler_destroy();
}
