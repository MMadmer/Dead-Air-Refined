// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The collision: the finest level's chunks as triangles, made where a query first reaches. Their arrays are two ranges of
// reserved addresses, so a triangle keeps its index and its place while its chunk lives. A chunk's triangles lie in
// 16 x 16 bins under a tree of four children a node, whose boxes are the chunk's own sixteen-bit positions.
#include "vox_core.h"

#include "xrCore/Platform/Memory.h"

#include <chrono>
#include <emmintrin.h>
#include <mutex>

namespace vox
{
namespace
{
constexpr u32 kBlock = 1024;          // triangles or vertices: whole pages of memory either way
constexpr u32 kTriangles = 24 * 1024; // blocks of addresses
constexpr u32 kVertices = 16 * 1024;
constexpr u64 kKeep = 2500;           // ms a chunk stays readable after it left
constexpr i32 kBins = 16;
constexpr u32 kFirst[4] = {0, 1, 5, 21}; // the tree's groups of four by level, the root's first
constexpr u32 kGroups = 85;

u64 milliseconds()
{
    return u64(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

// The addresses of one array, given out by blocks.
class Arena
{
public:
    void create(u32 element, u32 front, u32 blocks)
    {
        m_element = element;
        m_front = (front + kBlock - 1) / kBlock * kBlock;
        m_size = (u64(m_front) + u64(blocks) * kBlock) * element;
        m_data = static_cast<u8*>(Platform::reserve_pages(m_size));
        m_free.push_back({0, blocks});
    }
    ~Arena()
    {
        if (m_data)
            Platform::release_pages(m_data, m_size);
    }
    u8* data() const { return m_data; }
    bool commit_front(u32 count) { return !count || Platform::commit_pages(m_data, u64(count) * m_element); }

    u32 take(u32 count) // the first element, ~0 when there is no room
    {
        const u32 blocks = (count + kBlock - 1) / kBlock;
        for (size_t i = 0; i < m_free.size(); ++i)
        {
            Span& s = m_free[i];
            if (s.count < blocks)
                continue;
            const u32 at = m_front + s.first * kBlock;
            if (!Platform::commit_pages(m_data + u64(at) * m_element, u64(blocks) * kBlock * m_element))
                return ~0u;
            s.first += blocks;
            s.count -= blocks;
            if (!s.count)
                m_free.erase(m_free.begin() + i);
            return at;
        }
        return ~0u;
    }
    void give(u32 first, u32 count)
    {
        const u32 blocks = (count + kBlock - 1) / kBlock, at = (first - m_front) / kBlock;
        Platform::decommit_pages(m_data + u64(first) * m_element, u64(blocks) * kBlock * m_element);
        auto it = std::lower_bound(m_free.begin(), m_free.end(), at, [](const Span& s, u32 v) { return s.first < v; });
        it = m_free.insert(it, {at, blocks});
        if (it + 1 != m_free.end() && it->first + it->count == (it + 1)->first)
        {
            it->count += (it + 1)->count;
            m_free.erase(it + 1);
        }
        if (it != m_free.begin() && (it - 1)->first + (it - 1)->count == it->first)
        {
            (it - 1)->count += it->count;
            m_free.erase(it);
        }
    }
    u64 bytes_of(u32 count) const { return u64((count + kBlock - 1) / kBlock) * kBlock * m_element; }

private:
    struct Span
    {
        u32 first, count;
    };
    u8* m_data = nullptr;
    u64 m_size = 0;
    u32 m_element = 0, m_front = 0;
    std::vector<Span> m_free; // by place
};

// Four boxes side by side, in parts of a voxel from the chunk's corner.
struct Group
{
    i16 lo[3][4], hi[3][4];
};

struct Chunk
{
    Group groups[kGroups];
    u32 start[kBins * kBins + 1]; // the bins' triangles, bins in the tree's order
    u32 first_triangle = 0, triangles = 0, first_vertex = 0, vertices = 0;
    float base[3]{};
    u64 bytes = 0;
    std::atomic<u32> used{0};
};

// A bin's place in the tree's order: the bits of x and z taken in turn.
constexpr u32 bin_order(u32 x, u32 z)
{
    u32 r = 0;
    for (u32 i = 0; i < 4; ++i)
        r |= ((x >> i) & 1) << (2 * i) | ((z >> i) & 1) << (2 * i + 1);
    return r;
}

__m128 four(const i16 v[4])
{
    const __m128i s = _mm_loadl_epi64(reinterpret_cast<const __m128i*>(v));
    return _mm_cvtepi32_ps(_mm_srai_epi32(_mm_unpacklo_epi16(s, s), 16));
}
} // namespace
} // namespace vox

using namespace vox;

struct vox_collider
{
    vox_collider_desc desc{};
    Arena triangles, vertices;
    Ref<Field> field;
    i32 cx = 0, cz = 0;
    float voxel = 1.f, origin[3]{};
    std::atomic<i32> lowest{0}, highest{0};
    std::vector<std::atomic<Chunk*>> slots;
    std::vector<std::atomic<u32>> reach; // a column's lowest surface, and its highest in the upper half
    std::vector<u32> turn;               // raised when a column changes
    std::atomic<u64> bytes{0};
    std::atomic<u32> now{1};
    std::atomic<u32> serial{1};
    struct Gone
    {
        Chunk* chunk;
        u64 when;
    };
    std::vector<Gone> gone;
    std::mutex lock; // of the field, the arenas, the turns and the gone
    std::mutex making[16];
    std::atomic<u32> version{0}; // odd while a change is under way

