// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "TrueType.h"

namespace
{
using FontBytes = std::span<const u8>;

constexpr u32 font_tag(const char (&name)[5])
{
    return u32(u8(name[0])) << 24 | u32(u8(name[1])) << 16 | u32(u8(name[2])) << 8 | u8(name[3]);
}

// Past the end of the table everything reads as zero.
u32 font_u16(FontBytes bytes, size_t at) { return at + 2 <= bytes.size() ? u32(bytes[at]) << 8 | bytes[at + 1] : 0; }
float font_s16(FontBytes bytes, size_t at) { return float(s16(font_u16(bytes, at))); }
u32 font_u32(FontBytes bytes, size_t at) { return font_u16(bytes, at) << 16 | font_u16(bytes, at + 2); }
float font_f2dot14(FontBytes bytes, size_t at) { return font_s16(bytes, at) / 16384.f; }

FontBytes font_part(FontBytes bytes, size_t at, size_t size)
{
    return at <= bytes.size() && size <= bytes.size() - at ? bytes.subspan(at, size) : FontBytes{};
}
FontBytes font_rest(FontBytes bytes, size_t at) { return at <= bytes.size() ? bytes.subspan(at) : FontBytes{}; }

constexpr u32 kMostGlyphPieces = 256;     // of a glyph made of glyphs, on all levels
constexpr u32 kMostGlyphSegments = 16384; // of one glyph
} // namespace

TrueTypeFont::Bytes TrueTypeFont::Table(u32 tag) const
{
    const Bytes file = m_file;
    const u32 count = font_u16(file, 4);
    for (u32 i = 0; i < count; ++i)
        if (const size_t at = 12 + size_t(i) * 16; font_u32(file, at) == tag)
            return font_part(file, font_u32(file, at + 8), font_u32(file, at + 12));
    return {};
}

bool TrueTypeFont::Open(xr_vector<u8>&& file, pcstr& reason)
{
    m_file = std::move(file);
    const u32 kind = font_u32(m_file, 0);
    if (kind == font_tag("OTTO"))
    {
        reason = "its outlines are PostScript ones (CFF); TrueType outlines are read";
        return false;
    }
    if (kind == font_tag("ttcf"))
    {
        reason = "it is a collection of fonts; a font of its own is read";
        return false;
    }
    if (kind != 0x00010000 && kind != font_tag("true"))
    {
        reason = "it is not a TrueType font";
        return false;
    }

    const Bytes head = Table(font_tag("head")), across = Table(font_tag("hhea")), most = Table(font_tag("maxp"));
    const Bytes characters = Table(font_tag("cmap"));
    m_metrics = Table(font_tag("hmtx"));
    m_places = Table(font_tag("loca"));
    m_glyphs = Table(font_tag("glyf"));
    const u32 units = font_u16(head, 18);
    m_glyph_count = font_u16(most, 4);
    m_metric_count = std::min<u32>(font_u16(across, 34), u32(m_metrics.size() / 4));
    if (!units || !m_glyph_count || !m_metric_count || m_places.empty() || m_glyphs.empty())
    {
        reason = "a table of its glyphs is missing or cut short";
        return false;
    }
    m_em = 1.f / float(units);
    m_long_places = font_u16(head, 50) != 0;
    m_ascent = font_s16(across, 4) * m_em;
    m_descent = -font_s16(across, 6) * m_em;

    // Unicode, all of it (format 12) rather than its first plane (format 4).
    m_characters = {};
    for (u32 i = 0, count = font_u16(characters, 2); i < count; ++i)
    {
        const size_t at = 4 + size_t(i) * 8;
        const u32 platform = font_u16(characters, at), encoding = font_u16(characters, at + 2);
        if (platform != 0 && !(platform == 3 && (encoding == 1 || encoding == 10)))
            continue;
        const Bytes table = font_rest(characters, font_u32(characters, at + 4));
        const u32 format = font_u16(table, 0);
        if (format == 12 || (format == 4 && m_characters.empty()))
        {
            m_wide_characters = format == 12;
            m_characters = font_part(table, 0, format == 12 ? font_u32(table, 4) : font_u16(table, 2));
            if (format == 12 && !m_characters.empty())
                break;
        }
    }
    if (m_characters.empty())
    {
        reason = "it does not say which glyph a character of Unicode has";
        return false;
    }
    return true;
}

