// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "DistanceField.h"

namespace glyph_field
{
struct Vec
{
    double x{}, y{};
    Vec operator+(Vec v) const { return {x + v.x, y + v.y}; }
    Vec operator-(Vec v) const { return {x - v.x, y - v.y}; }
    Vec operator*(double k) const { return {x * k, y * k}; }
};
static double dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y; }
static double cross(Vec a, Vec b) { return a.x * b.y - a.y * b.x; }
static double length(Vec v) { return std::sqrt(dot(v, v)); }
static Vec unit(Vec v)
{
    const double l = length(v);
    return l > 0. ? v * (1. / l) : Vec{0., 0.};
}
static Vec vec(const Fvector2& v) { return {v.x, v.y}; }
static double side(double value) { return value < 0. ? -1. : 1.; }

enum Channels : u8
{
    Red = 1,
    Green = 2,
    Blue = 4,
    Yellow = Red | Green,
    Magenta = Red | Blue,
    Cyan = Green | Blue,
    White = Red | Green | Blue,
};

struct Edge
{
    Vec p0, p1, p2;
    bool curve;
    u8 channels;
    Vec low, high; // a box around it
    double away;   // from the middle of a tile
    double bend;   // no point of it is farther from the straight line between its ends

    Vec Direction(double t) const
    {
        if (!curve)
            return p2 - p0;
        const Vec d = (p1 - p0) * (1. - t) + (p2 - p1) * t;
        return d.x == 0. && d.y == 0. ? p2 - p0 : d;
    }
    Vec At(double t) const
    {
        return curve ? p0 * ((1. - t) * (1. - t)) + p1 * (2. * t * (1. - t)) + p2 * (t * t) : p0 + (p2 - p0) * t;
    }
    void Box()
    {
        low = {std::min({p0.x, p1.x, p2.x}), std::min({p0.y, p1.y, p2.y})};
        high = {std::max({p0.x, p1.x, p2.x}), std::max({p0.y, p1.y, p2.y})};
        bend = curve ? length(p1 - (p0 + p2) * .5) * .5 : 0.;
    }
    // No nearer than this.
    double Beyond(Vec p) const
    {
        const double x = std::max({low.x - p.x, 0., p.x - high.x}), y = std::max({low.y - p.y, 0., p.y - high.y});
        return std::sqrt(x * x + y * y);
    }
    // How far the straight line between its ends is.
    double FromChord(Vec p) const
    {
        const Vec d = p2 - p0, from = p - p0;
        const double whole = dot(d, d);
        return length(from - d * (whole > 0. ? std::clamp(dot(from, d) / whole, 0., 1.) : 0.));
    }
};

// Positive on the right of the edge. Of two edges that meet in the nearest point, the one that is more across the way to
// it is the nearer.
struct Distance
{
    double value{-1e30}, along{1.};
    bool Nearer(const Distance& d) const
    {
        const double a = std::abs(value), b = std::abs(d.value);
        return a < b || (a == b && along < d.along);
    }
};

// The real roots of x^3 a + x^2 b + x c + d.
static u32 roots(double a, double b, double c, double d, double (&x)[3])
{
    const auto quadratic = [&](double k2, double k1, double k0) -> u32
    {
        if (k2 == 0. || std::abs(k1) > 1e12 * std::abs(k2))
        {
            if (k1 == 0.)
                return 0;
            x[0] = -k0 / k1;
            return 1;
        }
        const double under = k1 * k1 - 4. * k2 * k0;
        if (under < 0.)
            return 0;
        const double root = std::sqrt(under);
        x[0] = (-k1 + root) / (2. * k2);
        x[1] = (-k1 - root) / (2. * k2);
        return 2;
    };
    if (a == 0. || std::abs(b) > 1e6 * std::abs(a))
        return quadratic(b, c, d);

    b /= a;
    c /= a;
    d /= a;
    const double q = (b * b - 3. * c) / 9., r = (b * (2. * b * b - 9. * c) + 27. * d) / 54.;
    if (r * r < q * q * q)
    {
        // The three lie a third of a turn from each other.
        const double third = std::cos(std::acos(std::clamp(r / std::sqrt(q * q * q), -1., 1.)) / 3.);
        const double k = -2. * std::sqrt(q), off = std::sqrt(3. * (1. - third * third));
        x[0] = k * third - b / 3.;
        x[1] = k * -.5 * (third + off) - b / 3.;
        x[2] = k * -.5 * (third - off) - b / 3.;
        return 3;
    }
    const double u = -side(r) * std::cbrt(std::abs(r) + std::sqrt(r * r - q * q * q)), v = u == 0. ? 0. : q / u;
    x[0] = u + v - b / 3.;
    x[1] = -.5 * (u + v) - b / 3.;
    return u == v ? 2 : 1;
}