    const vox_triangle* triangle(u32 id) const { return reinterpret_cast<const vox_triangle*>(triangles.data()) + id; }
    const float* vertex(u32 id) const { return reinterpret_cast<const float*>(vertices.data()) + size_t(id) * 3; }

    // A query sees the field before a change or after it: two columns of different ages leave a gap between them. The one
    // that a change crossed is asked again.
    template <class F>
    void whole(F&& query) const
    {
        for (;;)
        {
            u32 v;
            while ((v = version.load(std::memory_order_acquire)) & 1)
                _mm_pause();
            query();
            std::atomic_thread_fence(std::memory_order_acquire);
            if (version.load(std::memory_order_relaxed) == v)
                return;
        }
    }
    struct Change
    {
        std::atomic<u32>& version;
        explicit Change(std::atomic<u32>& v) : version(v) { version.fetch_add(1, std::memory_order_acq_rel); }
        ~Change() { version.fetch_add(1, std::memory_order_release); }
    };

    // ---- chunks ----

    // The tiles a column's triangles read: its own and the ones beside it.
    void measure(i32 x, i32 z)
    {
        u32 lo = 0xFFFF, hi = 0;
        for (i32 tz = std::max(z * 2 - 1, 0); tz <= std::min(z * 2 + 2, field->tz - 1); ++tz)
            for (i32 tx = std::max(x * 2 - 1, 0); tx <= std::min(x * 2 + 2, field->tx - 1); ++tx)
            {
                const Tile& t = field->tile(tx, tz);
                lo = std::min<u32>(lo, t.floor);
                hi = std::max<u32>(hi, t.hi);
            }
        reach[size_t(z) * cx + x].store(lo | hi << 16, std::memory_order_relaxed);
    }

    void retire(Chunk* c)
    {
        if (!c)
            return;
        gone.push_back({c, milliseconds()});
        serial.fetch_add(1, std::memory_order_release);
    }
    void release(Chunk* c)
    {
        if (c->triangles)
        {
            triangles.give(c->first_triangle, c->triangles);
            vertices.give(c->first_vertex, c->vertices);
        }
        bytes -= c->bytes;
        delete c;
    }

    const Chunk* chunk(i32 x, i32 z)
    {
        const size_t k = size_t(z) * cx + x;
        Chunk* c = slots[k].load(std::memory_order_acquire);
        if (!c)
        {
            std::lock_guard one(making[k & 15]);
            c = slots[k].load(std::memory_order_acquire);
            if (!c)
                c = make(x, z, k);
        }
        const u32 t = now.load(std::memory_order_relaxed);
        if (c && c->used.load(std::memory_order_relaxed) != t)
            c->used.store(t, std::memory_order_relaxed);
        return c;
    }

