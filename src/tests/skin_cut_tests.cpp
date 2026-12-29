// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The skin of a body cut where a limb has come off (Render/SkinCut.h): what is left of the mesh, what it hangs on, and
// the flesh that closes the hole.

#include "xrCore/xrCore.h"
#include "Layers/Vulkan/Render/SkinStrands.h"

#include "check.h"

#include <cmath>
#include <map>
#include <numbers>

using namespace xray::render;

namespace
{
constexpr u16 NONE = u16(-1);
constexpr u32 ROUND = 24, RINGS = 41;
constexpr float RADIUS = 0.05f, LONG = 1.f;

// A limb along x: a trunk to 0.5 and what hangs on it from there on, then a hand from 0.8.
const SkinCut::Bone SKELETON[] = {
    {NONE, {0.f, 0.f, 0.f}}, {0, {0.1f, 0.f, 0.f}}, {1, {0.5f, 0.f, 0.f}}, {2, {0.8f, 0.f, 0.f}}};

// A pipe with rounds of vertices, whose corners go round the normal the right-handed way or the other.
SkinMesh pipe(const bool right_handed, const float radius = RADIUS)
{
    SkinMesh mesh;
    for (u32 r = 0; r < RINGS; ++r)
    {
        const float x = LONG * float(r) / (RINGS - 1);
        for (u32 i = 0; i < ROUND; ++i)
        {
            const float angle = float(i) / ROUND * 2 * std::numbers::pi_v<float>;
            SkinVertex v{};
            v.P.set(x, radius * std::cos(angle), radius * std::sin(angle));
            v.tc.set(x, float(i) / ROUND);
            const Fvector frame[3] = {{0.f, std::cos(angle), std::sin(angle)}, {1.f, 0.f, 0.f}, {0.f, 0.f, 1.f}};
            skin_pack_frame(frame, v.frame);
            // It bends over ten centimetres round each joint.
            const float to_limb = std::clamp((x - 0.45f) / 0.1f, 0.f, 1.f), to_hand = std::clamp((x - 0.75f) / 0.1f, 0.f, 1.f);
            const u16 bones[] = {1, 2, 3};
            const float weights[] = {1 - to_limb, to_limb - to_hand, to_hand};
            skin_set_links(v, bones, weights, 3);
            mesh.vertices.push_back(v);
        }
    }
    for (u32 r = 0; r + 1 < RINGS; ++r)
    {
        for (u32 i = 0; i < ROUND; ++i)
        {
            const u16 a = u16(r * ROUND + i), b = u16(r * ROUND + (i + 1) % ROUND), c = u16(a + ROUND), d = u16(b + ROUND);
            if (right_handed)
                mesh.indices.insert(mesh.indices.end(), {a, b, d, a, d, c});
            else
                mesh.indices.insert(mesh.indices.end(), {a, d, b, a, c, d});
        }
    }
    return mesh;
}

BoneSet bones(std::initializer_list<u16> list)
{
    BoneSet set;
    for (const u16 bone : list)
        set.set(bone);
    return set;
}

Fvector turn(const SkinMesh& mesh, const size_t face)
{
    const Fvector &a = mesh.vertices[mesh.indices[face]].P, &b = mesh.vertices[mesh.indices[face + 1]].P,
                  &c = mesh.vertices[mesh.indices[face + 2]].P;
    return Fvector().crossproduct(Fvector().sub(b, a), Fvector().sub(c, a));
}

void sound(const SkinMesh& mesh, const BoneSet& gone)
{
    CHECK(mesh.indices.size() % 3 == 0 && !mesh.indices.empty());
    for (const u16 index : mesh.indices)
        CHECK(index < mesh.vertices.size());
    for (const SkinVertex& v : mesh.vertices)
    {
        u32 whole = 0;
        for (u32 i = 0; i < kSkinLinks; ++i)
        {
            whole += v.weight[i];
            CHECK(!v.weight[i] || !gone.test(v.bone[i]));
        }
        CHECK(whole == 65535);
        CHECK(std::isfinite(v.P.x) && std::isfinite(v.P.y) && std::isfinite(v.P.z));
    }
}
} // namespace

