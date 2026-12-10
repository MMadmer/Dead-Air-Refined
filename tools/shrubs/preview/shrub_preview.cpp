// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The shrub generator outside the engine: builds bushes of a species of dead_air_x64_shrubs.ltx with the engine's
// own generator (src/Layers/xrRender/da_shrub_gen.cpp) and writes them as OBJ for render_preview.py.
//
//   shrub_preview <shrubs.ltx> <species> <out.obj> [h,w ...] [--seed n] [--lod 0|1|2]
//   shrub_preview <trees.ltx> <species> <out.obj> --grown <file.dtgr> [--seed n] [--lod 0|1|2] [--cap n] [--dump <file.bin>]
//
// Every h,w pair is one bush, placed in a row along x. --lod 1 writes the clusters, --lod 2 the blobs, as the
// middle and far distance draw them. --grown makes the template of a grown tree (gamedata/meshes/da/trees/*.dtgr,
// generate_grown) in a [tree_species_N]: its wood, the leaves (or the clusters, the blobs), the blooms; --cap the leaf
// elements' cap (the level's budget share, 80000 by default), --dump the template's elements as float sections ('LEAF',
// 'SEGM', 'AXIS', 'BLOM', 'META', each a tag, a count, a stride and that many rows of floats). Prints the template
// statistics.
#include "da_shrub_gen.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using namespace da_shrub;

