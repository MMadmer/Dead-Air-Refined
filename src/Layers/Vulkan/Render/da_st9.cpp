// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The .st9 reader (da_st9.h). Every offset, count and index is checked against the file before it is used: a module
// may ship a broken file, and it is refused with its reason instead of being read past its end. The first failure is
// kept and every read after it answers zero, so the reading runs on harmlessly to the next check.
#include "da_st9.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include <parallel_hashmap/phmap.h>

namespace da_st9
{
namespace
{
constexpr uint32_t kMaxLods = 8, kMaxBones = 16384;
constexpr uint64_t kMaxVertices = 4000000, kMaxIndices = 12000000;
constexpr size_t kVertexBytes = 144, kDrawBytes = 16, kBoneBytes = 36;
// (A tree a hundred metres from its root is no tree of a level.)
constexpr float kFar = 100.f;

struct Bytes
{
    const uint8_t* p{};
    uint64_t size{};

    bool has(uint64_t at, uint64_t n) const { return at <= size && n <= size - at; }
    uint32_t u32(uint64_t at) const
    {
        uint32_t v;
        std::memcpy(&v, p + at, 4);
        return v;
    }
    float f32(uint64_t at) const
    {
        float v;
        std::memcpy(&v, p + at, 4);
        return v;
    }
    V3 v3(uint64_t at) const { return {f32(at), f32(at + 4), f32(at + 8)}; }
};

// A table: a count and that many offsets from the table's own start.
struct Table
{
    uint64_t at{};
    uint32_t n{};
};

class Reader
{
public:
    explicit Reader(Bytes b) : b(b) {}

    bool fail(const char* reason) const
    {
        if (!why)
            why = reason;
        return false;
    }
    bool ok() const { return !why; }

    Table table(uint64_t at) const
    {
        if (why || !b.has(at, 4) || !b.has(at + 4, uint64_t(b.u32(at)) * 4))
            return fail("a table past the end of the file"), Table{};
        return {at, b.u32(at)};
    }
    // The field i of a table (0: the table lacks it).
    uint64_t field(const Table& t, uint32_t i, bool required = true) const
    {
        if (why)
            return 0;
        if (i >= t.n)
            return required ? fail("a table without a field the engine reads"), 0 : 0;
        const uint64_t at = t.at + b.u32(t.at + 4 + uint64_t(i) * 4);
        if (!b.has(at, 4))
            return fail("a field past the end of the file"), 0;
        return at;
    }
    // An array of n elements of the given size: its count, its first element's offset.
    uint32_t array(uint64_t at, uint64_t elem, uint64_t& first) const
    {
        first = at + 4;
        if (why || !b.has(at, 4) || !b.has(at + 4, uint64_t(b.u32(at)) * elem))
            return fail("an array past the end of the file"), 0;
        return b.u32(at);
    }
    bool need(uint64_t at, uint64_t n) const { return !why && (b.has(at, n) || fail("a field past the end of the file")); }
    uint32_t u32(uint64_t at) const { return need(at, 4) ? b.u32(at) : 0; }
    float f32(uint64_t at) const
    {
        if (!need(at, 4))
            return 0.f;
        const float v = b.f32(at);
        return std::isfinite(v) || fail("a number that is not finite") ? v : 0.f;
    }
    V3 v3(uint64_t at) const { return {f32(at), f32(at + 4), f32(at + 8)}; }
    void string(uint64_t at) const
    {
        if (need(at, 4))
            need(at + 4, b.u32(at));
    }
    float radius(uint64_t at, float unit) const
    {
        const float v = f32(at) * unit;
        return std::abs(v) < kFar || fail("a radius of 100 m or more") ? v : 0.f;
    }
    void near_root(V3 p) const
    {
        if (!(std::abs(p.x) < kFar && std::abs(p.y) < kFar && std::abs(p.z) < kFar))
            fail("a position 100 m or more off the root");
    }