// `t`: where on the edge the nearest point lies, outside of nought to one past its ends.
static Distance distance_to(const Edge& e, Vec p, double& t)
{
    const Vec from = p - e.p0, to = p - e.p2;
    if (!e.curve)
    {
        const Vec d = e.p2 - e.p0;
        t = dot(from, d) / dot(d, d);
        const Vec end = t > .5 ? to : from;
        const double away = length(end);
        if (t > 0. && t < 1.)
            if (const double off = cross(from, d) / length(d); std::abs(off) < away)
                return {off, 0.};
        return {side(cross(from, d)) * away, std::abs(dot(unit(d), unit(end)))};
    }

    const Vec first = e.Direction(0.), last = e.Direction(1.);
    double best = side(cross(from, first)) * length(from);
    t = dot(from, first) / dot(first, first);
    if (const double away = length(to); away < std::abs(best))
    {
        best = side(cross(to, last)) * away;
        t = dot(p - e.p1, last) / dot(last, last);
    }
    const Vec qa = e.p0 - p, ab = e.p1 - e.p0, br = e.p2 - e.p1 - ab;
    double x[3];
    const u32 count = roots(dot(br, br), 3. * dot(ab, br), 2. * dot(ab, ab) + dot(qa, br), dot(qa, ab), x);
    for (u32 i = 0; i < count; ++i)
    {
        if (x[i] <= 0. || x[i] >= 1.)
            continue;
        const Vec off = p - e.At(x[i]);
        if (const double away = length(off); away <= std::abs(best))
        {
            best = side(cross(off, e.Direction(x[i]))) * away;
            t = x[i];
        }
    }
    if (t >= 0. && t <= 1.)
        return {best, 0.};
    return {best, std::abs(t < .5 ? dot(unit(first), unit(from)) : dot(unit(last), unit(to)))};
}

// Past an end of the edge the distance is that to the line which goes on from it, so that two edges which meet in a
// corner keep it sharp.
static double to_the_line(const Edge& e, Vec p, double t, double distance)
{
    if (t < 0. || t > 1.)
    {
        const Vec along = unit(e.Direction(t < 0. ? 0. : 1.)), off = p - (t < 0. ? e.p0 : e.p2);
        const double before = dot(off, along);
        if (t < 0. ? before < 0. : before > 0.)
            if (const double line = cross(off, along); std::abs(line) <= std::abs(distance))
                return line;
    }
    return distance;
}

// Two edges that meet in a corner share one channel.
static void colour(std::span<Edge> contour)
{
    constexpr double kSmooth = .1411; // the sine of eight degrees
    const u32 count = u32(contour.size());
    xr_vector<u32> corners;
    for (u32 i = 0; i < count; ++i)
    {
        const Vec before = unit(contour[(i + count - 1) % count].Direction(1.)), after = unit(contour[i].Direction(0.));
        if (dot(before, after) <= 0. || std::abs(cross(before, after)) > kSmooth)
            corners.push_back(i);
    }

    if (corners.empty())
    {
        for (Edge& e : contour)
            e.channels = White;
        return;
    }
    if (corners.size() == 1)
    {
        constexpr u8 thirds[] = {Magenta, White, Yellow};
        for (u32 i = 0; i < count; ++i)
            contour[(corners[0] + i) % count].channels = count < 3 ? thirds[i * 2] : thirds[i * 3 / count];
        return;
    }
    constexpr u8 turns[] = {Cyan, Magenta, Yellow};
    const u32 last = u32(corners.size()) - 1;
    for (u32 c = 0; c <= last; ++c)
    {
        // The last one differs from the first as well.
        const u8 channels = c == last && c % 3 == 0 ? turns[1] : turns[c % 3];
        const u32 end = c == last ? corners[0] + count : corners[c + 1];
        for (u32 i = corners[c]; i < end; ++i)
            contour[i % count].channels = channels;
    }
}