namespace
{
using Section = std::vector<std::pair<std::string, std::string>>;

std::string trim(const std::string& s)
{
    const size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos)
        return {};
    const size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

// A minimal ltx reader: [section] and key = value lines, ';' comments, no includes or inheritance.
std::map<std::string, Section> read_ltx(const char* path)
{
    std::map<std::string, Section> out;
    std::ifstream f(path);
    std::string line, cur;
    while (std::getline(f, line))
    {
        const size_t c = line.find(';');
        if (c != std::string::npos)
            line.resize(c);
        line = trim(line);
        if (line.empty())
            continue;
        if (line[0] == '[')
        {
            const size_t e = line.find(']');
            cur = trim(line.substr(1, e == std::string::npos ? std::string::npos : e - 1));
            out[cur];
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos || cur.empty())
            continue;
        out[cur].emplace_back(trim(line.substr(0, eq)), trim(line.substr(eq + 1)));
    }
    return out;
}

struct Obj
{
    FILE* f{};
    uint32_t base = 1;
    void v(V3 p) { std::fprintf(f, "v %.4f %.4f %.4f\n", p.x, p.y, p.z); }
    void face(std::initializer_list<uint32_t> ids)
    {
        std::fputc('f', f);
        for (uint32_t i : ids)
            std::fprintf(f, " %u", base + i);
        std::fputc('\n', f);
    }
};

V3 any_perp(V3 t)
{
    const V3 a = std::fabs(t.y) < 0.9f ? v3(0.f, 1.f, 0.f) : v3(1.f, 0.f, 0.f);
    return normalize(cross(t, a));
}

void write_segment(Obj& o, const Segment& g, V3 off)
{
    const int sides = 6;
    const V3 t = normalize(g.b - g.a);
    const V3 u = any_perp(t), w = cross(t, u);
    for (int end = 0; end < 2; ++end)
        for (int i = 0; i < sides; ++i)
        {
            const float a = 6.2831853f * float(i) / float(sides);
            const V3 r = u * std::cos(a) + w * std::sin(a);
            o.v((end ? g.b : g.a) + off + r * (end ? g.rb : g.ra));
        }
    for (int i = 0; i < sides; ++i)
    {
        const uint32_t j = uint32_t((i + 1) % sides);
        o.face({uint32_t(i), j, sides + j, uint32_t(sides + i)});
    }
    o.base += 2 * sides;
}

void write_blade(Obj& o, const Leaf& l, float droop, V3 off);

// A leaf as the shaders draw it: a blade, a needle tuft, a compound leaf's leaflets on its rachis (ratio: a
// leaflet's width over its length), or a spray's leaves round its stretch of shoot.
void write_leaf(Obj& o, const Leaf& l, const Arch& a, float ratio, V3 off)
{
    const float droop = a.leaf_droop;
    const bool needles = a.leaf_kind == lkNeedles;
    if (a.leaf_kind == lkSpray)
    {
        // As the near spray draws (r3\da_shrub_leaf_vs.h): leaf j at its node, round the shoot by the phyllotaxis
        // from the spray's own side, an opposite pair sharing a node.
        const int n = std::max(int(std::lround(a.leaflets * l.len / std::max(a.spray_len, 0.03f))), 1);
        const int per = a.leaf_per_node > 1.5f ? 2 : 1;
        const int nodes = (n + per - 1) / per;
        const float splay = 0.5f * (a.leaf_angle[0] + a.leaf_angle[1]) * 0.0174533f;
        const float ll = l.wid / (2.f * std::max(std::sin(splay), 0.3f) + ratio);
        const V3 u = l.side, w = normalize(cross(l.dir, l.side), any_perp(l.dir));
        for (int j = 0; j < n; ++j)
        {
            const int node = j / per, m = j % per;
            const float az = float(node) * a.leaf_phyllo * 0.0174533f + float(m) * 3.14159265f;
            const V3 radial = u * std::cos(az) + w * std::sin(az);
            Leaf q = l;
            q.p = l.p + l.dir * (l.len * (float(node) + 0.25f) / float(nodes));
            q.dir = normalize(l.dir * std::cos(splay) + radial * std::sin(splay));
            q.side = normalize(cross(q.dir, radial), l.side);
            q.len = ll;
            q.wid = ll * ratio;
            write_blade(o, q, droop, off);
        }
        return;
    }
    if (a.leaf_kind == lkCompound && a.leaflets >= 1.f)
    {
        const int n = int(std::lround(a.leaflets));
        const int pairs = n / 2;
        const float ll = l.wid / (2.f * std::max(std::sin(a.leaflet_angle * 0.0174533f), 0.3f));
        const float rach = l.len - ll * ((n & 1) ? 1.f : 0.5f);
        const V3 up = normalize(cross(l.side, l.dir), v3(0.f, 1.f, 0.f));
        for (int j = 0; j < pairs; ++j)
        {
            const float v = pairs > 1 ? float(j) / float(pairs - 1) : 0.5f;
            for (int sg = -1; sg <= 1; sg += 2)
            {
                Leaf q = l;
                const float an = float(sg) * a.leaflet_angle * 0.0174533f;
                q.p = l.p + l.dir * (rach * (0.2f + 0.65f * v));
                q.dir = normalize(l.dir * std::cos(an) + l.side * std::sin(an));
                q.side = normalize(cross(up, q.dir), l.side);
                q.len = ll * (0.8f + 0.2f * v);
                q.wid = q.len * ratio;
                write_blade(o, q, droop, off);
            }
        }
        if (n & 1)
        {
            Leaf q = l;
            q.p = l.p + l.dir * rach;
            q.len = ll;
            q.wid = ll * ratio;
            write_blade(o, q, droop, off);
        }
        return;
    }
    if (!needles)
    {
        write_blade(o, l, droop, off);
        return;
    }
    {
        // A tuft: two crossed strips along the shoot.
        const V3 u = any_perp(l.dir), w = cross(l.dir, u);
        for (int k = 0; k < 2; ++k)
        {
            const V3 s = (k ? w : u) * (0.5f * l.wid);
            o.v(l.p + off - s);
            o.v(l.p + off + s);
            o.v(l.p + off + l.dir * l.len + s);
            o.v(l.p + off + l.dir * l.len - s);
            o.face({0, 1, 2, 3});
            o.base += 4;
        }
    }
}

// A blade outline: 7 points a side, widest a third up, the tip drooping.
void write_blade(Obj& o, const Leaf& l, float droop, V3 off)
{
    const int n = 7;
    const V3 up = normalize(cross(l.side, l.dir), v3(0.f, 1.f, 0.f));
    std::vector<V3> mid(n + 1);
    for (int i = 0; i <= n; ++i)
    {
        const float t = float(i) / float(n);
        mid[i] = l.p + off + l.dir * (t * l.len) - up * (droop * l.len * t * t);
    }
    // Width profile: an ovate blade.
    auto width = [](float t) { return std::pow(std::sin(3.14159265f * std::pow(t, 0.75f)), 0.9f); };
    o.v(mid[0]);
    for (int i = 1; i < n; ++i)
    {
        const float t = float(i) / float(n);
        o.v(mid[i] + l.side * (0.5f * l.wid * width(t)));
        o.v(mid[i] - l.side * (0.5f * l.wid * width(t)));
    }
    o.v(mid[n]);
    // Fan: 0, then pairs (1,2), (3,4) ..., tip 2n-1.
    const uint32_t tip = uint32_t(2 * (n - 1) + 1);
    o.face({0, 1, 2});
    for (int i = 0; i < n - 2; ++i)
    {
        const uint32_t a = 1 + 2 * i, b = 2 + 2 * i;
        o.face({a, a + 2, b + 2, b});
    }
    o.face({uint32_t(2 * (n - 2) + 1), tip, uint32_t(2 * (n - 2) + 2)});
    o.base += tip + 1;
}

void write_ball(Obj& o, V3 c, float r)
{
    const V3 p[6] = {v3(r, 0, 0), v3(-r, 0, 0), v3(0, r, 0), v3(0, -r, 0), v3(0, 0, r), v3(0, 0, -r)};
    for (const V3& q : p)
        o.v(c + q);
    o.face({0, 2, 4});
    o.face({4, 2, 1});
    o.face({1, 2, 5});
    o.face({5, 2, 0});
    o.face({4, 3, 0});
    o.face({1, 3, 4});
    o.face({5, 3, 1});
    o.face({0, 3, 5});
    o.base += 6;
}

// A disc facing n.
void write_disc(Obj& o, V3 c, V3 n, float r)
{
    const int k = 10;
    const V3 u = any_perp(n), w = cross(n, u);
    o.v(c);
    for (int i = 0; i < k; ++i)
    {
        const float a = 6.2831853f * float(i) / float(k);
        o.v(c + (u * std::cos(a) + w * std::sin(a)) * r);
    }
    for (int i = 0; i < k; ++i)
        o.face({0, uint32_t(1 + i), uint32_t(1 + (i + 1) % k)});
    o.base += k + 1;
}
} // namespace

