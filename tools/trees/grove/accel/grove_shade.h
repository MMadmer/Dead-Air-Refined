// The Grove's shade test: a batch of rays from every branch tip against the year's shade casters, each ray asking
// only whether anything is in its way - a double-sided triangle hit at a distance of 0 or more, as Blender's BVH
// ray cast the add-on uses. grove_accel.cpp gives it to the add-on, grove_grow.cpp grows with it.
#pragma once

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <immintrin.h>
#include <intrin.h>
#include <mutex>
#include <thread>
#include <type_traits>
#include <vector>

namespace grove_shade
{
struct V3
{
    float x, y, z;
};

inline V3 sub(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline bool finite_point(V3 p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); }
inline V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float axis(V3 v, int k) { return k == 0 ? v.x : (k == 1 ? v.y : v.z); }

// A fixed set of worker threads: run(n, f) calls f(i) for every i below n on the workers and the caller, each index
// to whichever is free next. A run is one of thousands a tree takes, most of them short: the workers keep looking
// for the next one for a while before they sleep, so a run starts in microseconds instead of a wake-up's tenth of a
// millisecond. One thread calls run at a time, never from inside a run.
class Pool
{
public:
    explicit Pool(int threads)
    {
        for (int i = 1; i < threads; ++i)
            workers_.emplace_back([this] { serve(); });
    }
    ~Pool()
    {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stop_ = true;
            ++generation_;
        }
        wake_.notify_all();
        for (std::thread& t : workers_)
            t.join();
    }
    Pool(const Pool&) = delete;
    Pool& operator=(const Pool&) = delete;

    int size() const { return int(workers_.size()) + 1; }

    template <class F>
    void run(size_t n, F&& f)
    {
        if (workers_.empty() || n < 2)
        {
            for (size_t i = 0; i < n; ++i)
                f(i);
            return;
        }
        using Fn = std::remove_reference_t<F>;
        Job job;
        job.call = [](void* c, size_t i) { (*static_cast<Fn*>(c))(i); };
        job.ctx = const_cast<void*>(static_cast<const void*>(&f));
        job.count = n;
        job.left.store(n);
        job_.store(&job);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            ++generation_;
        }
        if (sleeping_.load())
            wake_.notify_all();
        work(job);
        while (job.left.load(std::memory_order_acquire))
            _mm_pause();
        // No worker may still hold the job once this frame returns.
        job_.store(nullptr);
        while (inside_.load())
            _mm_pause();
    }

private:
    struct Job
    {
        void (*call)(void*, size_t) = nullptr;
        void* ctx = nullptr;
        size_t count = 0;
        std::atomic<size_t> next{0}, left{0};
    };

    static void work(Job& job)
    {
        for (size_t i; (i = job.next.fetch_add(1)) < job.count;)
        {
            job.call(job.ctx, i);
            job.left.fetch_sub(1, std::memory_order_release);
        }
    }

    void serve()
    {
        uint64_t seen = 0;
        for (;;)
        {
            for (int spin = 0; generation_.load() == seen; ++spin)
            {
                if (spin < kSpin)
                {
                    _mm_pause();
                    continue;
                }
                std::unique_lock<std::mutex> lock(mutex_);
                sleeping_.fetch_add(1);
                wake_.wait(lock, [&] { return generation_.load() != seen; });
                sleeping_.fetch_sub(1);
                break;
            }
            seen = generation_.load();
            if (stop_)
                return;
            inside_.fetch_add(1);
            if (Job* job = job_.load())
                work(*job);
            inside_.fetch_sub(1);
        }
    }

    static constexpr int kSpin = 1 << 10;
    std::vector<std::thread> workers_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::atomic<Job*> job_{nullptr};
    std::atomic<int> inside_{0}, sleeping_{0};
    std::atomic<uint64_t> generation_{0};
    bool stop_ = false;
};

// f(i) for i below n: on the pool's threads when there is one.
template <class F>
void each(Pool* pool, size_t n, F&& f)
{
    if (pool)
        pool->run(n, f);
    else
        for (size_t i = 0; i < n; ++i)
            f(i);
}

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
};

// The traversal's tree: four children a node, their boxes side by side. A child with `count` packs is a leaf whose
// triangles are packs `child` on, one with none the node `child`, one with -1 no child (its box lies at infinity).
struct alignas(16) Node4
{
    float lo[3][4], hi[3][4];
    int child[4], count[4];
};