// Halves a contour's edges until it has enough of them to colour.
static void split(xr_vector<Edge>& edges, size_t first)
{
    while (edges.size() - first < 3)
    {
        const size_t count = edges.size() - first;
        for (size_t i = 0; i < count; ++i)
        {
            const Edge e = edges[first + i * 2];
            const Vec middle = e.At(.5);
            Edge one = e, two = e;
            one.p2 = two.p0 = middle;
            one.p1 = e.curve ? (e.p0 + e.p1) * .5 : middle;
            two.p1 = e.curve ? (e.p1 + e.p2) * .5 : middle;
            edges[first + i * 2] = one;
            edges.insert(edges.begin() + ptrdiff_t(first + i * 2 + 1), two);
        }
    }
}

// How many times the outline goes around the points of a row, left to right.
struct Crossing
{
    double x;
    int turn;
};
static void cross_row(std::span<const Edge> edges, double y, xr_vector<Crossing>& crossings)
{
    crossings.clear();
    for (const Edge& e : edges)
    {
        if (y < e.low.y || y > e.high.y)
            continue;
        // The curve in parts that go one way.
        double cuts[3] = {0., 1., 1.};
        if (e.curve)
            if (const double bend = e.p0.y - 2. * e.p1.y + e.p2.y; bend != 0.)
                if (const double top = (e.p0.y - e.p1.y) / bend; top > 0. && top < 1.)
                    cuts[1] = top;
        for (u32 i = 0; i < 2; ++i)
        {
            double low = cuts[i], high = cuts[i + 1];
            if (low == high)
                continue;
            const double a = e.At(low).y, b = e.At(high).y;
            if ((a <= y) == (b <= y))
                continue;
            // The root on the side of the curve's top where it rises, or falls, as this part does.
            const double way = a <= y ? 1. : -1., k2 = e.p0.y - 2. * e.p1.y + e.p2.y, k1 = e.p1.y - e.p0.y, k0 = e.p0.y - y;
            const double root = way * std::sqrt(std::max(k1 * k1 - k2 * k0, 0.));
            double t = low;
            if (!e.curve)
                t = k0 / (e.p0.y - e.p2.y);
            else if (k1 * way < 0.)
                t = (root - k1) / k2;
            else if (k1 + root != 0.)
                t = -k0 / (k1 + root);
            crossings.push_back({e.At(std::clamp(t, low, high)).x, a <= y ? 1 : -1});
        }
    }
    std::sort(crossings.begin(), crossings.end(), [](const Crossing& a, const Crossing& b) { return a.x < b.x; });
}

static float middle_of(const Fvector4& v) { return std::max(std::min(v.x, v.y), std::min(std::max(v.x, v.y), v.z)); }

// Between two texels whose channels cross on their own the middle one shows an edge that is not there: such a texel
// gives its corner up.
static void drop_false_edges(xr_vector<Fvector4>& field, u32 width, u32 height)
{
    constexpr float kStep = 1.001f / float(GlyphField::Range);
    const auto clash = [&](const Fvector4& a, const Fvector4& b, float step)
    {
        if ((std::abs(b.x - a.x) >= step) + (std::abs(b.y - a.y) >= step) + (std::abs(b.z - a.z) >= step) < 2)
            return false;
        // The channels by how much they differ. Two that do by more than the way between the texels: of the pair the
        // texel farther from the outline is the false one.
        float a0 = a.x, a1 = a.y, a2 = a.z, b0 = b.x, b1 = b.y, b2 = b.z;
        if (std::abs(b0 - a0) < std::abs(b1 - a1))
        {
            std::swap(a0, a1);
            std::swap(b0, b1);
        }
        if (std::abs(b1 - a1) < std::abs(b2 - a2))
        {
            std::swap(a1, a2);
            std::swap(b1, b2);
            if (std::abs(b0 - a0) < std::abs(b1 - a1))
            {
                std::swap(a0, a1);
                std::swap(b0, b1);
            }
        }
        return !(b0 == b1 && b0 == b2) && std::abs(a2 - .5f) >= std::abs(b2 - .5f);
    };
    xr_vector<u32> bad;
    for (u32 y = 0; y < height; ++y)
        for (u32 x = 0; x < width; ++x)
        {
            const u32 at = y * width + x;
            const Fvector4& own = field[at];
            const auto with = [&](int dx, int dy)
            {
                const u32 nx = u32(int(x) + dx), ny = u32(int(y) + dy);
                return nx < width && ny < height && clash(own, field[ny * width + nx], dx && dy ? kStep * 1.42f : kStep);
            };
            if (with(-1, 0) || with(1, 0) || with(0, -1) || with(0, 1) || with(-1, -1) || with(1, -1) || with(-1, 1) || with(1, 1))
                bad.push_back(at);
        }
    for (const u32 at : bad)
        field[at].x = field[at].y = field[at].z = middle_of(field[at]);
}
} // namespace glyph_field