TEST(skin_cut, a_limb_and_its_stump)
{
    for (const bool right_handed : {true, false})
    {
        const SkinMesh whole = pipe(right_handed);
        const BoneSet limb = bones({2, 3}), body = bones({0, 1});
        for (const bool stump : {true, false})
        {
            const BoneSet& gone = stump ? limb : body;
            SkinCut cut(SKELETON, gone);
            const SkinMesh left = cut.cut(whole.vertices, whole.indices);
            sound(left, gone);
            // The line runs near the joint, on the right side of it.
            float edge = stump ? 0.f : LONG;
            for (const SkinVertex& v : left.vertices)
                edge = stump ? std::max(edge, v.P.x) : std::min(edge, v.P.x);
            CHECK(std::abs(edge - 0.5f) < 0.06f);

            const SkinMesh flesh = cut.flesh();
            sound(flesh, gone);
            float faces_out = 0.f, area = 0.f, highest = -1.f;
            for (size_t face = 0; face < flesh.indices.size(); face += 3)
            {
                const Fvector t = turn(flesh, face);
                faces_out += (stump ? t.x : -t.x) * (right_handed ? 1.f : -1.f);
                area += t.magnitude();
            }
            for (const SkinVertex& v : flesh.vertices)
            {
                CHECK(std::hypot(v.P.y, v.P.z) < RADIUS * 1.2f);
                CHECK(std::abs(v.P.x - 0.5f) < 0.08f);
                CHECK(v.tc.x >= 0 && v.tc.x <= 1 && v.tc.y >= 0 && v.tc.y <= 1);
                highest = std::max(highest, skin_normal(v).x * (stump ? 1.f : -1.f));
            }
            // It looks away from what is left, as the rest of the mesh does, and covers the whole hole.
            CHECK(faces_out > 2 * std::numbers::pi_v<float> * RADIUS * RADIUS * 0.9f);
            CHECK(area < 2 * std::numbers::pi_v<float> * RADIUS * RADIUS * 3.f);
            CHECK(highest > 0.9f);
        }
    }
}

TEST(skin_cut, the_same_line_from_both_sides)
{
    const SkinMesh whole = pipe(true);
    SkinCut body(SKELETON, bones({2, 3}));
    const SkinMesh left = body.cut(whole.vertices, whole.indices);
    // The cut makes no holes of its own: every edge inside the mesh has two faces, but for the ends of the pipe.
    std::map<std::pair<u16, u16>, u32> met;
    for (size_t i = 0; i < left.indices.size(); i += 3)
        for (u32 k = 0; k < 3; ++k)
        {
            const u16 a = left.indices[i + k], b = left.indices[i + (k + 1) % 3];
            ++met[std::minmax(a, b)];
        }
    for (const auto& [edge, faces] : met)
    {
        if (faces == 2)
            continue;
        CHECK(faces == 1);
        const float x = left.vertices[edge.first].P.x;
        CHECK(x == 0.f || std::abs(x - 0.5f) < 0.06f);
    }
}

TEST(skin_cut, two_cuts_and_none)
{
    // A forearm without its hand: it is cut at both ends.
    const SkinMesh whole = pipe(true), sleeve = pipe(true, RADIUS * 1.3f);
    const BoneSet gone = bones({0, 1, 3});
    SkinCut cut(SKELETON, gone);
    sound(cut.cut(whole.vertices, whole.indices), gone);
    const u32 one = u32(cut.flesh().vertices.size());
    CHECK(one > 0);
    // The sleeve over it is closed with the same flesh, which reaches to the sleeve.
    sound(cut.cut(sleeve.vertices, sleeve.indices), gone);
    const SkinMesh flesh = cut.flesh();
    CHECK(flesh.vertices.size() == one);
    float widest = 0.f;
    for (const SkinVertex& v : flesh.vertices)
        widest = std::max(widest, std::hypot(v.P.y, v.P.z));
    CHECK(widest > RADIUS * 1.25f);

    SkinCut nothing(SKELETON, {});
    const SkinMesh same = nothing.cut(whole.vertices, whole.indices);
    CHECK(same.indices.size() == whole.indices.size() && same.vertices.size() == whole.vertices.size());
    CHECK(nothing.flesh().indices.empty());
}