u32 TrueTypeFont::GlyphOf(char32_t character) const
{
    const Bytes table = m_characters;
    u32 glyph = 0;
    if (m_wide_characters)
    {
        // Ranges in order: the first that ends at the character or after it.
        u32 low = 0, high = std::min(font_u32(table, 12), u32(table.size() / 12));
        while (low < high)
        {
            const u32 middle = (low + high) / 2;
            if (font_u32(table, 16 + size_t(middle) * 12 + 4) < character)
                low = middle + 1;
            else
                high = middle;
        }
        const size_t at = 16 + size_t(low) * 12;
        const u32 first = font_u32(table, at);
        if (at + 12 <= table.size() && character >= first && character <= font_u32(table, at + 4))
            glyph = font_u32(table, at + 8) + (character - first);
    }
    else if (character <= 0xFFFF)
    {
        const size_t doubled = font_u16(table, 6);
        u32 low = 0, high = u32(doubled / 2);
        while (low < high)
        {
            const u32 middle = (low + high) / 2;
            if (font_u16(table, 14 + size_t(middle) * 2) < character)
                low = middle + 1;
            else
                high = middle;
        }
        const size_t starts = 16 + doubled, deltas = starts + doubled, offsets = deltas + doubled, at = size_t(low) * 2;
        const u32 first = font_u16(table, starts + at);
        if (at < doubled && character >= first)
        {
            const u32 delta = font_u16(table, deltas + at), offset = font_u16(table, offsets + at);
            if (!offset)
                glyph = (character + delta) & 0xFFFF;
            else if (glyph = font_u16(table, offsets + at + offset + size_t(character - first) * 2); glyph)
                glyph = (glyph + delta) & 0xFFFF;
        }
    }
    return glyph < m_glyph_count ? glyph : 0;
}

float TrueTypeFont::Advance(u32 glyph) const
{
    return float(font_u16(m_metrics, size_t(std::min(glyph, m_metric_count - 1)) * 4)) * m_em;
}

TrueTypeFont::Bytes TrueTypeFont::GlyphBytes(u32 glyph) const
{
    if (glyph >= m_glyph_count)
        return {};
    size_t from, to;
    if (m_long_places)
    {
        from = font_u32(m_places, size_t(glyph) * 4);
        to = font_u32(m_places, size_t(glyph) * 4 + 4);
    }
    else
    {
        from = size_t(font_u16(m_places, size_t(glyph) * 2)) * 2;
        to = size_t(font_u16(m_places, size_t(glyph) * 2 + 2)) * 2;
    }
    return to > from ? font_part(m_glyphs, from, to - from) : Bytes{};
}

void TrueTypeFont::Outline(u32 glyph, GlyphOutline& outline) const
{
    outline.segments.clear();
    outline.contours.clear();
    Transform units;
    units.xx = units.yy = m_em;
    u32 pieces = 0;
    Append(glyph, units, pieces, outline);
}

void TrueTypeFont::Append(u32 glyph, const Transform& transform, u32& pieces, GlyphOutline& outline) const
{
    const Bytes bytes = GlyphBytes(glyph);
    if (bytes.size() < 10 || ++pieces > kMostGlyphPieces)
        return;
    const int contours = s16(font_u16(bytes, 0));
    if (contours >= 0)
    {
        AppendSimple(bytes, u32(contours), transform, outline);
        return;
    }

    enum : u32
    {
        Words = 1 << 0,
        Offsets = 1 << 1,
        Scale = 1 << 3,
        More = 1 << 5,
        TwoScales = 1 << 6,
        Matrix = 1 << 7,
    };
    size_t at = 10;
    for (u32 flags = More; flags & More && at + 4 <= bytes.size() && pieces < kMostGlyphPieces;)
    {
        flags = font_u16(bytes, at);
        const u32 piece = font_u16(bytes, at + 2);
        at += 4;
        Transform own;
        // Two points of the glyphs to lay on each other are a thing of hinting: the piece stays where it is.
        if (flags & Offsets)
        {
            own.x = flags & Words ? font_s16(bytes, at) : at < bytes.size() ? float(s8(bytes[at])) : 0.f;
            own.y = flags & Words ? font_s16(bytes, at + 2) : at + 1 < bytes.size() ? float(s8(bytes[at + 1])) : 0.f;
        }
        at += flags & Words ? 4 : 2;
        if (flags & Scale)
        {
            own.xx = own.yy = font_f2dot14(bytes, at);
            at += 2;
        }
        else if (flags & TwoScales)
        {
            own.xx = font_f2dot14(bytes, at);
            own.yy = font_f2dot14(bytes, at + 2);
            at += 4;
        }
        else if (flags & Matrix)
        {
            own.xx = font_f2dot14(bytes, at);
            own.xy = font_f2dot14(bytes, at + 2);
            own.yx = font_f2dot14(bytes, at + 4);
            own.yy = font_f2dot14(bytes, at + 6);
            at += 8;
        }

        Transform both;
        both.xx = transform.xx * own.xx + transform.yx * own.xy;
        both.xy = transform.xy * own.xx + transform.yy * own.xy;
        both.yx = transform.xx * own.yx + transform.yx * own.yy;
        both.yy = transform.xy * own.yx + transform.yy * own.yy;
        const Fvector2 moved = transform(own.x, own.y);
        both.x = moved.x;
        both.y = moved.y;
        Append(piece, both, pieces, outline);
    }
}