    Chunk* make(i32 x, i32 z, size_t k)
    {
        Ref<Field> f;
        u32 asked;
        {
            std::lock_guard guard(lock);
            f = field;
            asked = turn[k];
        }
        thread_local Mesh mesh;
        build_mesh(*f, 0, x, z, MeshPlain, mesh);
        auto c = std::make_unique<Chunk>();
        c->triangles = u32(mesh.indices.size() / 3);
        c->vertices = u32(mesh.vertices.size());
        c->base[0] = origin[0] + float(x * kChunk) * voxel;
        c->base[1] = origin[1] + 256.f * voxel;
        c->base[2] = origin[2] + float(z * kChunk) * voxel;
        if (c->triangles)
        {
            std::lock_guard guard(lock);
            c->first_triangle = triangles.take(c->triangles);
            c->first_vertex = c->first_triangle == ~0u ? ~0u : vertices.take(c->vertices);
            if (c->first_vertex == ~0u)
            {
                if (c->first_triangle != ~0u)
                    triangles.give(c->first_triangle, c->triangles);
                return nullptr; // no memory left: the query passes the column by
            }
        }
        c->bytes = sizeof(Chunk) + triangles.bytes_of(c->triangles) + vertices.bytes_of(c->vertices);
        bytes += c->bytes;
        fill(*c, mesh);
        std::lock_guard guard(lock);
        Chunk* out = c.release();
        if (turn[k] == asked)
            slots[k].store(out, std::memory_order_release);
        else
            retire(out); // the column changed meanwhile: good for this query alone
        return out;
    }

    void fill(Chunk& c, const Mesh& mesh)
    {
        const float unit = voxel / float(kUnit);
        float* v = reinterpret_cast<float*>(vertices.data()) + size_t(c.first_vertex) * 3;
        for (const vox_vertex& p : mesh.vertices)
            for (int a = 0; a < 3; ++a)
                *v++ = c.base[a] + float(p.p[a]) * unit;

        // The triangles by the bin of their middles.
        thread_local std::vector<u8> bins;
        bins.resize(c.triangles);
        std::memset(c.start, 0, sizeof(c.start));
        for (size_t t = 0; t < c.triangles; ++t)
        {
            i32 x = 0, z = 0;
            for (u32 i = 0; i < 3; ++i)
            {
                x += mesh.vertices[mesh.indices[t * 3 + i]].p[0];
                z += mesh.vertices[mesh.indices[t * 3 + i]].p[2];
            }
            constexpr i32 span = kChunk / kBins * kUnit * 3;
            bins[t] = u8(bin_order(u32(std::clamp(x / span, 0, kBins - 1)), u32(std::clamp(z / span, 0, kBins - 1))));
            ++c.start[bins[t] + 1];
        }
        for (i32 i = 0; i < kBins * kBins; ++i)
            c.start[i + 1] += c.start[i];
        u32 at[kBins * kBins];
        std::copy_n(c.start, kBins * kBins, at);
        for (Group& g : c.groups)
        {
            std::fill_n(&g.lo[0][0], 12, i16(32767));
            std::fill_n(&g.hi[0][0], 12, i16(-32768));
        }
        vox_triangle* out = reinterpret_cast<vox_triangle*>(triangles.data()) + c.first_triangle;
        for (size_t t = 0; t < c.triangles; ++t)
        {
            const u16* i = &mesh.indices[t * 3];
            const u32 b = bins[t];
            vox_triangle& o = out[at[b]++];
            Group& g = c.groups[kFirst[3] + (b >> 2)];
            for (u32 j = 0; j < 3; ++j)
            {
                o.v[j] = c.first_vertex + i[j];
                for (u32 a = 0; a < 3; ++a)
                {
                    const i16 p = mesh.vertices[i[j]].p[a];
                    g.lo[a][b & 3] = std::min(g.lo[a][b & 3], p);
                    g.hi[a][b & 3] = std::max(g.hi[a][b & 3], p);
                }
            }
            // The material two of its corners agree on, else the first's.
            const u8 m0 = mesh.vertices[i[0]].material[0], m1 = mesh.vertices[i[1]].material[0], m2 = mesh.vertices[i[2]].material[0];
            o.dummy = desc.dummies[std::min<u32>(m1 == m2 ? m1 : m0, VOX_MAX_MATERIALS - 1)];
        }
        // A group is its parent's child.
        for (u32 level = 3; level > 0; --level)
            for (u32 i = 0; i < (1u << (2 * level)); ++i)
            {
                const Group& g = c.groups[kFirst[level] + i];
                Group& p = c.groups[kFirst[level - 1] + (i >> 2)];
                for (u32 a = 0; a < 3; ++a)
                {
                    p.lo[a][i & 3] = *std::min_element(g.lo[a], g.lo[a] + 4);
                    p.hi[a][i & 3] = *std::max_element(g.hi[a], g.hi[a] + 4);
                }
            }
    }