// Four triangles side by side; a lane with no triangle has no edges, which no ray hits.
struct alignas(16) Pack
{
    float a[3][4], e1[3][4], e2[3][4];
};

class Scene
{
public:
    static constexpr int kMaxDepth = 120;

    // With a pool the tree is built on every core (Scene's build below); it is the same tree on any number of threads.
    // `group` triangles in a row are one primitive of the tree (2: the two halves of a quad), kept in one leaf.
    Scene(const float* v, int nv, const int* t, int nt, Pool* pool = nullptr, int group = 1)
    {
        if (group < 1 || group > 4 || nt % group)
            group = 1;
        group_ = group;
        // Every triangle's corners, every primitive's box and centre. A triangle naming a vertex that is not there,
        // or with a corner that is no finite point, is left out: alone it goes, in a group it hits nothing, and a
        // group of none such goes.
        const int np = nt / group;
        tris_.resize(nt);
        std::vector<Box> boxes(np);
        std::vector<V3> centres(np);
        std::atomic<bool> all{true};
        each(pool, (static_cast<size_t>(np) + kChunk - 1) / kChunk, [&](size_t c) {
            for (int q = static_cast<int>(c) * kChunk, e = std::min(np, q + kChunk); q < e; ++q)
            {
                Box box;
                V3 centre{};
                int found = 0;
                for (int i = q * group; i < (q + 1) * group; ++i)
                {
                    const int ia = t[3 * i], ib = t[3 * i + 1], ic = t[3 * i + 2];
                    if (ia < 0 || ib < 0 || ic < 0 || ia >= nv || ib >= nv || ic >= nv)
                    {
                        tris_[i] = {};
                        continue;
                    }
                    const V3 a{v[3 * ia], v[3 * ia + 1], v[3 * ia + 2]};
                    const V3 b{v[3 * ib], v[3 * ib + 1], v[3 * ib + 2]};
                    const V3 c3{v[3 * ic], v[3 * ic + 1], v[3 * ic + 2]};
                    if (!finite_point(a) || !finite_point(b) || !finite_point(c3))
                    {
                        tris_[i] = {};
                        continue;
                    }
                    tris_[i] = {a, sub(b, a), sub(c3, a)};
                    box.add(a);
                    box.add(b);
                    box.add(c3);
                    centre = {centre.x + (a.x + b.x + c3.x) / 3.0f, centre.y + (a.y + b.y + c3.y) / 3.0f,
                              centre.z + (a.z + b.z + c3.z) / 3.0f};
                    ++found;
                }
                if (!found)
                {
                    all = false;
                    box.lo[0] = NAN;
                }
                boxes[q] = box;
                centres[q] = {centre.x / found, centre.y / found, centre.z / found};
            }
        });
        if (!all)
        {
            size_t kept = 0;
            for (size_t q = 0; q < boxes.size(); ++q)
                if (!std::isnan(boxes[q].lo[0]))
                {
                    std::copy(tris_.begin() + q * group, tris_.begin() + (q + 1) * group, tris_.begin() + kept * group);
                    boxes[kept] = boxes[q];
                    centres[kept] = centres[q];
                    ++kept;
                }
            tris_.resize(kept * group);
            boxes.resize(kept);
            centres.resize(kept);
        }
        order_.resize(boxes.size());
        for (size_t i = 0; i < order_.size(); ++i)
            order_[i] = static_cast<int>(i);
        if (order_.empty())
            return;
        nodes_.reserve(2 * order_.size());
        nodes_.emplace_back();
        const int n = static_cast<int>(order_.size());
        if (!pool)
        {
            std::vector<int> scratch;
            build(nodes_, 0, 0, n, 0, boxes, centres, scratch);
        }
        else
        {
            // The top, a level at a time: a level of fewer nodes than threads splits each node on every core, a wider
            // one splits its nodes side by side; the subtrees below kTaskDepth are built side by side.
            struct Open
            {
                int node, first, count;
            };
            std::vector<Open> open{{0, 0, n}};
            for (int depth = 0; depth < kTaskDepth && !open.empty(); ++depth)
            {
                std::vector<Cut> cuts(open.size());
                if (open.size() < static_cast<size_t>(pool->size()))
                    for (size_t i = 0; i < open.size(); ++i)
                    {
                        std::vector<int> scratch;
                        cuts[i] = cut(open[i].first, open[i].count, depth, boxes, centres, pool, scratch);
                    }
                else
                    pool->run(open.size(), [&](size_t i) {
                        std::vector<int> scratch;
                        cuts[i] = cut(open[i].first, open[i].count, depth, boxes, centres, nullptr, scratch);
                    });
                std::vector<Open> next;
                for (size_t i = 0; i < open.size(); ++i)
                {
                    const Open& o = open[i];
                    Node& node = nodes_[o.node];
                    node.box = cuts[i].box;
                    if (cuts[i].mid < 0)
                    {
                        node.first = o.first;
                        node.count = o.count;
                        continue;
                    }
                    const int left = static_cast<int>(nodes_.size());
                    nodes_.emplace_back();
                    nodes_.emplace_back();
                    nodes_[o.node].first = left;
                    nodes_[o.node].count = 0;
                    next.push_back({left, o.first, cuts[i].mid - o.first});
                    next.push_back({left + 1, cuts[i].mid, o.first + o.count - cuts[i].mid});
                }
                open.swap(next);
            }
            std::vector<Task> tasks;
            for (const Open& o : open)
                tasks.push_back({o.node, o.first, o.count, kTaskDepth, {}});
            pool->run(tasks.size(), [&](size_t i) {
                Task& k = tasks[i];
                std::vector<int> scratch;
                k.nodes.reserve(2 * static_cast<size_t>(k.count));
                k.nodes.emplace_back();
                build(k.nodes, 0, k.first, k.count, k.depth, boxes, centres, scratch);
            });
            // A task's root is the node it was left at; its other nodes follow the tree's, children still in pairs.
            for (Task& k : tasks)
            {
                const int base = static_cast<int>(nodes_.size()) - 1;
                for (Node& node : k.nodes)
                    if (!node.count)
                        node.first += base;
                nodes_[k.node] = k.nodes[0];
                nodes_.insert(nodes_.end(), k.nodes.begin() + 1, k.nodes.end());
            }
        }
        // The leaves' packs: where each leaf's go, then filled on every core.
        std::vector<int> pack_at(nodes_.size(), -1);
        int packs = 0;
        for (size_t i = 0; i < nodes_.size(); ++i)
            if (nodes_[i].count)
            {
                pack_at[i] = packs;
                packs += (nodes_[i].count * group_ + 3) / 4;
            }
        packs_.resize(packs);
        each(pool, (nodes_.size() + kChunk - 1) / kChunk, [&](size_t c) {
            for (size_t i = c * kChunk, e = std::min(nodes_.size(), i + kChunk); i < e; ++i)
                if (nodes_[i].count)
                    pack(nodes_[i], pack_at[i]);
        });
        nodes4_.reserve(nodes_.size() / 2 + 1);
        if (nodes_[0].count)
        {
            nodes4_.emplace_back();
            clear(nodes4_[0]);
            put(0, 0, nodes_[0], pack_at[0]);
        }
        else
            collapse(0, pack_at);
        std::vector<Node>().swap(nodes_);
        std::vector<Tri>().swap(tris_);
        std::vector<int>().swap(order_);
    }

