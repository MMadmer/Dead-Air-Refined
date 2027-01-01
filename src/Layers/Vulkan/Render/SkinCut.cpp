// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "SkinCut.h"

#include <algorithm>
#include <array>
#include <bit>
#include <numbers>
#include <unordered_map>

namespace xray::render
{
namespace
{
// The same number from 0 to 1 for the same place, whichever mesh and vertex it is asked for.
float chance(u32 a, u32 b = 0, u32 c = 0)
{
    u32 h = a * 0x9e3779b1u ^ std::rotl(b * 0x85ebca77u, 13) ^ std::rotl(c * 0xc2b2ae3du, 7);
    h = (h ^ h >> 15) * 0x2c1b3c6du;
    h = (h ^ h >> 12) * 0x297a2d39u;
    return float((h ^ h >> 15) & 0xffffff) / float(0x1000000);
}

Fvector direction(const u32 packed)
{
    const auto axis = [&](const u32 shift) { return float(packed >> shift & 1023) / 1023.f * 2 - 1; };
    return {axis(20), axis(10), axis(0)};
}

Fvector cross(const Fvector& a, const Fvector& b) { return Fvector().crossproduct(a, b); }
Fvector from_to(const Fvector& a, const Fvector& b) { return Fvector().sub(b, a); }

// configs\engine\torn_limb.ltx.
struct LimbCut
{
    float ragged, ragged_most, upright, top_least, outer_by_front, outer_by_height;
    float near_joint, least_length, least_area, farthest;

    void Read(const Tuning::Section& in)
    {
        in(ragged, "ragged");
        in(ragged_most, "ragged_most", 0.f, 0.5f);
        in(upright, "upright");
        in(top_least, "top_least");
        in(outer_by_front, "outer_by_front");
        in(outer_by_height, "outer_by_height");
        in(near_joint, "near_joint", EPS);
        in(least_length, "least_length", 0.f);
        in(least_area, "least_area");
        in(farthest, "farthest", 1.f);
    }
};
const Tuning::Table<LimbCut> g_limb_cut{"engine_torn_limb_cut"};

// From the lip over the edge of the skin to the middle of the meat.
struct LimbMeat
{
    static constexpr u32 rings = 5;
    std::array<float, rings> radius, height, follows, ragged;
    std::array<int, rings> on_skin;
    float ragged_aside, middle_depth, picture;
    float widest; // of the rings

    void Read(const Tuning::Section& in)
    {
        in(radius, "radius", EPS, flt_max);
        in(height, "height");
        in(follows, "follows");
        in(ragged, "ragged");
        in(on_skin, "on_skin", 0, 1);
        in(ragged_aside, "ragged_aside");
        in(middle_depth, "middle_depth");
        in(picture, "picture", 0.f, 0.5f);
        widest = *std::ranges::max_element(radius);
    }
};
const Tuning::Table<LimbMeat> g_limb_meat{"engine_torn_limb_meat"};

// The end of a broken bone, from the meat over the ragged edge into the marrow.
struct LimbBone
{
    static constexpr u32 rings = 3;
    std::array<float, rings> radius, height, ragged, shows;
    float marrow, stands, stands_most;
    u32 sides;

    void Read(const Tuning::Section& in)
    {
        in(radius, "radius");
        in(height, "height");
        in(ragged, "ragged");
        in(shows, "shows");
        in(marrow, "marrow");
        in(stands, "stands");
        in(stands_most, "stands_most");
        in(sides, "sides", 3, 64);
    }
};
const Tuning::Table<LimbBone> g_limb_bone{"engine_torn_limb_bone"};
} // namespace

// The bones a vertex hangs on while they are being put together.
struct SkinCut::Links
{
    std::array<std::pair<float, u16>, 2 * kSkinLinks> of{};
    u32 count{};

    void add(const u16 bone, const float weight)
    {
        if (weight <= 0.f)
            return;
        const auto end = of.begin() + count;
        const auto known = std::find_if(of.begin(), end, [&](const auto& link) { return link.second == bone; });
        if (known != end)
            known->first += weight;
        else
            of[count++] = {weight, bone};
    }