    // ---- rays ----

    // A ray seen along its own main axis, sheared to run straight. The three edge products of two triangles on one edge
    // are each other's negative to the last bit, so no ray slips between them.
    struct Sheared
    {
        int kx, ky, kz;
        float sx, sy, sz, o[3];
        Sheared(const float start[3], const float dir[3])
        {
            const float l[3] = {std::abs(dir[0]), std::abs(dir[1]), std::abs(dir[2])};
            kz = l[0] > l[1] ? (l[0] > l[2] ? 0 : 2) : (l[1] > l[2] ? 1 : 2);
            kx = (kz + 1) % 3;
            ky = (kx + 1) % 3;
            if (dir[kz] < 0.f)
                std::swap(kx, ky); // the winding stays
            sx = dir[kx] / dir[kz];
            sy = dir[ky] / dir[kz];
            sz = 1.f / dir[kz];
            std::copy_n(start, 3, o);
        }
    };

    template <class F>
    bool ray_triangle(u32 id, const Sheared& s, float& range, u32 mode, F&& hit)
    {
        const vox_triangle& t = *triangle(id);
        const float *a = vertex(t.v[0]), *b = vertex(t.v[1]), *c = vertex(t.v[2]);
        const float az = a[s.kz] - s.o[s.kz], bz = b[s.kz] - s.o[s.kz], cz = c[s.kz] - s.o[s.kz];
        const float ax = a[s.kx] - s.o[s.kx] - s.sx * az, ay = a[s.ky] - s.o[s.ky] - s.sy * az;
        const float bx = b[s.kx] - s.o[s.kx] - s.sx * bz, by = b[s.ky] - s.o[s.ky] - s.sy * bz;
        const float cx = c[s.kx] - s.o[s.kx] - s.sx * cz, cy = c[s.ky] - s.o[s.ky] - s.sy * cz;
        const float u = cx * by - cy * bx, v = ax * cy - ay * cx, w = bx * ay - by * ax;
        if ((u < 0.f || v < 0.f || w < 0.f) && (mode & VOX_RAY_CULL || u > 0.f || v > 0.f || w > 0.f))
            return false;
        const float det = u + v + w;
        if (det == 0.f)
            return false;
        const float inv = 1.f / det, r = (u * az + v * bz + w * cz) * s.sz * inv;
        if (!(r > 0.f && r < range))
            return false;
        if (mode & VOX_RAY_NEAREST)
            range = r;
        hit(vox_hit{{a, b, c}, id, t.dummy, r, v * inv, w * inv});
        return (mode & VOX_RAY_FIRST) != 0;
    }