    const Bytes b;
    mutable const char* why{};
};

V3 scaled(V3 a, V3 o, float unit) { return {(a.x + o.x) * unit, (a.y + o.y) * unit, (a.z + o.z) * unit}; }
V3 scaled(V3 a, float unit) { return {a.x * unit, a.y * unit, a.z * unit}; }

Vertex vertex(const Reader& r, uint64_t at, float unit)
{
    // (The branch wind and the ripple, fields 26 .. 33, are not read: their packing differs between the Modeler's
    // versions and their weights are signed. The sway comes from the bones: read_limbs.)
    // (The array the vertex is in was measured already.)
    float f[26];
    std::memcpy(f, r.b.p + at, sizeof(f));
    for (float& x : f)
        if (!std::isfinite(x))
        {
            r.fail("a number that is not finite");
            x = 0.f;
        }
    const V3 anchor{f[0], f[1], f[2]}, offset{f[3], f[4], f[5]}, next{f[6], f[7], f[8]};
    Vertex v;
    v.pos = scaled(anchor, offset, unit);
    v.next = scaled(anchor, next, unit);
    v.anchor = scaled(anchor, unit);
    r.near_root(v.pos);
    r.near_root(v.next);
    v.normal = {f[9], f[10], f[11]};
    v.tangent = {f[12], f[13], f[14]};
    // (The wood's binormal is cross(tangent, normal); a leaf's is mirrored leaf by leaf.)
    const V3 n = v.normal, t = v.tangent, tn{t.y * n.z - t.z * n.y, t.z * n.x - t.x * n.z, t.x * n.y - t.y * n.x};
    v.mirrored = tn.x * f[15] + tn.y * f[16] + tn.z * f[17] < 0.f;
    v.u = f[18];
    v.v = f[19];
    v.ao = f[25];
    v.bone = r.b.u32(at + 35 * 4);
    return v;
}

bool read_lod(const Reader& r, uint64_t at, const std::vector<bool>& two_sided, float unit, bool foliage, Lod& out)
{
    const Table t = r.table(at);
    uint64_t v0, i0, d0;
    const uint32_t nv = r.array(r.field(t, 0), kVertexBytes, v0);
    const uint32_t ni = r.array(r.field(t, 1), 4, i0);
    const uint32_t nd = r.array(r.field(t, 2), kDrawBytes, d0);
    if (!r.ok())
        return false;
    if (nv > kMaxVertices || ni > kMaxIndices)
        return r.fail("a level of detail over four million vertices or twelve million indices");

    std::vector<uint32_t> wood, leaf; // the triangle lists in the file's indices
    uint64_t gathered = 0;
    for (uint32_t d = 0; d < nd; ++d)
    {
        const uint64_t at_d = d0 + uint64_t(d) * kDrawBytes;
        const uint32_t material = r.b.u32(at_d), facing = r.b.u32(at_d + 4), first = r.b.u32(at_d + 8),
                       count = r.b.u32(at_d + 12);
        if (material >= two_sided.size())
            return r.fail("a material out of range");
        if (uint64_t(first) + count > ni)
            return r.fail("an index out of range");
        if (facing)
            continue;
        // (Draws over one range again and again would multiply the level.)
        gathered += count;
        if (gathered > ni)
            return r.fail("draws of more indices than their level holds");
        const bool leaves = two_sided[material];
        if (leaves && !foliage)
            continue;
        std::vector<uint32_t>& list = leaves ? leaf : wood;
        const size_t from = list.size(), n = count - count % 3;
        list.resize(from + n);
        if (n)
            std::memcpy(list.data() + from, r.b.p + i0 + uint64_t(first) * 4, n * 4);
        for (size_t k = from; k < list.size(); ++k)
            if (list[k] >= nv)
                return r.fail("an index out of range");
    }

    // The wood: its vertices in their first use's order.
    std::vector<uint32_t> map(nv, UINT32_MAX);
    for (uint32_t& i : wood)
    {
        if (map[i] == UINT32_MAX)
        {
            map[i] = uint32_t(out.wood_v.size());
            out.wood_v.push_back(vertex(r, v0 + uint64_t(i) * kVertexBytes, unit));
        }
        i = map[i];
    }
    out.wood_i = std::move(wood);
    if (leaf.empty())
        return r.ok();

    // The foliage: its vertices grouped by anchor, the leaves in their first use's order.
    std::fill(map.begin(), map.end(), UINT32_MAX);
    struct Key
    {
        uint32_t x, y, z;
        bool operator==(const Key& o) const { return x == o.x && y == o.y && z == o.z; }
    };
    struct Hash
    {
        size_t operator()(const Key& k) const { return (size_t(k.x) * 73856093u) ^ (size_t(k.y) * 19349663u) ^ (size_t(k.z) * 83492791u); }
    };
    phmap::flat_hash_map<Key, uint32_t, Hash> by_anchor;
    struct Used
    {
        uint32_t vertex, leaf;
    };
    std::vector<Used> used;
    std::vector<uint32_t> place; // where the next vertex of a leaf goes
    for (const uint32_t i : leaf)
    {
        if (map[i] != UINT32_MAX)
            continue;
        map[i] = 0;
        const uint64_t at_v = v0 + uint64_t(i) * kVertexBytes;
        const Key k{r.b.u32(at_v), r.b.u32(at_v + 4), r.b.u32(at_v + 8)};
        const auto [it, added] = by_anchor.emplace(k, uint32_t(out.leaves.size()));
        if (added)
        {
            Leaf l;
            l.fnv = 2166136261u;
            for (const uint32_t word : {k.x, k.y, k.z})
                for (uint32_t b = 0; b < 4; ++b)
                    l.fnv = (l.fnv ^ ((word >> (8 * b)) & 0xFFu)) * 16777619u;
            out.leaves.push_back(l);
        }
        ++out.leaves[it->second].count;
        used.push_back({i, it->second});
    }
    place.reserve(out.leaves.size());
    uint32_t total = 0;
    for (Leaf& l : out.leaves)
    {
        l.first = total;
        place.push_back(total);
        total += l.count;
    }
    out.leaf_v.resize(total);
    for (const Used& u : used)
    {
        const uint32_t to = place[u.leaf]++;
        map[u.vertex] = to;
        out.leaf_v[to] = vertex(r, v0 + uint64_t(u.vertex) * kVertexBytes, unit);
    }
    for (Leaf& l : out.leaves)
    {
        for (uint32_t k = l.first; k < l.first + l.count; ++k)
            l.ao += out.leaf_v[k].ao;
        l.anchor = out.leaf_v[l.first].anchor;
        l.ao /= float(l.count);
    }
    for (uint32_t& i : leaf)
        i = map[i];
    out.leaf_i = std::move(leaf);
    return r.ok();
}
float dist(V3 a, V3 b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z)); }