    // The rays from `count` origins (at most 64) along one direction `d`: bit r of the answer is set when ray r
    // reaches the sky. The rays go down the tree together, each node read once for all of them; a box meets eight
    // rays at once and a ray four triangles at once, each ray with the same arithmetic as alone: no answer differs
    // from one ray's.
    // `near[r]` holds the pack that stopped ray r's origin last and `hint` the one that stopped a ray of `d` last;
    // they are tried first, and the pack that stops a ray becomes both.
    uint64_t free_rays(const V3* o, int count, V3 d, int* near, int& hint) const
    {
        uint64_t live = count >= 64 ? ~uint64_t(0) : (uint64_t(1) << count) - 1;
        if (nodes4_.empty() || !live)
            return live;
        const __m128 dir[3] = {_mm_set1_ps(d.x), _mm_set1_ps(d.y), _mm_set1_ps(d.z)};
        // Along an axis the ray does not move on, an origin on a box's face is inside its slab: the infinite inverse
        // makes that face's distance not a number, which the max and min below pass over (they keep their second
        // operand), and puts an origin off the slab at an infinite distance.
        const float iv[3] = {d.x != 0.0f ? 1.0f / d.x : INFINITY, d.y != 0.0f ? 1.0f / d.y : INFINITY,
                             d.z != 0.0f ? 1.0f / d.z : INFINITY};
        const __m128 inv[3] = {_mm_set1_ps(iv[0]), _mm_set1_ps(iv[1]), _mm_set1_ps(iv[2])};
        const __m256 wide[3] = {_mm256_set1_ps(iv[0]), _mm256_set1_ps(iv[1]), _mm256_set1_ps(iv[2])};
        __m128 org[64][3];
        alignas(32) float ox[3][64] = {};
        for (int r = 0; r < count; ++r)
        {
            ox[0][r] = o[r].x;
            ox[1][r] = o[r].y;
            ox[2][r] = o[r].z;
            org[r][0] = _mm_set1_ps(o[r].x);
            org[r][1] = _mm_set1_ps(o[r].y);
            org[r][2] = _mm_set1_ps(o[r].z);
            int& mine = near[r];
            if (mine >= 0 && hits_pack(packs_[mine], org[r], dir))
                hint = mine;
            else if (hint >= 0 && hint != mine && hits_pack(packs_[hint], org[r], dir))
                mine = hint;
            else
                continue;
            live &= ~(uint64_t(1) << r);
        }
        struct Visit
        {
            int node;
            uint64_t rays;
        };
        Visit stack[4 * (kMaxDepth + 2)];
        int top = 0;
        if (live)
            stack[top++] = {0, live};
        while (top)
        {
            const Visit v = stack[--top];
            const uint64_t rays = v.rays & live;
            if (!rays)
                continue;
            const Node4& n = nodes4_[v.node];
            // Which rays enter which child, and the nearest entry of any of them: eight rays a step a child at a
            // time where the rays are many, else the four children a step a ray at a time.
            uint64_t into[4] = {};
            alignas(16) float t[4];
            int groups = 0;
            for (int g = 0; g < 8; ++g)
                groups += (rays >> (8 * g) & 0xFF) != 0;
            if (static_cast<int>(__popcnt64(rays)) <= 3 * groups)
            {
                __m128 first = _mm_set1_ps(INFINITY);
                for (uint64_t m = rays; m; m &= m - 1)
                {
                    const int r = lowest(m);
                    __m128 t0 = _mm_setzero_ps(), t1 = _mm_set1_ps(FLT_MAX);
                    for (int k = 0; k < 3; ++k)
                    {
                        const __m128 a = _mm_mul_ps(_mm_sub_ps(_mm_load_ps(n.lo[k]), org[r][k]), inv[k]);
                        const __m128 c = _mm_mul_ps(_mm_sub_ps(_mm_load_ps(n.hi[k]), org[r][k]), inv[k]);
                        const __m128 swap = _mm_cmpgt_ps(a, c);
                        t0 = _mm_max_ps(_mm_blendv_ps(a, c, swap), t0);
                        t1 = _mm_min_ps(_mm_blendv_ps(c, a, swap), t1);
                    }
                    const __m128 in = _mm_cmple_ps(t0, t1);
                    const int hit = _mm_movemask_ps(in);
                    if (!hit)
                        continue;
                    first = _mm_min_ps(first, _mm_blendv_ps(_mm_set1_ps(INFINITY), t0, in));
                    const uint64_t bit = uint64_t(1) << r;
                    for (int i = 0; i < 4; ++i)
                        if (hit >> i & 1)
                            into[i] |= bit;
                }
                _mm_store_ps(t, first);
            }
            else
                for (int i = 0; i < 4; ++i)
            {
                t[i] = INFINITY;
                if (n.count[i] < 0)
                    continue;
                const __m256 lo[3] = {_mm256_set1_ps(n.lo[0][i]), _mm256_set1_ps(n.lo[1][i]), _mm256_set1_ps(n.lo[2][i])};
                const __m256 hi[3] = {_mm256_set1_ps(n.hi[0][i]), _mm256_set1_ps(n.hi[1][i]), _mm256_set1_ps(n.hi[2][i])};
                for (int g = 0; g < 8; ++g)
                {
                    const unsigned on = static_cast<unsigned>(rays >> (8 * g)) & 0xFF;
                    if (!on)
                        continue;
                    __m256 t0 = _mm256_setzero_ps(), t1 = _mm256_set1_ps(FLT_MAX);
                    for (int k = 0; k < 3; ++k)
                    {
                        const __m256 at = _mm256_load_ps(ox[k] + 8 * g);
                        const __m256 a = _mm256_mul_ps(_mm256_sub_ps(lo[k], at), wide[k]);
                        const __m256 c = _mm256_mul_ps(_mm256_sub_ps(hi[k], at), wide[k]);
                        const __m256 swap = _mm256_cmp_ps(a, c, _CMP_GT_OS);
                        t0 = _mm256_max_ps(_mm256_blendv_ps(a, c, swap), t0);
                        t1 = _mm256_min_ps(_mm256_blendv_ps(c, a, swap), t1);
                    }
                    const __m256 in = _mm256_cmp_ps(t0, t1, _CMP_LE_OS);
                    const unsigned hit = static_cast<unsigned>(_mm256_movemask_ps(in)) & on;
                    if (!hit)
                        continue;
                    into[i] |= uint64_t(hit) << (8 * g);
                    // The nearest entry of the rays that are this node's and enter the child.
                    alignas(32) float e[8];
                    _mm256_store_ps(e, t0);
                    for (unsigned b = hit; b; b &= b - 1)
                        t[i] = std::min(t[i], e[lowest(b)]);
                }
            }
            // Leaves first, then the inner children with the nearest taken first.
            int inner[4], m = 0;
            for (int i = 0; i < 4; ++i)
            {
                if (!into[i])
                    continue;
                if (n.count[i] > 0)
                {
                    for (uint64_t w = into[i] & live; w; w &= w - 1)
                    {
                        const int r = lowest(w);
                        for (int j = n.child[i], e = j + n.count[i]; j < e; ++j)
                            if (hits_pack(packs_[j], org[r], dir))
                            {
                                live &= ~(uint64_t(1) << r);
                                near[r] = hint = j;
                                break;
                            }
                    }
                    if (!live)
                        return 0;
                }
                else if (!n.count[i])
                {
                    int at = m++;
                    for (; at > 0 && t[inner[at - 1]] < t[i]; --at)
                        inner[at] = inner[at - 1];
                    inner[at] = i;
                }
            }
            for (int i = 0; i < m; ++i)
                stack[top++] = {n.child[inner[i]], into[inner[i]]};
        }
        return live;
    }

private:
    static int lowest(uint64_t m)
    {
        unsigned long i;
        _BitScanForward64(&i, m);
        return static_cast<int>(i);
    }

