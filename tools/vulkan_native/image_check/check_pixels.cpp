// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Pixel services and writers of the library against DirectXTex and WIC: conversion, the box resize, the
// point mip chain, the scanline transform, BC1, PNG, JPEG, TGA.
#include "check.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include <wincodec.h>
#include <windows.h>

using namespace DirectX;
using gvk::image::Format;
using gvk::image::ImageView;
using gvk::image::JpegOptions;
using gvk::image::Result;
using gvk::image::compress_bc1;
using gvk::image::convert_image;
using gvk::image::format_name;
using gvk::image::generate_mips_point;
using gvk::image::resize_box;
using gvk::image::transform_scanlines;
using gvk::image::write_jpeg;
using gvk::image::write_png;
using gvk::image::write_tga;
using Mine = gvk::image::Image;

namespace check
{
namespace
{
ImageView view_of(const Image& image)
{
    return { to_gvk(image.format), static_cast<uint32_t>(image.width), static_cast<uint32_t>(image.height), image.rowPitch,
        image.pixels };
}

// How a format's storage is compared: bytes, 16-bit integers, or the ordered integers of a float.
enum class Unit { Bytes, U16, F16, F32 };

Unit unit_of(DXGI_FORMAT format)
{
    switch (format)
    {
    case DXGI_FORMAT_R16G16B16A16_FLOAT:
    case DXGI_FORMAT_R16_FLOAT: return Unit::F16;
    case DXGI_FORMAT_R32G32B32A32_FLOAT:
    case DXGI_FORMAT_R32_FLOAT: return Unit::F32;
    case DXGI_FORMAT_R16G16B16A16_UNORM:
    case DXGI_FORMAT_R16_UNORM:
    case DXGI_FORMAT_R16G16_UNORM: return Unit::U16;
    default: return Unit::Bytes;
    }
}

int64_t ordered(uint32_t bits, int width)
{
    const uint32_t sign = 1u << (width - 1);
    return (bits & sign) ? -int64_t(bits & (sign - 1)) : int64_t(bits);
}

// The largest difference in units of the last place between two pictures of one format.
int64_t max_ulp(DXGI_FORMAT format, const uint8_t* a, size_t a_pitch, const uint8_t* b, size_t b_pitch, uint32_t width,
    uint32_t height)
{
    const size_t row = size_t(width) * (BitsPerPixel(format) / 8);
    const Unit unit = unit_of(format);
    int64_t worst = 0;
    for (uint32_t y = 0; y < height; ++y)
    {
        const uint8_t* pa = a + size_t(y) * a_pitch;
        const uint8_t* pb = b + size_t(y) * b_pitch;
        if (unit == Unit::Bytes)
        {
            for (size_t i = 0; i < row; ++i)
                worst = std::max<int64_t>(worst, std::abs(int(pa[i]) - int(pb[i])));
        }
        else if (unit == Unit::U16 || unit == Unit::F16)
        {
            for (size_t i = 0; i + 1 < row; i += 2)
            {
                uint16_t va, vb;
                std::memcpy(&va, pa + i, 2);
                std::memcpy(&vb, pb + i, 2);
                worst = std::max<int64_t>(worst, unit == Unit::U16 ? std::abs(int(va) - int(vb))
                                                                    : std::abs(ordered(va, 16) - ordered(vb, 16)));
            }
        }
        else
        {
            for (size_t i = 0; i + 3 < row; i += 4)
            {
                uint32_t va, vb;
                std::memcpy(&va, pa + i, 4);
                std::memcpy(&vb, pb + i, 4);
                worst = std::max<int64_t>(worst, std::abs(ordered(va, 32) - ordered(vb, 32)));
            }
        }
    }
    return worst;
}

// A picture of random values in [low, high] (alpha in [0, 1]) in the given format, made by DirectXTex.
bool make_source(DXGI_FORMAT format, size_t width, size_t height, uint64_t seed, float low, float high, ScratchImage& out)
{
    ScratchImage base;
    if (FAILED(base.Initialize2D(DXGI_FORMAT_R32G32B32A32_FLOAT, width, height, 1, 1)))
        return false;
    Random random(seed);
    auto* px = reinterpret_cast<float*>(base.GetPixels());
    for (size_t i = 0; i < width * height; ++i)
    {
        for (int c = 0; c < 3; ++c)
            px[i * 4 + c] = low + (high - low) * random.unit();
        px[i * 4 + 3] = random.unit();
    }
    if (format == DXGI_FORMAT_R32G32B32A32_FLOAT)
    {
        out = std::move(base);
        return true;
    }
    return SUCCEEDED(Convert(*base.GetImage(0, 0, 0), format, TEX_FILTER_FORCE_NON_WIC, TEX_THRESHOLD_DEFAULT, out));
}

// A picture that looks like a picture: gradients, waves, a little noise and hard edges, R8G8B8A8.
ScratchImage natural_image(size_t width, size_t height, uint64_t seed, bool varying_alpha)
{
    ScratchImage out;
    out.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM, width, height, 1, 1);
    Random random(seed);
    uint8_t* px = out.GetPixels();
    for (size_t y = 0; y < height; ++y)
    {
        for (size_t x = 0; x < width; ++x, px += 4)
        {
            const float u = float(x) / float(width);
            const float v = float(y) / float(height);
            float r = 0.5f + 0.4f * std::sin(u * 9.f + v * 3.f);
            float g = 0.5f + 0.4f * std::sin(v * 7.f - u * 2.f);
            float b = u * 0.6f + v * 0.3f;
            if (x > width / 3 && x < width / 2 && y > height / 4 && y < height / 2)
                r = 1.f, g = 0.1f, b = 0.1f;
            const auto q = [&](float f) { return static_cast<uint8_t>(std::clamp(f * 255.f + (random.unit() - 0.5f) * 8.f, 0.f, 255.f)); };
            px[0] = q(r);
            px[1] = q(g);
            px[2] = q(b);
            px[3] = varying_alpha ? static_cast<uint8_t>(random.next()) : 255;
        }
    }
    return out;
}

ScratchImage in_format(const ScratchImage& source, DXGI_FORMAT format)
{
    ScratchImage out;
    if (source.GetMetadata().format == format)
        out.InitializeFromImage(*source.GetImage(0, 0, 0));
    else
        Convert(*source.GetImage(0, 0, 0), format, TEX_FILTER_FORCE_NON_WIC, TEX_THRESHOLD_DEFAULT, out);
    return out;
}

double psnr_rgb(const Image& a, const Image& b)
{
    double sum = 0;
    size_t count = 0;
    for (size_t y = 0; y < a.height; ++y)
    {
        for (size_t x = 0; x < a.width; ++x)
        {
            for (int c = 0; c < 3; ++c)
            {
                const double d = double(a.pixels[y * a.rowPitch + x * 4 + c]) - double(b.pixels[y * b.rowPitch + x * 4 + c]);
                sum += d * d;
                ++count;
            }
        }
    }
    const double mse = sum / double(count);
    return mse <= 0 ? 99.0 : 10.0 * std::log10(255.0 * 255.0 / mse);
}

std::string fmt(double value)
{
    char text[32];
    std::snprintf(text, sizeof(text), "%.2f", value);
    return text;
}

// ---------------------------------------------------------------------------------------------------------

void check_convert(Report& report)
{
    static const DXGI_FORMAT sources[] = {
        DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_B8G8R8X8_UNORM,
        DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, DXGI_FORMAT_R8_UNORM, DXGI_FORMAT_A8_UNORM, DXGI_FORMAT_R8G8_UNORM,
        DXGI_FORMAT_R16_UNORM, DXGI_FORMAT_R16G16_UNORM, DXGI_FORMAT_R16G16B16A16_UNORM, DXGI_FORMAT_R16_FLOAT,
        DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32G32B32A32_FLOAT,
        DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R11G11B10_FLOAT, DXGI_FORMAT_B5G6R5_UNORM,
        DXGI_FORMAT_B5G5R5A1_UNORM, DXGI_FORMAT_B4G4R4A4_UNORM, DXGI_FORMAT_R8G8B8A8_SNORM,
    };
    static const DXGI_FORMAT targets[] = {
        DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_B8G8R8A8_UNORM,
        DXGI_FORMAT_B8G8R8X8_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, DXGI_FORMAT_B8G8R8X8_UNORM_SRGB,
        DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R32G32B32A32_FLOAT, DXGI_FORMAT_R16G16B16A16_UNORM,
    };

    uint64_t seed = 100;
    for (const DXGI_FORMAT from : sources)
    {
        const bool wide = from == DXGI_FORMAT_R16G16B16A16_FLOAT || from == DXGI_FORMAT_R32G32B32A32_FLOAT
            || from == DXGI_FORMAT_R16_FLOAT || from == DXGI_FORMAT_R32_FLOAT || from == DXGI_FORMAT_R11G11B10_FLOAT;
        ScratchImage source;
        if (!make_source(from, 37, 19, ++seed, wide ? -0.4f : 0.f, wide ? 1.6f : 1.f, source))
        {
            report.note(std::string("convert: no source of ") + format_name(to_gvk(from)));
            continue;
        }
        const Image& image = *source.GetImage(0, 0, 0);
        for (const DXGI_FORMAT to : targets)
        {
            if (to == from)
                continue;
            const std::string pair = std::string(format_name(to_gvk(from))) + " -> " + format_name(to_gvk(to));
            ScratchImage exact;
            ScratchImage normal;
            const HRESULT hr_exact = Convert(image, to, TEX_FILTER_FORCE_NON_WIC, TEX_THRESHOLD_DEFAULT, exact);
            const HRESULT hr_normal = Convert(image, to, TEX_FILTER_DEFAULT, TEX_THRESHOLD_DEFAULT, normal);
            Mine mine;
            const Result result = convert_image(view_of(image), to_gvk(to), mine);
            if (FAILED(hr_exact))
            {
                if (result.ok())
                    report.known("convert", pair + ": converted where DirectXTex refuses");
                continue;
            }
            if (!result.ok())
            {
                if (to == DXGI_FORMAT_R8G8B8A8_UNORM || to == DXGI_FORMAT_B8G8R8X8_UNORM)
                    report.compared("convert", false, pair + ": refused (" + result.reason + ")");
                else
                    report.known("convert", pair + ": refused (" + result.reason + ")");
                continue;
            }
            const Image& ref = *exact.GetImage(0, 0, 0);
            const int64_t ulp = max_ulp(to, mine.pixels.data(), mine.row_pitch, ref.pixels, ref.rowPitch, 37, 19);
            report.compared("convert", ulp <= (unit_of(to) == Unit::F32 ? 8 : 1), pair + ": " + std::to_string(ulp) + " ulp from DirectXTex (non-WIC)");
            if (SUCCEEDED(hr_normal))
            {
                const Image& wic = *normal.GetImage(0, 0, 0);
                const int64_t wic_ulp = max_ulp(to, mine.pixels.data(), mine.row_pitch, wic.pixels, wic.rowPitch, 37, 19);
                if (wic_ulp > 1)
                    report.known("convert.vs_default", pair + ": " + std::to_string(wic_ulp) + " ulp from DirectXTex's default path");
                else
                    report.compared("convert.vs_default", true);
            }
        }
    }
}

// The area average of the source under each target pixel in double precision, rounded to 8 bits.
void reference_box(const Image& source, uint32_t dw, uint32_t dh, std::vector<uint8_t>& out)
{
    const uint32_t sw = static_cast<uint32_t>(source.width);
    const uint32_t sh = static_cast<uint32_t>(source.height);
    out.assign(size_t(dw) * dh * 4, 0);
    for (uint32_t y = 0; y < dh; ++y)
    {
        for (uint32_t x = 0; x < dw; ++x)
        {
            double acc[4] = {};
            const double x0 = double(x) * sw / dw, x1 = double(x + 1) * sw / dw;
            const double y0 = double(y) * sh / dh, y1 = double(y + 1) * sh / dh;
            for (uint32_t sy = static_cast<uint32_t>(y0); sy < sh && sy < y1; ++sy)
            {
                const double wy = std::min<double>(y1, sy + 1) - std::max<double>(y0, sy);
                for (uint32_t sx = static_cast<uint32_t>(x0); sx < sw && sx < x1; ++sx)
                {
                    const double wx = std::min<double>(x1, sx + 1) - std::max<double>(x0, sx);
                    for (int c = 0; c < 4; ++c)
                        acc[c] += wx * wy * source.pixels[sy * source.rowPitch + size_t(sx) * 4 + c];
                }
            }
            const double area = (x1 - x0) * (y1 - y0);
            for (int c = 0; c < 4; ++c)
                out[(size_t(y) * dw + x) * 4 + c] = static_cast<uint8_t>(std::clamp(acc[c] / area + 0.5, 0.0, 255.0));
        }
    }
}

void check_resize(Report& report)
{
    struct Size
    {
        size_t sw, sh;
        uint32_t dw, dh;
    };
    static const Size sizes[] = { { 256, 256, 128, 128 }, { 64, 40, 32, 20 }, { 301, 173, 128, 128 }, { 1920, 1080, 128, 128 },
        { 130, 130, 128, 128 }, { 128, 128, 128, 128 }, { 17, 9, 3, 2 } };
    for (const DXGI_FORMAT format : { DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM })
    {
        for (const Size& size : sizes)
        {
            const ScratchImage source = in_format(natural_image(size.sw, size.sh, 3, true), format);
            const Image& image = *source.GetImage(0, 0, 0);
            const std::string tag = std::string(format_name(to_gvk(format))) + " " + std::to_string(size.sw) + "x"
                + std::to_string(size.sh) + " -> " + std::to_string(size.dw) + "x" + std::to_string(size.dh);

            Mine mine;
            const Result result = resize_box(view_of(image), size.dw, size.dh, mine);
            if (!result.ok())
            {
                report.compared("resize", false, tag + ": refused (" + result.reason + ")");
                continue;
            }

            // Against the exact area average (the byte order does not matter to an average of channels).
            std::vector<uint8_t> reference;
            reference_box(image, size.dw, size.dh, reference);
            const int64_t exact = max_ulp(DXGI_FORMAT_R8G8B8A8_UNORM, mine.pixels.data(), mine.row_pitch, reference.data(),
                size_t(size.dw) * 4, size.dw, size.dh);
            report.compared("resize", exact <= 1, tag + ": " + std::to_string(exact) + " from the area average");

            const bool half = size.sw == size.dw * 2 && size.sh == size.dh * 2;
            ScratchImage non_wic;
            if (half && SUCCEEDED(Resize(image, size.dw, size.dh, TEX_FILTER_BOX | TEX_FILTER_FORCE_NON_WIC, non_wic)))
            {
                const Image& ref = *non_wic.GetImage(0, 0, 0);
                const int64_t ulp = max_ulp(image.format, mine.pixels.data(), mine.row_pitch, ref.pixels, ref.rowPitch, size.dw, size.dh);
                report.compared("resize.half", ulp <= 1, tag + ": " + std::to_string(ulp) + " ulp from DirectXTex's box filter");
            }

            // The engine's call: TEX_FILTER_BOX with WIC allowed, which is WIC's Fant scaler.
            ScratchImage wic;
            if (SUCCEEDED(Resize(image, size.dw, size.dh, TEX_FILTER_BOX, wic)))
            {
                const Image& ref = *wic.GetImage(0, 0, 0);
                double sum = 0;
                const int64_t worst = max_ulp(image.format, mine.pixels.data(), mine.row_pitch, ref.pixels, ref.rowPitch, size.dw, size.dh);
                for (uint32_t y = 0; y < size.dh; ++y)
                    for (size_t i = 0; i < size_t(size.dw) * 4; ++i)
                        sum += std::abs(int(mine.pixels[y * mine.row_pitch + i]) - int(ref.pixels[y * ref.rowPitch + i]));
                const double mean = sum / (double(size.dw) * size.dh * 4);
                report.known("resize.vs_wic", tag + ": max " + std::to_string(worst) + ", mean " + fmt(mean) + " levels from WIC's Fant");
            }
        }
    }
}

void check_mips(Report& report)
{
    struct Size
    {
        size_t w, h;
    };
    static const Size sizes[] = { { 64, 64 }, { 37, 19 }, { 1, 5 }, { 5, 1 }, { 128, 32 }, { 3, 3 }, { 100, 100 } };
    static const DXGI_FORMAT formats[] = { DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_R8_UNORM,
        DXGI_FORMAT_A8_UNORM, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32G32B32A32_FLOAT,
        DXGI_FORMAT_R16G16_UNORM, DXGI_FORMAT_B8G8R8X8_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM };
    uint64_t seed = 900;
    for (const DXGI_FORMAT format : formats)
    {
        for (const Size& size : sizes)
        {
            ScratchImage source;
            if (!make_source(format, size.w, size.h, ++seed, 0.f, 1.f, source))
                continue;
            const Image& image = *source.GetImage(0, 0, 0);
            for (const uint32_t levels : { 0u, 3u })
            {
                const std::string tag = std::string(format_name(to_gvk(format))) + " " + std::to_string(size.w) + "x"
                    + std::to_string(size.h) + " levels " + std::to_string(levels);
                ScratchImage chain;
                const HRESULT hr = GenerateMipMaps(image, TEX_FILTER_POINT | TEX_FILTER_FORCE_NON_WIC, levels, chain);
                std::vector<Mine> mine;
                const Result result = generate_mips_point(view_of(image), levels, mine);
                if (FAILED(hr) || !result.ok())
                {
                    report.compared("mips", FAILED(hr) == !result.ok(),
                        tag + ": DirectXTex " + (FAILED(hr) ? "refuses" : "accepts") + ", the library " + (result.ok() ? "accepts" : result.reason));
                    continue;
                }
                bool same = mine.size() + 1 == chain.GetMetadata().mipLevels;
                std::string bad = same ? "" : "the count of levels differs";
                for (size_t i = 0; same && i < mine.size(); ++i)
                {
                    const Image* ref = chain.GetImage(i + 1, 0, 0);
                    if (!ref || ref->width != mine[i].width || ref->height != mine[i].height
                        || max_ulp(ref->format, mine[i].pixels.data(), mine[i].row_pitch, ref->pixels, ref->rowPitch,
                               mine[i].width, mine[i].height) != 0)
                    {
                        same = false;
                        bad = "level " + std::to_string(i + 1) + " differs";
                    }
                }
                report.compared("mips", same, tag + ": " + bad);
            }
        }
    }
}

void check_transform(Report& report)
{
    for (const DXGI_FORMAT format : { DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R32G32B32A32_FLOAT })
    {
        ScratchImage source;
        if (!make_source(format, 40, 24, 77, 0.f, 1.f, source))
            continue;
        const Image& image = *source.GetImage(0, 0, 0);
        ScratchImage ref;
        const HRESULT hr = TransformImage(image,
            [](XMVECTOR* out, const XMVECTOR* in, size_t width, size_t y) {
                for (size_t x = 0; x < width; ++x)
                    out[x] = XMVectorSetW(XMVectorMultiplyAdd(XMVectorSplatW(in[x]), XMVectorReplicate(0.5f), XMVectorReplicate(float(y) * 0.01f)), 1.f);
            }, ref);
        Mine mine;
        const Result result = transform_scanlines(view_of(image),
            [](float* out, const float* in, uint32_t width, uint32_t y) {
                for (uint32_t x = 0; x < width; ++x)
                {
                    const float v = in[x * 4 + 3] * 0.5f + float(y) * 0.01f;
                    out[x * 4 + 0] = out[x * 4 + 1] = out[x * 4 + 2] = v;
                    out[x * 4 + 3] = 1.f;
                }
            }, mine);
        const std::string tag = std::string("transform ") + format_name(to_gvk(format));
        if (FAILED(hr) || !result.ok())
        {
            report.compared("transform", false, tag + ": failed (" + std::to_string(static_cast<long>(hr)) + ", " + result.reason + ")");
            continue;
        }
        const Image& r = *ref.GetImage(0, 0, 0);
        const int64_t ulp = max_ulp(image.format, mine.pixels.data(), mine.row_pitch, r.pixels, r.rowPitch, 40, 24);
        report.compared("transform", ulp <= 1, tag + ": " + std::to_string(ulp) + " ulp");
    }
}

void check_bc1(Report& report)
{
    struct Size
    {
        size_t w, h;
    };
    for (const Size size : { Size{ 128, 128 }, Size{ 37, 19 }, Size{ 4, 4 }, Size{ 1, 1 }, Size{ 256, 128 }, Size{ 6, 130 } })
    {
        const ScratchImage rgba = natural_image(size.w, size.h, 5, false);
        const Image& image = *rgba.GetImage(0, 0, 0);
        const std::string tag = "BC1 " + std::to_string(size.w) + "x" + std::to_string(size.h);

        Mine mine;
        const Result result = compress_bc1(view_of(image), mine);
        ScratchImage ref;
        const HRESULT hr = Compress(image, DXGI_FORMAT_BC1_UNORM, TEX_COMPRESS_DEFAULT, 0.f, ref);
        if (!result.ok() || FAILED(hr))
        {
            report.compared("bc1", false, tag + ": failed (" + std::to_string(static_cast<long>(hr)) + ", " + result.reason + ")");
            continue;
        }
        const Image& r = *ref.GetImage(0, 0, 0);
        if (mine.row_pitch != r.rowPitch || mine.pixels.size() != r.slicePitch || mine.format != Format::BC1_Unorm)
        {
            report.compared("bc1", false, tag + ": the layout of the blocks differs");
            continue;
        }

        // Both decoded with DirectXTex's decoder, against the source.
        ScratchImage packed;
        packed.Initialize2D(DXGI_FORMAT_BC1_UNORM, size.w, size.h, 1, 1);
        std::memcpy(packed.GetPixels(), mine.pixels.data(), mine.pixels.size());
        ScratchImage mine_decoded, ref_decoded;
        if (FAILED(Decompress(*packed.GetImage(0, 0, 0), DXGI_FORMAT_R8G8B8A8_UNORM, mine_decoded))
            || FAILED(Decompress(r, DXGI_FORMAT_R8G8B8A8_UNORM, ref_decoded)))
        {
            report.compared("bc1", false, tag + ": cannot decode");
            continue;
        }
        const double mine_psnr = psnr_rgb(image, *mine_decoded.GetImage(0, 0, 0));
        const double ref_psnr = psnr_rgb(image, *ref_decoded.GetImage(0, 0, 0));
        report.compared("bc1", mine_psnr >= ref_psnr - 1.0, tag + ": PSNR " + fmt(mine_psnr) + " dB against " + fmt(ref_psnr) + " dB");
        report.note("bc1 " + tag + ": library " + fmt(mine_psnr) + " dB, DirectXTex " + fmt(ref_psnr) + " dB");

        // The same picture as B8G8R8A8 compresses to the same blocks.
        const ScratchImage bgra = in_format(rgba, DXGI_FORMAT_B8G8R8A8_UNORM);
        Mine from_bgra;
        if (compress_bc1(view_of(*bgra.GetImage(0, 0, 0)), from_bgra).ok())
            report.compared("bc1.formats", from_bgra.pixels == mine.pixels, tag + ": B8G8R8A8 source gives other blocks");
    }
}

// ---------------------------------------------------------------------------------------------------------

bool decode_wic(const std::vector<uint8_t>& bytes, ScratchImage& out)
{
    TexMetadata meta;
    return SUCCEEDED(LoadFromWICMemory(bytes.data(), bytes.size(), WIC_FLAGS_NONE, &meta, out));
}

void fill_bytes(ScratchImage& scratch, uint64_t seed)
{
    Random random(seed);
    for (size_t i = 0; i < scratch.GetPixelsSize(); ++i)
        scratch.GetPixels()[i] = static_cast<uint8_t>(random.next());
}

void check_png(Report& report)
{
    for (const DXGI_FORMAT format : { DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_B8G8R8X8_UNORM,
             DXGI_FORMAT_R8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB })
    {
        for (const size_t width : { size_t(33), size_t(1), size_t(256) })
        {
            ScratchImage source;
            source.Initialize2D(format, width, 21, 1, 1);
            fill_bytes(source, 31 + width);
            const Image& image = *source.GetImage(0, 0, 0);
            const std::string tag = std::string("PNG ") + format_name(to_gvk(format)) + " " + std::to_string(width) + "x21";

            std::vector<uint8_t> bytes;
            if (!write_png(view_of(image), bytes).ok())
            {
                report.compared("png", false, tag + ": refused");
                continue;
            }
            ScratchImage decoded;
            if (!decode_wic(bytes, decoded))
            {
                report.compared("png", false, tag + ": WIC cannot read the file");
                continue;
            }
            // Both sides as R8G8B8A8 (grey stays grey): the alpha of an X format is opaque.
            const bool grey = format == DXGI_FORMAT_R8_UNORM;
            ScratchImage expected = grey ? in_format(source, DXGI_FORMAT_R8_UNORM) : in_format(source, DXGI_FORMAT_R8G8B8A8_UNORM);
            ScratchImage actual = grey ? in_format(decoded, DXGI_FORMAT_R8_UNORM) : in_format(decoded, DXGI_FORMAT_R8G8B8A8_UNORM);
            if (format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB)
            {
                // WIC hands the bytes back unchanged; the conversion above applied the colour space.
                expected = ScratchImage();
                expected.InitializeFromImage(image);
                expected.OverrideFormat(DXGI_FORMAT_R8G8B8A8_UNORM);
            }
            const Image& e = *expected.GetImage(0, 0, 0);
            const Image& a = *actual.GetImage(0, 0, 0);
            const bool same = e.width == a.width && e.height == a.height
                && max_ulp(e.format, e.pixels, e.rowPitch, a.pixels, a.rowPitch, static_cast<uint32_t>(e.width),
                       static_cast<uint32_t>(e.height)) == 0;
            report.compared("png", same, tag + ": the decoded picture differs from the source");
        }
    }
}

bool write_wic_jpeg(const Image& image, float quality, bool full_chroma, std::vector<uint8_t>& out)
{
    Blob blob;
    const bool custom = quality != 0.9f || full_chroma;
    const HRESULT hr = SaveToWICMemory(image, WIC_FLAGS_NONE, GUID_ContainerFormatJpeg, blob, &GUID_WICPixelFormat24bppBGR,
        [&](IPropertyBag2* props) {
            if (!custom)
                return;
            PROPBAG2 options[2] = {};
            options[0].pstrName = const_cast<LPOLESTR>(L"ImageQuality");
            options[1].pstrName = const_cast<LPOLESTR>(L"JpegYCrCbSubsampling");
            VARIANT values[2] = {};
            values[0].vt = VT_R4;
            values[0].fltVal = quality;
            values[1].vt = VT_UI1;
            values[1].bVal = full_chroma ? 3 : 1;
            props->Write(2, options, values);
        });
    if (FAILED(hr))
        return false;
    out.assign(static_cast<const uint8_t*>(blob.GetBufferPointer()),
        static_cast<const uint8_t*>(blob.GetBufferPointer()) + blob.GetBufferSize());
    return true;
}

void check_jpeg(Report& report)
{
    struct Setting
    {
        float quality;
        bool full_chroma;
    };
    for (const DXGI_FORMAT format : { DXGI_FORMAT_B8G8R8X8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM })
    {
        const ScratchImage source = in_format(natural_image(256, 192, 9, false), format);
        const ScratchImage truth = in_format(source, DXGI_FORMAT_R8G8B8A8_UNORM);
        for (const Setting setting : { Setting{ 0.9f, false }, Setting{ 0.96f, true } })
        {
            const std::string tag = std::string("JPEG ") + format_name(to_gvk(format)) + " q" + fmt(setting.quality)
                + (setting.full_chroma ? " 4:4:4" : " 4:2:0");
            JpegOptions options;
            options.quality = setting.quality;
            options.full_chroma = setting.full_chroma;
            std::vector<uint8_t> mine_bytes;
            std::vector<uint8_t> wic_bytes;
            ScratchImage mine_decoded, wic_decoded;
            if (!write_jpeg(view_of(*source.GetImage(0, 0, 0)), options, mine_bytes).ok() || !decode_wic(mine_bytes, mine_decoded)
                || !write_wic_jpeg(*source.GetImage(0, 0, 0), setting.quality, setting.full_chroma, wic_bytes)
                || !decode_wic(wic_bytes, wic_decoded))
            {
                report.compared("jpeg", false, tag + ": failed");
                continue;
            }
            const ScratchImage a = in_format(mine_decoded, DXGI_FORMAT_R8G8B8A8_UNORM);
            const ScratchImage b = in_format(wic_decoded, DXGI_FORMAT_R8G8B8A8_UNORM);
            const double mine_psnr = psnr_rgb(*truth.GetImage(0, 0, 0), *a.GetImage(0, 0, 0));
            const double wic_psnr = psnr_rgb(*truth.GetImage(0, 0, 0), *b.GetImage(0, 0, 0));
            report.compared("jpeg", mine_psnr >= wic_psnr - 2.0 && mine_psnr >= 28.0,
                tag + ": PSNR " + fmt(mine_psnr) + " dB against WIC's " + fmt(wic_psnr) + " dB");
            report.note(tag + ": library " + std::to_string(mine_bytes.size()) + " bytes " + fmt(mine_psnr) + " dB, WIC "
                + std::to_string(wic_bytes.size()) + " bytes " + fmt(wic_psnr) + " dB");
        }
    }
}

void check_tga(Report& report)
{
    for (const DXGI_FORMAT format : { DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_B8G8R8A8_UNORM,
             DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, DXGI_FORMAT_B8G8R8X8_UNORM, DXGI_FORMAT_B8G8R8X8_UNORM_SRGB, DXGI_FORMAT_R8_UNORM,
             DXGI_FORMAT_A8_UNORM, DXGI_FORMAT_B5G5R5A1_UNORM, DXGI_FORMAT_B5G6R5_UNORM, DXGI_FORMAT_R16_UNORM })
    {
        for (const size_t width : { size_t(13), size_t(64), size_t(1) })
        {
            ScratchImage source;
            source.Initialize2D(format, width, 7, 1, 1);
            fill_bytes(source, 41 + width);
            const std::string tag = std::string("TGA ") + format_name(to_gvk(format)) + " " + std::to_string(width) + "x7";
            Blob blob;
            const HRESULT hr = SaveToTGAMemory(*source.GetImage(0, 0, 0), TGA_FLAGS_NONE, blob);
            std::vector<uint8_t> bytes;
            const Result result = write_tga(view_of(*source.GetImage(0, 0, 0)), bytes);
            if (FAILED(hr))
            {
                report.compared("tga", !result.ok(), tag + ": written where DirectXTex refuses");
                continue;
            }
            const bool same = result.ok() && bytes.size() == blob.GetBufferSize()
                && std::memcmp(bytes.data(), blob.GetBufferPointer(), bytes.size()) == 0;
            report.compared("tga", same, tag + ": the bytes differ");
        }
    }
}
}  // namespace

void check_pixels(Report& report)
{
    check_convert(report);
    check_resize(report);
    check_mips(report);
    check_transform(report);
    check_bc1(report);
}

void check_writers(Report& report)
{
    check_png(report);
    check_jpeg(report);
    check_tga(report);
    check_dds_writer(report);
}

}  // namespace check
