// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "base/combat/Blast.h"

#include <algorithm>

namespace combat
{
namespace
{
// The nodes of Chebyshev's rule: the mean over them is the mean over [-1, 1] for any cubic curve.
constexpr float two_nodes = 0.577350269f;
constexpr float three_nodes = 0.707106781f;

// A thing smaller than this from its middle to the farthest side is looked at in fewer points.
constexpr float small_thing = 0.25f;

// Four corners of a cube no two of which share an edge.
constexpr float corners[4][3] = {{1.f, 1.f, 1.f}, {1.f, -1.f, -1.f}, {-1.f, 1.f, -1.f}, {-1.f, -1.f, 1.f}};
} // namespace

BlastSource BlastSource::box(const Fvector& centre, const Fvector& half)
{
    return {centre, {half.x, 0.f, 0.f}, {0.f, half.y, 0.f}, {0.f, 0.f, half.z}};
}

BlastSource BlastSource::box(const Fmatrix& place, const Fvector& centre, const Fvector& half)
{
    BlastSource source;
    place.transform_tiny(source.centre, centre);
    source.side.mul(place.i, half.x);
    source.up.mul(place.j, half.y);
    source.front.mul(place.k, half.z);
    return source;
}

Fvector BlastSource::point(const u32 i) const
{
    const float(&corner)[3] = corners[i % 4];
    return Fvector(centre)
        .mad(side, two_nodes * corner[0])
        .mad(up, two_nodes * corner[1])
        .mad(front, two_nodes * corner[2]);
}

BlastBody::BlastBody(const Fmatrix& place, const Fvector& centre, const Fvector& half, const float volume)
    : m_axes{place.i, place.j, place.k}, m_half(half)
{
    Fmatrix box = place;
    place.transform_tiny(box.c, centre);
    m_middle = box.c;
    m_to_box.invert(box);

    m_faces.set(half.y * half.z, half.x * half.z, half.x * half.y);
    const float largest = std::max({m_faces.x, m_faces.y, m_faces.z});
    const float whole = half.x * half.y * half.z;
    const float filled = volume > 0.f && volume < whole ? volume / whole : 1.f;
    m_faces.mul(largest > 0.f ? filled / largest : 0.f);

    const float* sizes = &half.x;
    const u32 longest = u32(std::max_element(sizes, sizes + 3) - sizes);
    if (sizes[longest] < small_thing)
    {
        // The corners stand against those of the source, so that neither side leans towards the other.
        m_count = 4;
        for (u32 i = 0; i < 4; ++i)
        {
            const float(&corner)[3] = corners[(i + 1) % 4];
            box.transform_tiny(m_points[i],
                Fvector().set(half.x * corner[0], half.y * corner[2], half.z * corner[1]).mul(two_nodes));
        }
        return;
    }

    m_count = most_points;
    for (u32 i = 0; i < most_points; ++i)
    {
        float at[3];
        at[longest] = (float(i / 4) - 1.f) * three_nodes;
        at[(longest + 1) % 3] = i & 1 ? two_nodes : -two_nodes;
        at[(longest + 2) % 3] = i & 2 ? two_nodes : -two_nodes;
        box.transform_tiny(m_points[i], Fvector().set(half.x * at[0], half.y * at[1], half.z * at[2]));
    }
}

void BlastBody::look_at(std::span<BlastPart> parts)
{
    const auto taken = std::min<size_t>(parts.size(), most_parts);
    std::partial_sort(parts.begin(), parts.begin() + taken, parts.end(),
        [](const BlastPart& a, const BlastPart& b) { return a.volume > b.volume; });
    m_count = u32(taken);
    for (u32 i = 0; i < m_count; ++i)
        m_points[i] = parts[i].centre;
}

bool BlastBody::contains(const Fvector& point) const
{
    Fvector at;
    m_to_box.transform_tiny(at, point);
    return _abs(at.x) <= m_half.x && _abs(at.y) <= m_half.y && _abs(at.z) <= m_half.z;
}

Fvector BlastBody::nearest(const Fvector& point) const
{
    Fvector at;
    m_to_box.transform_tiny(at, point);
    return Fvector(m_middle)
        .mad(m_axes[0], std::clamp(at.x, -m_half.x, m_half.x))
        .mad(m_axes[1], std::clamp(at.y, -m_half.y, m_half.y))
        .mad(m_axes[2], std::clamp(at.z, -m_half.z, m_half.z));
}

float BlastBody::shown(const Fvector& direction) const
{
    return _sqrt(_abs(direction.dotproduct(m_axes[0])) * m_faces.x + _abs(direction.dotproduct(m_axes[1])) * m_faces.y +
        _abs(direction.dotproduct(m_axes[2])) * m_faces.z);
}

bool foot_on(const Fvector& point, const Fvector (&triangle)[3], Fvector& foot, float& distance)
{
    const Fvector first = Fvector().sub(triangle[1], triangle[0]);
    const Fvector second = Fvector().sub(triangle[2], triangle[0]);
    Fvector normal;
    normal.crossproduct(first, second);
    const float area = normal.square_magnitude();
    const Fvector from = Fvector().sub(point, triangle[0]);
    const float above = normal.dotproduct(from);
    if (area <= 0.f || above <= 0.f)
        return false;

    const float s = Fvector().crossproduct(from, second).dotproduct(normal);
    const float t = Fvector().crossproduct(first, from).dotproduct(normal);
    if (s <= 0.f || t <= 0.f || s + t >= area)
        return false;
    distance = above / _sqrt(area);
    foot.mad(point, normal, -above / area);
    return true;
}
} // namespace combat