    // The strongest of them, one in sum.
    void give(SkinVertex& vertex)
    {
        std::sort(of.begin(), of.begin() + count, std::greater());
        const u32 taken = std::min(count, kSkinLinks);
        float whole = 0.f;
        for (u32 i = 0; i < taken; ++i)
            whole += of[i].first;
        u16 bones[kSkinLinks]{};
        float weights[kSkinLinks]{};
        for (u32 i = 0; i < taken; ++i)
        {
            bones[i] = of[i].second;
            weights[i] = of[i].first / whole;
        }
        skin_set_links(vertex, bones, weights, taken);
    }
};

SkinCut::SkinCut(const std::span<const Bone> skeleton, const BoneSet& gone, const Fvector& front)
    : m_gone(gone), m_front(front), m_holds(skeleton.size()), m_joint_of(skeleton.size(), u16(-1))
{
    const u16 count = u16(skeleton.size());
    // Of a limb that has come off, everything above its first bone is gone.
    u16 first = 0;
    while (first < count && gone.test(first))
        ++first;
    if (first == count)
        return;
    for (u16 bone = skeleton[first].parent; bone < count; bone = skeleton[bone].parent)
        if (!gone.test(bone))
            first = bone;

    for (u16 bone = 0; bone < count; ++bone)
    {
        m_holds[bone] = bone;
        if (!gone.test(bone))
            continue;
        u16 behind = bone, holds = skeleton[bone].parent;
        while (holds < count && gone.test(holds))
            behind = std::exchange(holds, skeleton[holds].parent);
        const bool above = holds < count;
        m_holds[bone] = above ? holds : first;
        m_joint_of[bone] = above ? joint(behind, holds, true, skeleton) : joint(first, first, false, skeleton);
    }
}

u16 SkinCut::joint(const u16 bone, const u16 holds, const bool behind_is_gone, const std::span<const Bone> skeleton)
{
    if (const auto known = std::ranges::find(m_joints, bone, &Joint::bone); known != m_joints.end())
        return u16(known - m_joints.begin());

    // Along the limb: the way to the joint and the way on from it, in equal shares.
    const Fvector& place = skeleton[bone].place;
    Fvector middle{};
    u32 behind = 0;
    for (u16 other = 0; other < skeleton.size(); ++other)
    {
        u16 up = other;
        while (up < skeleton.size() && up != bone)
            up = skeleton[up].parent;
        if (up == bone && other != bone)
        {
            middle.add(skeleton[other].place);
            ++behind;
        }
    }
    Fvector out{};
    if (const u16 parent = skeleton[bone].parent; parent < skeleton.size())
        out = from_to(skeleton[parent].place, place).normalize_safe();
    if (behind)
        out.add(from_to(place, middle.div(float(behind))).normalize_safe());
    out.normalize_safe();
    if (out.square_magnitude() < EPS)
        out.set(0.f, 1.f, 0.f);
    if (!behind_is_gone)
        out.invert();
    m_joints.push_back({bone, holds, place, out, skeleton[bone].slice});
    return u16(m_joints.size() - 1);
}

// The share of a vertex that is left.
float SkinCut::share_of(const SkinVertex& vertex) const
{
    float share = 0.f;
    for (u32 i = 0; i < kSkinLinks; ++i)
        if (!m_gone.test(vertex.bone[i]))
            share += skin_weight(vertex, i);
    return share;
}

// How far from the middle the ragged line between what is left and what is gone goes, in shares: on a wide trunk, where
// one bone gives way to the other slowly, as many centimetres as on an arm.
float SkinCut::ragged_by(const std::span<const SkinVertex> vertices, const std::span<const u16> indices) const
{
    float shares = 0.f, way = 0.f;
    for (size_t face = 0; face + 2 < indices.size(); face += 3)
    {
        for (u32 i = 0; i < 3; ++i)
        {
            const SkinVertex& a = vertices[indices[face + i]];
            const SkinVertex& b = vertices[indices[face + (i + 1) % 3]];
            const float of_a = share_of(a), of_b = share_of(b);
            if (of_a > 0.5f == of_b > 0.5f)
                continue;
            shares += std::abs(of_a - of_b);
            way += from_to(a.P, b.P).magnitude();
        }
    }
    return way > 0.f ? std::min(g_limb_cut->ragged_most, g_limb_cut->ragged * shares / way) : g_limb_cut->ragged_most;
}

u16 SkinCut::joint_of(const SkinVertex& vertex) const
{
    u16 joint = u16(-1), weight = 0;
    for (u32 i = 0; i < kSkinLinks; ++i)
    {
        if (vertex.weight[i] <= weight || !m_gone.test(vertex.bone[i]))
            continue;
        weight = vertex.weight[i];
        joint = m_joint_of[vertex.bone[i]];
    }
    return joint;
}

SkinVertex SkinCut::held(const SkinVertex& vertex) const
{
    if (std::ranges::none_of(vertex.bone, [&](const u16 bone) { return m_gone.test(bone); }))
        return vertex;
    Links links;
    for (u32 i = 0; i < kSkinLinks; ++i)
        links.add(m_holds[vertex.bone[i]], skin_weight(vertex, i));
    SkinVertex out = vertex;
    links.give(out);
    return out;
}

SkinVertex SkinCut::between(const SkinVertex& a, const SkinVertex& b, const float share) const
{
    SkinVertex out;
    out.P.lerp(a.P, b.P, share);
    out.tc.set(a.tc.x + (b.tc.x - a.tc.x) * share, a.tc.y + (b.tc.y - a.tc.y) * share);
    Fvector frame[3];
    for (u32 i = 0; i < 3; ++i)
        frame[i].lerp(direction(a.frame[i]), direction(b.frame[i]), share);
    frame[0].normalize_safe();
    skin_pack_frame(frame, out.frame);
    Links links;
    for (u32 i = 0; i < kSkinLinks; ++i)
    {
        links.add(m_holds[a.bone[i]], skin_weight(a, i) * (1 - share));
        links.add(m_holds[b.bone[i]], skin_weight(b, i) * share);
    }
    links.give(out);
    return out;
}

SkinMesh SkinCut::cut(const std::span<const SkinVertex> vertices, const std::span<const u16> indices)
{
    constexpr u16 none = u16(-1);
    SkinMesh mesh;
    xr_vector<float> left(vertices.size());
    const float ragged = ragged_by(vertices, indices);
    // Above zero for a vertex that is left.
    std::ranges::transform(vertices, left.begin(), [&](const SkinVertex& vertex) {
        const auto bits = [](const float value) { return std::bit_cast<u32>(value); };
        const float aside = 2 * chance(bits(vertex.P.x), bits(vertex.P.y), bits(vertex.P.z)) - 1;
        return share_of(vertex) - 0.5f + ragged * aside;
    });
    xr_vector<u16> kept(vertices.size(), none);
    std::unordered_map<u32, u16> crossed;

    const auto add = [&](const SkinVertex& vertex) {
        mesh.vertices.push_back(vertex);
        return u16(mesh.vertices.size() - 1);
    };
    const auto keep = [&](const u16 vertex) {
        if (kept[vertex] == none)
            kept[vertex] = add(held(vertices[vertex]));
        return kept[vertex];
    };
    // Two triangles meet at the same vertex: it is made from the lesser number to the greater one.
    const auto crossing = [&](u16 a, u16 b) {
        if (a > b)
            std::swap(a, b);
        const auto [at, fresh] = crossed.try_emplace(u32(a) << 16 | b, none);
        if (fresh)
            at->second = add(between(vertices[a], vertices[b], left[a] / (left[a] - left[b])));
        return at->second;
    };

    for (size_t face = 0; face + 2 < indices.size(); face += 3)
    {
        // A mesh as full as sixteen bits can number has no place for the vertices of the cut.
        if (mesh.vertices.size() + 4 >= none)
            break;
        const u16 corner[3] = {indices[face], indices[face + 1], indices[face + 2]};
        const auto stays = [&](const u32 i) { return left[corner[i % 3]] > 0; };
        const u32 staying = stays(0) + stays(1) + stays(2);
        if (!staying)
            continue;
        if (staying == 3)
        {
            for (const u16 vertex : corner)
                mesh.indices.push_back(keep(vertex));
            continue;
        }

        u16 ring[4], around = 0, leaves = 0, enters = 0, joint = none;
        for (u32 i = 0; i < 3; ++i)
        {
            const u16 a = corner[i], b = corner[(i + 1) % 3];
            if (stays(i))
                ring[around++] = keep(a);
            if (stays(i) == stays(i + 1))
                continue;
            (stays(i) ? leaves : enters) = ring[around++] = crossing(a, b);
            if (joint == none)
                joint = joint_of(vertices[stays(i) ? b : a]);
        }
        for (u16 i = 2; i < around; ++i)
            mesh.indices.insert(mesh.indices.end(), {ring[0], ring[i - 1], ring[i]});
        if (joint == none)
            continue;
        m_edges.push_back({mesh.vertices[leaves], mesh.vertices[enters], joint});
        const Fvector& at = vertices[corner[0]].P;
        const Fvector turn = cross(from_to(at, vertices[corner[1]].P), from_to(at, vertices[corner[2]].P));
        for (const u16 vertex : corner)
            m_facing += turn.dotproduct(skin_normal(vertices[vertex]));
    }
    return mesh;
}

SkinMesh SkinCut::flesh() const
{
    SkinMesh flesh;
    for (u16 joint = 0; joint < m_joints.size(); ++joint)
        close(joint, flesh);
    return flesh;
}

std::pair<Fvector, Fvector> SkinCut::lies(const Joint& joint, const Fvector& out) const
{
    constexpr Fvector up{0.f, 1.f, 0.f};
    const auto on_cut = [&](const Fvector& way) { return Fvector().mad(way, out, -out.dotproduct(way)); };
    // Of a trunk that lies the belly is its front. An arm stretched aside has the palm down, a foreleg has it behind.
    const LimbCut& told_by = *g_limb_cut;
    const bool upright = std::abs(out.y) > told_by.upright;
    Fvector top = joint.slice && joint.slice->palm ? (upright ? Fvector(m_front).invert() : Fvector(up).invert()) : m_front;
    if (on_cut(top).magnitude() < told_by.top_least)
        top = upright ? m_front : Fvector(up).invert();
    top = on_cut(top).normalize_safe();

    Fvector outer = cross(top, out);
    const Fvector aside{joint.place.x < 0.f ? -1.f : 1.f, 0.f, 0.f};
    if (outer.dotproduct(aside) + told_by.outer_by_front * outer.dotproduct(m_front) +
            told_by.outer_by_height * outer.dotproduct(up) < 0.f)
        outer.invert();
    return {top, outer};
}

void SkinCut::close(const u16 joint, SkinMesh& flesh) const
{
    constexpr u32 SECTORS = 32;
    const LimbCut& hole = *g_limb_cut;
    const Joint& at = m_joints[joint];

    // The middle of the cut. What hangs far from the joint, a skirt of a coat, has little say in it.
    Fvector centre{};
    float length = 0.f, weight = 0.f;
    for (const Edge& edge : m_edges)
    {
        if (edge.joint != joint)
            continue;
        const float long_ = edge.from.P.distance_to(edge.to.P);
        const Fvector middle = Fvector().lerp(edge.from.P, edge.to.P, 0.5f);
        const float share = long_ / (hole.near_joint + middle.distance_to_sqr(at.place));
        centre.mad(middle, share);
        weight += share;
        length += long_;
    }
    if (length < hole.least_length)
        return;
    centre.div(weight);

    // The plane the cut lies in; that of the joint where the edges do not go round.
    Fvector out{};
    for (const Edge& edge : m_edges)
        if (edge.joint == joint)
            out.add(cross(from_to(centre, edge.from.P), from_to(centre, edge.to.P)));
    if (out.magnitude() < hole.least_area * length * length)
        out = at.out;
    else if (out.normalize().dotproduct(at.out) < 0)
        out.invert();
    const auto [up, outer] = lies(at, out);
    const Fvector right = cross(up, out);
    const float mirrored = right.dotproduct(outer) < 0.f ? -1.f : 1.f;

    // The edge of the skin all round: the outermost there is, short of what flies about.
    struct Rim
    {
        Fvector2 way; // of the sector in the plane
        float radius{}, height{};
        const SkinVertex* near{};
    };
    std::array<Rim, SECTORS> rim;
    const auto flat = [&](const Fvector& place) {
        const Fvector from = from_to(centre, place);
        return Fvector2{from.dotproduct(right), from.dotproduct(up)};
    };
    const auto each_met = [&](const Rim& sector, const auto& visit) {
        for (const Edge& edge : m_edges)
        {
            if (edge.joint != joint)
                continue;
            const Fvector2 a = flat(edge.from.P), b = flat(edge.to.P);
            const float to_a = sector.way.x * a.y - sector.way.y * a.x, to_b = sector.way.x * b.y - sector.way.y * b.x;
            if (to_a > 0 == to_b > 0)
                continue;
            const float share = to_a / (to_a - to_b);
            const float radius = sector.way.x * (a.x + (b.x - a.x) * share) + sector.way.y * (a.y + (b.y - a.y) * share);
            if (radius > 0)
                visit(edge, share, radius);
        }
    };
    xr_vector<float> inner;
    for (u32 i = 0; i < SECTORS; ++i)
    {
        const float angle = float(i) / SECTORS * 2 * std::numbers::pi_v<float>;
        rim[i].way.set(std::cos(angle), std::sin(angle));
        float nearest = flt_max;
        each_met(rim[i], [&](const Edge&, float, const float radius) { nearest = std::min(nearest, radius); });
        if (nearest < flt_max)
            inner.push_back(nearest);
    }
    if (inner.size() < 3)
        return;
    std::ranges::nth_element(inner, inner.begin() + inner.size() / 2);
    const float farthest = hole.farthest * inner[inner.size() / 2];
    for (Rim& sector : rim)
        each_met(sector, [&](const Edge& edge, const float share, const float radius) {
            if (radius <= sector.radius || radius > farthest)
                return;
            sector.radius = radius;
            sector.near = share < 0.5f ? &edge.from : &edge.to;
            sector.height = from_to(centre, Fvector().lerp(edge.from.P, edge.to.P, share)).dotproduct(out);
        });

    // Where the skin is open the edge goes on from one side of the gap to the other.
    const auto first = std::ranges::find_if(rim, [](const Rim& sector) { return sector.near; });
    if (first == rim.end())
        return;
    const u32 begin = u32(first - rim.begin());
    for (u32 i = begin, end = begin + SECTORS; i < end;)
    {
        u32 next = i + 1;
        while (!rim[next % SECTORS].near)
            ++next;
        const Rim &a = rim[i % SECTORS], &b = rim[next % SECTORS];
        for (u32 gap = i + 1; gap < next; ++gap)
        {
            const float share = float(gap - i) / float(next - i);
            Rim& sector = rim[gap % SECTORS];
            sector.radius = a.radius + (b.radius - a.radius) * share;
            sector.height = a.height + (b.height - a.height) * share;
            sector.near = share < 0.5f ? a.near : b.near;
        }
        i = next;
    }
    float size = 0.f, level = 0.f;
    for (const Rim& sector : rim)
    {
        size += sector.radius / SECTORS;
        level += sector.height / SECTORS;
    }

    const LimbMeat& meat = *g_limb_meat;
    const LimbBone& broken = *g_limb_bone;
    constexpr u32 RINGS = LimbMeat::rings, BREAKS = LimbBone::rings;
    const u32 sides = broken.sides;

    const SkinSlice plain = SkinSlice::plain();
    const SkinSlice& slice = at.slice ? *at.slice : plain;
    const u32 base = u32(flesh.vertices.size());
    if (base + RINGS * SECTORS + 1 + slice.bones.size() * (BREAKS * sides + 1) >= u16(-1))
        return;
    // `at_x` and `at_y` are the place in the picture, in the radii of the cut.
    const auto put = [&](const Fvector& where, const float at_x, const float at_y, const SkinVertex* const skin) {
        SkinVertex vertex;
        if (skin)
            vertex = *skin;
        else
            skin_set_links(vertex, &at.holds, nullptr, 1);
        vertex.P = where;
        const float reach = meat.picture / std::max(std::hypot(at_x, at_y), 1.f);
        vertex.tc.set(slice.corner.x + slice.size.x * (0.5f + at_x * reach), slice.corner.y + slice.size.y * (0.5f - at_y * reach));
        flesh.vertices.push_back(vertex);
    };
    const auto place = [&](const Fvector2& way, const float radius, const float height) {
        return Fvector(centre).mad(right, way.x * radius).mad(up, way.y * radius).mad(out, height);
    };
    // Towards the middle the shape of the limb gives way to a round one.
    const auto stretched = [&](const float radius, const float share) {
        return share * (size + (radius - size) * std::min(share, 1.f));
    };
    for (u32 r = 0; r < RINGS; ++r)
    {
        for (u32 i = 0; i < SECTORS; ++i)
        {
            const Rim& sector = rim[i];
            const float aside = 2 * chance(at.bone, r, i) - 1, along = 2 * chance(at.bone, r + RINGS, i) - 1;
            const float height =
                level + (sector.height - level) * meat.follows[r] + size * (meat.height[r] + meat.ragged[r] * along);
            const float radius = stretched(sector.radius, meat.radius[r] + meat.ragged_aside * meat.ragged[r] * aside);
            const float shown = meat.radius[r] / meat.widest;
            put(place(sector.way, radius, height), mirrored * sector.way.x * shown, sector.way.y * shown,
                meat.on_skin[r] ? sector.near : nullptr);
        }
    }
    put(place({1.f, 0.f}, 0.f, level - meat.middle_depth * size), 0.f, 0.f, nullptr);
    for (u32 b = 0; b < slice.bones.size(); ++b)
    {
        const SkinSlice::Bone& bone = slice.bones[b];
        const float stands = std::min(broken.stands_most, broken.stands * std::min(bone.wide, bone.high));
        const auto put_bone = [&](const float aside, const float over, const float height, const float shows, const float angle) {
            const Fvector2 way{std::cos(angle), std::sin(angle)};
            Fvector2 to{mirrored * bone.x + way.x * bone.wide * aside, bone.y + way.y * bone.high * aside};
            const float share = std::hypot(to.x, to.y);
            if (share > EPS_S)
                to.set(to.x / share, to.y / share);
            const float turn = std::atan2(to.y, to.x) / (2 * std::numbers::pi_v<float>) * SECTORS;
            const float before = std::floor(turn);
            const auto rim_at = [&](const float sector) { return rim[u32(int(sector) + int(SECTORS)) % SECTORS].radius; };
            const float edge = rim_at(before) + (rim_at(before + 1.f) - rim_at(before)) * (turn - before);
            put(place(to, stretched(edge, share), level + size * (over * stands + height)),
                bone.x + mirrored * way.x * bone.wide * shows, bone.y + way.y * bone.high * shows, nullptr);
        };
        for (u32 r = 0; r < BREAKS; ++r)
        {
            for (u32 i = 0; i < sides; ++i)
            {
                const float ragged = broken.ragged[r] * (chance(at.bone, 64 + b * BREAKS + r, i) - 0.5f);
                put_bone(broken.radius[r], broken.height[r] + ragged, 0.f, broken.shows[r],
                    float(i) / float(sides) * 2 * std::numbers::pi_v<float>);
            }
        }
        put_bone(0.f, broken.marrow, 0.f, 0.f, 0.f);
    }

    // Normals of the faces that meet at a vertex, together.
    xr_vector<Fvector> normals(flesh.vertices.size() - base, Fvector{});
    const auto face = [&](const u32 a, const u32 b, const u32 c) {
        const Fvector& from = flesh.vertices[base + a].P;
        const Fvector turn =
            cross(from_to(from, flesh.vertices[base + b].P), from_to(from, flesh.vertices[base + c].P));
        for (const u32 vertex : {a, b, c})
            normals[vertex].add(turn);
        const bool same = m_facing >= 0;
        flesh.indices.insert(flesh.indices.end(), {u16(base + a), u16(base + (same ? b : c)), u16(base + (same ? c : b))});
    };
    // Rings one inside another, and the middle of the last of them after it.
    const auto closed = [&](const u32 first, const u32 count, const u32 around) {
        for (u32 r = 0; r < count; ++r)
        {
            for (u32 i = 0; i < around; ++i)
            {
                const u32 a = first + r * around + i, b = first + r * around + (i + 1) % around;
                if (r + 1 == count)
                {
                    face(a, b, first + count * around);
                    continue;
                }
                face(a, b, b + around);
                face(a, b + around, a + around);
            }
        }
    };
    closed(0, RINGS, SECTORS);
    for (u32 b = 0; b < slice.bones.size(); ++b)
        closed(RINGS * SECTORS + 1 + b * (BREAKS * sides + 1), BREAKS, sides);
    for (u32 i = 0; i < normals.size(); ++i)
    {
        Fvector frame[3];
        frame[0] = normals[i].normalize_safe();
        frame[1] = Fvector().mad(right, frame[0], -right.dotproduct(frame[0])).normalize_safe();
        frame[2] = Fvector().mad(up, frame[0], -up.dotproduct(frame[0])).normalize_safe();
        skin_pack_frame(frame, flesh.vertices[base + i].frame);
    }
}
} // namespace xray::render