// The template's elements as float sections (--dump).
void dump_template(const Template& t, const char* path)
{
    FILE* f = std::fopen(path, "wb");
    if (!f)
        return;
    const auto section = [f](const char* tag, const std::vector<float>& rows, uint32_t stride) {
        const uint32_t head[2] = {stride ? uint32_t(rows.size() / stride) : 0u, stride};
        std::fwrite(tag, 1, 4, f);
        std::fwrite(head, 4, 2, f);
        if (!rows.empty())
            std::fwrite(rows.data(), 4, rows.size(), f);
    };
    const auto leaves = [](const std::vector<Leaf>& src) {
        std::vector<float> v;
        for (const Leaf& l : src)
            v.insert(v.end(), {l.p.x, l.p.y, l.p.z, l.dir.x, l.dir.y, l.dir.z, l.side.x, l.side.y, l.side.z, l.len, l.wid,
                                  l.area, float(l.axis), l.s, l.rank, l.fall, l.light, l.exposure});
        return v;
    };
    std::fwrite("DTLD", 1, 4, f);
    section("LEAF", leaves(t.leaves), 18);
    std::vector<float> v;
    for (const Segment& g : t.segments)
    {
        const Axis& ax = t.axes[g.axis];
        v.insert(v.end(), {g.a.x, g.a.y, g.a.z, g.b.x, g.b.y, g.b.z, g.ra, g.rb, float(g.axis), g.s0, g.vis, float(ax.level),
                              ax.dead ? 1.f : 0.f});
    }
    section("SEGM", v, 13);
    v.clear();
    for (const Axis& a : t.axes)
        v.insert(v.end(), {a.base.x, a.base.y, a.base.z, a.dir.x, a.dir.y, a.dir.z, a.length, a.r_base, a.r_tip, float(a.parent),
                              a.attach, float(a.level), a.dead ? 1.f : 0.f, float(a.first_seg), float(a.segs)});
    section("AXIS", v, 15);
    v.clear();
    for (const Bloom& b : t.blooms)
        v.insert(v.end(), {b.p.x, b.p.y, b.p.z, b.dir.x, b.dir.y, b.dir.z, b.size, float(b.axis), b.s, b.rank, float(b.kind)});
    section("BLOM", v, 11);
    section("META", {t.height, t.width, t.bmin.x, t.bmin.y, t.bmin.z, t.bmax.x, t.bmax.y, t.bmax.z, t.leaf_area}, 9);
    std::fclose(f);
}

