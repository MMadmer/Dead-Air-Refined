// The Grove 11's growth simulation, ported to C++ from the add-on's Python (Simulation/Branch.py, Simulation/Grove.py,
// Simulation/TreeMath.py, Operators/OperatorRestart.py and the twig placement of Operators/OperatorBuild.py with its
// geometry nodes).
//
// The Grove: Copyright 2014 - 2022, Wybren van Keulen. This port: Copyright (c) 2026 Grizzly.
// This program is free software; you can redistribute it and/or modify it under the terms of the GNU General Public
// License as published by the Free Software Foundation; either version 2 of the License, or (at your option) any
// later version. It is distributed WITHOUT ANY WARRANTY; see the GNU General Public License for more details.
// It is a standalone tool: nothing of the game links it.
//
// One variant of a recipe grows as export_grove.py grows it in Blender (the same years, the same self-pruning, the
// same random sequence as Python's generator draws it) and is written as the same raw export, which the converter
// reads. grow.py writes the input (the add-on's properties resolved for the variant) and runs it:
//
//     grove_grow.exe <input file>
//
// The trees of a grove are one tree here: the recipes plant one. The add-on's environment reactions (attract,
// deflect, block, shade objects) and surrounding trees are not ported; grow.py refuses a recipe that enables them.

#include "grove_shade.h"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace
{
constexpr double kPi = 3.14159265358979323846;

// ---------------------------------------------------------------------------------------------------------------
// Vectors, quaternions and matrices with mathutils' semantics.

struct Vec
{
    double x = 0.0, y = 0.0, z = 0.0;
};

Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec operator-(Vec a) { return {-a.x, -a.y, -a.z}; }
Vec operator*(Vec a, double s) { return {a.x * s, a.y * s, a.z * s}; }
Vec operator/(Vec a, double s) { return {a.x / s, a.y / s, a.z / s}; }
Vec& operator+=(Vec& a, Vec b) { return a = a + b; }
Vec& operator-=(Vec& a, Vec b) { return a = a - b; }
double dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec cross(Vec a, Vec b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double length(Vec a) { return std::sqrt(dot(a, a)); }

Vec normalized(Vec a)
{
    const double l = length(a);
    return l > 0.0 ? a / l : Vec{};
}

Vec flat(Vec a) { return {a.x, a.y, 0.0}; }

// Vector.angle: the fallback stands for a zero vector (the add-on's calls without one raise there; here they take 0).
double angle(Vec a, Vec b, double fallback = 0.0)
{
    const double la = dot(a, a), lb = dot(b, b);
    if (la == 0.0 || lb == 0.0)
        return fallback;
    return std::acos(std::clamp(dot(a, b) / (std::sqrt(la) * std::sqrt(lb)), -1.0, 1.0));
}

Vec lerp(Vec a, Vec b, double t) { return a + (b - a) * t; }

// Vector.slerp: a unit vector between the two directions. Where the add-on raises (a zero vector, opposite vectors)
// the first direction is kept.
Vec slerp(Vec a, Vec b, double t)
{
    const double la = length(a), lb = length(b);
    constexpr double kEps = 1.1920929e-7;
    if (la < kEps || lb < kEps)
        return a;
    const Vec na = a / la, nb = b / lb;
    const double c = dot(na, nb);
    if (c < -1.0 + kEps)
        return a;
    double w0 = 1.0 - t, w1 = t;
    if (std::fabs(c) < 1.0 - 1e-4)
    {
        const double om = std::acos(c), so = std::sin(om);
        w0 = std::sin((1.0 - t) * om) / so;
        w1 = std::sin(t * om) / so;
    }
    return na * w0 + nb * w1;
}

struct Quat
{
    double w = 1.0, x = 0.0, y = 0.0, z = 0.0;
};

// Quaternion(axis, angle): a zero axis is no rotation.
Quat axis_angle(Vec axis, double a)
{
    const double l = length(axis);
    if (l == 0.0)
        return {};
    const Vec n = axis / l;
    const double s = std::sin(a * 0.5);
    return {std::cos(a * 0.5), n.x * s, n.y * s, n.z * s};
}

Quat conjugated(Quat q) { return {q.w, -q.x, -q.y, -q.z}; }

// Quaternion @ Vector (mul_qt_v3).
Vec rotate(Quat q, Vec r)
{
    const double t0 = -q.x * r.x - q.y * r.y - q.z * r.z;
    double t1 = q.w * r.x + q.y * r.z - q.z * r.y;
    double t2 = q.w * r.y + q.z * r.x - q.x * r.z;
    const double rz = q.w * r.z + q.x * r.y - q.y * r.x;
    const Vec m{t1, t2, rz};
    t1 = t0 * -q.x + m.x * q.w - m.y * q.z + m.z * q.y;
    t2 = t0 * -q.y + m.y * q.w - m.z * q.x + m.x * q.z;
    const double z = t0 * -q.z + m.z * q.w - m.x * q.y + m.y * q.x;
    return {t1, t2, z};
}

// Vector.rotation_difference (rotation_between_vecs_to_quat).
Quat rotation_difference(Vec a, Vec b)
{
    const Vec v1 = normalized(a), v2 = normalized(b);
    Vec ax = cross(v1, v2);
    double s = length(ax);
    double c = dot(v1, v2);
    if (s > 1.1920929e-7)
        ax = ax / s;
    else if (c > 0.0)
        return {};
    else
    {
        const double x = std::fabs(v1.x), y = std::fabs(v1.y), z = std::fabs(v1.z);
        const int dominant = x > y ? (x > z ? 0 : 2) : (y > z ? 1 : 2);
        if (dominant == 0)
            ax = {-v1.y - v1.z, v1.x, v1.x};
        else if (dominant == 1)
            ax = {v1.y, -v1.x - v1.z, v1.y};
        else
            ax = {v1.z, v1.z, -v1.x - v1.y};
        ax = normalized(ax);
        s = 1.0;
        c = -1.0;
    }
    const double half = std::atan2(s, c) * 0.5, sh = std::sin(half);
    return {std::cos(half), ax.x * sh, ax.y * sh, ax.z * sh};
}

// A rotation and a translation (the add-on's 4x4 matrices are never anything else).
struct Xf
{
    double m[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    Vec t;

    Vec apply(Vec v) const
    {
        return {m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z + t.x, m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z + t.y,
                m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z + t.z};
    }
    Vec rotate(Vec v) const { return apply(v) - t; }
};

// TreeMath.two_point_transform: Translation(origin) @ RotZ @ RotY, with its constants.
Xf two_point_transform(Vec origin, Vec target)
{
    const Vec v = target - origin;
    const Vec vf = flat(v);
    double ya = angle(v, vf, 3.14159);
    if (v.z > 0.0)
        ya = -ya;
    double za = angle({1.0, 0.0, 0.0}, vf, 0.0);
    if (v.y < 0.0)
        za = 6.283 - za;
    const double cy = std::cos(ya), sy = std::sin(ya), cz = std::cos(za), sz = std::sin(za);
    // RotZ @ RotY.
    Xf x;
    x.m[0][0] = cz * cy;
    x.m[0][1] = -sz;
    x.m[0][2] = cz * sy;
    x.m[1][0] = sz * cy;
    x.m[1][1] = cz;
    x.m[1][2] = sz * sy;
    x.m[2][0] = -sy;
    x.m[2][1] = 0.0;
    x.m[2][2] = cy;
    x.t = origin;
    return x;
}

// ---------------------------------------------------------------------------------------------------------------
// Python's random module: MT19937 seeded by init_by_array with the integer's 32-bit words, random() of 53 bits.

class Rng
{
public:
    explicit Rng(uint32_t seed)
    {
        mt_[0] = 19650218u;
        for (int i = 1; i < kN; ++i)
            mt_[i] = 1812433253u * (mt_[i - 1] ^ (mt_[i - 1] >> 30)) + uint32_t(i);
        int i = 1;
        const uint32_t key = seed;
        for (int k = kN; k; --k)
        {
            mt_[i] = (mt_[i] ^ ((mt_[i - 1] ^ (mt_[i - 1] >> 30)) * 1664525u)) + key;
            if (++i >= kN)
            {
                mt_[0] = mt_[kN - 1];
                i = 1;
            }
        }
        for (int k = kN - 1; k; --k)
        {
            mt_[i] = (mt_[i] ^ ((mt_[i - 1] ^ (mt_[i - 1] >> 30)) * 1566083941u)) - uint32_t(i);
            if (++i >= kN)
            {
                mt_[0] = mt_[kN - 1];
                i = 1;
            }
        }
        mt_[0] = 0x80000000u;
        index_ = kN;
    }

    double operator()()
    {
        const uint32_t a = next() >> 5, b = next() >> 6;
        return (a * 67108864.0 + b) * (1.0 / 9007199254740992.0);
    }

    // `n` draws nobody keeps.
    void skip(int n)
    {
        for (int i = 0; i < 2 * n; ++i)
            next();
    }

private:
    static constexpr int kN = 624, kM = 397;

    uint32_t next()
    {
        if (index_ >= kN)
        {
            for (int k = 0; k < kN; ++k)
            {
                const uint32_t y = (mt_[k] & 0x80000000u) | (mt_[(k + 1) % kN] & 0x7fffffffu);
                mt_[k] = mt_[(k + kM) % kN] ^ (y >> 1) ^ ((y & 1u) ? 0x9908b0dfu : 0u);
            }
            index_ = 0;
        }
        uint32_t y = mt_[index_++];
        y ^= y >> 11;
        y ^= (y << 7) & 0x9d2c5680u;
        y ^= (y << 15) & 0xefc60000u;
        y ^= y >> 18;
        return y;
    }

    uint32_t mt_[kN];
    int index_;
};

// ---------------------------------------------------------------------------------------------------------------
// The add-on's properties.

struct Props
{
    double add_angle, add_chance, add_chance_reduce, add_fork, add_horizontal, add_only_on_end, add_planar,
        add_regenerate, add_twist, add_up, add_up_random, auto_prune_keep_thick, auto_prune_low, bend_end_weight,
        bend_end_weight_solidify, bend_fatigue, bend_reaction, bend_weight, bend_weight_solidify, drop_obsolete,
        drop_shaded, drop_stick_around, drop_weak, favor_bright, favor_end, favor_end_reduce, favor_rising,
        grow_length, internode_gain, shade_area, shade_area_depth, shade_area_reduce, simulation_scale,
        thicken_deadwood, thicken_join, thicken_tips, thicken_tips_reduce, turn_random, turn_to_horizon,
        turn_to_light, turn_up, turn_up_in_shade, twig_density;
    int add_bud_life, add_side_branches, grow_nodes, shade_samples, simulation_flushes, twig_longevity, twig_wither;
    bool auto_prune_enabled, shade_leaf_sides, twig_side_on_end;

    static Props from(const std::map<std::string, double>& v)
    {
        const auto get = [&](const char* name) {
            const auto it = v.find(name);
            if (it == v.end())
                throw std::runtime_error(std::string("the input lacks the property ") + name);
            return it->second;
        };
        Props p{};
#define GROVE_F(n) p.n = get(#n);
#define GROVE_I(n) p.n = int(get(#n));
#define GROVE_B(n) p.n = get(#n) != 0.0;
        GROVE_F(add_angle) GROVE_F(add_chance) GROVE_F(add_chance_reduce) GROVE_F(add_fork) GROVE_F(add_horizontal)
        GROVE_F(add_only_on_end) GROVE_F(add_planar) GROVE_F(add_regenerate) GROVE_F(add_twist) GROVE_F(add_up)
        GROVE_F(add_up_random) GROVE_F(auto_prune_keep_thick) GROVE_F(auto_prune_low) GROVE_F(bend_end_weight)
        GROVE_F(bend_end_weight_solidify) GROVE_F(bend_fatigue) GROVE_F(bend_reaction) GROVE_F(bend_weight)
        GROVE_F(bend_weight_solidify) GROVE_F(drop_obsolete) GROVE_F(drop_shaded) GROVE_F(drop_stick_around)
        GROVE_F(drop_weak) GROVE_F(favor_bright) GROVE_F(favor_end) GROVE_F(favor_end_reduce) GROVE_F(favor_rising)
        GROVE_F(grow_length) GROVE_F(internode_gain) GROVE_F(shade_area) GROVE_F(shade_area_depth)
        GROVE_F(shade_area_reduce) GROVE_F(simulation_scale) GROVE_F(thicken_deadwood) GROVE_F(thicken_join)
        GROVE_F(thicken_tips) GROVE_F(thicken_tips_reduce) GROVE_F(turn_random) GROVE_F(turn_to_horizon)
        GROVE_F(turn_to_light) GROVE_F(turn_up) GROVE_F(turn_up_in_shade) GROVE_F(twig_density)
        GROVE_I(add_bud_life) GROVE_I(add_side_branches) GROVE_I(grow_nodes) GROVE_I(shade_samples)
        GROVE_I(simulation_flushes) GROVE_I(twig_longevity) GROVE_I(twig_wither)
        GROVE_B(auto_prune_enabled) GROVE_B(shade_leaf_sides) GROVE_B(twig_side_on_end)
#undef GROVE_F
#undef GROVE_I
#undef GROVE_B
        return p;
    }

    double internode_length() const { return grow_length / grow_nodes; }
    double thicken_exponent() const { return thicken_join * -2.0 + 4.0; }
};

// TreeMath.deviate: a side branch's direction from its parent's.
Vec deviate(double add_angle, int count, double add_twist, double initial_angle, double add_horizontal, double add_up,
            Vec parent_direction, int i, int j)
{
    const Vec direction = normalized(parent_direction);
    const Vec ax = two_point_transform({}, direction).rotate({0.0, 0.0, 1.0});
    Vec dev = rotate(axis_angle(ax, add_angle), direction);
    double offset = 0.0;
    switch (count)
    {
    case 1: offset = 2.4; break;
    case 2: offset = 1.5708 + add_twist; break;
    case 3: offset = 2.4; break;
    case 4: offset = 0.7854 + add_twist; break;
    case 5: offset = 0.6283; break;
    case 6: offset = 0.5236; break;
    default: break;
    }
    double ph = initial_angle + offset * i;
    ph += 6.2832 * j / count;
    ph = std::fmod(ph, 6.2832);
    if (ph < 0.0)
        ph += 6.2832;
    double horizontal = 1.0 - std::fabs(angle(parent_direction, flat(parent_direction), 0.0)) / 1.5708;
    if (parent_direction.x == 0.0 && parent_direction.y == 0.0)
        horizontal = 0.0;
    const double plagio = std::min(1.0, add_horizontal * horizontal);
    if (ph < 1.5708)
        ph = (1.0 - plagio) * ph;
    else if (ph < 4.7124)
        ph = plagio * 3.1416 + (1.0 - plagio) * ph;
    else
        ph = plagio * 6.2832 + (1.0 - plagio) * ph;
    dev = rotate(axis_angle(direction, ph), dev);
    const double strength = (1.0 - horizontal) * add_horizontal;
    dev = lerp(dev, flat(dev), strength);
    if (add_up != 0.0)
    {
        const Vec up{0.0, 0.0, 1.0}, down{0.0, 0.0, -1.0};
        if (add_up > 0.0)
            dev = angle(down, direction, 0.0) > 0.01 ? slerp(dev, up, add_up) : lerp(dev, up, add_up);
        else
            dev = angle(up, direction, 0.0) > 0.01 ? slerp(dev, down, -add_up) : lerp(dev, down, -add_up);
    }
    return dev;
}

// ---------------------------------------------------------------------------------------------------------------
// The tree.

using grove_shade::Pool;

// -- The tree's memory. Every branch, node list and list of branches is taken from the year's arena: a pass walks
// what Sim::compact laid out in its own order instead of allocations scattered over the heap, and what is taken off
// the tree is dropped without a free - its memory goes with its arena. ------------------------------------------
namespace arena
{
struct Year
{
    std::mutex lock;
    std::vector<std::unique_ptr<char[]>> chunks;
    uint64_t serial = 0;
    std::atomic<size_t> bytes{0};

    char* chunk(size_t size)
    {
        std::lock_guard<std::mutex> hold(lock);
        chunks.emplace_back(new char[size]);
        bytes += size;
        return chunks.back().get();
    }
};

static Year* current = nullptr;
static std::atomic<uint64_t> serial{0};
thread_local char* at = nullptr;
thread_local char* end = nullptr;
thread_local uint64_t taken_from = 0;

inline void* take(size_t bytes)
{
    constexpr size_t kChunk = size_t(1) << 22;
    bytes = (bytes + 15) & ~size_t(15);
    if (taken_from != current->serial || size_t(end - at) < bytes)
    {
        const size_t size = std::max(kChunk, bytes);
        at = current->chunk(size);
        end = at + size;
        taken_from = current->serial;
    }
    void* p = at;
    at += bytes;
    return p;
}

// A new arena for what is taken from now on; the one before stays until it is let go.
inline std::unique_ptr<Year> begin()
{
    auto year = std::make_unique<Year>();
    year->serial = ++serial;
    current = year.get();
    return year;
}

template <class T>
struct Alloc
{
    using value_type = T;
    Alloc() = default;
    template <class U>
    Alloc(const Alloc<U>&)
    {
    }
    T* allocate(size_t n) { return static_cast<T*>(take(n * sizeof(T))); }
    void deallocate(T*, size_t) {}
};
template <class T, class U>
bool operator==(const Alloc<T>&, const Alloc<U>&)
{
    return true;
}
template <class T, class U>
bool operator!=(const Alloc<T>&, const Alloc<U>&)
{
    return false;
}

// A branch is never destroyed: its memory, and that of everything under it, goes with its arena.
struct Leave
{
    template <class T>
    void operator()(T*) const
    {
    }
};
} // namespace arena

struct Branch;
using BranchPtr = std::unique_ptr<Branch, arena::Leave>;
using Subs = std::vector<BranchPtr, arena::Alloc<BranchPtr>>;

struct Node
{
    // What most passes read first, together: a pass reads whole cache lines.
    Subs subs;
    bool dead = false;
    int age = 0;
    Vec direction, pos;
    double radius = 0.0, weight = 0.0, thickness = 0.0, baked_weight = 0.0, photosynthesis = 0.0;
    Vec pos_last_year;
    double radius_last_year = 0.0, area_balanced = 0.0, area_balanced_last_year = 0.0, area_dead = 0.0,
           area_dead_total = 0.0, area_excess = 0.0, area_excess_ratio = 0.0;

    explicit Node(Vec d) : direction(d) {}

    // The takeover's copy of a node: every value, no branches.
    Node bare() const
    {
        Node c(direction);
        c.pos = pos;
        c.pos_last_year = pos_last_year;
        c.weight = weight;
        c.thickness = thickness;
        c.radius = radius;
        c.radius_last_year = radius_last_year;
        c.area_balanced = area_balanced;
        c.area_balanced_last_year = area_balanced_last_year;
        c.area_dead = area_dead;
        c.area_dead_total = area_dead_total;
        c.area_excess = area_excess;
        c.area_excess_ratio = area_excess_ratio;
        c.photosynthesis = photosynthesis;
        c.baked_weight = baked_weight;
        c.age = age;
        c.dead = dead;
        return c;
    }
};

struct Sim;

using Nodes = std::vector<Node, arena::Alloc<Node>>;

struct Branch
{
    Nodes nodes;
    bool is_trunk = false, marked_to_drop = false, dead = false, is_regenerative = false;
    // The pass (Sim::epoch) whose walk leaves this branch's subtree to a core of its own (Sim::down, Sim::up).
    uint32_t root = 0;
    double power = 1.0, shade = 0.0, photosynthesis = 0.0, leaf_area = 0.0, tip_thickness = 0.001,
           initial_angle = 0.0;
    Vec turn_to_light;

    // A branch whose two texture offsets were drawn for it in the walk's order (they are kept by nobody).
    explicit Branch(Vec direction) { nodes.emplace_back(direction); }

    // A new branch draws its two texture offsets, as the add-on's does.
    Branch(Vec direction, Rng& rng) : Branch(direction) { rng.skip(2); }

    void die()
    {
        dead = true;
        for (Node& n : nodes)
        {
            n.area_dead_total = 3.1415 * n.radius * n.radius;
            for (auto& sb : n.subs)
                sb->die();
        }
    }

    // The nodes after `keep` go, with the branches on them.
    void cut(size_t keep)
    {
        Node& end = nodes[keep];
        end.dead = true;
        end.area_dead += nodes[keep + 1].area_dead_total;
        nodes.erase(nodes.begin() + long(keep) + 1, nodes.end());
    }

    double highest(double h) const
    {
        for (const Node& n : nodes)
        {
            h = std::max(h, n.pos.z);
            for (const auto& sb : n.subs)
                h = std::max(h, sb->highest(h));
        }
        return h;
    }
};

// Python's `for b in list: ... list.remove(b)`: the branch after a removed one is skipped.
template <class Visit>
void visit_removing(Subs& subs, Visit&& visit)
{
    for (size_t k = 0; k < subs.size(); ++k)
        if (visit(*subs[k]))
            subs.erase(subs.begin() + long(k));
}

template <class... A>
BranchPtr make_branch(A&&... a)
{
    return BranchPtr(new (arena::take(sizeof(Branch))) Branch(std::forward<A>(a)...));
}

struct Twig
{
    Xf m;
    int type; // 0 side, 1 end.
    double leaf_area;
};

struct Sim
{
    Props p;
    Rng rng;
    // The arena the tree lives in; the tree moves to a new one once the old holds as much again of what the tree
    // no longer uses (Sim::compact).
    std::unique_ptr<arena::Year> memory = arena::begin();
    size_t compacted = 0;
    BranchPtr tree;
    int age = 0;
    int threads = 0;
    // Seconds spent building the shade casters and casting the shade rays.
    double shade_build = 0.0, shade_cast = 0.0;
    std::unique_ptr<Pool> pool;
    // The branches the last shade counted: a tree this large walks its passes on every core.
    size_t size_hint = 0;
    static constexpr size_t kWide = 3000;

    // What the thickening remembers of last year and weighs as it goes (Sim::thicken_tree), and what the year's
    // settling makes the values relative to (Sim::settle_tree).
    static constexpr int kPosition = 1, kRadius = 2;
    struct Weights
    {
        double end, bend;
    };
    struct Relative
    {
        double thickness, photosynthesis;
    };

    // -- The passes on every core. The branches two levels below the trunk ("roots") head subtrees no pass reads
    // across: a pass that hands values down walks the trunk and the first level, leaves the roots it reaches in
    // `jobs` and walks their subtrees side by side after it; a pass that sums values up walks the roots it would reach
    // first and then the trunk and the first level, taking the roots' sums as they stand; a walk that lists things
    // has each root's list put in where the trunk's walk left the root. Each branch gets the same arithmetic in the
    // same order as in one walk, and the random draws are taken in one walk's order, so the tree is the same to the
    // bit. ----------------------------------------------------------------------------------------------------
    struct Job
    {
        Branch* b;
        Vec pos;
        Quat q;
        // What the bend up hands the root (Sim::settle).
        Vec up_pos;
        Quat up_q;
        const Node* a;
        const Node* z;
        // Where the root's list goes into the trunk's walk's list (Sim::gather).
        size_t at;
        // Where the root goes when it has moved (Sim::compact).
        BranchPtr* slot = nullptr;
    };
    bool split = false;
    // The pass the roots are marked for: a root is a branch whose `root` is this number.
    uint32_t epoch = 0;
    std::vector<Job> jobs;

    bool wide() const { return pool && pool->size() > 1 && size_hint >= kWide; }

    // Marks the roots under the trunk's and the first level's branches that `reach` lets a walk into.
    template <class Reach>
    void mark(Reach&& reach, std::vector<Branch*>* out = nullptr)
    {
        ++epoch;
        for (Node& n0 : tree->nodes)
            for (auto& b1 : n0.subs)
                if (reach(*b1))
                    for (Node& n1 : b1->nodes)
                        for (auto& b2 : n1.subs)
                            if (reach(*b2))
                            {
                                b2->root = epoch;
                                if (out)
                                    out->push_back(b2.get());
                            }
    }

    // A pass handing values down meets a root: left for later (true) while the trunk's walk is split.
    bool defer(Branch& b, Vec pos = {}, Quat q = {}, const Node* a = nullptr, const Node* z = nullptr)
    {
        if (!split || b.root != epoch)
            return false;
        jobs.push_back({&b, pos, q, {}, {}, a, z, 0});
        return true;
    }

    // A walk that lists things meets a root: its list goes in at `at` of the trunk's walk's list.
    bool defer_at(Branch& b, size_t at)
    {
        if (!defer(b))
            return false;
        jobs.back().at = at;
        return true;
    }

    // A pass summing values up meets a root whose sums it has already.
    bool taken(const Branch& b) const { return split && b.root == epoch; }

    template <class Walk, class Rest>
    void down(Walk&& walk, Rest&& rest)
    {
        if (!wide())
        {
            walk();
            return;
        }
        mark([](const Branch&) { return true; });
        jobs.clear();
        split = true;
        walk();
        split = false;
        pool->run(jobs.size(), [&](size_t i) { rest(jobs[i]); });
    }

    template <class Reach, class One, class Walk>
    void up(Reach&& reach, One&& one, Walk&& walk)
    {
        if (!wide())
        {
            walk();
            return;
        }
        std::vector<Branch*> roots;
        mark(reach, &roots);
        pool->run(roots.size(), [&](size_t i) { one(*roots[i]); });
        split = true;
        walk();
        split = false;
    }

    // `top` with `parts[i]` put in at `at[i]` (in order).
    template <class T>
    static std::vector<T> join(const std::vector<T>& top, const std::vector<size_t>& at,
                               const std::vector<std::vector<T>>& parts)
    {
        size_t total = top.size();
        for (const auto& part : parts)
            total += part.size();
        std::vector<T> all;
        all.reserve(total);
        size_t from = 0;
        for (size_t i = 0; i < parts.size(); ++i)
        {
            all.insert(all.end(), top.begin() + long(from), top.begin() + long(at[i]));
            all.insert(all.end(), parts[i].begin(), parts[i].end());
            from = at[i];
        }
        all.insert(all.end(), top.begin() + long(from), top.end());
        return all;
    }

    // What a walk from the trunk lists, in its order: walk(list) from the trunk, rest(job, list) from a root.
    template <class T, class Walk, class Rest>
    std::vector<T> gather(Walk&& walk, Rest&& rest)
    {
        std::vector<T> top;
        if (!wide())
        {
            walk(top);
            return top;
        }
        mark([](const Branch&) { return true; });
        jobs.clear();
        split = true;
        walk(top);
        split = false;
        std::vector<std::vector<T>> parts(jobs.size());
        std::vector<size_t> at(jobs.size());
        pool->run(jobs.size(), [&](size_t i) {
            at[i] = jobs[i].at;
            rest(jobs[i], parts[i]);
        });
        return join(top, at, parts);
    }

    // f(i) for i below n, on every core in runs of `grain` when the tree is large.
    template <class F>
    void each(size_t n, size_t grain, F&& f)
    {
        if (!wide())
        {
            for (size_t i = 0; i < n; ++i)
                f(i);
            return;
        }
        pool->run((n + grain - 1) / grain, [&](size_t k) {
            for (size_t i = k * grain, e = std::min(n, i + grain); i < e; ++i)
                f(i);
        });
    }

    void make_relative_tree()
    {
        const double t = tree->nodes[0].thickness, ph = tree->nodes[0].photosynthesis;
        down([&] { make_relative(*tree, t, ph); }, [&](const Job& j) { make_relative(*j.b, t, ph); });
    }
    // The year's start: the values made relative to the trunk's base (Grove's make_relative), the wood bent down,
    // solidified and bent up.
    void settle_tree()
    {
        const Vec base = tree->nodes[0].pos;
        const Relative r{tree->nodes[0].thickness, tree->nodes[0].photosynthesis};
        down([&] { settle(*tree, base, {}, base, {}, r); }, [&](const Job& j) {
            if (j.b->nodes.size() >= 2)
                settle(*j.b, j.pos, j.q, j.up_pos, j.up_q, r);
            else
                solidify(*j.b, r);
        });
    }
    void bend_down_tree()
    {
        down([&] { bend_down(*tree, tree->nodes[0].pos, {}); }, [&](const Job& j) { bend_down(*j.b, j.pos, j.q); });
    }
    void engulf_tree()
    {
        down([&] { engulf(*tree, nullptr, nullptr); }, [&](const Job& j) { engulf(*j.b, j.a, j.z); });
    }
    void dissolve_tree()
    {
        down([&] { dissolve(*tree); }, [&](const Job& j) { dissolve(*j.b); });
    }
    void weigh_tree(double end_weight, double bend_weight)
    {
        up([](const Branch&) { return true; }, [&](Branch& b) { weigh(b, end_weight, bend_weight); },
           [&] { weigh(*tree, end_weight, bend_weight); });
    }
    // The thickening; `what` takes each node's position (kPosition) or radius (kRadius) as last year's first, as
    // Grove does in a walk of its own just before, and with `w` the wood is weighed in the same walk (Grove's weigh
    // just after, which reads a node once the thickening has done with it).
    void thicken_tree(double e, double gain, double deadwood, int what = 0, const Weights* w = nullptr)
    {
        up([](const Branch&) { return true; },
           [&](Branch& b) {
               if (b.nodes.size() >= 2 && !b.dead)
                   thicken(b, e, gain, deadwood, what, w);
               else
               {
                   if (what)
                       remember(b, what);
                   if (w)
                       weigh(b, w->end, w->bend);
               }
           },
           [&] { thicken(*tree, e, gain, deadwood, what, w); });
    }
    void photosynthesize_tree()
    {
        up([](const Branch& b) { return !b.dead; }, [&](Branch& b) { photosynthesize(b); },
           [&] { photosynthesize(*tree); });
    }
    void flow_tree()
    {
        down([&] { flow(*tree); }, [&](const Job& j) { flow(*j.b); });
    }

    // A takeover's new branch draws its two texture offsets and keeps neither: the walk counts them and the stream
    // moves on by as many after it, as one walk's would.
    std::atomic<int> takeovers{0};
    void lateral_takeover_tree()
    {
        takeovers = 0;
        down([&] { lateral_takeover(*tree); }, [&](const Job& j) { lateral_takeover(*j.b); });
        rng.skip(2 * takeovers);
    }

    // The year's growth. The draws a tip takes depend on the turns it has taken, so the turns are worked out one tip
    // after another in the add-on's order; what a tip starts from is read and what it grew is written on every core.
    struct Tip
    {
        Vec pos, previous, direction, ply, light;
        double turn_up, light_strength, power, internode, horizon;
        int new_nodes, single;
        size_t at;
    };
    struct Step
    {
        Vec direction, pos, ply;
    };

    void grow_tree()
    {
        const auto tips = gather<Branch*>([&](std::vector<Branch*>& out) { age_nodes(*tree, out); },
                                          [&](const Job& j, std::vector<Branch*>& out) { age_nodes(*j.b, out); });
        std::vector<Tip> from(tips.size());
        each(tips.size(), 1024, [&](size_t k) { from[k] = tip(*tips[k]); });
        size_t total = 0;
        for (Tip& t : from)
        {
            t.at = total;
            total += size_t(t.new_nodes);
        }
        std::vector<Step> steps(total);
        std::vector<Vec> first(tips.size());
        for (size_t k = 0; k < tips.size(); ++k)
            turn(from[k], &steps[from[k].at], first[k]);
        each(tips.size(), 1024, [&](size_t k) {
            Branch& b = *tips[k];
            const Tip& t = from[k];
            if (t.new_nodes)
            {
                if (t.single)
                    b.nodes[0].direction = first[k];
                else
                    b.nodes.back().direction = steps[t.at].direction;
                b.nodes.reserve(b.nodes.size() + size_t(t.new_nodes));
                for (int i = 0; i < t.new_nodes; ++i)
                {
                    const Step& s = steps[t.at + size_t(i)];
                    b.nodes.emplace_back(i + 1 < t.new_nodes ? steps[t.at + size_t(i) + 1].direction : s.direction);
                    b.nodes.back().pos = s.pos;
                    b.nodes.back().pos_last_year = s.ply;
                }
                const double tip = p.thicken_tips / 2.0;
                const double reduced = std::sqrt(tip * tip * t.power);
                b.tip_thickness = 2.0 * (p.thicken_tips_reduce * reduced + (1.0 - p.thicken_tips_reduce) * tip);
            }
            b.is_regenerative = false;
            b.leaf_area = std::max(0.0, b.power);
        });
    }

    // What a tip starts its growth from (Grove's grow before its turns).
    Tip tip(const Branch& b) const
    {
        Tip t{};
        const double gn = double(p.grow_nodes);
        t.turn_up = ((1.0 - b.shade) * p.turn_up + b.shade * p.turn_up_in_shade) / gn;
        if (b.is_regenerative)
            t.turn_up = p.turn_up / 5.0;
        t.light_strength = p.turn_to_light * length(b.turn_to_light) * b.shade / gn * 10.0;
        double power = std::min(b.power, 1.0);
        const size_t n = b.nodes.size();
        const Vec direction = n > 1 ? b.nodes.back().pos - b.nodes[n - 2].pos : b.nodes.back().direction;
        const Vec up{0.0, 0.0, 1.0};
        power *= 1.0 - angle(up, direction, 0.0) / 3.1415 * p.favor_rising;
        t.power = std::max(power, 0.0);
        t.new_nodes = int(t.power * gn);
        if (std::fmod(t.power * gn, 1.0) > 0.3)
            ++t.new_nodes;
        t.internode = t.new_nodes ? t.power * p.internode_length() * gn / t.new_nodes : 0.0;
        if (t.light_strength != 0.0)
            t.light = normalized(b.turn_to_light) * t.internode;
        t.horizon = p.turn_to_horizon * std::sqrt(b.shade) * 3.0 / gn;
        t.single = n == 1;
        t.pos = b.nodes.back().pos;
        t.previous = n > 1 ? b.nodes[n - 2].pos : Vec{};
        t.direction = b.nodes.back().direction;
        t.ply = b.nodes.back().pos_last_year;
        return t;
    }

    // A tip's turns (Grove's grow loop) on what tip() read: each new node's direction, position and last year's
    // position; `first` the first node's direction when the branch had one node.
    void turn(Tip t, Step* out, Vec& first)
    {
        const Vec up{0.0, 0.0, 1.0};
        static const Quat quarter = axis_angle(up, 0.5 * kPi);
        bool single = t.single != 0;
        for (int k = 0; k < t.new_nodes; ++k)
        {
            Vec direction = single ? t.direction : t.pos - t.previous;
            const Quat diff = rotation_difference(t.direction, direction);
            const Vec fd = flat(direction);
            const double heading = (1.0 - rng() * 2.0) * p.turn_random;
            direction = rotate(axis_angle(up, heading), direction);
            Vec pitch_axis = rotate(quarter, fd);
            if (fd.x < 0.01 && fd.y < 0.01)
                pitch_axis = rotate(axis_angle(up, 6.28 * rng()), pitch_axis);
            const double pitch = (1.0 - rng() * 2.0) * p.turn_random / (t.power + 0.00001);
            direction = rotate(axis_angle(pitch_axis, pitch), direction);
            direction = normalized(direction) * t.internode;
            if (t.light_strength != 0.0)
                direction = slerp(direction, t.light, t.light_strength);
            const Vec gravi = cross(normalized(direction), {0.0, 0.0, -1.0});
            direction = rotate(axis_angle(gravi, -t.turn_up * 1.5 * length(gravi)), direction);
            if (p.turn_to_horizon > 0.0 && std::fabs(direction.x) + std::fabs(direction.y) > 0.0001)
                direction = slerp(direction, flat(direction), t.horizon);
            direction = normalized(direction) * t.internode;
            direction = rotate(conjugated(diff), direction);
            if (single)
                first = normalized(t.direction) * length(direction);
            const Vec pos = t.pos + direction, ply = t.ply + direction * 0.1;
            out[k] = {direction, pos, ply};
            t.previous = t.pos;
            t.pos = pos;
            t.ply = ply;
            t.direction = direction;
            single = false;
        }
    }

    // A node a pass may give a branch: node `i` of `b`.
    struct Bud
    {
        Branch* b;
        uint32_t i;
    };

    // The side branches: the young nodes listed on every core, the draws taken in the walk's order (whether a bud
    // grows and forks, then per shoot its upturn, the two texture offsets and its angle), the shoots made on every
    // core.
    void add_side_branches_tree()
    {
        const auto buds = gather<Bud>([&](std::vector<Bud>& out) { side_buds(*tree, out); },
                                      [&](const Job& j, std::vector<Bud>& out) { side_buds(*j.b, out); });
        struct Shoot
        {
            Branch* b;
            uint32_t i;
            int count;
            bool fork;
            size_t draws;
        };
        std::vector<Shoot> shoots;
        std::vector<double> draws;
        for (const Bud& u : buds)
        {
            Branch& b = *u.b;
            const size_t n = b.nodes.size();
            Node& node = b.nodes[u.i];
            if (u.i != n - 1 && rng() < p.add_only_on_end)
                continue;
            const double add_chance = p.add_chance - p.add_chance_reduce * p.add_chance * (1.0 - b.power);
            if (rng() > add_chance || !node.subs.empty() || node.dead)
                continue;
            int count = int(p.add_side_branches * std::min(1.0, b.power));
            if (p.add_side_branches > 1 && count < 2)
                count = 2;
            else if (p.add_side_branches == 1 && count == 0)
                count = 1;
            bool fork = false;
            if (u.i == n - 1 && rng() < p.add_fork * b.power)
            {
                fork = true;
                b.nodes.back().dead = true;
                if (count == 1)
                    count = 2;
            }
            shoots.push_back({&b, u.i, count, fork, draws.size()});
            for (int j = 0; j < count; ++j)
            {
                draws.push_back(rng());
                rng.skip(2);
                draws.push_back(rng());
            }
        }
        each(shoots.size(), 16, [&](size_t k) {
            const Shoot& s = shoots[k];
            Branch& b = *s.b;
            const size_t n = b.nodes.size(), i = s.i;
            Node& node = b.nodes[i];
            const Vec up{0.0, 0.0, 1.0};
            const double add_angle = s.fork ? p.add_angle / 2.0 : p.add_angle;
            double favor_end = p.favor_end;
            Vec direction = node.direction;
            if (i < n - 1)
                direction = b.nodes[i + 1].pos - node.pos;
            const double squeeze_end = angle(up, direction, 0.0) / 3.1415 * p.favor_end_reduce * 2.0;
            favor_end *= 1.0 - squeeze_end;
            const double power = b.power * (1.0 - favor_end);
            direction = i != n - 1 ? b.nodes[i + 1].pos - node.pos : node.pos - b.nodes[i - 1].pos;
            const Quat diff = rotation_difference(node.direction, direction);
            for (int j = 0; j < s.count; ++j)
            {
                const double up_now = p.add_up + p.add_up_random * (0.5 - draws[s.draws + 2 * j]);
                Vec dir = deviate(add_angle, s.count, p.add_twist, b.initial_angle, p.add_horizontal, up_now,
                                  direction, int(i), j);
                dir = normalized(dir) * p.internode_length();
                dir = rotate(conjugated(diff), dir);
                auto sb = make_branch(dir);
                const double squeeze = angle(up, dir, 0.0) / 3.1415 * p.favor_rising;
                sb->power = std::max(0.0, power * (1.0 - squeeze));
                sb->shade = b.shade;
                sb->photosynthesis = sb->power * (1.0 - b.shade);
                sb->initial_angle = draws[s.draws + 2 * j + 1] * 6.2832;
                sb->nodes[0].pos = node.pos;
                sb->nodes[0].pos_last_year = node.pos_last_year;
                sb->tip_thickness = p.thicken_tips;
                sb->turn_to_light = b.turn_to_light;
                node.subs.push_back(std::move(sb));
            }
        });
    }

    // The regenerative shoots: the nodes listed on every core, four draws each in the walk's order, made on every
    // core.
    void add_regenerative_tree()
    {
        const auto buds = gather<Bud>([&](std::vector<Bud>& out) { regenerative_buds(*tree, out); },
                                      [&](const Job& j, std::vector<Bud>& out) { regenerative_buds(*j.b, out); });
        std::vector<double> draws(2 * buds.size());
        for (size_t k = 0; k < buds.size(); ++k)
        {
            draws[2 * k] = rng();
            rng.skip(2);
            draws[2 * k + 1] = rng();
        }
        each(buds.size(), 16, [&](size_t k) {
            Branch& b = *buds[k].b;
            const size_t n = b.nodes.size(), i = buds[k].i;
            Node& node = b.nodes[i];
            if (i != n - 1)
                node.dead = false;
            const double a = b.initial_angle + draws[2 * k] * 6.283;
            Vec dir = deviate(p.add_angle, 1, 0.0, a, p.add_horizontal, -0.5, node.direction, int(i), 0);
            dir = normalized(dir) * p.internode_length();
            auto sb = make_branch(dir);
            sb->power = 1.0;
            sb->shade = b.shade;
            sb->initial_angle = draws[2 * k + 1] * 6.2832;
            sb->nodes[0].pos = node.pos;
            sb->nodes[0].pos_last_year = node.pos_last_year;
            sb->is_regenerative = true;
            node.subs.push_back(std::move(sb));
        });
    }

    // The drop: the walk on every core (the roots first, as a pass summing values up, since a branch's fate waits on
    // its subs'), then the dead branches snapped in the walk's order with their draws and taken off their nodes.
    // A dead branch the walk met (`b`, under `node`) or, with no node, a branch whose end died of weakness.
    struct Drop
    {
        Branch* b;
        Node* node;
    };

    std::pair<int, int> drop_tree(double dead_exponent, double shaded)
    {
        Branch& t = *tree;
        if (t.is_trunk && t.dead)
            snap(t, snap_at(t, dead_exponent));
        std::vector<Drop> events;
        if (!wide())
            drop_walk(t, shaded, events);
        else
        {
            // The roots: the live branches under the first level's branches the trunk's walk walks and keeps alive.
            std::vector<Branch*> roots;
            ++epoch;
            for (Node& n0 : t.nodes)
                for (auto& b1 : n0.subs)
                {
                    const Branch& p1 = *b1;
                    if (p1.dead || p1.nodes[0].radius == 0.0 || p1.nodes[0].area_excess_ratio > 1.0 - p.drop_obsolete)
                        continue;
                    for (const Node& n1 : p1.nodes)
                        for (auto& b2 : n1.subs)
                            if (!b2->dead)
                            {
                                b2->root = epoch;
                                roots.push_back(b2.get());
                            }
                }
            std::vector<std::vector<Drop>> parts(roots.size());
            pool->run(roots.size(), [&](size_t i) {
                Branch& r = *roots[i];
                if (r.nodes[0].radius == 0.0)
                    r.die();
                else if (r.nodes[0].area_excess_ratio > 1.0 - p.drop_obsolete)
                    r.die();
                drop_walk(r, shaded, parts[i]);
            });
            std::vector<Drop> top;
            std::vector<size_t> at;
            split = true;
            drop_walk(t, shaded, top, &at);
            split = false;
            if (at.size() != roots.size())
                throw std::runtime_error("the drop's walk met other roots than it marked");
            events = join(top, at, parts);
        }
        // A branch marked to drop is dead, and the walk meets every dead branch under the nodes it walks: the nodes
        // that hold one are the only ones whose branches go. The snaps' draws are taken in the events' order; no dead
        // branch the walk met lies on another, so the snaps and the nodes' removals are done on every core.
        int dead_ends = 0;
        std::vector<Node*> holders;
        std::vector<int> snaps(events.size());
        for (size_t k = 0; k < events.size(); ++k)
            if (events[k].node)
            {
                snaps[k] = snap_at(*events[k].b, dead_exponent);
                holders.push_back(events[k].node);
            }
            else
                ++dead_ends;
        each(events.size(), 1024, [&](size_t k) {
            if (events[k].node)
                snap(*events[k].b, snaps[k]);
        });
        std::sort(holders.begin(), holders.end());
        holders.erase(std::unique(holders.begin(), holders.end()), holders.end());
        std::atomic<int> dropped{0};
        each(holders.size(), 256, [&](size_t k) {
            Node* node = holders[k];
            visit_removing(node->subs, [&](Branch& sb) {
                if (!sb.marked_to_drop)
                    return false;
                node->area_dead += 3.14159 * sb.nodes[0].radius * sb.nodes[0].radius;
                dropped.fetch_add(1, std::memory_order_relaxed);
                if (node->subs.size() == 1)
                    node->dead = true;
                return true;
            });
        });
        return {dropped.load(), dead_ends};
    }

    // Where a dead branch snaps, by its draw, and the snap.
    int snap_at(const Branch& d, double dead_exponent)
    {
        return int(std::pow(rng(), dead_exponent) * double(d.nodes.size() - 1)) + 1;
    }
    static void snap(Branch& d, int cut_after)
    {
        if (cut_after < 2)
            d.marked_to_drop = true;
        else if (size_t(cut_after) < d.nodes.size() - 1)
            d.cut(size_t(cut_after - 1));
    }

    // The drop's walk of a live branch: what dies, what is snapped and where the dead ends are, in order; `at` gets
    // where the trunk's walk takes a root's list.
    void drop_walk(Branch& b, double shaded, std::vector<Drop>& out, std::vector<size_t>* at = nullptr)
    {
        bool has_sub = false;
        for (Node& node : b.nodes)
            for (auto& sbp : node.subs)
            {
                Branch& sb = *sbp;
                if (taken(sb))
                    at->push_back(out.size());
                else if (sb.dead)
                    out.push_back({&sb, &node});
                else
                {
                    if (sb.nodes[0].radius == 0.0)
                        sb.die();
                    else if (sb.nodes[0].area_excess_ratio > 1.0 - p.drop_obsolete)
                        sb.die();
                    drop_walk(sb, shaded, out, at);
                }
                if (!sb.dead)
                    has_sub = true;
            }
        if (b.power < p.drop_weak)
        {
            out.push_back({&b, nullptr});
            b.nodes.back().dead = true;
        }
        if (b.shade > shaded)
        {
            b.nodes.back().dead = true;
            if (!has_sub && !b.is_trunk)
                b.die();
        }
    }

    Sim(const Props& props, uint32_t seed) : p(props), rng(seed) {}

    // -- Planting (OperatorRestart.create_new_trees under the properties the add operator planted with). --------
    void plant(const Props& a)
    {
        // The add operator places its placeholder grove first.
        for (int i = 0; i < 200; ++i)
            rng();
        const Vec direction{0.0, 0.002, a.internode_length()};
        tree = make_branch(direction, rng);
        Branch& t = *tree;
        t.nodes[0].direction = direction / 2.0;
        t.nodes.emplace_back(direction / 2.0);
        t.nodes.back().pos = direction / 2.0;
        t.nodes.back().pos_last_year = direction / 2.0 * 0.1;
        t.nodes.emplace_back(direction / 2.0);
        t.nodes.back().pos = direction;
        t.nodes.back().pos_last_year = direction * 0.1;
        t.tip_thickness = a.thicken_tips;
        t.initial_angle = rng() * 2.0 * kPi;
        t.is_trunk = true;
        weigh(t, 0.0, 0.0);
        thicken(t, a.thicken_exponent(), 0.0, a.thicken_deadwood, 0, nullptr);
        for (Node& n : t.nodes)
        {
            n.pos = n.pos / a.simulation_scale;
            n.pos_last_year = n.pos_last_year / a.simulation_scale;
        }
        // The add operator builds the new tree once: thickened, weighed and bent as the add-on's build does.
        thicken(t, a.thicken_exponent(), a.internode_gain, a.thicken_deadwood, 0, nullptr);
        make_relative(t, t.nodes[0].thickness, t.nodes[0].photosynthesis);
        weigh(t, a.bend_end_weight, a.bend_weight);
        bend_down(t, t.nodes[0].pos, {});
    }

    // -- The passes of Branch.py. ----------------------------------------------------------------------------------
    void auto_prune_low(Branch& b, double trim, double keep_thick)
    {
        long cut_after = -1;
        const size_t last = b.nodes.size() - 1;
        for (size_t i = 0; i < b.nodes.size(); ++i)
        {
            Node& node = b.nodes[i];
            if (!node.subs.empty())
            {
                const double top = b.nodes.back().pos.z;
                node.subs.erase(std::remove_if(node.subs.begin(), node.subs.end(),
                                               [&](const BranchPtr& sb) {
                                                   return !(sb->nodes[0].pos.z > trim ||
                                                            sb->nodes[0].radius * 2.0 > keep_thick ||
                                                            sb->nodes.back().pos.z > top);
                                               }),
                                node.subs.end());
                visit_removing(node.subs, [&](Branch& sb) {
                    auto_prune_low(sb, trim, keep_thick);
                    return sb.nodes.size() < 2;
                });
            }
            if (i != last)
            {
                if (b.nodes[i + 1].pos.z < trim && b.nodes[i].pos.z >= trim)
                {
                    if (b.is_trunk)
                    {
                        if (b.nodes.back().pos.z < trim)
                            cut_after = long(i);
                    }
                    else
                    {
                        cut_after = long(i);
                        break;
                    }
                }
                if (b.nodes[0].pos.z < trim && b.nodes[0].radius * 2.0 > keep_thick &&
                    b.nodes[i + 1].pos.z < b.nodes[i].pos.z && !b.is_trunk)
                {
                    cut_after = long(i);
                    break;
                }
            }
        }
        if (cut_after != -1)
            b.cut(size_t(cut_after));
    }

    void takeover(Branch& b, size_t i, Branch* thickest, bool kill_side)
    {
        auto& subs = b.nodes[i].subs;
        const auto it = std::find_if(subs.begin(), subs.end(), [&](const auto& s) { return s.get() == thickest; });
        BranchPtr t = std::move(*it);
        subs.erase(it);
        Vec offset;
        if (i != 0)
        {
            Vec& before = b.nodes[i - 1].direction;
            offset = (before - (before + t->nodes[0].direction) / 2.0) / 2.0;
            before -= offset;
        }
        Nodes lead;
        lead.reserve(i + t->nodes.size());
        for (size_t k = 0; k < i; ++k)
            lead.push_back(std::move(b.nodes[k]));
        Node at = b.nodes[i].bare();
        at.subs = std::move(b.nodes[i].subs);
        lead.push_back(std::move(at));
        for (size_t k = 1; k < t->nodes.size(); ++k)
            lead.push_back(std::move(t->nodes[k]));
        lead[i].direction = t->nodes[0].direction + offset;
        auto lateral = make_branch(Vec{});
        ++takeovers;
        lateral->nodes.clear();
        lateral->nodes.push_back(b.nodes[i].bare());
        for (size_t k = i + 1; k < b.nodes.size(); ++k)
            lateral->nodes.push_back(std::move(b.nodes[k]));
        // The add-on clears the branches of the lateral's second node too.
        if (lateral->nodes.size() > 1)
            lateral->nodes[1].subs.clear();
        lateral->tip_thickness = b.tip_thickness;
        b.tip_thickness = t->tip_thickness;
        if (kill_side)
        {
            lateral->die();
            lateral->nodes[0].area_dead = 0.0;
        }
        b.nodes = std::move(lead);
        if (lateral->nodes.size() > 1)
            b.nodes[i].subs.push_back(std::move(lateral));
        for (auto& sb : b.nodes[i].subs)
            sb->nodes[0].direction += offset;
    }

    void lateral_takeover(Branch& b)
    {
        if (b.nodes.back().dead)
        {
            bool flag = false, skip_thicker = false;
            size_t at = 0;
            Branch* thickest = nullptr;
            for (size_t j = b.nodes.size(); j-- > 0;)
            {
                Node& node = b.nodes[j];
                if (node.subs.empty())
                    continue;
                thickest = node.subs[0].get();
                for (size_t k = 1; k < node.subs.size(); ++k)
                {
                    Branch* sb = node.subs[k].get();
                    if (thickest->dead)
                    {
                        thickest = sb;
                        continue;
                    }
                    if (sb->nodes[0].thickness > thickest->nodes[0].thickness && sb->nodes.size() > 1)
                        thickest = sb;
                }
                if (thickest->nodes.size() < 2 || thickest->dead)
                    continue;
                if (node.radius < 0.01 || thickest->nodes[0].radius > 0.5 * node.radius)
                {
                    flag = true;
                    at = j;
                }
                else
                    skip_thicker = true;
                break;
            }
            if (flag)
                takeover(b, at, thickest, true);
            else if (!skip_thicker)
                b.die();
        }
        {
            bool flag = false;
            size_t at = 0;
            Branch* thickest = nullptr;
            const size_t last = b.nodes.size() - 1;
            for (size_t j = 0; j < b.nodes.size(); ++j)
            {
                Node& node = b.nodes[j];
                if (node.subs.empty())
                    continue;
                thickest = node.subs[0].get();
                for (size_t k = 1; k < node.subs.size(); ++k)
                    if (node.subs[k]->nodes[0].thickness > thickest->nodes[0].thickness)
                        thickest = node.subs[k].get();
                if (j != last && thickest->nodes[0].radius * 2.0 > b.nodes[j + 1].radius * 2.0 + 0.002 &&
                    !thickest->dead)
                {
                    flag = true;
                    at = j;
                    break;
                }
            }
            if (flag)
                takeover(b, at, thickest, false);
        }
        for (Node& node : b.nodes)
            for (auto& sb : node.subs)
                if (!sb->dead && !defer(*sb))
                    lateral_takeover(*sb);
    }

    void flow(Branch& b)
    {
        for (Node& node : b.nodes)
            for (auto& sb : node.subs)
            {
                if (sb->dead)
                {
                    sb->power = 0.0;
                    continue;
                }
                if (!defer(*sb))
                    flow(*sb);
            }
        b.power = p.favor_bright * b.photosynthesis + (1.0 - p.favor_bright);
    }

    void side_buds(Branch& b, std::vector<Bud>& out)
    {
        for (Node& node : b.nodes)
            for (auto& sb : node.subs)
                if (!sb->dead && !defer_at(*sb, out.size()))
                    side_buds(*sb, out);
        for (size_t i = 1; i < b.nodes.size(); ++i)
            if (b.nodes[i].age <= p.add_bud_life)
                out.push_back({&b, uint32_t(i)});
    }

    void regenerative_buds(Branch& b, std::vector<Bud>& out)
    {
        if (b.dead)
            return;
        const size_t n = b.nodes.size();
        for (size_t i = 1; i < n; ++i)
        {
            Node& node = b.nodes[i];
            for (auto& sb : node.subs)
                if (!sb->dead && !defer_at(*sb, out.size()))
                    regenerative_buds(*sb, out);
            if ((node.subs.empty() || i == n - 1) && node.area_excess_ratio > 1.0 - p.add_regenerate)
                out.push_back({&b, uint32_t(i)});
        }
    }

    // The year's ages; `out` gets the branches whose tips grow, in the order the add-on grows them.
    void age_nodes(Branch& b, std::vector<Branch*>& out)
    {
        for (Node& node : b.nodes)
        {
            ++node.age;
            for (auto& sb : node.subs)
                if (!sb->dead && !defer_at(*sb, out.size()))
                    age_nodes(*sb, out);
        }
        if (!b.nodes.back().dead)
            out.push_back(&b);
    }

    double photosynthesize(Branch& b)
    {
        for (size_t i = b.nodes.size(); i-- > 0;)
        {
            Node& node = b.nodes[i];
            if (i == b.nodes.size() - 1)
                node.photosynthesis = b.dead ? 0.0 : 1.0 - b.shade;
            else
                node.photosynthesis = b.nodes[i + 1].photosynthesis;
            for (auto& sb : node.subs)
                if (!sb->dead)
                    node.photosynthesis += taken(*sb) ? sb->nodes[0].photosynthesis : photosynthesize(*sb);
        }
        return b.nodes[0].photosynthesis;
    }

    // Returns the weight at the base.
    double weigh(Branch& b, double end_weight, double bend_weight)
    {
        for (size_t i = b.nodes.size(); i-- > 0;)
            weigh_node(b, i, end_weight, bend_weight, [&](const Branch& sb) { return taken(sb); });
        return b.nodes[0].weight;
    }

    // Node `i`'s weight: its wood's, the next node's and its branches' (weighed already where `weighed` says so).
    template <class Weighed>
    void weigh_node(Branch& b, size_t i, double end_weight, double bend_weight, Weighed&& weighed)
    {
        Node& node = b.nodes[i];
        if (i == b.nodes.size() - 1)
            node.weight = end_weight / 5000000.0;
        else
        {
            node.weight = length(node.direction) * kPi * node.radius * node.radius;
            node.weight *= bend_weight / 100.0;
            node.weight += b.nodes[i + 1].weight;
        }
        for (auto& sb : node.subs)
            node.weight += weighed(*sb) ? sb->nodes[0].weight : weigh(*sb, end_weight, bend_weight);
    }

    void bend_down(Branch& b, Vec pos, Quat parent)
    {
        const Vec gravity{0.0, 0.0, -1.0};
        Vec current = pos;
        for (Node& node : b.nodes)
        {
            node.pos = current;
            Vec bent = rotate(parent, node.direction);
            double resistance = std::pow(node.radius, 4) * 4712.37;
            if (resistance == 0.0)
                resistance = 1.0;
            const double weight = node.weight - node.baked_weight * (1.0 - p.bend_fatigue);
            const Vec cv = cross(normalized(bent), gravity * weight);
            double deflection = length(cv) * length(bent) / resistance;
            deflection = std::min(deflection, angle(bent, gravity));
            bent = rotate(axis_angle(cv, deflection), bent);
            for (auto& sb : node.subs)
                if (sb->nodes.size() >= 2 && !defer(*sb, current, parent))
                    bend_down(*sb, current, parent);
            parent = rotation_difference(node.direction, bent);
            current += bent;
        }
    }

    // Grove's make_relative, bend_down, solidify and bend_up of the year's start in one walk: a node is made relative
    // and bent down, solidified once the next node is bent (it reads where that node went) and bent up; the branches
    // on a node go with its bend up, given what both bends hand them. A branch of one node the bends pass by, with
    // what is on it, is only made relative and solidified.
    void settle(Branch& b, Vec down_pos, Quat down_q, Vec up_pos, Quat up_q, const Relative& rel)
    {
        const Vec gravity{0.0, 0.0, -1.0};
        const size_t last = b.nodes.size() - 1;
        // What the bend down handed the branches of the node waiting for its bend up, and where it put that node.
        Vec hand_pos, before;
        Quat hand_q;
        for (size_t i = 0; i <= last + 1; ++i)
        {
            Vec next_pos;
            Quat next_q;
            if (i <= last)
            {
                Node& node = b.nodes[i];
                node.thickness = node.radius * 2.0 / rel.thickness;
                node.photosynthesis /= rel.photosynthesis + 0.0000001;
                node.pos = down_pos;
                Vec bent = rotate(down_q, node.direction);
                double resistance = std::pow(node.radius, 4) * 4712.37;
                if (resistance == 0.0)
                    resistance = 1.0;
                const double weight = node.weight - node.baked_weight * (1.0 - p.bend_fatigue);
                const Vec cv = cross(normalized(bent), gravity * weight);
                double deflection = length(cv) * length(bent) / resistance;
                deflection = std::min(deflection, angle(bent, gravity));
                bent = rotate(axis_angle(cv, deflection), bent);
                next_pos = down_pos;
                next_q = down_q;
                down_q = rotation_difference(node.direction, bent);
                down_pos += bent;
            }
            if (i > 0)
            {
                const size_t j = i - 1;
                Node& node = b.nodes[j];
                if (j != last)
                {
                    node.direction = b.nodes[j + 1].pos - node.pos;
                    const double added = (node.weight - node.baked_weight) * p.bend_weight_solidify;
                    if (added > 0.0)
                        node.baked_weight += added;
                }
                else if (last != 0)
                    node.direction = node.pos - before;
                before = node.pos;
                node.pos = up_pos;
                Vec bent = rotate(up_q, node.direction);
                const double area_last = 3.1415 * node.radius_last_year * node.radius_last_year;
                const double area_now = 3.1415 * node.radius * node.radius;
                const double strength = area_last > 0.0 ? (area_now - area_last) / area_last * p.bend_reaction / 2.5 : 0.0;
                const Vec ax = cross(bent, gravity);
                bent = rotate(axis_angle(ax, -strength * length(ax)), bent);
                up_q = rotation_difference(node.direction, bent);
                for (auto& sb : node.subs)
                {
                    if (sb->nodes.size() < 2)
                    {
                        if (!defer(*sb))
                            solidify(*sb, rel);
                    }
                    else if (defer(*sb, hand_pos, hand_q))
                    {
                        jobs.back().up_pos = up_pos;
                        jobs.back().up_q = up_q;
                    }
                    else
                        settle(*sb, hand_pos, hand_q, up_pos, up_q, rel);
                }
                up_pos += bent;
                node.direction = bent;
            }
            hand_pos = next_pos;
            hand_q = next_q;
        }
    }

    // A branch the bends pass by, made relative and solidified (Sim::settle).
    void solidify(Branch& b, const Relative& rel)
    {
        const size_t last = b.nodes.size() - 1;
        for (size_t i = 0; i <= last; ++i)
        {
            Node& node = b.nodes[i];
            node.thickness = node.radius * 2.0 / rel.thickness;
            node.photosynthesis /= rel.photosynthesis + 0.0000001;
            if (i != last)
            {
                node.direction = b.nodes[i + 1].pos - node.pos;
                const double added = (node.weight - node.baked_weight) * p.bend_weight_solidify;
                if (added > 0.0)
                    node.baked_weight += added;
            }
            else if (last != 0)
                node.direction = node.pos - b.nodes[i - 1].pos;
            for (auto& sb : node.subs)
                if (!defer(*sb))
                    solidify(*sb, rel);
        }
    }

    static void remember_node(Node& node, int what)
    {
        if (what == kPosition)
            node.pos_last_year = node.pos;
        else if (what == kRadius)
        {
            node.radius_last_year = node.radius;
            node.area_balanced_last_year = node.area_balanced;
        }
    }

    // Last year's values of a subtree the thickening does not walk.
    static void remember(Branch& b, int what)
    {
        for (Node& node : b.nodes)
        {
            remember_node(node, what);
            for (auto& sb : node.subs)
                remember(*sb, what);
        }
    }

    void thicken(Branch& b, double e, double gain, double deadwood, int what, const Weights* w)
    {
        // A branch the thickening walks into is weighed by it; the others are weighed here.
        const auto weighed = [&](const Branch& sb) { return taken(sb) || (sb.nodes.size() >= 2 && !sb.dead); };
        const size_t last = b.nodes.size() - 1;
        for (size_t i = last + 1; i-- > 0;)
        {
            Node& node = b.nodes[i];
            remember_node(node, what);
            if (i == last)
            {
                node.thickness = b.tip_thickness;
                node.area_dead_total = node.area_dead;
            }
            else
            {
                node.thickness = b.nodes[i + 1].thickness + gain;
                node.area_dead_total = b.nodes[i + 1].area_dead_total + node.area_dead;
            }
            for (auto& sbp : node.subs)
            {
                Branch& sb = *sbp;
                if (sb.nodes.size() < 2)
                {
                    if (what && !taken(sb))
                        remember(sb, what);
                    continue;
                }
                double sub_thickness = 0.0;
                if (sb.dead)
                {
                    node.area_dead_total += 3.14159 * sb.nodes[0].radius * sb.nodes[0].radius;
                    if (what && !taken(sb))
                        remember(sb, what);
                }
                else
                {
                    if (!taken(sb))
                        thicken(sb, e, gain, deadwood, what, w);
                    sub_thickness = sb.nodes[0].thickness;
                    node.area_dead_total += sb.nodes[0].area_dead_total;
                }
                const double a = std::pow(node.thickness / 2.0, e), c = std::pow(sub_thickness / 2.0, e);
                node.thickness = std::pow(a + c, 1.0 / e) * 2.0;
            }
            node.radius = node.thickness / 2.0;
            node.area_balanced = 3.14159 * node.radius * node.radius;
            if (node.radius_last_year == 0.0)
                node.radius_last_year = node.radius;
            if (node.area_balanced < node.area_balanced_last_year)
            {
                node.area_excess = node.area_balanced_last_year - node.area_balanced;
                node.area_excess_ratio = node.area_excess / (node.area_balanced + node.area_excess);
            }
            else
            {
                node.area_excess = 0.0;
                node.area_excess_ratio = 0.0;
            }
            const double area = node.area_balanced + node.area_excess + node.area_dead_total * deadwood;
            node.radius = std::sqrt(area / 3.1415);
            node.thickness = node.radius * 2.0;
            if (node.radius < node.radius_last_year)
                node.radius = node.radius_last_year;
            if (last >= 1 && i < last - 1 && node.radius > b.nodes[i + 1].radius + 0.015)
                b.nodes[i + 1].radius = (node.radius + b.nodes[i + 2].radius) / 2.0;
            if (w && i < last)
                weigh_node(b, i + 1, w->end, w->bend, weighed);
        }
        if (w)
            weigh_node(b, 0, w->end, w->bend, weighed);
    }

    void make_relative(Branch& b, double root_thickness, double root_photosynthesis)
    {
        for (Node& node : b.nodes)
        {
            node.thickness = node.radius * 2.0 / root_thickness;
            node.photosynthesis /= root_photosynthesis + 0.0000001;
            for (auto& sb : node.subs)
                if (!defer(*sb))
                    make_relative(*sb, root_thickness, root_photosynthesis);
        }
    }

    void dissolve(Branch& b)
    {
        std::vector<size_t> gone;
        for (size_t i = 1; i < b.nodes.size(); ++i)
        {
            Node& node = b.nodes[i];
            if (!node.subs.empty())
                continue;
            const Vec previous = b.nodes[i - 1].direction;
            const double a = angle(previous, node.direction);
            if (b.is_trunk && i < 6)
                continue;
            if (node.radius > length(previous) && a < 0.2 && (gone.empty() || gone.back() != i - 1))
            {
                gone.push_back(i);
                b.nodes[i - 1].direction += node.direction;
            }
        }
        for (size_t k = gone.size(); k-- > 0;)
            b.nodes.erase(b.nodes.begin() + long(gone[k]));
        if (!gone.empty())
            for (Node& node : b.nodes)
                for (auto& sb : node.subs)
                    if (!defer(*sb))
                        dissolve(*sb);
    }

    void engulf(Branch& b, const Node* parent_node, const Node* parent_next)
    {
        if (parent_node && parent_next && b.nodes.size() > 2)
        {
            const Vec lead = parent_next->pos - parent_node->pos;
            const Vec sub = b.nodes[1].pos - b.nodes[0].pos;
            const double distance = std::cos(0.5 * kPi - angle(sub, lead, 0.0)) * length(sub);
            const bool keep = std::any_of(b.nodes[1].subs.begin(), b.nodes[1].subs.end(),
                                          [](const auto& sb) { return sb->nodes[0].age > 1; });
            if (distance < parent_node->radius * 2.0 && !keep)
            {
                b.nodes[0].direction += b.nodes[1].direction;
                b.nodes.erase(b.nodes.begin() + 1);
            }
        }
        for (size_t i = 0; i + 1 < b.nodes.size(); ++i)
            for (auto& sb : b.nodes[i].subs)
                if (!defer(*sb, {}, {}, &b.nodes[i], &b.nodes[i + 1]))
                    engulf(*sb, &b.nodes[i], &b.nodes[i + 1]);
    }

    // -- The shade (Grove.calculate_shade through build_twigs_shadow, as grove_accel.py casts it). ---------------
    // Where a shade twig goes (j: the side twig at node i, -1: the branch's end); make_twig places one, on any core.
    struct TwigAt
    {
        const Branch* b;
        uint32_t i;
        int j;
    };

    // The twig spots in the add-on's order: a branch's end (j -1) and a node whose side twigs are drawn for (j -2).
    void twig_spots(Branch& b, std::vector<TwigAt>& out)
    {
        if (b.dead)
            return;
        const size_t n = b.nodes.size();
        if (n > 1)
            out.push_back({&b, uint32_t(n - 1), -1});
        for (size_t i = n; i-- > 0;)
        {
            Node& node = b.nodes[i];
            if (!node.subs.empty())
            {
                for (auto& sb : node.subs)
                    if (!defer_at(*sb, out.size()))
                        twig_spots(*sb, out);
                continue;
            }
            if (!p.shade_leaf_sides || i == 0 || i == n - 1 || node.age > p.twig_longevity)
                continue;
            out.push_back({&b, uint32_t(i), -2});
        }
    }

    // The live branches, each before its subs.
    void live(Branch& b, std::vector<Branch*>& out)
    {
        out.push_back(&b);
        for (Node& node : b.nodes)
            for (auto& sb : node.subs)
                if (!sb->dead && !defer_at(*sb, out.size()))
                    live(*sb, out);
    }

    Twig make_twig(const TwigAt& t) const
    {
        const Branch& b = *t.b;
        const size_t n = b.nodes.size();
        if (t.j < 0)
        {
            const Vec a = b.nodes.back().pos;
            return {two_point_transform(a, a + (a - b.nodes[n - 2].pos)), 1, b.leaf_area};
        }
        const int count = p.add_side_branches;
        const Node& node = b.nodes[t.i];
        const Vec direction = b.nodes[t.i + 1].pos - node.pos;
        Vec dir = deviate(p.add_angle, count, p.add_twist, b.initial_angle, p.add_horizontal, 0.0, direction, int(t.i),
                          t.j);
        if (t.j == 1 && count == 2)
        {
            const Vec first = deviate(p.add_angle, count, p.add_twist, b.initial_angle, p.add_horizontal, 0.0,
                                      direction, int(t.i), 0);
            const Vec nrm = normalized(direction);
            dir = -first + nrm * (2.0 * dot(first, nrm));
        }
        Xf m = two_point_transform({}, dir);
        m.t = node.pos;
        return {m, 0, b.leaf_area};
    }

    void calculate_shade()
    {
        const auto t0 = std::chrono::steady_clock::now();
        const auto spots = gather<TwigAt>([&](std::vector<TwigAt>& out) { twig_spots(*tree, out); },
                                          [&](const Job& j, std::vector<TwigAt>& out) { twig_spots(*j.b, out); });
        std::vector<TwigAt> at;
        at.reserve(spots.size() * 2);
        for (const TwigAt& s : spots)
        {
            if (s.j == -1)
            {
                at.push_back(s);
                continue;
            }
            for (int j = 0; j < p.add_side_branches; ++j)
                if (!(rng() > p.twig_density))
                    at.push_back({s.b, s.i, j});
        }
        std::vector<Twig> twigs(at.size());
        each(at.size(), 512, [&](size_t i) { twigs[i] = make_twig(at[i]); });
        const double radius = std::sqrt(p.shade_area) / 10.0 / 2.0 * 1.4142;
        const double height = p.shade_area_depth * radius;
        const Vec shape[4] = {{radius, -radius, height}, {0.0, 0.0, 0.0}, {radius, radius, height}, {radius * 2.0, 0.0, 0.0}};
        std::vector<float> verts(twigs.size() * 12);
        std::vector<int> tris(twigs.size() * 6);
        each(twigs.size(), 512, [&](size_t i) {
            const Twig& tw = twigs[i];
            const Vec start = tw.m.t, end = tw.m.apply({1.0, 0.0, 0.0});
            const Vec target{end.x, end.y, start.z};
            const Xf m = two_point_transform(start, target);
            Vec shift;
            if (tw.type == 1)
            {
                const Vec d = end - start;
                shift = {-radius * std::fabs(angle(d, flat(d), 0.0)) / (0.5 * kPi), 0.0, 0.0};
            }
            double scale = (1.0 - p.shade_area_reduce) + p.shade_area_reduce * std::sqrt(std::max(0.0, tw.leaf_area));
            if (tw.type == 0)
                scale *= 1.0 - p.favor_end;
            scale = std::max(scale, 0.0);
            const int base = int(4 * i);
            float* out = &verts[12 * i];
            for (const Vec& v : shape)
            {
                const Vec w = m.apply((v + shift) * scale);
                *out++ = float(w.x);
                *out++ = float(w.y);
                *out++ = float(w.z);
            }
            const int corners[6] = {base + 1, base, base + 3, base + 1, base + 3, base + 2};
            std::copy(corners, corners + 6, &tris[6 * i]);
        });
        const auto branches = gather<Branch*>([&](std::vector<Branch*>& out) { live(*tree, out); },
                                              [&](const Job& j, std::vector<Branch*>& out) { live(*j.b, out); });
        const int samples = p.shade_samples;
        std::vector<float> dirs;
        for (int i = 0; i < samples; ++i)
        {
            const double x = std::acos(1.0 - double(i) / samples), y = i * 2.4;
            dirs.insert(dirs.end(), {float(std::sin(x) * std::cos(y)), float(std::sin(x) * std::sin(y)), float(std::cos(x))});
        }
        std::vector<float> tips(branches.size() * 3);
        each(branches.size(), 4096, [&](size_t i) {
            const Vec t = branches[i]->nodes.back().pos;
            tips[3 * i] = float(t.x);
            tips[3 * i + 1] = float(t.y);
            tips[3 * i + 2] = float(t.z);
        });
        std::vector<int> lit(branches.size());
        std::vector<float> light(branches.size() * 3);
        // A twig's shade area is a quad: its two triangles are one primitive of the scene's tree.
        const grove_shade::Scene scene(verts.data(), int(verts.size() / 3), tris.data(), int(tris.size() / 3),
                                       wide() ? pool.get() : nullptr, 2);
        const auto t1 = std::chrono::steady_clock::now();
        grove_shade::shade(scene, tips.data(), int(branches.size()), dirs.data(), samples, 0.01f, threads, lit.data(),
                           light.data(), pool.get());
        const auto t2 = std::chrono::steady_clock::now();
        shade_build += std::chrono::duration<double>(t1 - t0).count();
        shade_cast += std::chrono::duration<double>(t2 - t1).count();
        each(branches.size(), 4096, [&](size_t i) {
            Branch& b = *branches[i];
            const int n = lit[i];
            const double shade = double(samples - n) / samples;
            b.photosynthesis = (1.0 - shade) * b.power;
            b.shade = shade;
            Vec d{light[3 * i], light[3 * i + 1], light[3 * i + 2]};
            if (n > 0)
                d = d / double(n);
            b.turn_to_light = d;
        });
        size_hint = branches.size();
    }

    // -- The year (Grove.simulate). -------------------------------------------------------------------------------
    // The tree into a new arena in the order the passes walk it: each branch, its nodes, then the branches on each
    // node. The roots' subtrees are moved side by side, each into memory of its own thread; the old arena goes with
    // everything the tree no longer holds.
    void compact()
    {
        auto next = arena::begin();
        if (!wide())
            tree = BranchPtr(move_branch(*tree, nullptr));
        else
        {
            mark([](const Branch&) { return true; });
            jobs.clear();
            split = true;
            tree = BranchPtr(move_branch(*tree, &jobs));
            split = false;
            pool->run(jobs.size(), [&](size_t i) { *jobs[i].slot = BranchPtr(move_branch(*jobs[i].b, nullptr)); });
        }
        memory = std::move(next);
        compacted = memory->bytes;
    }

    // A branch and what is under it moved into the current arena; with `left`, a root is left for later in its slot.
    // A tip that may grow this year gets room for its new nodes.
    Branch* move_branch(Branch& b, std::vector<Job>* left)
    {
        Branch* c = new (arena::take(sizeof(Branch))) Branch(std::move(b));
        Nodes nodes;
        const bool tip = !c->dead && !c->nodes.back().dead;
        nodes.reserve(c->nodes.size() + (tip ? size_t(p.grow_nodes) + 1 : 0));
        for (Node& n : c->nodes)
        {
            nodes.push_back(std::move(n));
            Node& m = nodes.back();
            Subs subs;
            subs.reserve(m.subs.size());
            for (BranchPtr& sb : m.subs)
            {
                if (left && sb->root == epoch)
                {
                    subs.emplace_back();
                    left->push_back({sb.get(), {}, {}, {}, {}, nullptr, nullptr, 0, &subs.back()});
                    continue;
                }
                subs.emplace_back(move_branch(*sb, left));
            }
            m.subs = std::move(subs);
        }
        c->nodes = std::move(nodes);
        return c;
    }

    void year()
    {
        const double e = p.thicken_exponent();
        ++age;
        if (memory->bytes > 2 * compacted + (size_t(64) << 20))
            compact();
        if (age != 1)
        {
            const Weights w{p.bend_end_weight_solidify * p.bend_end_weight, p.bend_weight_solidify * p.bend_weight};
            thicken_tree(e, p.internode_gain, p.thicken_deadwood, kPosition, &w);
            settle_tree();
            double dead_exponent = p.drop_stick_around == 0.0 ? 0.0 : p.drop_stick_around * 0.5 + 0.5;
            dead_exponent = 1.0 - dead_exponent;
            const double shaded = 1.0 - p.drop_shaded;
            if (drop_tree(dead_exponent, shaded).first > 0 && drop_tree(dead_exponent, shaded).first > 0)
                drop_tree(dead_exponent, shaded);
            if (p.auto_prune_enabled)
                auto_prune();
            add_side_branches_tree();
            add_regenerative_tree();
        }
        grow_tree();
        thicken_tree(e, p.internode_gain, p.thicken_deadwood, kRadius);
        make_relative_tree();
        lateral_takeover_tree();
        engulf_tree();
        weigh_tree(p.bend_end_weight, p.bend_weight);
        bend_down_tree();
        calculate_shade();
        photosynthesize_tree();
        flow_tree();
        dissolve_tree();
    }

    void auto_prune()
    {
        Branch& t = *tree;
        const double base = t.nodes[0].pos.z;
        const double tree_height = t.highest(base) * p.simulation_scale - base;
        double trim = std::min(tree_height / 3.0, p.auto_prune_low);
        if (tree_height > 3.0 * p.auto_prune_low && p.auto_prune_low > 0.5)
            trim = 0.5;
        if (p.auto_prune_low < 0.0)
            trim = p.auto_prune_low;
        auto_prune_low(t, trim / p.simulation_scale + base, p.auto_prune_keep_thick);
    }

    // export_grove.py's self-pruning of the crown's base.
    void self_prune(double crown_base)
    {
        Branch& t = *tree;
        const double base = t.nodes[0].pos.z;
        const double h = (t.highest(base) - base) * p.simulation_scale;
        const double share = crown_base * std::min(1.0, h / 8.0);
        if (share > 0.0)
            auto_prune_low(t, base + share * h / p.simulation_scale, t.nodes[0].radius);
    }

    // The add-on's build with rebuild: the wood thickened and bent under its full weight once more.
    void finish()
    {
        const Weights w{p.bend_end_weight, p.bend_weight};
        thicken_tree(p.thicken_exponent(), p.internode_gain, p.thicken_deadwood, 0, &w);
        make_relative_tree();
        bend_down_tree();
    }
};

// ---------------------------------------------------------------------------------------------------------------
// The twig instances the add-on's geometry nodes make on the branch mesh's twig triangles.

enum Role
{
    kEnd,
    kSide,
    kUpward,
    kDead,
    kRoles
};

struct Duplicator
{
    Vec centre, normal;
    Role role;
};

// Branch.build_branches_mesh's twig triangles, in the mesh's order.
void duplicators(const Props& p, const Branch& b, std::vector<Duplicator>& out)
{
    const Vec dup[3] = {{0.0, -0.001, -0.001}, {0.0, 0.001, -0.001}, {0.0, 0.0, 0.001}};
    const auto add = [&](const Xf& m, Role role) {
        const Vec a = m.apply(dup[0]), c = m.apply(dup[1]), d = m.apply(dup[2]);
        out.push_back({(a + c + d) / 3.0, normalized(cross(c - a, d - a)), role});
    };
    const size_t n = b.nodes.size();
    const Node& last = b.nodes.back();
    if (last.age < 4)
    {
        const Vec direc = last.pos - b.nodes[n - 2].pos;
        Xf m = two_point_transform({}, direc);
        m.t = last.pos;
        Role role = kEnd;
        if (b.dead || last.dead)
            role = kDead;
        else if (angle(direc, flat(direc), 3.14159) > 0.7 && direc.z > 0.0)
            role = kUpward;
        add(m, role);
    }
    for (size_t i = 1; i < n; ++i)
    {
        const Node& node = b.nodes[i];
        if (node.age > p.twig_longevity + p.twig_wither || (i == n - 1 && !p.twig_side_on_end))
            continue;
        if (!node.subs.empty() && node.subs[0]->nodes.size() > 2)
            continue;
        const Vec direction = i != n - 1 ? b.nodes[i + 1].pos - node.pos : node.direction;
        int count = int(p.add_side_branches * std::min(1.0, b.power));
        if (p.add_side_branches > 1 && count < 2)
            count = 2;
        else if (p.add_side_branches == 1 && count == 0)
            count = 1;
        for (int k = 0; k < count; ++k)
        {
            const Vec dir =
                deviate(p.add_angle, count, p.add_twist, b.initial_angle, p.add_horizontal, 0.0, direction, int(i), k);
            Xf m = two_point_transform({}, dir);
            m.t = node.pos;
            add(m, node.age > p.twig_longevity || b.dead ? kDead : kSide);
        }
    }
    for (const Node& node : b.nodes)
        for (const auto& sb : node.subs)
            if (sb->nodes.size() >= 2)
                duplicators(p, *sb, out);
}

// The geometry nodes' Random Value (seed 0) of an index: BLI's hash_to_float.
double hash_to_float(uint32_t kx, uint32_t ky)
{
    const auto rot = [](uint32_t x, int k) { return (x << k) | (x >> (32 - k)); };
    uint32_t a, b, c;
    a = b = c = 0xdeadbeefu + (2u << 2) + 13u;
    b += ky;
    a += kx;
    c ^= b; c -= rot(b, 14);
    a ^= c; a -= rot(c, 11);
    b ^= a; b -= rot(a, 25);
    c ^= b; c -= rot(b, 16);
    a ^= c; a -= rot(c, 4);
    b ^= a; b -= rot(a, 14);
    c ^= b; c -= rot(b, 24);
    return double(float(c) / float(0xFFFFFFFFu));
}

// Align Euler to Vector: X to the face normal (auto pivot), then Z toward the sky about that X.
void instance_rotation(Vec n, double r[3][3])
{
    const Vec x0{1.0, 0.0, 0.0};
    Vec ax = cross(x0, n);
    if (length(ax) == 0.0)
        ax = Vec{0.0, 0.0, 1.0};
    const Quat q1 = axis_angle(ax, angle(x0, n, 0.0));
    const Vec cx = rotate(q1, x0), cy = rotate(q1, {0.0, 1.0, 0.0}), cz = rotate(q1, {0.0, 0.0, 1.0});
    const auto project = [&](Vec v) { return v - cx * dot(v, cx); };
    const Vec v1 = project({0.0, 0.0, 1.0}), v2 = project(cz);
    double a = angle(v1, v2, 0.0);
    if (dot(cross(v2, v1), cx) < 0.0)
        a = 2.0 * kPi - a;
    if (a > kPi)
        a -= 2.0 * kPi;
    const Quat q2 = axis_angle(cx, a);
    const Vec c[3] = {rotate(q2, cx), rotate(q2, cy), rotate(q2, cz)};
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 3; ++col)
            r[row][col] = row == 0 ? c[col].x : row == 1 ? c[col].y : c[col].z;
}

// ---------------------------------------------------------------------------------------------------------------
// Input and output.

struct Input
{
    std::map<std::string, std::string> text;
    std::map<std::string, double> props, added;
    std::string roles[kRoles];

    const std::string& get(const char* key) const
    {
        const auto it = text.find(key);
        if (it == text.end())
            throw std::runtime_error(std::string("the input lacks ") + key);
        return it->second;
    }
};

Input read_input(const char* path)
{
    std::ifstream f(path);
    if (!f)
        throw std::runtime_error(std::string("cannot open ") + path);
    Input in;
    std::string line;
    while (std::getline(f, line))
    {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        const size_t sp = line.find(' ');
        const std::string key = line.substr(0, sp), value = sp == std::string::npos ? "" : line.substr(sp + 1);
        if (key == "p" || key == "a")
        {
            const size_t s2 = value.find(' ');
            (key == "p" ? in.props : in.added)[value.substr(0, s2)] = std::stod(value.substr(s2 + 1));
        }
        else if (key == "role")
        {
            const size_t s2 = value.find(' ');
            const std::string r = value.substr(0, s2), name = s2 == std::string::npos ? "" : value.substr(s2 + 1);
            const char* names[kRoles] = {"end", "side", "upward", "dead"};
            for (int k = 0; k < kRoles; ++k)
                if (r == names[k])
                    in.roles[k] = name;
        }
        else if (!key.empty())
            in.text[key] = value;
    }
    // The add-on's build gives the upward ends the end twig when the twig names none of their own.
    if (in.roles[kUpward].empty())
        in.roles[kUpward] = in.roles[kEnd];
    return in;
}

std::string read_file(const std::string& path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f)
        throw std::runtime_error("cannot open " + path);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

// The JSON text of every member of the object named `key` in `json` (the twig data's meshes), by name.
std::map<std::string, std::string> members(const std::string& json, const std::string& key)
{
    std::map<std::string, std::string> out;
    size_t at = json.find("\"" + key + "\"");
    if (at == std::string::npos)
        throw std::runtime_error("the twig data has no " + key);
    at = json.find('{', at);
    size_t i = at + 1;
    const auto skip_ws = [&] {
        while (i < json.size() && (json[i] == ' ' || json[i] == '\n' || json[i] == '\r' || json[i] == '\t' || json[i] == ','))
            ++i;
    };
    const auto string_end = [&](size_t from) {
        size_t k = from + 1;
        while (json[k] != '"')
            k += json[k] == '\\' ? 2 : 1;
        return k;
    };
    for (;;)
    {
        skip_ws();
        if (json[i] == '}')
            break;
        const size_t name_end = string_end(i);
        const std::string name = json.substr(i + 1, name_end - i - 1);
        i = json.find(':', name_end) + 1;
        skip_ws();
        const size_t start = i;
        int depth = 0;
        for (;; ++i)
        {
            const char c = json[i];
            if (c == '"')
                i = string_end(i);
            else if (c == '{' || c == '[')
                ++depth;
            else if (c == '}' || c == ']')
            {
                if (--depth == 0)
                {
                    ++i;
                    break;
                }
            }
        }
        out[name] = json.substr(start, i - start);
    }
    return out;
}

std::string escaped(const std::string& s)
{
    std::string o;
    for (const char c : s)
    {
        if (c == '"' || c == '\\')
            o += '\\';
        o += c;
    }
    return o;
}

struct Writer
{
    std::string s;
    char buf[64];

    void num(double v)
    {
        const auto r = std::to_chars(buf, buf + sizeof buf, v, std::chars_format::general, 7);
        s.append(buf, r.ptr);
    }
    void vec(Vec v)
    {
        s += '[';
        num(v.x);
        s += ',';
        num(v.y);
        s += ',';
        num(v.z);
        s += ']';
    }
};

void write_branches(Writer& w, const Branch& b, int parent, size_t node_index, double scale, int& count)
{
    const int me = count++;
    if (me)
        w.s += ',';
    w.s += "{\"parent\":" + std::to_string(parent) + ",\"node\":" + std::to_string(node_index) +
           ",\"trunk\":" + (b.is_trunk ? "true" : "false") + ",\"dead\":" + (b.dead ? "true" : "false") + ",\"p\":[";
    for (size_t i = 0; i < b.nodes.size(); ++i)
    {
        if (i)
            w.s += ',';
        w.vec(b.nodes[i].pos * scale);
    }
    w.s += "],\"r\":[";
    for (size_t i = 0; i < b.nodes.size(); ++i)
    {
        if (i)
            w.s += ',';
        w.num(b.nodes[i].radius * scale);
    }
    w.s += "],\"ndead\":[";
    for (size_t i = 0; i < b.nodes.size(); ++i)
        w.s += (i ? "," : "") + std::string(b.nodes[i].dead ? "true" : "false");
    w.s += "]}";
    for (size_t i = 0; i < b.nodes.size(); ++i)
        for (const auto& sb : b.nodes[i].subs)
            write_branches(w, *sb, me, i, scale, count);
}

int run(const char* path)
{
    const auto t0 = std::chrono::steady_clock::now();
    const Input in = read_input(path);
    const Props p = Props::from(in.props), added = Props::from(in.added);
    const double target = std::stod(in.get("height")), crown_base = std::stod(in.get("crown_base"));
    const int max_years = std::stoi(in.get("max_years"));
    Sim sim(p, uint32_t(std::stoul(in.get("seed"))));
    sim.threads = std::stoi(in.get("threads"));
    sim.pool = std::make_unique<Pool>(sim.threads > 0 ? sim.threads : int(std::thread::hardware_concurrency()));
    sim.plant(added);
    const double scale = p.simulation_scale;
    int years = 0;
    while (years < max_years)
    {
        for (int k = 0; k < p.simulation_flushes; ++k)
            sim.year();
        years += p.simulation_flushes;
        sim.self_prune(crown_base);
        const double h = sim.tree->highest(0.0) * scale;
        const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("[native] %d years: height %.2f m, %.1f s\n", years, h, s);
        std::fflush(stdout);
        if (h >= target)
            break;
    }
    sim.finish();
    const double height = sim.tree->highest(0.0) * scale;

    // The twigs: every end and upward triangle, the side and dead ones at the twig density.
    std::vector<Duplicator> dups;
    duplicators(p, *sim.tree, dups);
    const std::string data = read_file(in.get("twig_data"));
    const auto meshes = members(data, "meshes");
    Writer w;
    w.s.reserve(64 << 20);
    w.s += "{\"info\":{\"species\":\"" + escaped(in.get("species")) + "\",\"variant\":\"" + escaped(in.get("variant")) +
           "\",\"seed\":" + in.get("seed") + ",\"years\":" + std::to_string(years) + ",\"height\":";
    w.num(height);
    w.s += ",\"scale\":";
    w.num(scale);
    w.s += ",\"preset\":\"" + escaped(in.get("preset")) + "\",\"twig\":\"" + escaped(in.get("twig")) +
           "\",\"grower\":\"native\"},\"branches\":[";
    int count = 0;
    write_branches(w, *sim.tree, -1, 0, scale, count);
    w.s += "],\"instances\":[";
    uint32_t index[kRoles] = {};
    bool used[kRoles] = {};
    size_t made = 0;
    for (const Duplicator& d : dups)
    {
        const uint32_t k = index[d.role]++;
        if (in.roles[d.role].empty())
            continue;
        if ((d.role == kSide || d.role == kDead) && !(hash_to_float(0, k) < p.twig_density))
            continue;
        used[d.role] = true;
        double r[3][3];
        instance_rotation(d.normal, r);
        const Vec t = d.centre * scale;
        w.s += made++ ? ",{\"o\":\"" : "{\"o\":\"";
        w.s += escaped(in.roles[d.role]) + "\",\"m\":[";
        for (int row = 0; row < 3; ++row)
        {
            w.s += '[';
            for (int col = 0; col < 3; ++col)
            {
                w.num(r[row][col]);
                w.s += ',';
            }
            w.num(row == 0 ? t.x : row == 1 ? t.y : t.z);
            w.s += "],";
        }
        w.s += "[0,0,0,1]]}";
    }
    w.s += "],\"meshes\":{";
    bool first = true;
    std::map<std::string, bool> written;
    for (int k = 0; k < kRoles; ++k)
    {
        if (!used[k] || written[in.roles[k]])
            continue;
        const auto it = meshes.find(in.roles[k]);
        if (it == meshes.end())
            throw std::runtime_error("the twig data has no mesh " + in.roles[k]);
        written[in.roles[k]] = true;
        w.s += (first ? "\"" : ",\"") + escaped(it->first) + "\":" + it->second;
        first = false;
    }
    w.s += "}}";
    const std::string out = in.get("out");
    {
        std::ofstream f(out + ".part", std::ios::binary);
        f << w.s;
        if (!f)
            throw std::runtime_error("cannot write " + out);
    }
    std::remove(out.c_str());
    if (std::rename((out + ".part").c_str(), out.c_str()) != 0)
        throw std::runtime_error("cannot write " + out);
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("[native] done: %d years, height %.2f m, %d branches, %zu twig instances, %.1f s (shade: casters %.1f s, "
                "rays %.1f s)\n",
                years, height, count, made, s, sim.shade_build, sim.shade_cast);
    return 0;
}
} // namespace

int main(int argc, char** argv)
{
    if (argc != 2)
    {
        std::fprintf(stderr, "usage: grove_grow <input file>\n");
        return 2;
    }
    try
    {
        return run(argv[1]);
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "[native] %s\n", e.what());
        return 1;
    }
}