    // Double-sided, a hit at any distance of 0 or more (as Blender's BVH ray cast with no epsilon). A comparison
    // with a NaN rejects nothing, as the one-triangle test's early returns.
    static bool hits_pack(const Pack& k, const __m128* o, const __m128* d)
    {
        const __m128 e1x = _mm_load_ps(k.e1[0]), e1y = _mm_load_ps(k.e1[1]), e1z = _mm_load_ps(k.e1[2]);
        const __m128 e2x = _mm_load_ps(k.e2[0]), e2y = _mm_load_ps(k.e2[1]), e2z = _mm_load_ps(k.e2[2]);
        const __m128 px = _mm_sub_ps(_mm_mul_ps(d[1], e2z), _mm_mul_ps(d[2], e2y));
        const __m128 py = _mm_sub_ps(_mm_mul_ps(d[2], e2x), _mm_mul_ps(d[0], e2z));
        const __m128 pz = _mm_sub_ps(_mm_mul_ps(d[0], e2y), _mm_mul_ps(d[1], e2x));
        const __m128 det = _mm_add_ps(_mm_add_ps(_mm_mul_ps(e1x, px), _mm_mul_ps(e1y, py)), _mm_mul_ps(e1z, pz));
        const __m128 zero = _mm_setzero_ps(), one = _mm_set1_ps(1.0f);
        __m128 reject = _mm_cmpeq_ps(det, zero);
        if (_mm_movemask_ps(reject) == 15)
            return false;
        const __m128 inv = _mm_div_ps(one, det);
        const __m128 sx = _mm_sub_ps(o[0], _mm_load_ps(k.a[0]));
        const __m128 sy = _mm_sub_ps(o[1], _mm_load_ps(k.a[1]));
        const __m128 sz = _mm_sub_ps(o[2], _mm_load_ps(k.a[2]));
        const __m128 u =
            _mm_mul_ps(_mm_add_ps(_mm_add_ps(_mm_mul_ps(sx, px), _mm_mul_ps(sy, py)), _mm_mul_ps(sz, pz)), inv);
        reject = _mm_or_ps(reject, _mm_or_ps(_mm_cmplt_ps(u, zero), _mm_cmpgt_ps(u, one)));
        if (_mm_movemask_ps(reject) == 15)
            return false;
        const __m128 qx = _mm_sub_ps(_mm_mul_ps(sy, e1z), _mm_mul_ps(sz, e1y));
        const __m128 qy = _mm_sub_ps(_mm_mul_ps(sz, e1x), _mm_mul_ps(sx, e1z));
        const __m128 qz = _mm_sub_ps(_mm_mul_ps(sx, e1y), _mm_mul_ps(sy, e1x));
        const __m128 v =
            _mm_mul_ps(_mm_add_ps(_mm_add_ps(_mm_mul_ps(d[0], qx), _mm_mul_ps(d[1], qy)), _mm_mul_ps(d[2], qz)), inv);
        reject = _mm_or_ps(reject, _mm_or_ps(_mm_cmplt_ps(v, zero), _mm_cmpgt_ps(_mm_add_ps(u, v), one)));
        const __m128 t =
            _mm_mul_ps(_mm_add_ps(_mm_add_ps(_mm_mul_ps(e2x, qx), _mm_mul_ps(e2y, qy)), _mm_mul_ps(e2z, qz)), inv);
        return _mm_movemask_ps(_mm_andnot_ps(reject, _mm_cmpge_ps(t, zero))) != 0;
    }