// A palm and three fingers on one bone, or a mitten.
TEST(skin_cut, fingers_on_one_bone)
{
    const SkinCut::Bone skeleton[] = {
        {NONE, {0.f, 0.f, 0.f}}, {0, {0.1f, 0.f, 0.f}}, {1, {0.14f, 0.f, 0.f}}, {2, {0.17f, 0.f, 0.f}}};
    constexpr float apart = 0.025f, thick = 0.009f;
    const auto finger = [&](const float aside) {
        SkinMesh mesh = pipe(true, thick);
        for (SkinVertex& v : mesh.vertices)
        {
            const float x = 0.08f + 0.12f * v.P.x;
            v.P.set(x, v.P.y, v.P.z + aside);
            const float to_finger = std::clamp((x - 0.09f) / 0.02f, 0.f, 1.f);
            const u16 held = x < 0.14f ? 1 : x < 0.17f ? 2 : 3;
            const u16 links[] = {0, held};
            const float weights[] = {1 - to_finger, to_finger};
            skin_set_links(v, links, weights, 2);
        }
        return mesh;
    };
    SkinMesh hand;
    xr_vector<SkinVertex> corners;
    for (const float aside : {-apart, 0.f, apart})
    {
        const SkinMesh one = finger(aside);
        const u16 base = u16(hand.vertices.size());
        hand.vertices.insert(hand.vertices.end(), one.vertices.begin(), one.vertices.end());
        for (const u16 index : one.indices)
        {
            hand.indices.push_back(base + index);
            corners.push_back(one.vertices[index]);
        }
    }
    const SkinStrands strands(skeleton, 1, corners);
    CHECK(strands.count() == 3);
    for (u32 strand = 0; strand < 3; ++strand)
    {
        const Fvector& root = strands.root(strand);
        CHECK(std::abs(root.x - 0.1f) < 0.001f && std::abs(root.y) < 0.001f);
        CHECK(strands.of({0.18f, 0.f, root.z}) == strand);
        CHECK(strands.of({0.11f, 0.004f, root.z}) == strand);
    }

    const u32 middle = strands.of({0.18f, 0.f, 0.f});
    xr_vector<SkinCut::Bone> bones_of_all(std::begin(skeleton), std::end(skeleton));
    const StrandBones own(strands, bones_of_all);
    CHECK(bones_of_all.size() == 4 + 3 * 3);
    xr_vector<SkinVertex> parted = hand.vertices;
    own.take(parted);
    // The hand without its middle finger, and the finger.
    for (const bool stump : {true, false})
    {
        BoneSet gone = bones({1, 2, 3});
        if (stump)
            gone |= own.of(middle);
        else
            gone |= bones({0}) | (own.of(0) | own.of(1) | own.of(2)) - own.of(middle);
        SkinCut cut(bones_of_all, gone);
        SkinMesh left = cut.cut(parted, hand.indices), flesh = cut.flesh();
        sound(left, gone);
        sound(flesh, gone);
        for (SkinMesh* const mesh : {&left, &flesh})
        {
            own.give_back(mesh->vertices);
            for (const SkinVertex& v : mesh->vertices)
                CHECK(std::ranges::all_of(v.bone, [](const u16 bone) { return bone < 4; }));
        }
        for (const SkinVertex& v : flesh.vertices)
            CHECK(std::abs(v.P.z) < 1.3f * thick && std::abs(v.P.x - 0.1f) < 0.02f);
        for (const SkinVertex& v : left.vertices)
            CHECK(stump ? std::abs(v.P.z) > thick * 1.1f || v.P.x < 0.115f : std::abs(v.P.z) < thick * 1.1f && v.P.x > 0.085f);
    }

    // One bone that holds one finger, or a mitten, has nothing to tell apart.
    corners.clear();
    const SkinMesh mitten = finger(0.f);
    for (const u16 index : mitten.indices)
        corners.push_back(mitten.vertices[index]);
    CHECK(SkinStrands(skeleton, 1, corners).count() == 0);
    CHECK(SkinStrands(skeleton, 3, corners).count() == 0);
    CHECK(SkinStrands(skeleton, 1, {}).count() == 0);
}

// Any links and any faces: what is left is sound, whatever comes in.
TEST(skin_cut, any_mesh)
{
    tests::Random random(29122026);
    for (u32 round = 0; round < 200; ++round)
    {
        SkinMesh mesh;
        for (u32 i = 0, count = 3 + u32(random(0.f, 60.f)); i < count; ++i)
        {
            SkinVertex v{};
            v.P.set(random(-1.f, 1.f), random(-1.f, 1.f), random(-1.f, 1.f));
            const Fvector frame[3] = {{0.f, 1.f, 0.f}, {1.f, 0.f, 0.f}, {0.f, 0.f, 1.f}};
            skin_pack_frame(frame, v.frame);
            u16 hangs[4];
            float weights[4];
            for (u32 k = 0; k < 4; ++k)
            {
                hangs[k] = u16(std::min(random(0.f, 4.f), 3.f));
                weights[k] = random(0.f, 0.4f);
            }
            skin_set_links(v, hangs, weights, 4);
            mesh.vertices.push_back(v);
        }
        for (u32 i = 0, count = 3 * u32(random(1.f, 60.f)); i < count; ++i)
            mesh.indices.push_back(u16(std::min(random(0.f, float(mesh.vertices.size())), float(mesh.vertices.size() - 1))));
        BoneSet gone;
        for (u16 bone = 0; bone < 4; ++bone)
            gone.set(bone, random(0.f, 1.f) < 0.4f);
        if ((bones({0, 1, 2, 3}) - gone).empty())
            continue;
        SkinCut cut(SKELETON, gone);
        const SkinMesh left = cut.cut(mesh.vertices, mesh.indices);
        if (!left.indices.empty())
            sound(left, gone);
        if (const SkinMesh flesh = cut.flesh(); !flesh.indices.empty())
            sound(flesh, gone);
    }
}