uint32_t hash32(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    return x ^ (x >> 16);
}

// The sway of every vertex from the bones: the trunk is the chain from the root bone that keeps the thickest child at
// every fork, every other chain off it a limb. A vertex on a limb's bone takes the path along the bones from the limb's
// foot to its projection on that bone over the longest such path in the limb, squared; a leaf takes its anchor's.
void read_limbs(Model& m)
{
    const size_t n = m.bones.size();
    if (!n)
        return;
    phmap::flat_hash_map<uint32_t, uint32_t> by_id;
    for (uint32_t i = 0; i < n; ++i)
        by_id.emplace(m.bones[i].id, i);
    std::vector<uint32_t> parent(n, UINT32_MAX);
    for (uint32_t i = 0; i < n; ++i)
        if (const auto it = by_id.find(m.bones[i].parent); it != by_id.end() && it->second != i)
            parent[i] = it->second;
    // (A parent chain that loops is cut where it would close.)
    std::vector<uint32_t> depth(n, UINT32_MAX);
    const auto depth_of = [&](uint32_t i) {
        std::vector<uint32_t> path;
        while (i != UINT32_MAX && depth[i] == UINT32_MAX && path.size() <= n)
        {
            path.push_back(i);
            depth[i] = UINT32_MAX - 1;
            i = parent[i];
        }
        uint32_t d = (i == UINT32_MAX || depth[i] >= UINT32_MAX - 1) ? 0 : depth[i] + 1;
        if (i != UINT32_MAX && depth[i] == UINT32_MAX - 1)
            parent[path.back()] = UINT32_MAX;
        for (auto it = path.rbegin(); it != path.rend(); ++it)
            depth[*it] = d++;
    };
    for (uint32_t i = 0; i < n; ++i)
        depth_of(i);
    // The bones in the order of their depth: every parent before its children.
    std::vector<uint32_t> order(n);
    for (uint32_t i = 0; i < n; ++i)
        order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&depth](uint32_t a, uint32_t b) { return depth[a] < depth[b]; });
    // The trunk: the root (the first bone without a parent), then the thickest child at every fork.
    std::vector<uint32_t> thickest(n, UINT32_MAX);
    for (uint32_t i = 0; i < n; ++i)
        if (const uint32_t p = parent[i]; p != UINT32_MAX && (thickest[p] == UINT32_MAX || m.bones[i].radius > m.bones[thickest[p]].radius))
            thickest[p] = i;
    std::vector<bool> trunk(n, false);
    for (uint32_t at = order[0]; at != UINT32_MAX; at = thickest[at])
        trunk[at] = true;
    // Each limb bone's limb (its first bone off the trunk) and the path to its start; each limb's longest path.
    std::vector<uint32_t> limb(n, UINT32_MAX);
    std::vector<float> base(n, 0.f), longest(n, 0.f);
    std::vector<uint32_t> level(n, 0);
    for (const uint32_t i : order)
    {
        if (trunk[i] || parent[i] == UINT32_MAX)
            continue;
        const uint32_t p = parent[i];
        level[i] = level[p] + 1;
        limb[i] = trunk[p] ? i : limb[p];
        base[i] = trunk[p] ? 0.f : base[p] + dist(m.bones[p].start, m.bones[p].end);
    }
    for (uint32_t i = 0; i < n; ++i)
        if (limb[i] != UINT32_MAX)
            longest[limb[i]] = std::max(longest[limb[i]], base[i] + dist(m.bones[i].start, m.bones[i].end));
    const auto place = [&](Vertex& v, V3 p) {
        const auto it = by_id.find(v.bone);
        const uint32_t b = it != by_id.end() ? it->second : UINT32_MAX;
        if (b == UINT32_MAX)
            return;
        const Bone& B = m.bones[b];
        v.radius = B.radius;
        v.level = level[b];
        if (limb[b] == UINT32_MAX || longest[limb[b]] <= 1e-4f)
            return;
        const V3 d{B.end.x - B.start.x, B.end.y - B.start.y, B.end.z - B.start.z};
        const float l2 = d.x * d.x + d.y * d.y + d.z * d.z;
        const float t = l2 > 1e-8f ? std::clamp(((p.x - B.start.x) * d.x + (p.y - B.start.y) * d.y + (p.z - B.start.z) * d.z) / l2, 0.f, 1.f) : 0.f;
        const uint32_t L = limb[b];
        const float w = std::clamp((base[b] + t * std::sqrt(l2)) / longest[L], 0.f, 1.f);
        v.limb_w = w * w;
        v.limb_len = longest[L];
        v.limb_phase = hash32(m.bones[L].id * 2654435761u + 0x51ED27u);
        const Bone& F = m.bones[L];
        const float ax = -(F.end.z - F.start.z), az = F.end.x - F.start.x, al = std::sqrt(ax * ax + az * az);
        v.limb_axis = al > 1e-5f ? V3{ax / al, 0.f, az / al} : V3{1.f, 0.f, 0.f};
    };
    for (Lod& l : m.lods)
    {
        for (Vertex& v : l.wood_v)
            place(v, v.pos);
        for (const Leaf& f : l.leaves)
        {
            Vertex& first = l.leaf_v[f.first];
            place(first, f.anchor);
            for (uint32_t k = 1; k < f.count; ++k)
            {
                Vertex& v = l.leaf_v[f.first + k];
                v.limb_w = first.limb_w, v.limb_len = first.limb_len, v.limb_phase = first.limb_phase, v.limb_axis = first.limb_axis;
            }
        }
    }
}
} // namespace