// One grown tree in the species (the engine's own generate_grown), written whole.
int grow_tree(const Arch& arch, float ratio, const char* path, const char* out, uint32_t seed, uint32_t lod, uint32_t cap, const char* dump)
{
    std::ifstream in(path, std::ios::binary);
    const std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    GrownWood wood;
    const char* why = nullptr;
    if (!read_grown(bytes.data(), bytes.size(), wood, &why))
    {
        std::fprintf(stderr, "%s: %s\n", path, why ? why : "unreadable");
        return 1;
    }
    Template t;
    const auto t0 = std::chrono::steady_clock::now();
    generate_grown(arch, wood, seed, cap, t);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    uint32_t levels[4]{};
    for (const Axis& a : t.axes)
        ++levels[std::min(a.level, 3u)];
    std::printf("tree: %zu axes (%u / %u / %u / %u by level), %zu segments, %zu leaves, %zu blooms, %zu clusters, %zu blobs, "
                "leaf area %.1f m2, box %.2f x %.2f x %.2f, %.0f ms\n",
        t.axes.size(), levels[0], levels[1], levels[2], levels[3], t.segments.size(), t.leaves.size(), t.blooms.size(),
        t.clusters.size(), t.blobs.size(), t.leaf_area, t.bmax.x - t.bmin.x, t.bmax.y - t.bmin.y, t.bmax.z - t.bmin.z, ms);
    if (dump)
        dump_template(t, dump);
    FILE* f = std::fopen(out, "w");
    if (!f)
        return 1;
    Obj o{f};
    const V3 zero = v3(0.f, 0.f, 0.f);
    std::fprintf(f, "o wood\n");
    for (const Segment& g : t.segments)
        write_segment(o, g, zero);
    std::fprintf(f, "o leaves\n");
    if (lod == 0)
    {
        for (const Leaf& l : t.leaves)
            write_leaf(o, l, arch, ratio, zero);
        std::fprintf(f, "o blooms\n");
        for (const Bloom& m : t.blooms)
            write_ball(o, m.p + m.dir * (0.5f * m.size), 0.5f * m.size);
    }
    else if (lod == 1)
        for (const Cluster& c : t.clusters)
            write_disc(o, c.c, c.n, c.r * 0.8f);
    else
        for (const Blob& c : t.blobs)
            write_ball(o, c.c, c.r);
    std::fclose(f);
    return 0;
}

