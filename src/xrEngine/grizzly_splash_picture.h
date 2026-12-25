// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// The picture of the splash screen, drawn by the processor. (It opens before the engine's core: nothing here takes the
// engine's allocator or file system.)

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <emmintrin.h>
#include <vector>

struct GrizzlyStroke
{
    float x0, y0, x1, y1, start;
};
#include "grizzly_emblem.inl"

// A stroke grows from its first end over grizzly_stroke_seconds from its start, so the distance to the emblem only shrinks
// as it is traced: every frame brings the distance of the pixels near the pieces just grown up to date. The colour is a
// matter of that distance and of the frame's brightness, and comes from a table made for them.
class SplashPicture
{
    // The look. Lengths are in the emblem's frame (1 = half the window's height): the tube's half-width and the glow's near
    // and far falloffs with their weights; the tube's core is nearly white, its glow violet.
    static constexpr float half_width = 0.0072f;
    static constexpr float glow_near = 0.011f, glow_near_k = 0.60f;
    static constexpr float glow_far = 0.05f, glow_far_k = 0.24f;
    static constexpr float hot[3] = { 0.93f, 0.80f, 1.0f };
    static constexpr float neon[3] = { 0.55f, 0.16f, 1.0f };
    static constexpr float exposure = 1.5f;

    // Beyond this distance the glow adds less than half a step of 8 bits.
    static constexpr float reach = 0.3f;
    // Distances are kept in steps, the last of them for all that is out of reach: a step moves a colour by one of 255 at the most.
    static constexpr int steps = 8192;
    static constexpr float per_unit = float(steps - 1) / reach;
    // The light of a channel is kept in parts of one, as the table over it is made for every new brightness.
    static constexpr float parts = 512.f;
    static constexpr std::uint32_t levels = 2048;

    int m_width, m_height;
    float m_unit; // pixels
    std::vector<std::uint16_t> m_distance;
    std::vector<std::uint32_t> m_pixels;
    std::array<float, std::size(grizzly_strokes)> m_traced{}; // the share of each stroke
    std::array<std::array<std::uint16_t, 3>, steps> m_light;  // by distance
    std::array<std::uint32_t, steps> m_colours;               // the same at m_brightness
    float m_brightness{ -1.f };

public:
    SplashPicture(int width, int height)
        : m_width(width), m_height(height), m_unit(float(height) * 0.5f), m_distance(size_t(width) * height, steps - 1),
          m_pixels(size_t(width) * height)
    {
        const float aa = 1.f / m_unit;
        for (int step = 0; step < steps; ++step)
        {
            const float d = float(step) / per_unit;
            const float core = std::clamp((half_width + aa - d) / (2.f * aa), 0.f, 1.f);
            const float glow = glow_near_k * std::exp(-d / glow_near) + glow_far_k * std::exp(-d / glow_far);
            for (int c = 0; c < 3; ++c)
                m_light[step][c] = std::uint16_t(std::min((core * hot[c] + glow * neon[c]) * exposure * parts + 0.5f, float(levels - 1)));
        }
    }

    [[nodiscard]] std::uint32_t* pixels() { return m_pixels.data(); }

    // The second the last stroke has been traced.
    [[nodiscard]] static float lit_at()
    {
        float last = 0.f;
        for (const GrizzlyStroke& s : grizzly_strokes)
            last = std::max(last, s.start);
        return last + grizzly_stroke_seconds;
    }

    // The strokes traced up to the second t.
    void trace(float t)
    {
        for (size_t i = 0; i < m_traced.size(); ++i)
        {
            const GrizzlyStroke& s = grizzly_strokes[i];
            const float from = m_traced[i], until = std::clamp((t - s.start) / grizzly_stroke_seconds, 0.f, 1.f);
            if (until <= from)
                continue;
            const auto x = [&](float share) { return s.x0 + (s.x1 - s.x0) * share; };
            const auto y = [&](float share) { return s.y0 + (s.y1 - s.y0) * share; };
            add_segment(x(from), y(from), x(until), y(until));
            m_traced[i] = until;
        }
    }