    // Answers true when the ray is done with: any hit was asked for, and there is one.
    template <class F>
    bool ray_chunk(const Chunk& c, const float start[3], const float dir[3], const Sheared& sheared, float& range, u32 mode, F&& hit)
    {
        // In the boxes' own units, the direction with them: a distance along the ray stays the caller's.
        const float scale = float(kUnit) / voxel;
        __m128 o[3], inv[3];
        for (int a = 0; a < 3; ++a)
        {
            const float d = dir[a] * scale;
            o[a] = _mm_set1_ps((start[a] - c.base[a]) * scale);
            inv[a] = _mm_set1_ps(1.f / (std::abs(d) > 1e-12f ? d : std::copysign(1e-12f, d)));
        }
        const __m128 slack = _mm_set1_ps(1.f);
        u32 stack[16], n = 0;
        stack[n++] = 0;
        while (n)
        {
            const u32 at = stack[--n];
            const Group& g = c.groups[at];
            __m128 t0 = _mm_setzero_ps(), t1 = _mm_set1_ps(range);
            for (int a = 0; a < 3; ++a)
            {
                const __m128 p = _mm_mul_ps(_mm_sub_ps(_mm_sub_ps(four(g.lo[a]), slack), o[a]), inv[a]);
                const __m128 q = _mm_mul_ps(_mm_sub_ps(_mm_add_ps(four(g.hi[a]), slack), o[a]), inv[a]);
                t0 = _mm_max_ps(t0, _mm_min_ps(p, q));
                t1 = _mm_min_ps(t1, _mm_max_ps(p, q));
            }
            u32 open = u32(_mm_movemask_ps(_mm_cmple_ps(t0, t1)));
            if (at < kFirst[3])
            {
                // The nearest child is taken first: put on the stack last.
                alignas(16) float near_t[4];
                _mm_store_ps(near_t, t0);
                u32 order[4], count = 0;
                for (; open; open &= open - 1)
                {
                    const u32 i = u32(std::countr_zero(open));
                    u32 j = count++;
                    for (; j > 0 && near_t[order[j - 1]] < near_t[i]; --j)
                        order[j] = order[j - 1];
                    order[j] = i;
                }
                for (u32 i = 0; i < count; ++i)
                    stack[n++] = at * 4 + 1 + order[i];
                continue;
            }
            for (; open; open &= open - 1)
            {
                const u32 b = (at - kFirst[3]) * 4 + u32(std::countr_zero(open));
                for (u32 t = c.start[b]; t < c.start[b + 1]; ++t)
                    if (ray_triangle(c.first_triangle + t, sheared, range, mode, hit))
                        return true;
            }
        }
        return false;
    }

