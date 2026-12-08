// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Pictures in memory: allocation, copies, format conversion, the box resize, the point mip chain and the
// scanline transform. Every pixel passes through float RGBA rows, as DirectXTex's custom filters do.
#include "gvk_pixels.h"

#include <algorithm>
#include <cstring>

namespace gvk::image
{
namespace
{
constexpr uint32_t k_max_extent = 16384;

Result fail(Status status, const char* reason) noexcept
{
    return Result{ status, reason };
}

bool plain_format(Format format) noexcept
{
    return is_valid(format) && !is_compressed(format) && !is_planar_or_video(format) && !is_typeless(format);
}

// The targets of convert_image: formats with colour and alpha channels. A conversion to one or two channels
// (grey, depth) is DirectXTex's own rule of channel choice and is left to the caller.
bool convert_target_ok(Format format) noexcept
{
    switch (format)
    {
    case Format::R8G8B8A8_Unorm:
    case Format::R8G8B8A8_Unorm_Srgb:
    case Format::B8G8R8A8_Unorm:
    case Format::B8G8R8A8_Unorm_Srgb:
    case Format::B8G8R8X8_Unorm:
    case Format::B8G8R8X8_Unorm_Srgb:
    case Format::R10G10B10A2_Unorm:
    case Format::R16G16B16A16_Unorm:
    case Format::R16G16B16A16_Float:
    case Format::R32G32B32A32_Float: return true;
    default: return false;
    }
}

bool is_snorm_format(Format format) noexcept
{
    switch (format)
    {
    case Format::R8G8B8A8_Snorm:
    case Format::R8G8_Snorm:
    case Format::R8_Snorm:
    case Format::R16G16B16A16_Snorm:
    case Format::R16G16_Snorm:
    case Format::R16_Snorm: return true;
    default: return false;
    }
}

bool is_unorm_target(Format format) noexcept
{
    return format != Format::R16G16B16A16_Float && format != Format::R32G32B32A32_Float;
}

// A source whose only colour channel is red: the other channels of an RGB target repeat it.
bool is_red_only(Format format) noexcept
{
    switch (format)
    {
    case Format::R8_Unorm:
    case Format::R8_Snorm:
    case Format::R16_Unorm:
    case Format::R16_Snorm:
    case Format::R16_Float:
    case Format::R32_Float: return true;
    default: return false;
    }
}

bool extent_ok(uint32_t width, uint32_t height) noexcept
{
    return width && height && width <= k_max_extent && height <= k_max_extent;
}

bool view_ok(const ImageView& view) noexcept
{
    size_t row = 0;
    size_t slice = 0;
    return view.pixels && extent_ok(view.width, view.height) && compute_pitch(view.format, view.width, view.height, row, slice)
        && view.row_pitch >= row;
}
}  // namespace

Result make_image(Format format, uint32_t width, uint32_t height, Image& out)
{
    out = Image{};
    if (!plain_format(format))
        return fail(Status::Unsupported, "the format cannot be allocated as a plain picture");
    if (!extent_ok(width, height))
        return fail(Status::InvalidArgument, "the picture has an empty or too large extent");
    size_t row = 0;
    size_t slice = 0;
    if (!compute_pitch(format, width, height, row, slice))
        return fail(Status::TooLarge, "the picture is too large");
    try
    {
        out.pixels.assign(slice, 0);
    }
    catch (...)
    {
        return fail(Status::OutOfMemory, "out of memory");
    }
    out.format = format;
    out.width = width;
    out.height = height;
    out.row_pitch = row;
    return {};
}

Result copy_image(const ImageView& source, Image& out)
{
    out = Image{};
    if (!is_valid(source.format) || is_planar_or_video(source.format) || !view_ok(source))
        return fail(Status::InvalidArgument, "the source picture is not valid");
    size_t row = 0;
    size_t slice = 0;
    compute_pitch(source.format, source.width, source.height, row, slice);
    const uint32_t rows = is_compressed(source.format) ? (source.height + 3) / 4 : source.height;
    try
    {
        out.pixels.resize(slice);
    }
    catch (...)
    {
        return fail(Status::OutOfMemory, "out of memory");
    }
    for (uint32_t y = 0; y < rows; ++y)
        std::memcpy(out.pixels.data() + size_t(y) * row, source.pixels + size_t(y) * source.row_pitch, row);
    out.format = source.format;
    out.width = source.width;
    out.height = source.height;
    out.row_pitch = row;
    return {};
}

Result convert_image(const ImageView& source, Format target, Image& out)
{
    out = Image{};
    if (source.format == Format::D32_Float || !plain_format(source.format) || !convert_target_ok(target) || !detail::can_load(source.format) || !detail::can_store(target))
        return fail(Status::Unsupported, "the format pair has no conversion");
    if (!view_ok(source))
        return fail(Status::InvalidArgument, "the source picture is not valid");

    Image result;
    if (const Result made = make_image(target, source.width, source.height, result); !made)
        return made;

    // The colour is converted when exactly one side is sRGB; A8 and the XR bias format are never sRGB.
    const auto srgb_side = [](Format format) {
        return is_srgb(format) && format != Format::A8_Unorm && format != Format::R10G10B10_Xr_Bias_A2_Unorm;
    };
    const bool in_srgb = srgb_side(source.format);
    const bool out_srgb = srgb_side(target);
    const bool to_linear = in_srgb && !out_srgb;
    const bool to_srgb = out_srgb && !in_srgb;

    std::vector<float> row(size_t(source.width) * 4);
    for (uint32_t y = 0; y < source.height; ++y)
    {
        const uint8_t* in = source.pixels + size_t(y) * source.row_pitch;
        if (!load_scanline(source.format, in, source.row_pitch, row.data(), source.width))
            return fail(Status::Unsupported, "the source row cannot be read");
        // The channel rules of the conversion, before the colour space: a signed source in an unsigned
        // target is remapped, a red-only or alpha-only source fills the colour of an opaque target.
        const bool remap_signed = is_snorm_format(source.format) && is_unorm_target(target);
        const bool splat_red = is_red_only(source.format);
        const bool splat_alpha = source.format == Format::A8_Unorm && (target == Format::B8G8R8X8_Unorm || target == Format::B8G8R8X8_Unorm_Srgb);
        if (remap_signed || splat_red || splat_alpha)
        {
            for (uint32_t x = 0; x < source.width; ++x)
            {
                float* px = row.data() + size_t(x) * 4;
                if (remap_signed)
                    for (int c = 0; c < 4; ++c)
                        px[c] = px[c] * 0.5f + 0.5f;
                if (splat_red)
                    px[1] = px[2] = px[0];
                else if (splat_alpha)
                    px[0] = px[1] = px[2] = px[3];
            }
        }
        if (to_linear || to_srgb)
        {
            for (uint32_t x = 0; x < source.width; ++x)
            {
                float* px = row.data() + size_t(x) * 4;
                for (int c = 0; c < 3; ++c)
                    px[c] = to_linear ? detail::srgb_to_linear(px[c]) : detail::linear_to_srgb(px[c]);
            }
        }
        if (!detail::store_scanline(target, result.row(y), result.row_pitch, row.data(), source.width))
            return fail(Status::Unsupported, "the target row cannot be written");
    }
    out = std::move(result);
    return {};
}

Result resize_box(const ImageView& source, uint32_t width, uint32_t height, Image& out)
{
    out = Image{};
    if (!plain_format(source.format) || !detail::can_load(source.format) || !detail::can_store(source.format))
        return fail(Status::Unsupported, "the format cannot be resized");
    if (!view_ok(source) || !extent_ok(width, height))
        return fail(Status::InvalidArgument, "the source or the target extent is not valid");

    Image result;
    if (const Result made = make_image(source.format, width, height, result); !made)
        return made;

    const uint32_t sw = source.width;
    const uint32_t sh = source.height;

    // A target pixel covers [x * sw, (x + 1) * sw) of the source scaled by the target width, so every weight is
    // an exact integer overlap divided by the source extent.
    struct Span
    {
        uint32_t first = 0;
        std::vector<float> weights;
    };
    const auto spans_of = [](uint32_t source_extent, uint32_t target_extent) {
        std::vector<Span> spans(target_extent);
        for (uint32_t t = 0; t < target_extent; ++t)
        {
            const uint64_t begin = uint64_t(t) * source_extent;
            const uint64_t end = begin + source_extent;
            const uint32_t first = static_cast<uint32_t>(begin / target_extent);
            const uint32_t last = static_cast<uint32_t>((end - 1) / target_extent);
            spans[t].first = first;
            for (uint32_t i = first; i <= last; ++i)
            {
                const uint64_t lo = std::max<uint64_t>(begin, uint64_t(i) * target_extent);
                const uint64_t hi = std::min<uint64_t>(end, uint64_t(i + 1) * target_extent);
                spans[t].weights.push_back(static_cast<float>(double(hi - lo) / double(source_extent)));
            }
        }
        return spans;
    };
    const std::vector<Span> columns = spans_of(sw, width);
    const std::vector<Span> rows = spans_of(sh, height);

    std::vector<float> loaded(size_t(sw) * 4);
    std::vector<float> reduced(size_t(width) * 4);
    std::vector<float> sum(size_t(width) * 4);
    uint32_t reduced_row = UINT32_MAX;

    for (uint32_t y = 0; y < height; ++y)
    {
        std::fill(sum.begin(), sum.end(), 0.f);
        const Span& band = rows[y];
        for (size_t k = 0; k < band.weights.size(); ++k)
        {
            const uint32_t sy = band.first + static_cast<uint32_t>(k);
            if (reduced_row != sy)
            {
                const uint8_t* in = source.pixels + size_t(sy) * source.row_pitch;
                if (!load_scanline(source.format, in, source.row_pitch, loaded.data(), sw))
                    return fail(Status::Unsupported, "the source row cannot be read");
                for (uint32_t x = 0; x < width; ++x)
                {
                    float acc[4] = {};
                    const Span& column = columns[x];
                    for (size_t j = 0; j < column.weights.size(); ++j)
                    {
                        const float* px = loaded.data() + size_t(column.first + j) * 4;
                        for (int c = 0; c < 4; ++c)
                            acc[c] += px[c] * column.weights[j];
                    }
                    std::memcpy(reduced.data() + size_t(x) * 4, acc, sizeof(acc));
                }
                reduced_row = sy;
            }
            const float weight = band.weights[k];
            for (size_t i = 0; i < sum.size(); ++i)
                sum[i] += reduced[i] * weight;
        }
        if (!detail::store_scanline(source.format, result.row(y), result.row_pitch, sum.data(), width))
            return fail(Status::Unsupported, "the target row cannot be written");
    }
    out = std::move(result);
    return {};
}

Result generate_mips_point(const ImageView& source, uint32_t levels, std::vector<Image>& out)
{
    out.clear();
    if (!plain_format(source.format) || !detail::can_load(source.format) || !detail::can_store(source.format))
        return fail(Status::Unsupported, "the format cannot be reduced");
    if (!view_ok(source))
        return fail(Status::InvalidArgument, "the source picture is not valid");

    uint32_t full = 1;
    for (uint32_t extent = std::max(source.width, source.height); extent > 1; extent >>= 1)
        ++full;
    if (levels == 0)
        levels = full;
    if (levels > full)
        return fail(Status::InvalidArgument, "more levels than the extent has");

    ImageView current = source;
    std::vector<float> row;
    for (uint32_t level = 1; level < levels; ++level)
    {
        const uint32_t width = current.width;
        const uint32_t height = current.height;
        const uint32_t next_width = width > 1 ? width >> 1 : 1;
        const uint32_t next_height = height > 1 ? height >> 1 : 1;

        Image next;
        if (const Result made = make_image(source.format, next_width, next_height, next); !made)
            return made;

        // The source column and row of a target pixel are worked out in 16.16 fixed point, as DirectXTex does.
        const size_t x_step = (size_t(width) << 16) / next_width;
        const size_t y_step = (size_t(height) << 16) / next_height;
        row.assign(size_t(width) * 4, 0.f);
        std::vector<float> target(size_t(next_width) * 4);
        size_t sy = 0;
        for (uint32_t y = 0; y < next_height; ++y, sy += y_step)
        {
            const uint8_t* in = current.pixels + (sy >> 16) * current.row_pitch;
            if (!load_scanline(current.format, in, current.row_pitch, row.data(), width))
                return fail(Status::Unsupported, "the source row cannot be read");
            size_t sx = 0;
            for (uint32_t x = 0; x < next_width; ++x, sx += x_step)
                std::memcpy(target.data() + size_t(x) * 4, row.data() + (sx >> 16) * 4, 4 * sizeof(float));
            if (!detail::store_scanline(source.format, next.row(y), next.row_pitch, target.data(), next_width))
                return fail(Status::Unsupported, "the target row cannot be written");
        }
        out.push_back(std::move(next));
        current = out.back().view();
    }
    return {};
}

Result transform_scanlines(const ImageView& source, const ScanlineTransform& transform, Image& out)
{
    out = Image{};
    if (!transform || !plain_format(source.format) || !detail::can_load(source.format) || !detail::can_store(source.format))
        return fail(Status::Unsupported, "the format cannot be transformed");
    if (!view_ok(source))
        return fail(Status::InvalidArgument, "the source picture is not valid");

    Image result;
    if (const Result made = make_image(source.format, source.width, source.height, result); !made)
        return made;

    std::vector<float> in(size_t(source.width) * 4);
    std::vector<float> transformed(size_t(source.width) * 4);
    for (uint32_t y = 0; y < source.height; ++y)
    {
        const uint8_t* line = source.pixels + size_t(y) * source.row_pitch;
        if (!load_scanline(source.format, line, source.row_pitch, in.data(), source.width))
            return fail(Status::Unsupported, "the source row cannot be read");
        transform(transformed.data(), in.data(), source.width, y);
        if (!detail::store_scanline(source.format, result.row(y), result.row_pitch, transformed.data(), source.width))
            return fail(Status::Unsupported, "the target row cannot be written");
    }
    out = std::move(result);
    return {};
}

}  // namespace gvk::image
