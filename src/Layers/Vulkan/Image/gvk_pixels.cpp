// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Pixel loads and stores through float RGBA, and the conversions of the legacy DDS pixel formats. The
// conversions are the ones DirectXTex's DDS loader applies (the legacy expansions, the red/blue swizzles and
// the bump-map formats), reproduced bit for bit; the colour arithmetic follows DirectXMath's packed-vector
// loads and stores (UNORM bytes are value/255 and are stored by truncating value*255 after the 0.5/255 bias
// DirectXTex adds, so a stored byte is the rounded value).
#include "gvk_pixels.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>

namespace gvk::image
{
namespace detail
{
namespace
{
constexpr float k_bias = 0.5f / 255.0f;

inline float saturate(float value) noexcept
{
    return std::min(std::max(value, 0.0f), 1.0f);
}

inline uint8_t store_unorm8_biased(float value) noexcept
{
    return static_cast<uint8_t>(saturate(value + k_bias) * 255.0f);
}

inline uint8_t store_unorm8_truncated(float value) noexcept
{
    return static_cast<uint8_t>(saturate(value) * 255.0f);
}

inline float load_unorm8(uint8_t value) noexcept
{
    return static_cast<float>(value) * (1.0f / 255.0f);
}

inline float load_snorm8(int8_t value) noexcept
{
    return std::max(static_cast<float>(value) * (1.0f / 127.0f), -1.0f);
}

inline float load_unorm16(uint16_t value) noexcept
{
    return static_cast<float>(value) * (1.0f / 65535.0f);
}

inline float load_snorm16(int16_t value) noexcept
{
    return std::max(static_cast<float>(value) * (1.0f / 32767.0f), -1.0f);
}

// An unsigned packed float of `mantissa_bits` mantissa bits and a five-bit exponent (R11G11B10's channels).
float unpack_float_unsigned(uint32_t bits, uint32_t mantissa_bits) noexcept
{
    const uint32_t mantissa_mask = (1u << mantissa_bits) - 1;
    uint32_t mantissa = bits & mantissa_mask;
    uint32_t exponent = (bits >> mantissa_bits) & 0x1f;
    if (exponent == 0x1f)
        return mantissa ? std::numeric_limits<float>::quiet_NaN() : std::numeric_limits<float>::infinity();
    if (exponent == 0)
        return std::ldexp(static_cast<float>(mantissa), -14 - static_cast<int>(mantissa_bits));
    return std::ldexp(1.0f + static_cast<float>(mantissa) / static_cast<float>(1u << mantissa_bits),
        static_cast<int>(exponent) - 15);
}


// Round to nearest, ties to even: what the SSE conversion DirectXMath's stores use does.
inline int32_t round_even(float value) noexcept
{
    return static_cast<int32_t>(std::nearbyint(value));
}

inline float clamp_signed(float value) noexcept
{
    return value < -1.f ? -1.f : (value > 1.f ? 1.f : value);
}

uint16_t float_to_half(float value) noexcept
{
    const uint32_t bits = std::bit_cast<uint32_t>(value);
    const uint32_t sign = (bits >> 16) & 0x8000u;
    const uint32_t magnitude = bits & 0x7fffffffu;
    if (magnitude > 0x7f800000u)
        return static_cast<uint16_t>(sign | 0x7e00u | ((magnitude >> 13) & 0x3ffu));
    if (magnitude >= 0x477ff000u)
        return static_cast<uint16_t>(sign | 0x7c00u);
    if (magnitude < 0x38800000u)
    {
        if (magnitude < 0x33000000u)
            return static_cast<uint16_t>(sign);
        const uint32_t exponent = magnitude >> 23;
        const uint32_t mantissa = (magnitude & 0x7fffffu) | 0x800000u;
        const uint32_t shift = 126 - exponent;
        uint32_t half = mantissa >> shift;
        const uint32_t rest = mantissa & ((1u << shift) - 1);
        const uint32_t middle = 1u << (shift - 1);
        if (rest > middle || (rest == middle && (half & 1)))
            ++half;
        return static_cast<uint16_t>(sign | half);
    }
    uint32_t half = (magnitude - 0x38000000u) >> 13;
    const uint32_t rest = magnitude & 0x1fffu;
    if (rest > 0x1000u || (rest == 0x1000u && (half & 1)))
        ++half;
    return static_cast<uint16_t>(sign | half);
}

template <typename T>
inline T read(const uint8_t* source) noexcept
{
    T value;
    std::memcpy(&value, source, sizeof(T));
    return value;
}

template <typename T>
inline void write(uint8_t* destination, T value) noexcept
{
    std::memcpy(destination, &value, sizeof(T));
}
}  // namespace

float half_to_float(uint16_t half) noexcept
{
    const uint32_t sign = (half & 0x8000u) << 16;
    uint32_t exponent = (half >> 10) & 0x1f;
    uint32_t mantissa = half & 0x3ff;
    uint32_t bits;
    if (exponent == 0)
    {
        if (mantissa == 0)
        {
            bits = sign;
        }
        else
        {
            // A subnormal half is a normal float.
            exponent = 127 - 14;
            while (!(mantissa & 0x400))
            {
                mantissa <<= 1;
                --exponent;
            }
            mantissa &= 0x3ff;
            bits = sign | (exponent << 23) | (mantissa << 13);
        }
    }
    else if (exponent == 0x1f)
    {
        bits = sign | 0x7f800000u | (mantissa << 13);
    }
    else
    {
        bits = sign | ((exponent + 112) << 23) | (mantissa << 13);
    }
    return std::bit_cast<float>(bits);
}

float srgb_to_linear(float value) noexcept
{
    if (value <= 0.04045f)
        return value / 12.92f;
    return std::pow((value + 0.055f) / 1.055f, 2.4f);
}

float linear_to_srgb(float value) noexcept
{
    if (value <= 0.0031308f)
        return value * 12.92f;
    return 1.055f * std::pow(value, 1.0f / 2.4f) - 0.055f;
}

bool can_load(Format format) noexcept
{
    switch (format)
    {
    case Format::R32G32B32A32_Float:
    case Format::R32G32B32_Float:
    case Format::R32G32_Float:
    case Format::R32_Float:
    case Format::D32_Float:
    case Format::R16G16B16A16_Float:
    case Format::R16G16B16A16_Unorm:
    case Format::R16G16B16A16_Snorm:
    case Format::R16G16_Float:
    case Format::R16G16_Unorm:
    case Format::R16G16_Snorm:
    case Format::R16_Float:
    case Format::R16_Unorm:
    case Format::R16_Snorm:
    case Format::R10G10B10A2_Unorm:
    case Format::R11G11B10_Float:
    case Format::R8G8B8A8_Unorm:
    case Format::R8G8B8A8_Unorm_Srgb:
    case Format::R8G8B8A8_Snorm:
    case Format::B8G8R8A8_Unorm:
    case Format::B8G8R8A8_Unorm_Srgb:
    case Format::B8G8R8X8_Unorm:
    case Format::B8G8R8X8_Unorm_Srgb:
    case Format::R8G8_Unorm:
    case Format::R8G8_Snorm:
    case Format::R8_Unorm:
    case Format::R8_Snorm:
    case Format::A8_Unorm:
    case Format::B5G6R5_Unorm:
    case Format::B5G5R5A1_Unorm:
    case Format::B4G4R4A4_Unorm: return true;
    default: return false;
    }
}

bool can_store(Format format) noexcept
{
    switch (format)
    {
    case Format::R32G32B32A32_Float:
    case Format::R8G8B8A8_Unorm:
    case Format::R8G8B8A8_Unorm_Srgb:
    case Format::B8G8R8A8_Unorm:
    case Format::B8G8R8A8_Unorm_Srgb:
    case Format::B8G8R8X8_Unorm:
    case Format::B8G8R8X8_Unorm_Srgb:
    case Format::R8_Unorm:
    case Format::A8_Unorm:
    case Format::R8G8B8A8_Snorm:
    case Format::R10G10B10A2_Unorm:
    case Format::R16G16B16A16_Float:
    case Format::R16G16B16A16_Unorm:
    case Format::R16G16B16A16_Snorm:
    case Format::R16G16_Float:
    case Format::R16G16_Unorm:
    case Format::R16G16_Snorm:
    case Format::R16_Float:
    case Format::R16_Unorm:
    case Format::R16_Snorm:
    case Format::R32G32_Float:
    case Format::R32_Float: return true;
    default: return false;
    }
}

bool store_scanline(Format format, void* destination, size_t destination_bytes, const float* rgba, uint32_t count) noexcept
{
    if (!destination || !rgba)
        return false;
    auto* out = static_cast<uint8_t*>(destination);
    const size_t pixel_bytes = bits_per_pixel(format) / 8;
    if (!pixel_bytes || destination_bytes < pixel_bytes)
        return false;
    count = static_cast<uint32_t>(std::min<size_t>(count, destination_bytes / pixel_bytes));

    switch (format)
    {
    case Format::R32G32B32A32_Float:
        std::memcpy(out, rgba, size_t(count) * 16);
        return true;
    case Format::R8G8B8A8_Unorm:
    case Format::R8G8B8A8_Unorm_Srgb:
        for (uint32_t x = 0; x < count; ++x, rgba += 4, out += 4)
        {
            out[0] = store_unorm8_biased(rgba[0]);
            out[1] = store_unorm8_biased(rgba[1]);
            out[2] = store_unorm8_biased(rgba[2]);
            out[3] = store_unorm8_biased(rgba[3]);
        }
        return true;
    case Format::B8G8R8A8_Unorm:
    case Format::B8G8R8A8_Unorm_Srgb:
        for (uint32_t x = 0; x < count; ++x, rgba += 4, out += 4)
        {
            out[0] = store_unorm8_biased(rgba[2]);
            out[1] = store_unorm8_biased(rgba[1]);
            out[2] = store_unorm8_biased(rgba[0]);
            out[3] = store_unorm8_biased(rgba[3]);
        }
        return true;
    case Format::B8G8R8X8_Unorm:
    case Format::B8G8R8X8_Unorm_Srgb:
        for (uint32_t x = 0; x < count; ++x, rgba += 4, out += 4)
        {
            out[0] = store_unorm8_biased(rgba[2]);
            out[1] = store_unorm8_biased(rgba[1]);
            out[2] = store_unorm8_biased(rgba[0]);
            out[3] = 255;
        }
        return true;
    case Format::R8_Unorm:
        for (uint32_t x = 0; x < count; ++x, rgba += 4)
            *out++ = store_unorm8_truncated(rgba[0]);
        return true;
    case Format::R8G8B8A8_Snorm:
        for (uint32_t x = 0; x < count; ++x, rgba += 4, out += 4)
            for (int c = 0; c < 4; ++c)
                out[c] = static_cast<uint8_t>(static_cast<int8_t>(round_even(clamp_signed(rgba[c]) * 127.f)));
        return true;
    case Format::R10G10B10A2_Unorm:
        for (uint32_t x = 0; x < count; ++x, rgba += 4, out += 4)
        {
            const uint32_t r = static_cast<uint32_t>(saturate(rgba[0]) * 1023.f);
            const uint32_t g = static_cast<uint32_t>(saturate(rgba[1]) * 1023.f);
            const uint32_t b = static_cast<uint32_t>(saturate(rgba[2]) * 1023.f);
            const uint32_t a = static_cast<uint32_t>(saturate(rgba[3]) * 3.f);
            write<uint32_t>(out, r | (g << 10) | (b << 20) | (a << 30));
        }
        return true;
    case Format::R16G16B16A16_Float:
    case Format::R16G16B16A16_Unorm:
    case Format::R16G16B16A16_Snorm:
    case Format::R16G16_Float:
    case Format::R16G16_Unorm:
    case Format::R16G16_Snorm:
    case Format::R16_Float:
    case Format::R16_Unorm:
    case Format::R16_Snorm:
    {
        const uint32_t channels = format == Format::R16G16B16A16_Float || format == Format::R16G16B16A16_Unorm
                || format == Format::R16G16B16A16_Snorm
            ? 4
            : (format == Format::R16_Float || format == Format::R16_Unorm || format == Format::R16_Snorm ? 1 : 2);
        const bool half = format == Format::R16G16B16A16_Float || format == Format::R16G16_Float || format == Format::R16_Float;
        const bool snorm = format == Format::R16G16B16A16_Snorm || format == Format::R16G16_Snorm || format == Format::R16_Snorm;
        for (uint32_t x = 0; x < count; ++x, rgba += 4)
        {
            for (uint32_t c = 0; c < channels; ++c, out += 2)
            {
                if (half)
                    write<uint16_t>(out, float_to_half(rgba[c]));
                else if (snorm)
                    write<int16_t>(out, static_cast<int16_t>(round_even(clamp_signed(rgba[c]) * 32767.f)));
                else
                    write<uint16_t>(out, static_cast<uint16_t>(round_even(saturate(rgba[c]) * 65535.f)));
            }
        }
        return true;
    }
    case Format::R32G32_Float:
        for (uint32_t x = 0; x < count; ++x, rgba += 4, out += 8)
            std::memcpy(out, rgba, 8);
        return true;
    case Format::R32_Float:
        for (uint32_t x = 0; x < count; ++x, rgba += 4, out += 4)
            std::memcpy(out, rgba, 4);
        return true;
    case Format::A8_Unorm:
        for (uint32_t x = 0; x < count; ++x, rgba += 4)
            *out++ = store_unorm8_truncated(rgba[3]);
        return true;
    default: return false;
    }
}
}  // namespace detail

bool load_scanline(Format format, const void* source, size_t source_bytes, float* rgba, uint32_t count) noexcept
{
    using namespace detail;
    if (!source || !rgba)
        return false;
    const auto* in = static_cast<const uint8_t*>(source);
    const size_t pixel_bytes = bits_per_pixel(format) / 8;
    if (!pixel_bytes || !can_load(format) || source_bytes < pixel_bytes)
        return false;
    count = static_cast<uint32_t>(std::min<size_t>(count, source_bytes / pixel_bytes));

    switch (format)
    {
    case Format::R32G32B32A32_Float:
        std::memcpy(rgba, in, size_t(count) * 16);
        return true;
    case Format::R32G32B32_Float:
        for (uint32_t x = 0; x < count; ++x, in += 12, rgba += 4)
        {
            rgba[0] = read<float>(in);
            rgba[1] = read<float>(in + 4);
            rgba[2] = read<float>(in + 8);
            rgba[3] = 1.0f;
        }
        return true;
    case Format::R32G32_Float:
        for (uint32_t x = 0; x < count; ++x, in += 8, rgba += 4)
        {
            rgba[0] = read<float>(in);
            rgba[1] = read<float>(in + 4);
            rgba[2] = 0.0f;
            rgba[3] = 1.0f;
        }
        return true;
    case Format::R32_Float:
    case Format::D32_Float:
        for (uint32_t x = 0; x < count; ++x, in += 4, rgba += 4)
        {
            rgba[0] = read<float>(in);
            rgba[1] = rgba[2] = 0.0f;
            rgba[3] = 1.0f;
        }
        return true;
    case Format::R16G16B16A16_Float:
        for (uint32_t x = 0; x < count; ++x, in += 8, rgba += 4)
            for (uint32_t c = 0; c < 4; ++c)
                rgba[c] = half_to_float(read<uint16_t>(in + c * 2));
        return true;
    case Format::R16G16B16A16_Unorm:
        for (uint32_t x = 0; x < count; ++x, in += 8, rgba += 4)
            for (uint32_t c = 0; c < 4; ++c)
                rgba[c] = load_unorm16(read<uint16_t>(in + c * 2));
        return true;
    case Format::R16G16B16A16_Snorm:
        for (uint32_t x = 0; x < count; ++x, in += 8, rgba += 4)
            for (uint32_t c = 0; c < 4; ++c)
                rgba[c] = load_snorm16(read<int16_t>(in + c * 2));
        return true;
    case Format::R16G16_Float:
        for (uint32_t x = 0; x < count; ++x, in += 4, rgba += 4)
        {
            rgba[0] = half_to_float(read<uint16_t>(in));
            rgba[1] = half_to_float(read<uint16_t>(in + 2));
            rgba[2] = 0.0f;
            rgba[3] = 1.0f;
        }
        return true;
    case Format::R16G16_Unorm:
        for (uint32_t x = 0; x < count; ++x, in += 4, rgba += 4)
        {
            rgba[0] = load_unorm16(read<uint16_t>(in));
            rgba[1] = load_unorm16(read<uint16_t>(in + 2));
            rgba[2] = 0.0f;
            rgba[3] = 1.0f;
        }
        return true;
    case Format::R16G16_Snorm:
        for (uint32_t x = 0; x < count; ++x, in += 4, rgba += 4)
        {
            rgba[0] = load_snorm16(read<int16_t>(in));
            rgba[1] = load_snorm16(read<int16_t>(in + 2));
            rgba[2] = 0.0f;
            rgba[3] = 1.0f;
        }
        return true;
    case Format::R16_Float:
        for (uint32_t x = 0; x < count; ++x, in += 2, rgba += 4)
        {
            rgba[0] = half_to_float(read<uint16_t>(in));
            rgba[1] = rgba[2] = 0.0f;
            rgba[3] = 1.0f;
        }
        return true;
    case Format::R16_Unorm:
        for (uint32_t x = 0; x < count; ++x, in += 2, rgba += 4)
        {
            rgba[0] = load_unorm16(read<uint16_t>(in));
            rgba[1] = rgba[2] = 0.0f;
            rgba[3] = 1.0f;
        }
        return true;
    case Format::R16_Snorm:
        for (uint32_t x = 0; x < count; ++x, in += 2, rgba += 4)
        {
            rgba[0] = load_snorm16(read<int16_t>(in));
            rgba[1] = rgba[2] = 0.0f;
            rgba[3] = 1.0f;
        }
        return true;
    case Format::R10G10B10A2_Unorm:
        for (uint32_t x = 0; x < count; ++x, in += 4, rgba += 4)
        {
            const uint32_t v = read<uint32_t>(in);
            rgba[0] = static_cast<float>(v & 0x3ff) * (1.0f / 1023.0f);
            rgba[1] = static_cast<float>((v >> 10) & 0x3ff) * (1.0f / 1023.0f);
            rgba[2] = static_cast<float>((v >> 20) & 0x3ff) * (1.0f / 1023.0f);
            rgba[3] = static_cast<float>(v >> 30) * (1.0f / 3.0f);
        }
        return true;
    case Format::R11G11B10_Float:
        for (uint32_t x = 0; x < count; ++x, in += 4, rgba += 4)
        {
            const uint32_t v = read<uint32_t>(in);
            rgba[0] = unpack_float_unsigned(v & 0x7ff, 6);
            rgba[1] = unpack_float_unsigned((v >> 11) & 0x7ff, 6);
            rgba[2] = unpack_float_unsigned((v >> 22) & 0x3ff, 5);
            rgba[3] = 1.0f;
        }
        return true;
    case Format::R8G8B8A8_Unorm:
    case Format::R8G8B8A8_Unorm_Srgb:
        for (uint32_t x = 0; x < count; ++x, in += 4, rgba += 4)
            for (uint32_t c = 0; c < 4; ++c)
                rgba[c] = load_unorm8(in[c]);
        return true;
    case Format::R8G8B8A8_Snorm:
        for (uint32_t x = 0; x < count; ++x, in += 4, rgba += 4)
            for (uint32_t c = 0; c < 4; ++c)
                rgba[c] = load_snorm8(static_cast<int8_t>(in[c]));
        return true;
    case Format::B8G8R8A8_Unorm:
    case Format::B8G8R8A8_Unorm_Srgb:
        for (uint32_t x = 0; x < count; ++x, in += 4, rgba += 4)
        {
            rgba[0] = load_unorm8(in[2]);
            rgba[1] = load_unorm8(in[1]);
            rgba[2] = load_unorm8(in[0]);
            rgba[3] = load_unorm8(in[3]);
        }
        return true;
    case Format::B8G8R8X8_Unorm:
    case Format::B8G8R8X8_Unorm_Srgb:
        for (uint32_t x = 0; x < count; ++x, in += 4, rgba += 4)
        {
            rgba[0] = load_unorm8(in[2]);
            rgba[1] = load_unorm8(in[1]);
            rgba[2] = load_unorm8(in[0]);
            rgba[3] = 1.0f;
        }
        return true;
    case Format::R8G8_Unorm:
        for (uint32_t x = 0; x < count; ++x, in += 2, rgba += 4)
        {
            rgba[0] = load_unorm8(in[0]);
            rgba[1] = load_unorm8(in[1]);
            rgba[2] = 0.0f;
            rgba[3] = 1.0f;
        }
        return true;
    case Format::R8G8_Snorm:
        for (uint32_t x = 0; x < count; ++x, in += 2, rgba += 4)
        {
            rgba[0] = load_snorm8(static_cast<int8_t>(in[0]));
            rgba[1] = load_snorm8(static_cast<int8_t>(in[1]));
            rgba[2] = 0.0f;
            rgba[3] = 1.0f;
        }
        return true;
    case Format::R8_Unorm:
        for (uint32_t x = 0; x < count; ++x, ++in, rgba += 4)
        {
            rgba[0] = load_unorm8(*in);
            rgba[1] = rgba[2] = 0.0f;
            rgba[3] = 1.0f;
        }
        return true;
    case Format::R8_Snorm:
        for (uint32_t x = 0; x < count; ++x, ++in, rgba += 4)
        {
            rgba[0] = load_snorm8(static_cast<int8_t>(*in));
            rgba[1] = rgba[2] = 0.0f;
            rgba[3] = 1.0f;
        }
        return true;
    case Format::A8_Unorm:
        for (uint32_t x = 0; x < count; ++x, ++in, rgba += 4)
        {
            rgba[0] = rgba[1] = rgba[2] = 0.0f;
            rgba[3] = load_unorm8(*in);
        }
        return true;
    case Format::B5G6R5_Unorm:
        for (uint32_t x = 0; x < count; ++x, in += 2, rgba += 4)
        {
            const uint32_t v = read<uint16_t>(in);
            rgba[0] = static_cast<float>((v >> 11) & 0x1f) * (1.0f / 31.0f);
            rgba[1] = static_cast<float>((v >> 5) & 0x3f) * (1.0f / 63.0f);
            rgba[2] = static_cast<float>(v & 0x1f) * (1.0f / 31.0f);
            rgba[3] = 1.0f;
        }
        return true;
    case Format::B5G5R5A1_Unorm:
        for (uint32_t x = 0; x < count; ++x, in += 2, rgba += 4)
        {
            const uint32_t v = read<uint16_t>(in);
            rgba[0] = static_cast<float>((v >> 10) & 0x1f) * (1.0f / 31.0f);
            rgba[1] = static_cast<float>((v >> 5) & 0x1f) * (1.0f / 31.0f);
            rgba[2] = static_cast<float>(v & 0x1f) * (1.0f / 31.0f);
            rgba[3] = static_cast<float>(v >> 15);
        }
        return true;
    case Format::B4G4R4A4_Unorm:
        for (uint32_t x = 0; x < count; ++x, in += 2, rgba += 4)
        {
            const uint32_t v = read<uint16_t>(in);
            rgba[0] = static_cast<float>((v >> 8) & 0xf) * (1.0f / 15.0f);
            rgba[1] = static_cast<float>((v >> 4) & 0xf) * (1.0f / 15.0f);
            rgba[2] = static_cast<float>(v & 0xf) * (1.0f / 15.0f);
            rgba[3] = static_cast<float>(v >> 12) * (1.0f / 15.0f);
        }
        return true;
    default: return false;
    }
}

namespace detail
{
uint32_t source_bits(SourceKind kind) noexcept
{
    switch (kind)
    {
    case SourceKind::Rgb24: return 24;
    case SourceKind::A8R3G3B2:
    case SourceKind::A8Pal8:
    case SourceKind::B4G4R4A4:
    case SourceKind::B5G6R5:
    case SourceKind::B5G5R5A1:
    case SourceKind::A4B4G4R4:
    case SourceKind::L6V5U5: return 16;
    case SourceKind::R3G3B2:
    case SourceKind::Pal8:
    case SourceKind::A4L4: return 8;
    default: return 0;
    }
}

namespace
{
// One loop over `in_bytes`-sized source pixels into `out_bytes`-sized destination pixels. The row ends with
// whichever side is shorter, as DirectXTex's loops do.
template <size_t In, size_t Out, typename Fn>
bool expand_row(void* destination, size_t destination_bytes, const void* source, size_t source_bytes, Fn&& convert) noexcept
{
    if (source_bytes < In || destination_bytes < Out)
        return false;
    const auto* in = static_cast<const uint8_t*>(source);
    auto* out = static_cast<uint8_t*>(destination);
    const size_t count = std::min(source_bytes / In, destination_bytes / Out);
    for (size_t i = 0; i < count; ++i, in += In, out += Out)
        convert(in, out);
    return true;
}

inline uint32_t alpha_or(bool set_alpha, uint32_t alpha) noexcept
{
    return set_alpha ? 0xff000000u : alpha;
}

inline uint32_t expand_332(uint32_t t) noexcept
{
    const uint32_t t1 = (t & 0xe0) | ((t & 0xe0) >> 3) | ((t & 0xc0) >> 6);
    const uint32_t t2 = ((t & 0x1c) << 11) | ((t & 0x1c) << 8) | ((t & 0x18) << 5);
    const uint32_t t3 = ((t & 0x03) << 22) | ((t & 0x03) << 20) | ((t & 0x03) << 18) | ((t & 0x03) << 16);
    return t1 | t2 | t3;
}
}  // namespace

bool legacy_scanline(SourceKind kind, Format out_format, void* destination, size_t destination_bytes,
    const void* source, size_t source_bytes, const uint32_t* palette, bool set_alpha) noexcept
{
    const bool rgba8 = out_format == Format::R8G8B8A8_Unorm;
    switch (kind)
    {
    case SourceKind::Rgb24:
        if (!rgba8)
            return false;
        // D3DFMT_R8G8B8 is stored blue first.
        return expand_row<3, 4>(destination, destination_bytes, source, source_bytes, [](const uint8_t* in, uint8_t* out) {
            out[0] = in[2];
            out[1] = in[1];
            out[2] = in[0];
            out[3] = 0xff;
        });

    case SourceKind::R3G3B2:
        if (rgba8)
        {
            return expand_row<1, 4>(destination, destination_bytes, source, source_bytes, [](const uint8_t* in, uint8_t* out) {
                write<uint32_t>(out, expand_332(*in) | 0xff000000u);
            });
        }
        if (out_format == Format::B5G6R5_Unorm)
        {
            return expand_row<1, 2>(destination, destination_bytes, source, source_bytes, [](const uint8_t* in, uint8_t* out) {
                const unsigned t = *in;
                const unsigned t1 = ((t & 0xe0u) << 8) | ((t & 0xc0u) << 5);
                const unsigned t2 = ((t & 0x1cu) << 6) | ((t & 0x1cu) << 3);
                const unsigned t3 = ((t & 0x03u) << 3) | ((t & 0x03u) << 1) | ((t & 0x02u) >> 1);
                write<uint16_t>(out, static_cast<uint16_t>(t1 | t2 | t3));
            });
        }
        return false;

    case SourceKind::A8R3G3B2:
        if (!rgba8)
            return false;
        return expand_row<2, 4>(destination, destination_bytes, source, source_bytes, [&](const uint8_t* in, uint8_t* out) {
            const uint32_t t = read<uint16_t>(in);
            write<uint32_t>(out, expand_332(t & 0xff) | alpha_or(set_alpha, (t & 0xff00u) << 16));
        });

    case SourceKind::Pal8:
        if (!rgba8 || !palette)
            return false;
        return expand_row<1, 4>(destination, destination_bytes, source, source_bytes, [&](const uint8_t* in, uint8_t* out) {
            write<uint32_t>(out, palette[*in]);
        });

    case SourceKind::A8Pal8:
        if (!rgba8 || !palette)
            return false;
        return expand_row<2, 4>(destination, destination_bytes, source, source_bytes, [&](const uint8_t* in, uint8_t* out) {
            const uint32_t t = read<uint16_t>(in);
            write<uint32_t>(out, palette[t & 0xff] | alpha_or(set_alpha, (t & 0xff00u) << 16));
        });

    case SourceKind::A4L4:
        if (out_format == Format::B4G4R4A4_Unorm)
        {
            return expand_row<1, 2>(destination, destination_bytes, source, source_bytes, [&](const uint8_t* in, uint8_t* out) {
                const unsigned t = *in;
                const unsigned t1 = t & 0x0fu;
                const unsigned ta = set_alpha ? 0xf000u : ((t & 0xf0u) << 8);
                write<uint16_t>(out, static_cast<uint16_t>(t1 | (t1 << 4) | (t1 << 8) | ta));
            });
        }
        if (rgba8)
        {
            return expand_row<1, 4>(destination, destination_bytes, source, source_bytes, [&](const uint8_t* in, uint8_t* out) {
                const uint32_t t = *in;
                const uint32_t t1 = ((t & 0x0f) << 4) | (t & 0x0f);
                const uint32_t ta = set_alpha ? 0xff000000u : (((t & 0xf0) << 24) | ((t & 0xf0) << 20));
                write<uint32_t>(out, t1 | (t1 << 8) | (t1 << 16) | ta);
            });
        }
        return false;

    case SourceKind::B4G4R4A4:
        if (!rgba8)
            return false;
        return expand_row<2, 4>(destination, destination_bytes, source, source_bytes, [&](const uint8_t* in, uint8_t* out) {
            const uint32_t t = read<uint16_t>(in);
            const uint32_t t1 = ((t & 0x0f00) >> 4) | ((t & 0x0f00) >> 8);
            const uint32_t t2 = ((t & 0x00f0) << 8) | ((t & 0x00f0) << 4);
            const uint32_t t3 = ((t & 0x000f) << 20) | ((t & 0x000f) << 16);
            const uint32_t ta = set_alpha ? 0xff000000u : (((t & 0xf000) << 16) | ((t & 0xf000) << 12));
            write<uint32_t>(out, t1 | t2 | t3 | ta);
        });

    case SourceKind::A4B4G4R4:
        if (!rgba8)
            return false;
        return expand_row<2, 4>(destination, destination_bytes, source, source_bytes, [&](const uint8_t* in, uint8_t* out) {
            const uint32_t t = read<uint16_t>(in);
            const uint32_t t1 = ((t & 0xf000) >> 8) | ((t & 0xf000) >> 12);
            const uint32_t t2 = (t & 0x0f00) | ((t & 0x0f00) << 4);
            const uint32_t t3 = ((t & 0x00f0) << 16) | ((t & 0x00f0) << 12);
            const uint32_t ta = set_alpha ? 0xff000000u : (((t & 0x000f) << 28) | ((t & 0x000f) << 24));
            write<uint32_t>(out, t1 | t2 | t3 | ta);
        });

    case SourceKind::B5G6R5:
        if (!rgba8)
            return false;
        return expand_row<2, 4>(destination, destination_bytes, source, source_bytes, [](const uint8_t* in, uint8_t* out) {
            const uint32_t t = read<uint16_t>(in);
            const uint32_t t1 = ((t & 0xf800) >> 8) | ((t & 0xe000) >> 13);
            const uint32_t t2 = ((t & 0x07e0) << 5) | ((t & 0x0600) >> 5);
            const uint32_t t3 = ((t & 0x001f) << 19) | ((t & 0x001c) << 14);
            write<uint32_t>(out, t1 | t2 | t3 | 0xff000000u);
        });

    case SourceKind::B5G5R5A1:
        if (!rgba8)
            return false;
        return expand_row<2, 4>(destination, destination_bytes, source, source_bytes, [&](const uint8_t* in, uint8_t* out) {
            const uint32_t t = read<uint16_t>(in);
            const uint32_t t1 = ((t & 0x7c00) >> 7) | ((t & 0x7000) >> 12);
            const uint32_t t2 = ((t & 0x03e0) << 6) | ((t & 0x0380) << 1);
            const uint32_t t3 = ((t & 0x001f) << 19) | ((t & 0x001c) << 14);
            const uint32_t ta = set_alpha ? 0xff000000u : ((t & 0x8000) ? 0xff000000u : 0u);
            write<uint32_t>(out, t1 | t2 | t3 | ta);
        });

    case SourceKind::L6V5U5:
        if (!rgba8)
            return false;
        return expand_row<2, 4>(destination, destination_bytes, source, source_bytes, [](const uint8_t* in, uint8_t* out) {
            const uint32_t t = read<uint16_t>(in);
            // Unsigned 6-bit luminance, signed 5-bit bump components, biased to unsigned 8 bits.
            const uint32_t t1 = ((t & 0xFC00) >> 8) | ((t & 0xC000) >> 14);
            constexpr int m = 1 << 4;
            const int8_t v = static_cast<int8_t>(((((t >> 5) & 0x1f) ^ m) - m) + 16);
            const int8_t u = static_cast<int8_t>((((t & 0x1f) ^ m) - m) + 16);
            const auto t2 = static_cast<uint32_t>(u << 3 | u >> 2);
            const auto t3 = static_cast<uint32_t>(v << 3 | v >> 2);
            write<uint32_t>(out, t1 | (t2 << 8) | (t3 << 16) | 0xff000000u);
        });

    case SourceKind::X8L8V8U8:
        if (!rgba8)
            return false;
        return expand_row<4, 4>(destination, destination_bytes, source, source_bytes, [](const uint8_t* in, uint8_t* out) {
            const uint32_t t = read<uint32_t>(in);
            const uint32_t t1 = (t >> 16) & 0xff;
            constexpr int m = 1 << 7;
            const uint32_t v = static_cast<uint32_t>(((((t >> 8) & 0xff) ^ m) - m) + 128);
            const uint32_t u = static_cast<uint32_t>((((t & 0xff) ^ m) - m) + 128);
            write<uint32_t>(out, t1 | (u << 8) | (v << 16) | 0xff000000u);
        });

    case SourceKind::A2W10V10U10:
        if (out_format != Format::R10G10B10A2_Unorm)
            return false;
        return expand_row<4, 4>(destination, destination_bytes, source, source_bytes, [&](const uint8_t* in, uint8_t* out) {
            const uint32_t t = read<uint32_t>(in);
            constexpr int m = 1 << 9;
            const uint32_t w = static_cast<uint32_t>(((((t >> 20) & 0x3ff) ^ m) - m) + 512);
            const uint32_t v = static_cast<uint32_t>(((((t >> 10) & 0x3ff) ^ m) - m) + 512);
            const uint32_t u = static_cast<uint32_t>((((t & 0x3ff) ^ m) - m) + 512);
            const uint32_t ta = set_alpha ? 0xC0000000u : (t & 0xC0000000u);
            write<uint32_t>(out, u | (v << 10) | (w << 20) | ta);
        });

    case SourceKind::Swizzle8888:
        return expand_row<4, 4>(destination, destination_bytes, source, source_bytes, [&](const uint8_t* in, uint8_t* out) {
            const uint32_t t = read<uint32_t>(in);
            const uint32_t t1 = (t & 0x00ff0000) >> 16;
            const uint32_t t2 = (t & 0x000000ff) << 16;
            const uint32_t t3 = t & 0x0000ff00;
            write<uint32_t>(out, t1 | t2 | t3 | (set_alpha ? 0xff000000u : (t & 0xff000000u)));
        });

    case SourceKind::SwizzleRgb10:
        return expand_row<4, 4>(destination, destination_bytes, source, source_bytes, [&](const uint8_t* in, uint8_t* out) {
            const uint32_t t = read<uint32_t>(in);
            const uint32_t t1 = (t & 0x3ff00000) >> 20;
            const uint32_t t2 = (t & 0x000003ff) << 20;
            const uint32_t t3 = t & 0x000ffc00;
            write<uint32_t>(out, t1 | t2 | t3 | (set_alpha ? 0xC0000000u : (t & 0xC0000000u)));
        });

    case SourceKind::SwizzleUyvy:
        return expand_row<4, 4>(destination, destination_bytes, source, source_bytes, [](const uint8_t* in, uint8_t* out) {
            const uint32_t t = read<uint32_t>(in);
            const uint32_t t1 = (t & 0x000000ff) << 8;
            const uint32_t t2 = (t & 0x0000ff00) >> 8;
            const uint32_t t3 = (t & 0x00ff0000) << 8;
            const uint32_t t4 = (t & 0xff000000) >> 8;
            write<uint32_t>(out, t1 | t2 | t3 | t4);
        });

    case SourceKind::None: break;
    }

    // A copy with the alpha forced to opaque, for the formats DirectXTex's CopyScanline knows.
    const size_t pixel_bytes = bits_per_pixel(out_format) / 8;
    if (!pixel_bytes)
        return false;
    const size_t size = std::min(destination_bytes, source_bytes);
    auto* out = static_cast<uint8_t*>(destination);
    const auto* in = static_cast<const uint8_t*>(source);
    if (!set_alpha)
    {
        std::memmove(out, in, size);
        return true;
    }
    const size_t count = size / pixel_bytes;
    switch (out_format)
    {
    case Format::R8G8B8A8_Unorm:
    case Format::R8G8B8A8_Unorm_Srgb:
    case Format::B8G8R8A8_Unorm:
    case Format::B8G8R8A8_Unorm_Srgb:
        for (size_t i = 0; i < count; ++i)
        {
            write<uint32_t>(out + i * 4, (read<uint32_t>(in + i * 4) & 0xffffff) | 0xff000000u);
        }
        return true;
    case Format::R10G10B10A2_Unorm:
        for (size_t i = 0; i < count; ++i)
            write<uint32_t>(out + i * 4, read<uint32_t>(in + i * 4) | 0xC0000000u);
        return true;
    case Format::B5G5R5A1_Unorm:
        for (size_t i = 0; i < count; ++i)
            write<uint16_t>(out + i * 2, static_cast<uint16_t>(read<uint16_t>(in + i * 2) | 0x8000));
        return true;
    case Format::B4G4R4A4_Unorm:
        for (size_t i = 0; i < count; ++i)
            write<uint16_t>(out + i * 2, static_cast<uint16_t>(read<uint16_t>(in + i * 2) | 0xF000));
        return true;
    default: std::memmove(out, in, size); return true;
    }
}
}  // namespace detail
}  // namespace gvk::image