int main(int argc, char** argv)
{
    if (argc < 4)
    {
        std::fprintf(stderr, "usage: shrub_preview <shrubs.ltx> <species> <out.obj> [h,w ...] [--seed n] [--lod 0|1|2]\n");
        return 2;
    }
    const auto ltx = read_ltx(argv[1]);
    const std::string want = argv[2];
    const Section* sec = nullptr;
    for (const auto& [name, s] : ltx)
    {
        if (name == want)
            sec = &s;
        for (const auto& [k, v] : s)
            if (k == "name" && v == want)
                sec = &s;
    }
    if (!sec)
    {
        std::fprintf(stderr, "no species %s\n", want.c_str());
        return 1;
    }
    Arch arch;
    float ratio = 0.55f;
    for (const auto& [k, v] : *sec)
    {
        arch_set(arch, k.c_str(), v.c_str());
        if (k == "leaflet_ratio")
            ratio = std::strtof(v.c_str(), nullptr);
    }

    std::vector<std::pair<float, float>> sizes;
    uint32_t seed = 1, lod = 0, cap = 80000;
    const char* grown = nullptr;
    const char* dump = nullptr;
    for (int i = 4; i < argc; ++i)
    {
        if (!std::strcmp(argv[i], "--seed") && i + 1 < argc)
            seed = uint32_t(std::atoi(argv[++i]));
        else if (!std::strcmp(argv[i], "--lod") && i + 1 < argc)
            lod = uint32_t(std::atoi(argv[++i]));
        else if (!std::strcmp(argv[i], "--grown") && i + 1 < argc)
            grown = argv[++i];
        else if (!std::strcmp(argv[i], "--cap") && i + 1 < argc)
            cap = uint32_t(std::atoi(argv[++i]));
        else if (!std::strcmp(argv[i], "--dump") && i + 1 < argc)
            dump = argv[++i];
        else
        {
            float h = 0.f, w = 0.f;
            if (std::sscanf(argv[i], "%f,%f", &h, &w) == 2)
                sizes.emplace_back(h, w);
        }
    }
    if (grown)
        return grow_tree(arch, ratio, grown, argv[3], seed, lod, cap, dump);
    if (sizes.empty())
        sizes.emplace_back(arch.href, arch.href * 0.8f);

    FILE* f = std::fopen(argv[3], "w");
    if (!f)
        return 1;
    Obj o{f};
    float x = 0.f;
    for (size_t b = 0; b < sizes.size(); ++b)
    {
        Template t;
        const auto t0 = std::chrono::steady_clock::now();
        generate(arch, sizes[b].first, sizes[b].second, seed + uint32_t(b) * 7919u, t);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        // Elements outside the bush's own reach: a generator fault.
        for (const Bloom& m : t.blooms)
            if (length(m.p) > 30.f || m.size > 2.f || m.size != m.size)
                std::printf("  bad bloom kind %u axis %u s %.3f p %.2f %.2f %.2f size %.3f\n", uint32_t(m.kind), m.axis, m.s, m.p.x, m.p.y, m.p.z, m.size);
        x += -t.bmin.x + 0.3f;
        const V3 off = v3(x, 0.f, 0.f);
        // The generator's target (da_shrub_gen.cpp leaf_target): the LAI over the crown's larger projection.
        const float rw = 0.5f * sizes[b].second;
        const float target = arch.lai * 3.14159265f * rw * std::max(rw, 0.5f * sizes[b].first);
        std::printf("bush %zu h=%.2f w=%.2f: axes %zu segments %zu leaves %zu blooms %zu clusters %zu blobs %zu "
                    "leaf area %.2f m2 (%.0f%% of the LAI) box %.2f x %.2f x %.2f, %.2f ms\n",
            b, sizes[b].first, sizes[b].second, t.axes.size(), t.segments.size(), t.leaves.size(), t.blooms.size(),
            t.clusters.size(), t.blobs.size(), t.leaf_area, 100.f * t.leaf_area / std::max(target, 1e-3f),
            t.bmax.x - t.bmin.x, t.height, t.bmax.z - t.bmin.z, ms);
        std::fprintf(f, "o wood_%zu\n", b);
        for (const Segment& g : t.segments)
            write_segment(o, g, off);
        if (lod == 0)
        {
            std::fprintf(f, "o leaves_%zu\n", b);
            for (const Leaf& l : t.leaves)
                write_leaf(o, l, arch, ratio, off);
            std::fprintf(f, "o blooms_%zu\n", b);
            for (const Bloom& m : t.blooms)
                write_ball(o, m.p + m.dir * (0.5f * m.size) + off, 0.5f * m.size);
        }
        else if (lod == 1)
        {
            std::fprintf(f, "o leaves_%zu\n", b);
            for (const Cluster& c : t.clusters)
                write_disc(o, c.c + off, c.n, c.r * 0.8f);
        }
        else
        {
            std::fprintf(f, "o leaves_%zu\n", b);
            for (const Blob& c : t.blobs)
                write_ball(o, c.c + off, c.r);
        }
        x += t.bmax.x + 0.3f;
    }
    std::fclose(f);
    return 0;
}