    static void clear(Node4& n)
    {
        for (int k = 0; k < 3; ++k)
            for (int i = 0; i < 4; ++i)
                n.lo[k][i] = n.hi[k][i] = INFINITY;
        for (int i = 0; i < 4; ++i)
        {
            n.child[i] = 0;
            n.count[i] = -1;
        }
    }

    // Lane `i` of node `n4` takes the binary tree's node `b`: its box, and its packs (from `at`) when it is a leaf.
    void put(int n4, int i, const Node& b, int at)
    {
        for (int k = 0; k < 3; ++k)
        {
            nodes4_[n4].lo[k][i] = b.box.lo[k];
            nodes4_[n4].hi[k][i] = b.box.hi[k];
        }
        if (!b.count)
            return;
        nodes4_[n4].child[i] = at;
        nodes4_[n4].count[i] = (b.count * group_ + 3) / 4;
    }

    // A leaf's triangles four to a pack from pack `at` on.
    void pack(const Node& b, int at)
    {
        const int count = b.count * group_;
        for (int j = 0; j < count; j += 4)
        {
            Pack& k = packs_[at + j / 4];
            for (int l = 0; l < 4; ++l)
            {
                const int m = j + l;
                const Tri t = m < count ? tris_[order_[b.first + m / group_] * group_ + m % group_] : Tri{};
                const V3* v[3] = {&t.a, &t.e1, &t.e2};
                float(*dst[3])[4] = {k.a, k.e1, k.e2};
                for (int w = 0; w < 3; ++w)
                {
                    dst[w][0][l] = v[w]->x;
                    dst[w][1][l] = v[w]->y;
                    dst[w][2][l] = v[w]->z;
                }
            }
        }
    }

