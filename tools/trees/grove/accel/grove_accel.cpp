// The Grove's shade on every core: a batch of rays from every branch tip against the year's shade casters, each ray
// asking only whether anything is in its way (tools/trees/grove/grove_accel.py loads it through ctypes).
//
// The add-on casts one ray at a time through Blender's BVH from Python; this does the same test - a double-sided
// triangle hit at a distance of 0 or more - for all of a year's rays at once, without the interpreter's lock.

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <thread>
#include <vector>

namespace
{
struct V3
{
    float x, y, z;
};

inline V3 sub(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float axis(V3 v, int k) { return k == 0 ? v.x : (k == 1 ? v.y : v.z); }

struct Tri
{
    V3 a, e1, e2;
};

struct Box
{
    float lo[3] = {FLT_MAX, FLT_MAX, FLT_MAX};
    float hi[3] = {-FLT_MAX, -FLT_MAX, -FLT_MAX};
    void add(V3 p)
    {
        for (int k = 0; k < 3; ++k)
        {
            lo[k] = std::min(lo[k], axis(p, k));
            hi[k] = std::max(hi[k], axis(p, k));
        }
    }
    void add(const Box& b)
    {
        for (int k = 0; k < 3; ++k)
        {
            lo[k] = std::min(lo[k], b.lo[k]);
            hi[k] = std::max(hi[k], b.hi[k]);
        }
    }
    float area() const
    {
        const float dx = hi[0] - lo[0], dy = hi[1] - lo[1], dz = hi[2] - lo[2];
        return dx < 0.0f ? 0.0f : 2.0f * (dx * dy + dy * dz + dz * dx);
    }
};

// A leaf holds `count` triangles from `first`; an inner node's children are `first` and `first + 1`.
struct Node
{
    Box box;
    int first = 0;
    int count = 0;
    int split = 0;
};

class Scene
{
public:
    static constexpr int kMaxDepth = 120;

    Scene(const float* v, int nv, const int* t, int nt)
    {
        tris_.reserve(nt);
        std::vector<Box> boxes;
        std::vector<V3> centres;
        boxes.reserve(nt);
        centres.reserve(nt);
        for (int i = 0; i < nt; ++i)
        {
            const int ia = t[3 * i], ib = t[3 * i + 1], ic = t[3 * i + 2];
            if (ia < 0 || ib < 0 || ic < 0 || ia >= nv || ib >= nv || ic >= nv)
                continue;
            const V3 a{v[3 * ia], v[3 * ia + 1], v[3 * ia + 2]};
            const V3 b{v[3 * ib], v[3 * ib + 1], v[3 * ib + 2]};
            const V3 c{v[3 * ic], v[3 * ic + 1], v[3 * ic + 2]};
            tris_.push_back({a, sub(b, a), sub(c, a)});
            Box box;
            box.add(a);
            box.add(b);
            box.add(c);
            boxes.push_back(box);
            centres.push_back({(a.x + b.x + c.x) / 3.0f, (a.y + b.y + c.y) / 3.0f, (a.z + b.z + c.z) / 3.0f});
        }
        order_.resize(tris_.size());
        for (size_t i = 0; i < order_.size(); ++i)
            order_[i] = static_cast<int>(i);
        if (tris_.empty())
            return;
        nodes_.reserve(2 * tris_.size());
        nodes_.emplace_back();
        build(0, 0, static_cast<int>(tris_.size()), 0, boxes, centres);
        // The triangles in the leaves' order, so a leaf reads one run of them.
        std::vector<Tri> sorted(tris_.size());
        for (size_t i = 0; i < order_.size(); ++i)
            sorted[i] = tris_[order_[i]];
        tris_.swap(sorted);
    }

    bool occluded(V3 o, V3 d) const
    {
        if (nodes_.empty())
            return false;
        const float inv[3] = {d.x != 0.0f ? 1.0f / d.x : FLT_MAX, d.y != 0.0f ? 1.0f / d.y : FLT_MAX,
                              d.z != 0.0f ? 1.0f / d.z : FLT_MAX};
        const float org[3] = {o.x, o.y, o.z};
        int stack[kMaxDepth + 2];
        int top = 0;
        stack[top++] = 0;
        while (top)
        {
            const Node& n = nodes_[stack[--top]];
            if (!hits_box(n.box, org, inv))
                continue;
            if (n.count)
            {
                for (int i = n.first; i < n.first + n.count; ++i)
                    if (hits_tri(tris_[i], o, d))
                        return true;
                continue;
            }
            // The child nearer the ray's start is taken first.
            const bool backwards = inv[n.split] < 0.0f;
            stack[top++] = backwards ? n.first : n.first + 1;
            stack[top++] = backwards ? n.first + 1 : n.first;
        }
        return false;
    }

private:
    static bool hits_box(const Box& b, const float* o, const float* inv)
    {
        float t0 = 0.0f, t1 = FLT_MAX;
        for (int k = 0; k < 3; ++k)
        {
            float a = (b.lo[k] - o[k]) * inv[k];
            float c = (b.hi[k] - o[k]) * inv[k];
            if (a > c)
                std::swap(a, c);
            t0 = std::max(t0, a);
            t1 = std::min(t1, c);
            if (t0 > t1)
                return false;
        }
        return true;
    }

    // Double-sided, a hit at any distance of 0 or more (as Blender's BVH ray cast with no epsilon).
    static bool hits_tri(const Tri& t, V3 o, V3 d)
    {
        const V3 p = cross(d, t.e2);
        const float det = dot(t.e1, p);
        if (det == 0.0f)
            return false;
        const float inv = 1.0f / det;
        const V3 s = sub(o, t.a);
        const float u = dot(s, p) * inv;
        if (u < 0.0f || u > 1.0f)
            return false;
        const V3 q = cross(s, t.e1);
        const float v = dot(d, q) * inv;
        if (v < 0.0f || u + v > 1.0f)
            return false;
        return dot(t.e2, q) * inv >= 0.0f;
    }

    // Binned surface-area split, at most four triangles a leaf (more only at the depth the traversal's stack holds).
    void build(int node, int first, int count, int depth, const std::vector<Box>& boxes,
               const std::vector<V3>& centres)
    {
        Box box, cbox;
        for (int i = first; i < first + count; ++i)
        {
            box.add(boxes[order_[i]]);
            cbox.add(centres[order_[i]]);
        }
        nodes_[node].box = box;
        if (count <= 4 || depth >= kMaxDepth)
        {
            nodes_[node].first = first;
            nodes_[node].count = count;
            return;
        }
        constexpr int kBins = 16;
        int best_axis = -1, best_bin = 0;
        float best_cost = box.area() * static_cast<float>(count);
        for (int k = 0; k < 3; ++k)
        {
            const float lo = cbox.lo[k], ext = cbox.hi[k] - cbox.lo[k];
            if (ext <= 0.0f)
                continue;
            Box bin_box[kBins];
            int bin_count[kBins] = {};
            for (int i = first; i < first + count; ++i)
            {
                const int b = std::min(kBins - 1, static_cast<int>((axis(centres[order_[i]], k) - lo) / ext * kBins));
                bin_box[b].add(boxes[order_[i]]);
                ++bin_count[b];
            }
            float right_area[kBins];
            int right_count[kBins];
            Box acc;
            int n = 0;
            for (int b = kBins - 1; b > 0; --b)
            {
                acc.add(bin_box[b]);
                n += bin_count[b];
                right_area[b] = acc.area();
                right_count[b] = n;
            }
            acc = Box();
            n = 0;
            for (int b = 0; b < kBins - 1; ++b)
            {
                acc.add(bin_box[b]);
                n += bin_count[b];
                if (!n || !right_count[b + 1])
                    continue;
                const float cost = acc.area() * n + right_area[b + 1] * right_count[b + 1];
                if (cost < best_cost)
                {
                    best_cost = cost;
                    best_axis = k;
                    best_bin = b;
                }
            }
        }
        int mid = first;
        if (best_axis >= 0)
        {
            const float lo = cbox.lo[best_axis], ext = cbox.hi[best_axis] - cbox.lo[best_axis];
            mid = static_cast<int>(std::partition(order_.begin() + first, order_.begin() + first + count, [&](int i) {
                                       const int b = std::min(
                                           kBins - 1, static_cast<int>((axis(centres[i], best_axis) - lo) / ext * kBins));
                                       return b <= best_bin;
                                   }) -
                                   order_.begin());
        }
        if (mid == first || mid == first + count)
        {
            // No split pays: a median split keeps the tree's depth in hand.
            int k = 0;
            for (int j = 1; j < 3; ++j)
                if (cbox.hi[j] - cbox.lo[j] > cbox.hi[k] - cbox.lo[k])
                    k = j;
            best_axis = k;
            mid = first + count / 2;
            std::nth_element(order_.begin() + first, order_.begin() + mid, order_.begin() + first + count,
                             [&](int a, int b) { return axis(centres[a], k) < axis(centres[b], k); });
        }
        const int left = static_cast<int>(nodes_.size());
        nodes_.emplace_back();
        nodes_.emplace_back();
        nodes_[node].first = left;
        nodes_[node].count = 0;
        nodes_[node].split = best_axis;
        build(left, first, mid - first, depth + 1, boxes, centres);
        build(left + 1, mid, first + count - mid, depth + 1, boxes, centres);
    }

    std::vector<Tri> tris_;
    std::vector<Node> nodes_;
    std::vector<int> order_;
};
} // namespace

extern "C"
{
// The shade casters: `nv` vertices (x, y, z) and `nt` triangles (three vertex indices each).
__declspec(dllexport) void* ga_scene(const float* vertices, int nv, const int* triangles, int nt)
{
    return new Scene(vertices, nv, triangles, nt);
}

__declspec(dllexport) void ga_free(void* scene) { delete static_cast<Scene*>(scene); }

// For each of `nt` tips (x, y, z), the rays of `nd` directions start `offset` along themselves from the tip: `lit`
// gets how many reach the sky, `light` the sum of their directions (in the directions' order, as the add-on sums
// them). `threads` 0 takes every core. Returns 0.
__declspec(dllexport) int ga_shade(void* scene, const float* tips, int nt, const float* dirs, int nd, float offset,
                                   int threads, int* lit, float* light)
{
    const Scene& s = *static_cast<Scene*>(scene);
    std::vector<V3> d(nd);
    for (int i = 0; i < nd; ++i)
        d[i] = {dirs[3 * i], dirs[3 * i + 1], dirs[3 * i + 2]};
    std::atomic<int> next{0};
    auto work = [&] {
        constexpr int kChunk = 64;
        for (;;)
        {
            const int from = next.fetch_add(kChunk);
            if (from >= nt)
                return;
            const int to = std::min(nt, from + kChunk);
            for (int i = from; i < to; ++i)
            {
                const V3 tip{tips[3 * i], tips[3 * i + 1], tips[3 * i + 2]};
                int n = 0;
                V3 sum{0.0f, 0.0f, 0.0f};
                for (const V3& r : d)
                {
                    const V3 o{tip.x + offset * r.x, tip.y + offset * r.y, tip.z + offset * r.z};
                    if (!s.occluded(o, r))
                    {
                        ++n;
                        sum = {sum.x + r.x, sum.y + r.y, sum.z + r.z};
                    }
                }
                lit[i] = n;
                light[3 * i] = sum.x;
                light[3 * i + 1] = sum.y;
                light[3 * i + 2] = sum.z;
            }
        }
    };
    int count = threads > 0 ? threads : static_cast<int>(std::thread::hardware_concurrency());
    count = std::max(1, std::min(count, (nt + 63) / 64));
    std::vector<std::thread> pool;
    for (int i = 1; i < count; ++i)
        pool.emplace_back(work);
    work();
    for (auto& t : pool)
        t.join();
    return 0;
}
}