    // The pixels at the brightness w, 0xFFRRGGBB.
    void colour(float w)
    {
        if (w != m_brightness)
        {
            m_brightness = w;
            std::array<std::uint8_t, levels> shades;
            for (std::uint32_t level = 0; level < levels; ++level)
                shades[level] = std::uint8_t((1.f - std::exp(-(float(level) / parts) * w)) * 255.f + 0.5f);
            for (int step = 0; step < steps; ++step)
            {
                const auto& [red, green, blue] = m_light[step];
                m_colours[step] = 0xFF000000u | std::uint32_t(shades[red]) << 16 | std::uint32_t(shades[green]) << 8 | shades[blue];
            }
        }
        const std::uint32_t* const colours = m_colours.data();
        std::ranges::transform(m_distance, m_pixels.data(), [colours](std::uint16_t step) { return colours[step]; });
    }

private:
    // The pixels within reach of the segment a-b take its distance where it is nearer.
    void add_segment(float ax, float ay, float bx, float by)
    {
        const float half_w = float(m_width) * 0.5f, half_h = float(m_height) * 0.5f;
        const int x0 = std::max(int(std::floor((std::min(ax, bx) - reach) * m_unit + half_w)), 0);
        const int x1 = std::min(int(std::ceil((std::max(ax, bx) + reach) * m_unit + half_w)), m_width);
        const int y0 = std::max(int(std::floor(half_h - (std::max(ay, by) + reach) * m_unit)), 0);
        const int y1 = std::min(int(std::ceil(half_h - (std::min(ay, by) - reach) * m_unit)), m_height);
        const float sx = bx - ax, sy = by - ay;
        const float inv = 1.f / std::max(sx * sx + sy * sy, 1e-8f);

        const auto all = [](float v) { return _mm_set1_ps(v); };
        const __m128 zero = _mm_setzero_ps(), one = all(1.f), four = all(4.f), pixel = all(1.f / m_unit);
        const __m128 along_x = all(sx * inv), side_x = all(sx), side_y = all(sy), scale = all(per_unit);
        for (int y = y0; y < y1; ++y)
        {
            const float qy = (half_h - float(y) - 0.5f) / m_unit - ay;
            const __m128 row = all(qy), along_y = all(qy * sy * inv);
            // Four distances, in steps, of the pixels whose middles lie at x from the first end.
            const auto distances = [&](__m128 x) {
                const __m128 qx = _mm_sub_ps(_mm_mul_ps(x, pixel), all(ax));
                const __m128 h = _mm_min_ps(_mm_max_ps(_mm_add_ps(_mm_mul_ps(qx, along_x), along_y), zero), one);
                const __m128 dx = _mm_sub_ps(qx, _mm_mul_ps(side_x, h)), dy = _mm_sub_ps(row, _mm_mul_ps(side_y, h));
                return _mm_cvtps_epi32(_mm_mul_ps(_mm_sqrt_ps(_mm_add_ps(_mm_mul_ps(dx, dx), _mm_mul_ps(dy, dy))), scale));
            };
            __m128 middle = _mm_add_ps(all(float(x0) + 0.5f - half_w), _mm_setr_ps(0.f, 1.f, 2.f, 3.f));
            std::uint16_t* const at = m_distance.data() + size_t(y) * m_width;
            for (int x = x0; x < x1; x += 8)
            {
                const __m128 next = _mm_add_ps(middle, four);
                __m128i found = _mm_packs_epi32(distances(middle), distances(next));
                middle = _mm_add_ps(next, four);

                alignas(16) std::uint16_t few[8];
                const int count = std::min(x1 - x, 8);
                std::uint16_t* const place = count == 8 ? at + x : few;
                if (count < 8)
                    std::copy_n(at + x, count, few);
                found = _mm_min_epi16(found, _mm_loadu_si128(reinterpret_cast<const __m128i*>(place)));
                _mm_storeu_si128(reinterpret_cast<__m128i*>(place), found);
                if (count < 8)
                    std::copy_n(few, count, at + x);
            }
        }
    }
};