GlyphField DrawGlyphField(const GlyphOutline& outline)
{
    using namespace glyph_field;

    GlyphField glyph;
    xr_vector<Edge> edges;
    edges.reserve(outline.segments.size() + 8);
    double area = 0.;
    u32 first = 0;
    for (const u32 end : outline.contours)
    {
        const size_t begin = edges.size();
        for (u32 i = first; i < end; ++i)
        {
            const OutlineSegment& s = outline.segments[i];
            Edge e{vec(s.from), vec(s.control), vec(s.to), s.curve, White};
            // A curve whose bend lies on an end or on the line is a line.
            if (e.curve && std::abs(cross(e.p1 - e.p0, e.p2 - e.p0)) < 1e-9)
                e.curve = false;
            if (!e.curve)
                e.p1 = e.p2;
            if (e.p0.x == e.p2.x && e.p0.y == e.p2.y && !e.curve)
                continue;
            edges.push_back(e);
            area += cross(e.p0, e.p1) + cross(e.p1, e.p2);
        }
        first = end;
        if (edges.size() == begin)
            continue;
        split(edges, begin);
        colour(std::span(edges).subspan(begin));
    }
    if (edges.empty())
        return glyph;

    Vec low = edges[0].p0, high = low;
    for (Edge& e : edges)
    {
        e.Box();
        low = {std::min(low.x, e.low.x), std::min(low.y, e.low.y)};
        high = {std::max(high.x, e.high.x), std::max(high.y, e.high.y)};
    }
    constexpr double texel = 1. / GlyphField::TexelsAnEm, margin = (GlyphField::Range * .5 + .5) * texel;
    glyph.width = std::min(u32(std::ceil((high.x - low.x + 2. * margin) / texel)), GlyphField::LargestSide);
    glyph.height = std::min(u32(std::ceil((high.y - low.y + 2. * margin) / texel)), GlyphField::LargestSide);
    const double left = low.x - margin, top = high.y + margin;
    glyph.left = float(left);
    glyph.top = float(top);
    glyph.right = float(left + glyph.width * texel);
    glyph.bottom = float(top - glyph.height * texel);

    // The outer contour of a TrueType glyph goes clockwise, of others it may go the other way.
    const double way = area > 0. ? -1. : 1.;
    const double reach = GlyphField::Range * texel;
    xr_vector<Fvector4> field(size_t(glyph.width) * glyph.height);

    // Square tiles of texels, each with the edges that may be the nearest one of a channel somewhere in it.
    constexpr u32 kTile = 4;
    constexpr double tile_radius = kTile * texel * .7072;
    const u32 across = (glyph.width + kTile - 1) / kTile;
    xr_vector<const Edge*> near_edges;
    xr_vector<u32> tiles(across + 1); // where each of a row begins in near_edges; an empty one lies out of the field's range
    const auto cull = [&](u32 top_row)
    {
        near_edges.clear();
        for (u32 t = 0; t < across; ++t)
        {
            tiles[t] = u32(near_edges.size());
            const Vec middle{left + (t + .5) * kTile * texel, top - (top_row + kTile * .5) * texel};
            double farthest[3]{1e30, 1e30, 1e30}, nearest = 1e30;
            for (Edge& e : edges)
            {
                e.away = e.FromChord(middle);
                nearest = std::min(nearest, e.away - e.bend);
                for (u32 c = 0; c < 3; ++c)
                    if (e.channels & 1 << c)
                        farthest[c] = std::min(farthest[c], e.away + e.bend);
            }
            if (nearest > reach * .5 + tile_radius)
                continue;
            for (const Edge& e : edges)
            {
                double most = 0.;
                for (u32 c = 0; c < 3; ++c)
                    if (e.channels & 1 << c)
                        most = std::max(most, farthest[c]);
                if (e.away - e.bend <= most + 2. * tile_radius)
                    near_edges.push_back(&e);
            }
        }
        tiles[across] = u32(near_edges.size());
    };

    xr_vector<Crossing> crossings;
    for (u32 row = 0; row < glyph.height; ++row)
    {
        if (row % kTile == 0)
            cull(row);
        const double y = top - (row + .5) * texel;
        cross_row(edges, y, crossings);
        size_t passed = 0;
        int turns = 0;
        const Edge* last[3]{};
        for (u32 column = 0; column < glyph.width; ++column)
        {
            const Vec p{left + (column + .5) * texel, y};
            for (; passed < crossings.size() && crossings[passed].x <= p.x; ++passed)
                turns += crossings[passed].turn;

            const std::span<const Edge* const> close{
                near_edges.data() + tiles[column / kTile], near_edges.data() + tiles[column / kTile + 1]};
            if (close.empty())
            {
                const float all_of = turns ? 1.f : 0.f;
                field[size_t(row) * glyph.width + column].set(all_of, all_of, all_of, all_of);
                continue;
            }

            Distance best[3], all;
            const Edge* of[3]{};
            double at[3]{};
            const auto look = [&](const Edge& e)
            {
                double worst = 0.;
                for (u32 c = 0; c < 3; ++c)
                    if (e.channels & 1 << c)
                        worst = std::max(worst, std::abs(best[c].value));
                if (e.Beyond(p) > worst)
                    return;
                double t;
                const Distance d = distance_to(e, p, t);
                if (d.Nearer(all))
                    all = d;
                for (u32 c = 0; c < 3; ++c)
                    if (e.channels & 1 << c && d.Nearer(best[c]))
                    {
                        best[c] = d;
                        of[c] = &e;
                        at[c] = t;
                    }
            };
            // The edges of the texel before are likely the nearest again, and the rest is out of question at once.
            const auto known = [&last](const Edge* e) { return e == last[0] || e == last[1] || e == last[2]; };
            for (u32 c = 0; c < 3; ++c)
                if (last[c] && std::find(last, last + c, last[c]) == last + c)
                    look(*last[c]);
            for (const Edge* e : close)
                if (!known(e))
                    look(*e);
            std::copy(std::begin(of), std::end(of), last);

            float values[3];
            for (u32 c = 0; c < 3; ++c)
                values[c] = of[c] ? float(way * to_the_line(*of[c], p, at[c], best[c].value) / reach + .5) : 0.f;
            const float inside = turns ? 1.f : -1.f;
            const float distance = float(std::abs(all.value) / reach) * inside + .5f;
            Fvector4 texel_of;
            texel_of.set(values[0], values[1], values[2], distance);
            // Where contours overlap the nearest edge may be one inside the letter.
            if ((middle_of(texel_of) - .5f) * inside < 0.f)
                texel_of.set(distance, distance, distance, distance);
            field[size_t(row) * glyph.width + column] = texel_of;
        }
    }
    drop_false_edges(field, glyph.width, glyph.height);

    glyph.texels.resize(field.size());
    for (size_t i = 0; i < field.size(); ++i)
    {
        const auto byte = [](float v) { return u32(std::clamp(v, 0.f, 1.f) * 255.f + .5f); };
        const Fvector4& v = field[i];
        glyph.texels[i] = byte(v.x) | byte(v.y) << 8 | byte(v.z) << 16 | byte(v.w) << 24;
    }
    return glyph;
}