void TrueTypeFont::AppendSimple(Bytes bytes, u32 contours, const Transform& transform, GlyphOutline& outline) const
{
    if (!contours)
        return;
    struct Point
    {
        Fvector2 at;
        bool on;
    };
    const size_t ends = 10;
    const u32 count = font_u16(bytes, ends + size_t(contours - 1) * 2) + 1;
    size_t at = ends + size_t(contours) * 2;
    at += 2 + font_u16(bytes, at); // the hinting program
    if (at >= bytes.size() || count > kMostGlyphSegments || outline.segments.size() > kMostGlyphSegments)
        return;

    enum : u8
    {
        OnCurve = 1 << 0,
        ShortX = 1 << 1,
        ShortY = 1 << 2,
        Repeated = 1 << 3,
        SameX = 1 << 4, // of a short one: it is positive
        SameY = 1 << 5,
    };
    xr_vector<u8> flags;
    flags.reserve(count);
    while (flags.size() < count)
    {
        if (at >= bytes.size())
            return;
        const u8 flag = bytes[at++];
        u32 times = 1;
        if (flag & Repeated)
            times += at < bytes.size() ? bytes[at++] : 0;
        flags.insert(flags.end(), std::min<size_t>(times, count - flags.size()), flag);
    }

    xr_vector<Fvector2> places(count);
    const auto coordinates = [&](u8 is_short, u8 same, float Fvector2::*axis)
    {
        float value = 0.f;
        for (u32 i = 0; i < count; ++i)
        {
            if (flags[i] & is_short)
            {
                const float step = at < bytes.size() ? float(bytes[at]) : 0.f;
                ++at;
                value += flags[i] & same ? step : -step;
            }
            else if (!(flags[i] & same))
            {
                value += font_s16(bytes, at);
                at += 2;
            }
            places[i].*axis = value;
        }
    };
    coordinates(ShortX, SameX, &Fvector2::x);
    coordinates(ShortY, SameY, &Fvector2::y);

    xr_vector<Point> points;
    u32 first = 0;
    for (u32 contour = 0; contour < contours; ++contour)
    {
        const u32 end = std::min(font_u16(bytes, ends + size_t(contour) * 2) + 1, count);
        if (end <= first)
            continue;
        // A point on the curve lies between every two that are not.
        points.clear();
        for (u32 i = first; i < end; ++i)
        {
            const Point point{transform(places[i].x, places[i].y), (flags[i] & OnCurve) != 0};
            const u32 before = i > first ? i - 1 : end - 1;
            if (!point.on && !(flags[before] & OnCurve))
            {
                const Fvector2 last = transform(places[before].x, places[before].y);
                points.push_back({{(last.x + point.at.x) / 2, (last.y + point.at.y) / 2}, true});
            }
            points.push_back(point);
        }
        first = end;

        const size_t size = points.size();
        size_t start = 0;
        while (start < size && !points[start].on)
            ++start;
        if (size < 2 || start == size)
            continue;
        const size_t kept = outline.segments.size();
        for (size_t i = 0; i < size;)
        {
            const Point& from = points[(start + i) % size];
            const Point& next = points[(start + i + 1) % size];
            const Point& to = next.on ? next : points[(start + i + 2) % size];
            if (!next.on || from.at.x != to.at.x || from.at.y != to.at.y)
                outline.segments.push_back({from.at, next.at, to.at, !next.on});
            i += next.on ? 1 : 2;
        }
        if (outline.segments.size() > kept)
            outline.contours.push_back(u32(outline.segments.size()));
    }
}