    // The four-wide node over the binary tree's inner node `b`: its children, the largest inner one opened while
    // fewer than four.
    int collapse(int b, const std::vector<int>& pack_at)
    {
        int kids[4] = {nodes_[b].first, nodes_[b].first + 1};
        int k = 2;
        while (k < 4)
        {
            int best = -1;
            float area = -1.0f;
            for (int i = 0; i < k; ++i)
                if (!nodes_[kids[i]].count && nodes_[kids[i]].box.area() > area)
                {
                    area = nodes_[kids[i]].box.area();
                    best = i;
                }
            if (best < 0)
                break;
            const int first = nodes_[kids[best]].first;
            kids[best] = first;
            kids[k++] = first + 1;
        }
        const int me = static_cast<int>(nodes4_.size());
        nodes4_.emplace_back();
        clear(nodes4_[me]);
        for (int i = 0; i < k; ++i)
        {
            const Node& c = nodes_[kids[i]];
            put(me, i, c, pack_at[kids[i]]);
            if (!c.count)
            {
                const int at = collapse(kids[i], pack_at);
                nodes4_[me].child[i] = at;
                nodes4_[me].count[i] = 0;
            }
        }
        return me;
    }

    // A subtree left for a thread of its own: its node in the tree, its triangles, its depth and its nodes.
    struct Task
    {
        int node, first, count, depth;
        std::vector<Node> nodes;
    };
    static constexpr int kTaskDepth = 8;
    // A node split on every core is cut in runs of this many triangles.
    static constexpr int kChunk = 4096;
    static constexpr int kBins = 16;

    struct Bins
    {
        Box box[3][kBins];
        int count[3][kBins] = {};
        void add(const Bins& o)
        {
            for (int k = 0; k < 3; ++k)
                for (int b = 0; b < kBins; ++b)
                {
                    box[k][b].add(o.box[k][b]);
                    count[k][b] += o.count[k][b];
                }
        }
    };