    // The columns a ray passes, the near ones first. A column's triangles reach a voxel past it on either side.
    template <class F>
    void ray(const float start[3], const float dir[3], float range, u32 mode, F&& hit)
    {
        if (slots.empty() || !(range > 0.f))
            return;
        const Sheared sheared(start, dir);
        const float s = float(kChunk) * voxel, unit = voxel / float(kUnit);
        const auto clip = [&](int axis, float lo, float hi, float& t0, float& t1) {
            if (std::abs(dir[axis]) < 1e-9f)
                return start[axis] >= lo && start[axis] <= hi;
            const float a = (lo - start[axis]) / dir[axis], b = (hi - start[axis]) / dir[axis];
            t0 = std::max(t0, std::min(a, b));
            t1 = std::min(t1, std::max(a, b));
            return t0 <= t1;
        };
        const auto clip_y = [&](i32 lo, i32 hi, float& t0, float& t1) {
            return clip(1, origin[1] + float(lo - kUnit) * unit, origin[1] + float(hi + kUnit) * unit, t0, t1);
        };
        float t0 = 0.f, t1 = range;
        if (!clip_y(lowest, highest, t0, t1) || !clip(0, origin[0] - voxel, origin[0] + float(cx) * s + voxel, t0, t1) ||
            !clip(2, origin[2] - voxel, origin[2] + float(cz) * s + voxel, t0, t1))
            return;
        struct Walk
        {
            i32 at, last, step;
        };
        const auto walk = [&](int axis, float a, float b, i32 count) {
            const float p = start[axis] + dir[axis] * a, q = start[axis] + dir[axis] * b;
            const i32 lo = std::clamp(i32(std::floor((std::min(p, q) - voxel - origin[axis]) / s)), 0, count - 1);
            const i32 hi = std::clamp(i32(std::floor((std::max(p, q) + voxel - origin[axis]) / s)), 0, count - 1);
            return dir[axis] < 0.f ? Walk{hi, lo, -1} : Walk{lo, hi, 1};
        };
        for (Walk z = walk(2, t0, t1, cz);; z.at += z.step)
        {
            float a = t0, b = std::min(t1, range);
            if (clip(2, origin[2] + float(z.at) * s - voxel, origin[2] + float(z.at + 1) * s + voxel, a, b))
                for (Walk x = walk(0, a, b, cx);; x.at += x.step)
                {
                    const u32 r = reach[size_t(z.at) * cx + x.at].load(std::memory_order_relaxed);
                    float c = a, d = std::min(b, range);
                    if (clip(0, origin[0] + float(x.at) * s - voxel, origin[0] + float(x.at + 1) * s + voxel, c, d) &&
                        clip_y(i32(r & 0xFFFF), i32(r >> 16), c, d))
                        if (const Chunk* k = chunk(x.at, z.at); k && k->triangles && ray_chunk(*k, start, dir, sheared, range, mode, hit))
                            return;
                    if (x.at == x.last)
                        break;
                }
            if (z.at == z.last)
                break;
        }
    }
};

vox_collider* vox_collider_create(const vox_collider_desc* desc)
{
    auto c = std::make_unique<vox_collider>();
    c->desc = *desc;
    c->triangles.create(sizeof(vox_triangle), desc->first_triangle, kTriangles);
    c->vertices.create(sizeof(float) * 3, desc->first_vertex, kVertices);
    if (!c->triangles.data() || !c->vertices.data())
    {
        set_error("no addresses left for the collision");
        return nullptr;
    }
    return c.release();
}

void vox_collider_destroy(vox_collider* c)
{
    if (!c)
        return;
    for (std::atomic<Chunk*>& s : c->slots)
        delete s.load();
    for (const vox_collider::Gone& g : c->gone)
        delete g.chunk;
    delete c;
}

void vox_collider_set(vox_collider* c, const vox_field* field, const vox_box* box)
{
    Ref<Field> next = Ref<Field>::share(field);
    std::lock_guard guard(c->lock);
    const vox_collider::Change change(c->version);
    c->serial.fetch_add(1, std::memory_order_release); // (who reads the new one asks after the change)
    const bool same_grid = c->field && next && !std::memcmp(&c->field->desc, &next->desc, sizeof(vox_desc));
    c->field = std::move(next);
    if (!same_grid)
    {
        // Another level's field: nobody asks anything meanwhile.
        for (std::atomic<Chunk*>& s : c->slots)
            c->retire(s.load());
        c->cx = c->field ? c->field->nx / kChunk : 0;
        c->cz = c->field ? c->field->nz / kChunk : 0;
        const size_t n = size_t(c->cx) * c->cz;
        std::vector<std::atomic<Chunk*>>(n).swap(c->slots);
        std::vector<std::atomic<u32>>(n).swap(c->reach);
        c->turn.assign(n, 0);
        if (!c->field)
            return;
        c->voxel = c->field->desc.voxel;
        std::copy_n(c->field->desc.origin, 3, c->origin);
    }
    i32 x0 = 0, x1 = c->cx - 1, z0 = 0, z1 = c->cz - 1;
    if (same_grid && box)
    {
        if (box->lo[0] > box->hi[0])
            return;
        const float s = float(kChunk) * c->voxel, margin = 3.f * c->voxel;
        const auto at = [&](int a, float v, i32 n) { return std::clamp(i32(std::floor((v - c->origin[a]) / s)), 0, n - 1); };
        x0 = at(0, box->lo[0] - margin, c->cx);
        x1 = at(0, box->hi[0] + margin, c->cx);
        z0 = at(2, box->lo[2] - margin, c->cz);
        z1 = at(2, box->hi[2] + margin, c->cz);
    }
    c->lowest = c->field->floor;
    c->highest = c->field->hi;
    for (i32 z = z0; z <= z1; ++z)
        for (i32 x = x0; x <= x1; ++x)
        {
            const size_t k = size_t(z) * c->cx + x;
            c->measure(x, z);
            ++c->turn[k];
            c->retire(c->slots[k].exchange(nullptr, std::memory_order_acq_rel));
        }
}

void vox_collider_tick(vox_collider* c)
{
    const u32 now = c->now.fetch_add(1, std::memory_order_relaxed) + 1;
    const u64 time = milliseconds();
    std::lock_guard guard(c->lock);
    size_t kept = 0;
    for (const vox_collider::Gone& g : c->gone)
    {
        if (time - g.when < kKeep)
            c->gone[kept++] = g;
        else
            c->release(g.chunk);
    }
    c->gone.resize(kept);
    if (!c->desc.budget || c->bytes <= c->desc.budget || now % 32)
        return;
    // The chunks unused for the longest go, down to nine tenths of the room.
    std::vector<std::pair<u32, size_t>> old;
    for (size_t i = 0; i < c->slots.size(); ++i)
        if (const Chunk* k = c->slots[i].load(std::memory_order_relaxed); k && now - k->used.load(std::memory_order_relaxed) > 64)
            old.push_back({k->used.load(std::memory_order_relaxed), i});
    std::sort(old.begin(), old.end());
    u64 left = c->bytes;
    for (const vox_collider::Gone& g : c->gone)
        left -= g.chunk->bytes; // on their way already
    for (const auto& [used, i] : old)
    {
        if (left <= c->desc.budget / 10 * 9)
            break;
        Chunk* k = c->slots[i].exchange(nullptr, std::memory_order_acq_rel);
        left -= k->bytes;
        c->retire(k);
    }
}

uint32_t vox_collider_serial(const vox_collider* c) { return c->serial.load(std::memory_order_acquire); }

vox_triangle* vox_collider_triangles(vox_collider* c) { return reinterpret_cast<vox_triangle*>(c->triangles.data()); }
float* vox_collider_vertices(vox_collider* c) { return reinterpret_cast<float*>(c->vertices.data()); }
int vox_collider_room(vox_collider* c, uint32_t triangles, uint32_t vertices)
{
    return triangles <= c->desc.first_triangle && vertices <= c->desc.first_vertex && c->triangles.commit_front(triangles) && c->vertices.commit_front(vertices);
}

uint32_t vox_ray(vox_collider* c, const float start[3], const float dir[3], float range, uint32_t mode, vox_hit* hit)
{
    u32 n = 0;
    c->whole([&] {
        n = 0;
        c->ray(start, dir, range, mode | (mode & VOX_RAY_FIRST ? 0 : VOX_RAY_NEAREST), [&](const vox_hit& h) {
            *hit = h;
            n = 1;
        });
    });
    return n;
}

namespace
{
// What a query found, passed on once it is whole.
struct Batch
{
    u32 count = 0;
    vox_hit hits[64];
    std::vector<vox_hit> more;
    void clear()
    {
        count = 0;
        more.clear();
    }
    void add(const vox_hit& h)
    {
        if (count < std::size(hits))
            hits[count++] = h;
        else
            more.push_back(h);
    }
    void pass_on(vox_emit emit, void* ctx) const
    {
        if (count)
            emit(ctx, hits, count);
        if (!more.empty())
            emit(ctx, more.data(), u32(more.size()));
    }
};

// Whether a triangle meets a box: the box's faces, the triangle's plane, the cross products of their edges.
bool triangle_box(const float* const t[3], const float m[3], const float half[3])
{
    float v[3][3], e[3][3];
    for (int i = 0; i < 3; ++i)
        for (int a = 0; a < 3; ++a)
            v[i][a] = t[i][a] - m[a];
    for (int a = 0; a < 3; ++a)
        if (std::min({v[0][a], v[1][a], v[2][a]}) > half[a] || std::max({v[0][a], v[1][a], v[2][a]}) < -half[a])
            return false;
    for (int i = 0; i < 3; ++i)
        for (int a = 0; a < 3; ++a)
            e[i][a] = v[(i + 1) % 3][a] - v[i][a];
    const float n[3] = {e[0][1] * e[1][2] - e[0][2] * e[1][1], e[0][2] * e[1][0] - e[0][0] * e[1][2], e[0][0] * e[1][1] - e[0][1] * e[1][0]};
    const float d = n[0] * v[0][0] + n[1] * v[0][1] + n[2] * v[0][2];
    if (std::abs(d) > half[0] * std::abs(n[0]) + half[1] * std::abs(n[1]) + half[2] * std::abs(n[2]))
        return false;
    for (int i = 0; i < 3; ++i)
        for (int a = 0; a < 3; ++a)
        {
            const int b = (a + 1) % 3, c = (a + 2) % 3;
            const float x = -e[i][c], y = e[i][b];
            float lo = 1e30f, hi = -1e30f;
            for (int k = 0; k < 3; ++k)
            {
                const float p = x * v[k][b] + y * v[k][c];
                lo = std::min(lo, p);
                hi = std::max(hi, p);
            }
            const float r = half[b] * std::abs(x) + half[c] * std::abs(y);
            if (lo > r || hi < -r)
                return false;
        }
    return true;
}
} // namespace

void vox_ray_all(vox_collider* c, const float start[3], const float dir[3], float range, uint32_t mode, vox_emit emit, void* ctx)
{
    Batch batch;
    c->whole([&] {
        batch.clear();
        c->ray(start, dir, range, mode & ~VOX_RAY_NEAREST, [&](const vox_hit& h) { batch.add(h); });
    });
    batch.pass_on(emit, ctx);
}

static void box_query(vox_collider* c, const float middle[3], const float half[3], Batch& batch)
{
    batch.clear();
    if (c->slots.empty())
        return;
    const float v = c->voxel, s = float(kChunk) * v, unit = v / float(kUnit);
    const auto at = [&](int a, float p) { return i32(std::floor((p - c->origin[a]) / s)); };
    const i32 x0 = std::max(at(0, middle[0] - half[0] - v), 0), x1 = std::min(at(0, middle[0] + half[0] + v), c->cx - 1);
    const i32 z0 = std::max(at(2, middle[2] - half[2] - v), 0), z1 = std::min(at(2, middle[2] + half[2] + v), c->cz - 1);
    for (i32 z = z0; z <= z1; ++z)
        for (i32 x = x0; x <= x1; ++x)
        {
            const u32 r = c->reach[size_t(z) * c->cx + x].load(std::memory_order_relaxed);
            if (middle[1] - half[1] > c->origin[1] + float(i32(r >> 16) + kUnit) * unit ||
                middle[1] + half[1] < c->origin[1] + float(i32(r & 0xFFFF) - kUnit) * unit)
                continue;
            const Chunk* k = c->chunk(x, z);
            if (!k || !k->triangles)
                continue;
            __m128 lo[3], hi[3];
            for (int a = 0; a < 3; ++a)
            {
                lo[a] = _mm_set1_ps((middle[a] - half[a] - k->base[a]) / unit - 1.f);
                hi[a] = _mm_set1_ps((middle[a] + half[a] - k->base[a]) / unit + 1.f);
            }
            u32 stack[16], n = 0;
            stack[n++] = 0;
            while (n)
            {
                const u32 g = stack[--n];
                const Group& group = k->groups[g];
                __m128 in = _mm_castsi128_ps(_mm_set1_epi32(-1));
                for (int a = 0; a < 3; ++a)
                    in = _mm_and_ps(in, _mm_and_ps(_mm_cmple_ps(four(group.lo[a]), hi[a]), _mm_cmpge_ps(four(group.hi[a]), lo[a])));
                for (u32 open = u32(_mm_movemask_ps(in)); open; open &= open - 1)
                {
                    const u32 i = u32(std::countr_zero(open));
                    if (g < kFirst[3])
                    {
                        stack[n++] = g * 4 + 1 + i;
                        continue;
                    }
                    const u32 b = (g - kFirst[3]) * 4 + i;
                    for (u32 t = k->first_triangle + k->start[b]; t < k->first_triangle + k->start[b + 1]; ++t)
                    {
                        const vox_triangle& o = *c->triangle(t);
                        const vox_hit h{{c->vertex(o.v[0]), c->vertex(o.v[1]), c->vertex(o.v[2])}, t, o.dummy, 0.f, 0.f, 0.f};
                        if (triangle_box(h.v, middle, half))
                            batch.add(h);
                    }
                }
            }
        }
}

void vox_box_query(vox_collider* c, const float middle[3], const float half[3], vox_emit emit, void* ctx)
{
    Batch batch;
    c->whole([&] { box_query(c, middle, half, batch); });
    batch.pass_on(emit, ctx);
}

uint64_t vox_collider_bytes(const vox_collider* c) { return c->bytes; }