bool read(const void* data, size_t size, Model& out, std::string* why)
{
    out = Model{};
    const Bytes b{static_cast<const uint8_t*>(data), data ? uint64_t(size) : 0};
    const Reader r(b);
    const auto refuse = [&out, why](const char* reason) {
        out = Model{};
        if (why)
            *why = reason;
        return false;
    };
    if (!b.has(0, 16) || std::memcmp(b.p, "SpeedTree9______", 16) != 0)
        return refuse("not a SpeedTree 9 export");
    const Table root = r.table(16);
    out.major = r.u32(r.field(root, 0));
    out.minor = r.u32(r.field(root, 1));
    if (r.ok() && out.major != 9 && out.major != 10)
        return refuse("an unknown version");

    const Table scene = r.table(r.field(root, 3));
    out.unit = r.f32(r.field(scene, 1));
    if (r.ok() && !(out.unit >= 0.001f && out.unit <= 100.f))
        return refuse("a unit outside 0.001 .. 100 m");
    const uint64_t ext = r.field(root, 2);
    out.lo = scaled(r.v3(ext), out.unit);
    out.hi = scaled(r.v3(ext + 12), out.unit);
    r.near_root(out.lo);
    r.near_root(out.hi);

    // The materials: two-sided is foliage.
    const Table mats = r.table(r.field(root, 10));
    std::vector<bool> two_sided(mats.n);
    for (uint32_t m = 0; m < mats.n; ++m)
    {
        const Table mat = r.table(r.field(mats, m));
        r.string(r.field(mat, 0));
        two_sided[m] = r.u32(r.field(mat, 1)) != 0;
    }

    // The levels, the last dropped when it is the billboard.
    const Table lods = r.table(r.field(root, 5));
    uint32_t n_lods = lods.n;
    if (const uint64_t bb = r.field(root, 6, false))
    {
        const Table bbt = r.table(bb);
        if (bbt.n > 0 && r.u32(r.field(bbt, 0)) != 0 && n_lods > 0)
            --n_lods;
    }
    if (!r.ok())
        return refuse(r.why);
    if (n_lods == 0 || n_lods > kMaxLods)
        return refuse("no level of detail or more than eight");
    out.lods.resize(n_lods);
    for (uint32_t l = 0; l < n_lods; ++l)
    {
        if (!read_lod(r, r.field(lods, l), two_sided, out.unit, l == 0, out.lods[l]))
            return refuse(r.why);
        if (out.lods[l].wood_i.empty())
            return refuse("a level of detail without wood");
    }

    if (const uint64_t col = r.field(root, 7, false))
    {
        const Table ct = r.table(col);
        for (uint32_t c = 0; c < ct.n; ++c)
        {
            const Table o = r.table(r.field(ct, c));
            Collision k;
            k.a = scaled(r.v3(r.field(o, 0)), out.unit);
            k.b = scaled(r.v3(r.field(o, 1)), out.unit);
            k.radius = r.radius(r.field(o, 2), out.unit);
            r.near_root(k.a);
            r.near_root(k.b);
            if (k.radius > 0.f)
                out.collision.push_back(k);
        }
    }

    if (const uint64_t bones = r.field(root, 20, false))
    {
        uint64_t first;
        const uint32_t n = r.array(bones, kBoneBytes, first);
        if (n > kMaxBones)
            return refuse("more than 16384 bones");
        out.bones.resize(n);
        for (uint32_t i = 0; i < n; ++i)
        {
            const uint64_t at = first + uint64_t(i) * kBoneBytes;
            Bone& bone = out.bones[i];
            bone.id = r.b.u32(at);
            bone.parent = r.b.u32(at + 4);
            bone.start = scaled(r.v3(at + 8), out.unit);
            bone.end = scaled(r.v3(at + 20), out.unit);
            bone.radius = r.radius(at + 32, out.unit);
            r.near_root(bone.start);
            r.near_root(bone.end);
        }
    }

    if (!r.ok())
        return refuse(r.why);

    read_limbs(out);

    // The crown's base and width from the finest level's leaves.
    const Lod& l0 = out.lods[0];
    if (!l0.leaves.empty())
    {
        out.crown_base = l0.leaves[0].anchor.y;
        for (const Leaf& l : l0.leaves)
            out.crown_base = std::min(out.crown_base, l.anchor.y);
        V3 lo{1e9f, 0.f, 1e9f}, hi{-1e9f, 0.f, -1e9f};
        for (const Vertex& v : l0.leaf_v)
        {
            lo.x = std::min(lo.x, v.pos.x), lo.z = std::min(lo.z, v.pos.z);
            hi.x = std::max(hi.x, v.pos.x), hi.z = std::max(hi.z, v.pos.z);
        }
        out.crown_width = std::max(hi.x - lo.x, hi.z - lo.z);
    }
    return true;
}
} // namespace da_st9
