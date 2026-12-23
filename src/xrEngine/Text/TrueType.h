// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The outlines of a TrueType font: a character's glyph, its curves and its advance. The file may come from anywhere:
// every offset and count of it is checked before it is used.
#pragma once

#include "xrCore/xr_types.h"
#include "xrCore/_vector2.h"
#include "xrCommon/xr_vector.h"

#include <span>

// A line, or a quadratic curve bent towards `control`.
struct OutlineSegment
{
    Fvector2 from, control, to;
    bool curve;
};

// In units of the em, y up, zero on the line the letters stand on. The contours are closed; what they wind around more
// than nought times is inside.
struct GlyphOutline
{
    xr_vector<OutlineSegment> segments;
    xr_vector<u32> contours; // where each ends in `segments`
};

class TrueTypeFont
{
public:
    // Takes the file. False, with the reason, for one that is not a TrueType font with outlines of its own.
    bool Open(xr_vector<u8>&& file, pcstr& reason);

    // 0: the font has no glyph for the character.
    u32 GlyphOf(char32_t character) const;
    // In em.
    float Advance(u32 glyph) const;
    float Ascent() const { return m_ascent; }   // over the line the letters stand on
    float Descent() const { return m_descent; } // under it, positive
    // Empty for a space, and for a glyph the file spoils.
    void Outline(u32 glyph, GlyphOutline& outline) const;

private:
    using Bytes = std::span<const u8>;
    struct Transform
    {
        float xx{1.f}, xy{}, yx{}, yy{1.f}, x{}, y{};
        Fvector2 operator()(float px, float py) const { return {xx * px + yx * py + x, xy * px + yy * py + y}; }
    };

    Bytes Table(u32 tag) const;
    Bytes GlyphBytes(u32 glyph) const;
    void Append(u32 glyph, const Transform& transform, u32& pieces, GlyphOutline& outline) const;
    void AppendSimple(Bytes bytes, u32 contours, const Transform& transform, GlyphOutline& outline) const;

    xr_vector<u8> m_file;
    Bytes m_characters; // the subtable of cmap in use
    Bytes m_metrics, m_places, m_glyphs;
    u32 m_glyph_count{}, m_metric_count{};
    bool m_wide_characters{}, m_long_places{};
    float m_em{}; // of a unit
    float m_ascent{}, m_descent{};
};