    // Binned surface-area split, at most four triangles a leaf (more only at the depth the traversal's stack holds;
    // a group stays whole).
    // With `tasks`, a node at kTaskDepth is left there for a thread of its own.
    // One node's box, and where its triangles part (`mid`; -1 for a leaf). On `wide`, the node's runs side by side.
    struct Cut
    {
        Box box;
        int mid;
    };

    Cut cut(int first, int count, int depth, const std::vector<Box>& boxes, const std::vector<V3>& centres, Pool* pool,
            std::vector<int>& scratch)
    {
        Pool* wide = pool && count >= 2 * kChunk ? pool : nullptr;
        const int runs = wide ? (count + kChunk - 1) / kChunk : 1;
        const int run = wide ? kChunk : count;
        const auto each_run = [&](auto&& f) {
            each(wide, runs, [&](size_t r) {
                const int from = first + static_cast<int>(r) * run;
                f(r, from, std::min(first + count, from + run));
            });
        };
        Box box, cbox;
        {
            std::vector<Box> rb(runs), rc(runs);
            each_run([&](size_t r, int from, int to) {
                for (int i = from; i < to; ++i)
                {
                    rb[r].add(boxes[order_[i]]);
                    rc[r].add(centres[order_[i]]);
                }
            });
            for (int r = 0; r < runs; ++r)
            {
                box.add(rb[r]);
                cbox.add(rc[r]);
            }
        }
        if (count * group_ <= 4 || depth >= kMaxDepth)
            return {box, -1};
        float lo[3], ext[3];
        for (int k = 0; k < 3; ++k)
        {
            lo[k] = cbox.lo[k];
            ext[k] = cbox.hi[k] - cbox.lo[k];
        }
        const auto bin = [&](int i, int k) {
            return std::clamp(static_cast<int>((axis(centres[i], k) - lo[k]) / ext[k] * kBins), 0, kBins - 1);
        };
        Bins bins;
        {
            std::vector<Bins> rb(runs);
            each_run([&](size_t r, int from, int to) {
                for (int i = from; i < to; ++i)
                    for (int k = 0; k < 3; ++k)
                        if (ext[k] > 0.0f)
                        {
                            const int b = bin(order_[i], k);
                            rb[r].box[k][b].add(boxes[order_[i]]);
                            ++rb[r].count[k][b];
                        }
            });
            for (const Bins& r : rb)
                bins.add(r);
        }
        int best_axis = -1, best_bin = 0;
        float best_cost = box.area() * static_cast<float>(count);
        for (int k = 0; k < 3; ++k)
        {
            if (ext[k] <= 0.0f)
                continue;
            float right_area[kBins];
            int right_count[kBins];
            Box acc;
            int n = 0;
            for (int b = kBins - 1; b > 0; --b)
            {
                acc.add(bins.box[k][b]);
                n += bins.count[k][b];
                right_area[b] = acc.area();
                right_count[b] = n;
            }
            acc = Box();
            n = 0;
            for (int b = 0; b < kBins - 1; ++b)
            {
                acc.add(bins.box[k][b]);
                n += bins.count[k][b];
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
            // Stable: each side keeps its order, so the tree is the same on any number of cores.
            const auto left = [&](int i) { return bin(i, best_axis) <= best_bin; };
            if (wide)
            {
                std::vector<int> lefts(runs);
                each_run([&](size_t r, int from, int to) {
                    for (int i = from; i < to; ++i)
                        lefts[r] += left(order_[i]);
                });
                std::vector<int> at_left(runs), at_right(runs);
                int l = 0, total = 0;
                for (int r = 0; r < runs; ++r)
                    total += lefts[r];
                int rr = total;
                for (int r = 0; r < runs; ++r)
                {
                    at_left[r] = l;
                    at_right[r] = rr;
                    l += lefts[r];
                    rr += std::min(run, count - r * run) - lefts[r];
                }
                std::vector<int> parted(count);
                each_run([&](size_t r, int from, int to) {
                    int a = at_left[r], b = at_right[r];
                    for (int i = from; i < to; ++i)
                        parted[left(order_[i]) ? a++ : b++] = order_[i];
                });
                std::copy(parted.begin(), parted.end(), order_.begin() + first);
                mid = first + total;
            }
            else
            {
                scratch.clear();
                int w = first;
                for (int i = first; i < first + count; ++i)
                {
                    const int t = order_[i];
                    if (left(t))
                        order_[w++] = t;
                    else
                        scratch.push_back(t);
                }
                std::copy(scratch.begin(), scratch.end(), order_.begin() + w);
                mid = w;
            }
        }
        if (mid == first || mid == first + count)
        {
            // No split pays: a median split keeps the tree's depth in hand.
            int k = 0;
            for (int j = 1; j < 3; ++j)
                if (cbox.hi[j] - cbox.lo[j] > cbox.hi[k] - cbox.lo[k])
                    k = j;
            mid = first + count / 2;
            std::nth_element(order_.begin() + first, order_.begin() + mid, order_.begin() + first + count,
                             [&](int a, int b) { return axis(centres[a], k) < axis(centres[b], k); });
        }
        return {box, mid};
    }

    void build(std::vector<Node>& nodes, int node, int first, int count, int depth, const std::vector<Box>& boxes,
               const std::vector<V3>& centres, std::vector<int>& scratch)
    {
        const Cut c = cut(first, count, depth, boxes, centres, nullptr, scratch);
        nodes[node].box = c.box;
        if (c.mid < 0)
        {
            nodes[node].first = first;
            nodes[node].count = count;
            return;
        }
        const int left = static_cast<int>(nodes.size());
        nodes.emplace_back();
        nodes.emplace_back();
        nodes[node].first = left;
        nodes[node].count = 0;
        build(nodes, left, first, c.mid - first, depth + 1, boxes, centres, scratch);
        build(nodes, left + 1, c.mid, first + count - c.mid, depth + 1, boxes, centres, scratch);
    }

    int group_ = 1;
    std::vector<Tri> tris_;
    std::vector<Node> nodes_;
    std::vector<int> order_;
    std::vector<Node4> nodes4_;
    std::vector<Pack> packs_;
};

// For each of `nt` tips (x, y, z), the rays of `nd` directions start `offset` along themselves from the tip: `lit`
// gets how many reach the sky, `light` the sum of their directions (in the directions' order, as the add-on sums
// them). On the pool when there is one, else on `threads` threads (0 takes every core).
inline void shade(const Scene& s, const float* tips, int nt, const float* dirs, int nd, float offset, int threads,
                  int* lit, float* light, Pool* pool = nullptr)
{
    std::vector<V3> d(nd);
    for (int i = 0; i < nd; ++i)
        d[i] = {dirs[3 * i], dirs[3 * i + 1], dirs[3 * i + 2]};
    static constexpr int kTips = 64;
    const int runs = (nt + kTips - 1) / kTips;
    const auto run = [&](size_t r) {
        // Neighbouring tips are shaded by the same twigs and their rays of one direction cross the same nodes: a run
        // casts a direction from all its tips at once (Scene::free_rays). Each tip still sums its free directions in
        // their order.
        const int from = static_cast<int>(r) * kTips, to = std::min(nt, from + kTips);
        int n[kTips] = {}, near[kTips];
        V3 sum[kTips] = {}, o[kTips];
        std::fill(near, near + kTips, -1);
        for (int k = 0; k < nd; ++k)
        {
            const V3& ray = d[k];
            for (int i = from; i < to; ++i)
                o[i - from] = {tips[3 * i] + offset * ray.x, tips[3 * i + 1] + offset * ray.y,
                               tips[3 * i + 2] + offset * ray.z};
            int hint = -1;
            const uint64_t sky = s.free_rays(o, to - from, ray, near, hint);
            for (int i = from; i < to; ++i)
                if (sky >> (i - from) & 1)
                {
                    V3& m = sum[i - from];
                    ++n[i - from];
                    m = {m.x + ray.x, m.y + ray.y, m.z + ray.z};
                }
        }
        for (int i = from; i < to; ++i)
        {
            lit[i] = n[i - from];
            light[3 * i] = sum[i - from].x;
            light[3 * i + 1] = sum[i - from].y;
            light[3 * i + 2] = sum[i - from].z;
        }
    };
    if (pool)
    {
        pool->run(runs, run);
        return;
    }
    std::atomic<int> next{0};
    auto work = [&] {
        for (int r; (r = next.fetch_add(1)) < runs;)
            run(r);
    };
    int count = threads > 0 ? threads : static_cast<int>(std::thread::hardware_concurrency());
    count = std::max(1, std::min(count, runs));
    std::vector<std::thread> workers;
    for (int i = 1; i < count; ++i)
        workers.emplace_back(work);
    work();
    for (auto& t : workers)
        t.join();
}
} // namespace grove_shade
