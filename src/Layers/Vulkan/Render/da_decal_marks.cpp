// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#pragma hdrstop

#include "da_decal_marks.h"

namespace xray::render
{
DecalBox decal_box(const Fvector& point, const Fvector& normal, float size, float angle)
{
    Fvector top{0.f, 1.f, 0.f};
    if (_abs(normal.y) > .99f)
        top.set(1.f, 0.f, 0.f);
    Fvector right, up;
    right.crossproduct(normal, top).normalize();
    up.crossproduct(right, normal);
    const float s = _sin(angle), c = _cos(angle);

    // As deep as it is wide, so the picture bends with the surface; a large one less, or it would reach through the floor
    // it lies on.
    const MarkRules& rules = *g_mark_rules;
    const float depth = size > rules.large_from ? _max(rules.large_from, size * rules.large_depth) : _max(size, rules.least_depth);
    DecalBox box;
    box.x.mul(right, c * size).mad(up, -s * size);
    box.y.mul(right, s * size).mad(up, c * size);
    box.z.mul(normal, -depth);
    box.c = point;
    return box;
}

DecalBox decal_carry(const Fmatrix& transform, const DecalBox& box)
{
    DecalBox out;
    transform.transform_tiny(out.c, box.c);
    transform.transform_dir(out.x, box.x);
    transform.transform_dir(out.z, box.z);
    const float width = box.x.magnitude();
    const float scale = out.x.magnitude() / width;
    out.z.normalize_safe();
    out.x.mad(out.z, -out.z.dotproduct(out.x)).normalize_safe();
    out.y.crossproduct(out.z, out.x);
    out.y.mul(box.y.magnitude() * scale);
    out.x.mul(width * scale);
    out.z.mul(box.z.magnitude() * scale);
    return out;
}

DecalHold DecalHold::of(const SkinVertex (&face)[3], const float (&at)[3])
{
    struct Link
    {
        u16 bone;
        float share;
    } links[3 * kSkinLinks];
    u32 count = 0;
    for (u32 v = 0; v < 3; ++v)
    {
        for (u32 i = 0; i < kSkinLinks; ++i)
        {
            const float share = face[v].weight[i] ? skin_weight(face[v], i) * _max(at[v], 0.f) : 0.f;
            if (share <= 0.f)
                continue;
            Link* const end = links + count;
            Link* const found = std::find_if(links, end, [&](const Link& link) { return link.bone == face[v].bone[i]; });
            if (found == end)
                links[count++] = {face[v].bone[i], share};
            else
                found->share += share;
        }
    }
    std::sort(links, links + count, [](const Link& a, const Link& b) { return a.share > b.share; });
    count = std::min(count, kSkinLinks);
    float sum = 0.f;
    for (u32 i = 0; i < count; ++i)
        sum += links[i].share;

    DecalHold hold;
    hold.bone[0] = face[0].bone[0];
    hold.share[0] = 1.f;
    for (u32 i = 0; i < count; ++i)
    {
        hold.bone[i] = links[i].bone;
        hold.share[i] = links[i].share / sum;
    }
    return hold;
}

void DecalMarks::add(const DecalMark& mark, const Fvector& at)
{
    const u32 budget = g_mark_rules->budget;
    const float same = g_mark_rules->same;
    if (!m_marks.capacity())
    {
        m_marks.reserve(budget);
        m_points.reserve(budget);
    }
    const u32 count = size();
    u32 place = count;
    for (u32 i = 0; i < count; ++i)
    {
        if (m_points[i].similar(at, same) && m_marks[i].look == mark.look && m_marks[i].body == mark.body)
        {
            place = i;
            break;
        }
    }
    if (place == count && count >= budget)
    {
        place = u32(std::min_element(m_marks.begin(), m_marks.end(),
            [](const DecalMark& a, const DecalMark& b) { return a.born < b.born; }) - m_marks.begin());
    }
    if (place == count)
    {
        m_marks.emplace_back();
        m_points.emplace_back();
    }
    m_marks[place] = mark;
    m_marks[place].born = m_born++;
    m_points[place] = at;
}

void DecalMarks::remove(const void* body)
{
    remove_if([body](const DecalMark& mark, const Fvector&) { return mark.body == body; });
}

void DecalMarks::clear()
{
    m_marks.clear();
    m_points.clear();
}

void DecalMarks::drop(u32 i)
{
    m_marks[i] = m_marks.back();
    m_marks.pop_back();
    m_points[i] = m_points.back();
    m_points.pop_back();
}

DecalBlend decal_blend(gvk::LegacyBlend source, gvk::LegacyBlend destination)
{
    // The alpha is the share of the picture.
    if (source == gvk::LEGACY_BLEND_SRCALPHA || (source == gvk::LEGACY_BLEND_ONE && destination == gvk::LEGACY_BLEND_ZERO))
        return {0.f, 0.f, 1.f};
    // The picture multiplied into the surface, twice over or once.
    if (source == gvk::LEGACY_BLEND_DESTCOLOR && destination == gvk::LEGACY_BLEND_SRCCOLOR)
        return {.5f, 1.f, 0.f};
    if ((source == gvk::LEGACY_BLEND_DESTCOLOR && destination == gvk::LEGACY_BLEND_ZERO) ||
        (source == gvk::LEGACY_BLEND_ZERO && destination == gvk::LEGACY_BLEND_SRCCOLOR))
        return {1.f, 1.f, 0.f};
    // Added to it, or lying over it with its own share multiplied in.
    return {0.f, 1.f, 1.f};
}
} // namespace xray::render
