// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "SkinStrands.h"

#include <algorithm>
#include <array>
#include <bit>
#include <map>
#include <numeric>

namespace xray::render
{
namespace
{
constexpr u32 NO_STRAND = u32(-1);

// configs\engine\torn_limb.ltx.
struct FingerPieces
{
    u32 most, least_places, least_of_largest;
    float beside;

    void Read(const Tuning::Section& in)
    {
        in(most, "most", 2, 16);
        in(least_places, "least_places", 1);
        in(least_of_largest, "least_of_largest", 1);
        in(beside, "beside");
    }
};
const Tuning::Table<FingerPieces> g_finger_pieces{"engine_torn_limb_fingers"};

// Of `offset` what goes across the axis.
Fvector aside(const Fvector& offset, const Fvector& axis)
{
    return Fvector().mad(offset, axis, -offset.dotproduct(axis));
}

struct Hand
{
    struct Node
    {
        Fvector place;
        u32 depth; // of the bone that holds it, below the one the strands are on
        u32 strand{NO_STRAND};
    };
    xr_vector<Node> nodes;
    xr_vector<std::array<u32, 3>> faces;

    // Gives a strand to each separate piece of what the bones from that depth down hold. False when it is all one.
    bool tell_apart(u32 depth, const Fvector& axis);
    // What is above follows the strand it is nearest to along the mesh.
    void spread();
};

bool Hand::tell_apart(const u32 depth, const Fvector& axis)
{
    xr_vector<u32> up(nodes.size());
    std::iota(up.begin(), up.end(), 0u);
    const auto top = [&](u32 node) {
        while (up[node] != node)
            node = up[node] = up[up[node]];
        return node;
    };
    const auto below = [&](const u32 node) { return nodes[node].depth >= depth; };
    for (const auto& face : faces)
    {
        if (!std::ranges::all_of(face, below))
            continue;
        up[top(face[0])] = top(face[1]);
        up[top(face[1])] = top(face[2]);
    }

    struct Piece
    {
        u32 top;
        u32 size{};
        Fvector middle{};
        u32 strand{NO_STRAND};
    };
    xr_vector<Piece> pieces;
    const auto piece_of = [&](const u32 node) { return std::ranges::find(pieces, top(node), &Piece::top); };
    for (u32 node = 0; node < nodes.size(); ++node)
    {
        if (!below(node))
            continue;
        auto piece = piece_of(node);
        if (piece == pieces.end())
            piece = pieces.insert(pieces.end(), Piece{top(node)});
        ++piece->size;
        piece->middle.add(nodes[node].place);
    }
    // A ring or a nail is not a finger, and two pieces one after another are the same one.
    u32 largest = 0;
    for (const Piece& piece : pieces)
        largest = std::max(largest, piece.size);
    const FingerPieces& told_by = *g_finger_pieces;
    std::erase_if(pieces, [&](const Piece& piece) {
        return piece.size < told_by.least_places || piece.size * told_by.least_of_largest < largest;
    });
    u32 count = 0;
    for (auto piece = pieces.begin(); piece != pieces.end(); ++piece)
    {
        piece->middle.div(float(piece->size));
        const auto same = std::find_if(pieces.begin(), piece, [&](const Piece& other) {
            return aside(Fvector().sub(piece->middle, other.middle), axis).magnitude() < told_by.beside;
        });
        piece->strand = same != piece ? same->strand : count++;
    }
    if (count < 2 || count > told_by.most)
        return false;
    for (u32 node = 0; node < nodes.size(); ++node)
        if (below(node))
            if (const auto piece = piece_of(node); piece != pieces.end())
                nodes[node].strand = piece->strand;
    return true;
}

void Hand::spread()
{
    xr_vector<float> way(nodes.size());
    std::ranges::transform(nodes, way.begin(), [](const Node& node) { return node.strand == NO_STRAND ? flt_max : 0.f; });
    const auto follow = [&](const u32 from, const u32 to) {
        if (way[from] == flt_max)
            return false;
        const float length = way[from] + nodes[from].place.distance_to(nodes[to].place);
        if (length >= way[to])
            return false;
        way[to] = length;
        nodes[to].strand = nodes[from].strand;
        return true;
    };
    for (bool changed = true; changed;)
    {
        changed = false;
        for (const auto& face : faces)
            for (u32 i = 0; i < 3; ++i)
            {
                const u32 one = face[i], next = face[(i + 1) % 3];
                changed |= follow(one, next);
                changed |= follow(next, one);
            }
    }
    for (u32 node = 0; node < nodes.size(); ++node)
    {
        if (way[node] != flt_max)
            continue;
        float nearest = flt_max;
        for (u32 other = 0; other < nodes.size(); ++other)
        {
            if (way[other] == flt_max)
                continue;
            if (const float to = nodes[node].place.distance_to_sqr(nodes[other].place); to < nearest)
            {
                nearest = to;
                nodes[node].strand = nodes[other].strand;
            }
        }
    }
}
} // namespace

SkinStrands::SkinStrands(
    const std::span<const SkinCut::Bone> skeleton, const u16 bone, const std::span<const SkinVertex> corners)
{
    constexpr u32 outside = u32(-1);
    xr_vector<u32> depth(skeleton.size(), outside);
    for (u16 below = 0; below < skeleton.size(); ++below)
    {
        u32 steps = 0;
        u16 up = below;
        for (; up < skeleton.size() && up != bone; up = skeleton[up].parent)
            ++steps;
        if (up != bone)
            continue;
        depth[below] = steps;
        m_branch.push_back(below);
    }
    std::ranges::stable_sort(m_branch, {}, [&](const u16 below) { return depth[below]; });
    const u32 deepest = depth[m_branch.back()];
    const Fvector& knuckle = skeleton[bone].place;
    const Fvector axis = Fvector().sub(skeleton[m_branch.back()].place, knuckle).normalize_safe();

    Hand hand;
    std::map<std::array<u32, 3>, u32> known;
    for (size_t face = 0; face + 2 < corners.size(); face += 3)
    {
        std::array<u32, 3> held;
        for (u32 i = 0; i < 3; ++i)
        {
            const SkinVertex& vertex = corners[face + i];
            const u16 strongest = vertex.bone[std::ranges::max_element(vertex.weight) - std::begin(vertex.weight)];
            held[i] = strongest < depth.size() ? depth[strongest] : outside;
        }
        if (std::ranges::contains(held, outside))
            continue;
        std::array<u32, 3>& nodes = hand.faces.emplace_back();
        for (u32 i = 0; i < 3; ++i)
        {
            const Fvector& place = corners[face + i].P;
            const auto [node, fresh] = known.try_emplace(std::bit_cast<std::array<u32, 3>>(place), u32(hand.nodes.size()));
            if (fresh)
                hand.nodes.push_back({place, held[i]});
            nodes[i] = node->second;
        }
    }

    // Gloves hold the fingers together up to the second joint.
    u32 from = 1;
    while (from <= deepest && !hand.tell_apart(from, axis))
        ++from;
    if (from > deepest)
        return;
    hand.spread();

    u32 count = 0;
    for (const Hand::Node& node : hand.nodes)
    {
        m_points.push_back({node.place, node.strand});
        count = std::max(count, node.strand + 1);
    }
    for (u32 strand = 0; strand < count; ++strand)
    {
        Fvector near_knuckle{}, all{};
        u32 near_count = 0, all_count = 0;
        for (const Hand::Node& node : hand.nodes)
        {
            if (node.strand != strand)
                continue;
            const Fvector offset = aside(Fvector().sub(node.place, knuckle), axis);
            all.add(offset);
            ++all_count;
            if (node.depth)
                continue;
            near_knuckle.add(offset);
            ++near_count;
        }
        m_roots.push_back(near_count ? near_knuckle.div(float(near_count)) : all.div(float(all_count)));
        m_roots.back().add(knuckle);
    }
}

u32 SkinStrands::of(const Fvector& place) const
{
    const auto nearest =
        std::ranges::min_element(m_points, {}, [&](const Point& point) { return point.place.distance_to_sqr(place); });
    return nearest != m_points.end() ? nearest->strand : 0;
}

StrandBones::StrandBones(const SkinStrands& strands, xr_vector<SkinCut::Bone>& skeleton)
    : m_strands(strands), m_first(u16(skeleton.size()))
{
    const xr_vector<u16>& branch = strands.branch();
    for (u32 strand = 0; strand < strands.count(); ++strand)
    {
        const u16 begin = u16(skeleton.size());
        const Fvector offset = Fvector().sub(strands.root(strand), skeleton[branch.front()].place);
        for (const u16 bone : branch)
        {
            SkinCut::Bone own = skeleton[bone];
            own.place.add(offset);
            if (bone != branch.front())
                own.parent = u16(begin + (std::ranges::find(branch, own.parent) - branch.begin()));
            skeleton.push_back(own);
        }
    }
}

BoneSet StrandBones::of(const u32 strand) const
{
    BoneSet bones;
    const u32 length = u32(m_strands.branch().size());
    for (u32 i = 0; i < length; ++i)
        bones.set(m_first + strand * length + i);
    return bones;
}

void StrandBones::take(const std::span<SkinVertex> vertices) const
{
    const xr_vector<u16>& branch = m_strands.branch();
    for (SkinVertex& vertex : vertices)
    {
        u32 strand = NO_STRAND;
        for (u16& bone : vertex.bone)
        {
            const auto own = std::ranges::find(branch, bone);
            if (own == branch.end())
                continue;
            if (strand == NO_STRAND)
                strand = m_strands.of(vertex.P);
            bone = u16(m_first + strand * branch.size() + (own - branch.begin()));
        }
    }
}

void StrandBones::give_back(const std::span<SkinVertex> vertices) const
{
    const xr_vector<u16>& branch = m_strands.branch();
    const size_t end = m_first + m_strands.count() * branch.size();
    for (SkinVertex& vertex : vertices)
        for (u16& bone : vertex.bone)
            if (bone >= m_first && bone < end)
                bone = branch[(bone - m_first) % branch.size()];
}
} // namespace xray::render
