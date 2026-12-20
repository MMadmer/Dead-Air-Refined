// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The mesher: naive surface nets. Each cell of the level's lattice that the surface passes through holds one vertex, the
// mean of its edges' crossings; each lattice edge the surface crosses joins the four cells round it. The next level's
// lattice is every second point of this one, so a vertex knows where its cell's parent has its own: moved there, the mesh
// is the next level's exactly, and two levels meet without a seam. Everything up to the crossings is integers, and a
// crossing depends on its cell's eight densities alone: chunks that share a cell place its vertex alike.
#include "vox_core.h"

#include <emmintrin.h>

namespace vox
{
namespace
{
constexpr i32 kSide = kChunk + 3;  // lattice points: the chunk's own and two before them, one after
constexpr i32 kCells = kSide - 1;
constexpr i32 kOwn = 2;            // the index of the chunk's first point
constexpr u64 kOwnMask = ((u64(1) << kChunk) - 1) << kOwn;
constexpr u32 kNoCell = ~0u;

struct CellVertex
{
    i32 p[3];  // parts of the level's cell: x and z from the chunk's corner, y from the field's lowest
    i8 n[2];
    u8 material;
    u8 sky = 0;
    bool lit = false;
    u32 vertex = kNoCell; // in the mesh, where its triangles are of one material
};

void pack_normal(float x, float y, float z, i8 out[2])
{
    const float l = std::abs(x) + std::abs(y) + std::abs(z);
    if (l <= 0.f)
    {
        out[0] = out[1] = 0;
        return;
    }
    float u = x / l, v = z / l;
    if (y < 0.f)
    {
        const float pu = u;
        u = (1.f - std::abs(v)) * (pu >= 0.f ? 1.f : -1.f);
        v = (1.f - std::abs(pu)) * (v >= 0.f ? 1.f : -1.f);
    }
    out[0] = i8(std::lround(u * 127.f));
    out[1] = i8(std::lround(v * 127.f));
}

void unpack_normal(const i8 in[2], float n[3])
{
    const float u = float(in[0]) / 127.f, v = float(in[1]) / 127.f;
    n[0] = u;
    n[2] = v;
    n[1] = 1.f - std::abs(u) - std::abs(v);
    if (n[1] < 0.f)
    {
        n[0] = (1.f - std::abs(v)) * (u >= 0.f ? 1.f : -1.f);
        n[2] = (1.f - std::abs(u)) * (v >= 0.f ? 1.f : -1.f);
    }
    const float l = 1.f / std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    for (int i = 0; i < 3; ++i)
        n[i] *= l;
}

// The vertex of a cell by its corners' densities (bit 0 x, bit 1 y, bit 2 z): its place in parts of the cell and its
// normal. False where the surface passes it by.
bool cell_vertex(const i32 d[8], i32 step, i32 place[3], i8 normal[2])
{
    u32 solid = 0;
    for (u32 i = 0; i < 8; ++i)
        solid |= u32(d[i] < 0) << i;
    if (solid == 0 || solid == 0xFF)
        return false;
    float sum[3]{};
    u32 n = 0;
    for (u32 axis = 0; axis < 3; ++axis)
    {
        const u32 bit = 1u << axis, u = (axis + 1) % 3, v = (axis + 2) % 3;
        for (u32 k = 0; k < 4; ++k)
        {
            const u32 a = ((k & 1) << u) | ((k >> 1) << v), b = a | bit;
            if (((solid >> a) ^ (solid >> b)) & 1)
            {
                sum[axis] += float(d[a]) / float(d[a] - d[b]);
                sum[u] += float(k & 1);
                sum[v] += float(k >> 1);
                ++n;
            }
        }
    }
    for (u32 i = 0; i < 3; ++i)
        place[i] = i32(std::lround(sum[i] / float(n) * float(kUnit)));
    // A density far from the surface tells its height, not its shape.
    const i32 cap = 4 * kUnit * step;
    float c[8];
    for (u32 i = 0; i < 8; ++i)
        c[i] = float(std::clamp(d[i], -cap, cap));
    const float gx = (c[1] + c[3] + c[5] + c[7]) - (c[0] + c[2] + c[4] + c[6]);
    const float gy = (c[2] + c[3] + c[6] + c[7]) - (c[0] + c[1] + c[4] + c[5]);
    const float gz = (c[4] + c[5] + c[6] + c[7]) - (c[0] + c[1] + c[2] + c[3]);
    pack_normal(gx, gy, gz, normal);
    return true;
}

float sky_over(const Field& f, i32 x, i32 z);

// One chunk's lattice and cells. Its buffers are the thread's, kept from chunk to chunk.
struct Builder
{
    const Field* f = nullptr;
    i32 step = 1, cx = 0, cz = 0;
    i32 low = 0, rows = 0; // the first lattice row and their count
    bool dense = false;    // a brick is in reach: densities are kept, not worked out from heights
    u16 h[kSide][kSide];
    std::vector<i16> d;
    std::vector<u8> m;
    std::vector<u64> solid; // [row][z], a bit a point along x
    std::vector<u32> index, parent_index;
    std::vector<CellVertex> cells, parents;

    size_t at(i32 j, i32 z, i32 x) const { return (size_t(j) * kSide + z) * kSide + x; }
    i32 column_x(i32 i) const { return std::clamp((cx * kChunk + i - kOwn) * step, 0, f->nx - 1); }
    i32 column_z(i32 i) const { return std::clamp((cz * kChunk + i - kOwn) * step, 0, f->nz - 1); }
    i32 density(i32 j, i32 z, i32 x) const
    {
        return dense ? i32(d[at(j, z, x)]) : clamp_density((low + j) * step * kUnit - i32(h[z][x]));
    }

    void gather()
    {
        i32 lo = 0xFFFF, hi = 0, floor = 0xFFFF;
        dense = false;
        const Tile* tiles[kSide][kSide];
        for (i32 z = 0; z < kSide; ++z)
        {
            const i32 wz = column_z(z);
            for (i32 x = 0; x < kSide; ++x)
            {
                const i32 wx = column_x(x);
                const Tile* t = x && (wx >> 4) == (column_x(x - 1) >> 4) ? tiles[z][x - 1] : &f->tile(wx >> 4, wz >> 4);
                tiles[z][x] = t;
                const i32 v = t->h[((wz & 15) << 4) | (wx & 15)];
                h[z][x] = u16(v);
                lo = std::min(lo, v);
                hi = std::max(hi, v);
                if (!t->bricks.empty())
                {
                    dense = true;
                    floor = std::min<i32>(floor, t->floor);
                }
            }
        }
        const i32 unit = step * kUnit;
        lo = std::min(lo, floor);
        low = (lo - 1) / unit - 1;
        low -= low & 1; // the next level's rows are the even ones
        i32 last = hi / unit + 2;
        last += last & 1;
        rows = last - low + 1;
        solid.assign(size_t(rows) * kSide, 0);
        if (!dense)
        {
            for (i32 j = 0; j < rows; ++j)
            {
                const i32 y = (low + j) * unit;
                if (y >= 0xFFFF)
                    break;
                const __m128i level = _mm_set1_epi16(i16(u16(std::max(y, 0))));
                for (i32 z = 0; z < kSide; ++z)
                {
                    u64 bits = 0;
                    if (y < 0)
                        bits = (u64(1) << kSide) - 1;
                    else
                    {
                        for (i32 x = 0; x + 16 <= kSide; x += 16)
                        {
                            const __m128i zero = _mm_setzero_si128();
                            const __m128i a = _mm_cmpeq_epi16(_mm_subs_epu16(_mm_loadu_si128(reinterpret_cast<const __m128i*>(h[z] + x)), level), zero);
                            const __m128i b = _mm_cmpeq_epi16(_mm_subs_epu16(_mm_loadu_si128(reinterpret_cast<const __m128i*>(h[z] + x + 8)), level), zero);
                            bits |= u64(u16(~_mm_movemask_epi8(_mm_packs_epi16(a, b)))) << x;
                        }
                        for (i32 x = kSide & ~15; x < kSide; ++x)
                            bits |= u64(i32(h[z][x]) > y) << x;
                    }
                    solid[size_t(j) * kSide + z] = bits;
                }
            }
            return;
        }
        d.resize(size_t(rows) * kSide * kSide);
        m.resize(d.size());
        for (i32 z = 0; z < kSide; ++z)
            for (i32 x = 0; x < kSide; ++x)
            {
                const Tile& t = *tiles[z][x];
                const i32 c = ((column_z(z) & 15) << 4) | (column_x(x) & 15), height = h[z][x];
                i32 row = -1;
                const Slot* s = nullptr;
                for (i32 j = 0; j < rows; ++j)
                {
                    const i32 wy = (low + j) * step, y = std::clamp(wy, 0, f->ny - 1);
                    i32 v;
                    u8 mat = VOX_NO_MATERIAL;
                    if (!t.bricks.empty() && (y >> 4) != row)
                    {
                        row = y >> 4;
                        s = t.slot(row);
                    }
                    if (!s)
                        v = clamp_density(wy * kUnit - height);
                    else if (s->kind == Slot::Mixed)
                    {
                        const u32 k = u32((y & 15) << 8) | u32(c);
                        v = s->brick->d[k];
                        mat = s->brick->m[k];
                    }
                    else
                    {
                        v = s->kind == Slot::Solid ? -kFar : kFar;
                        mat = s->material;
                    }
                    // The surface's map says the material of the surface itself.
                    if (mat != VOX_NO_MATERIAL && mat == t.m[c] && std::abs(wy * kUnit - height) <= kTopSolid * kUnit * step)
                        mat = VOX_NO_MATERIAL;
                    const size_t k = at(j, z, x);
                    d[k] = i16(v);
                    m[k] = mat;
                    solid[size_t(j) * kSide + z] |= u64(v < 0) << x;
                }
            }
    }

    void corners(i32 j, i32 z, i32 x, i32 span, i32 out[8]) const
    {
        for (u32 i = 0; i < 8; ++i)
            out[i] = density(j + i32((i >> 1) & 1) * span, z + i32(i >> 2) * span, x + i32(i & 1) * span);
    }

    void find_cells(bool plain)
    {
        cells.clear();
        index.assign(size_t(rows) * kCells * kCells, kNoCell);
        for (i32 j = 0; j + 1 < rows; ++j)
            for (i32 z = 0; z < kCells; ++z)
            {
                const u64 a = solid[size_t(j) * kSide + z], b = solid[size_t(j) * kSide + z + 1];
                const u64 c = solid[size_t(j + 1) * kSide + z], e = solid[size_t(j + 1) * kSide + z + 1];
                const u64 any = a | b | c | e, all = a & b & c & e;
                u64 active = (any | (any >> 1)) & ~(all & (all >> 1)) & ((u64(1) << kCells) - 1);
                for (; active; active &= active - 1)
                {
                    const i32 x = std::countr_zero(active);
                    i32 v[8];
                    corners(j, z, x, 1, v);
                    CellVertex cell;
                    i32 place[3];
                    if (!cell_vertex(v, step, place, cell.n))
                        continue;
                    cell.p[0] = (x - kOwn) * kUnit + place[0];
                    cell.p[1] = (low + j) * kUnit + place[1];
                    cell.p[2] = (z - kOwn) * kUnit + place[2];
                    cell.material = VOX_NO_MATERIAL;
                    if (dense)
                    {
                        i32 best = -0x10000;
                        for (u32 i = 0; i < 8; ++i)
                            if (v[i] < 0 && v[i] > best)
                            {
                                best = v[i];
                                cell.material = m[at(j + i32((i >> 1) & 1), z + i32(i >> 2), x + i32(i & 1))];
                            }
                    }
                    if (plain && cell.material == VOX_NO_MATERIAL)
                    {
                        const i32 wx = column_x(x + (place[0] >= kUnit / 2)), wz = column_z(z + (place[2] >= kUnit / 2));
                        cell.material = f->tile(wx >> 4, wz >> 4).m[((wz & 15) << 4) | (wx & 15)];
                    }
                    index[(size_t(j) * kCells + z) * kCells + x] = u32(cells.size());
                    cells.push_back(cell);
                }
            }
    }

    // Where the next level has the vertex of the cell that holds this one; a cell the surface is too fine for there gets
    // the mean of its own.
    u32 parent(i32 j, i32 z, i32 x)
    {
        const i32 pj = j >> 1, pz = z >> 1, px = x >> 1;
        u32& k = parent_index[(size_t(pj) * (kCells / 2) + pz) * (kCells / 2) + px];
        if (k != kNoCell)
            return k;
        k = u32(parents.size());
        CellVertex& out = parents.emplace_back();
        i32 v[8], place[3];
        corners(pj * 2, pz * 2, px * 2, 2, v);
        if (cell_vertex(v, step * 2, place, out.n))
        {
            out.p[0] = (px * 2 - kOwn) * kUnit + place[0] * 2;
            out.p[1] = (low + pj * 2) * kUnit + place[1] * 2;
            out.p[2] = (pz * 2 - kOwn) * kUnit + place[2] * 2;
            return k;
        }
        i32 sum[3]{}, n = 0;
        float normal[3]{};
        for (u32 i = 0; i < 8; ++i)
        {
            const i32 cj = pj * 2 + i32((i >> 1) & 1);
            if (cj + 1 >= rows)
                continue;
            const u32 c = index[(size_t(cj) * kCells + pz * 2 + i32(i >> 2)) * kCells + px * 2 + i32(i & 1)];
            if (c == kNoCell)
                continue;
            float q[3];
            unpack_normal(cells[c].n, q);
            for (int a = 0; a < 3; ++a)
            {
                sum[a] += cells[c].p[a];
                normal[a] += q[a];
            }
            ++n;
        }
        for (int a = 0; a < 3; ++a)
            out.p[a] = n ? i32(std::lround(float(sum[a]) / float(n))) : 0;
        pack_normal(normal[0], normal[1], normal[2], out.n);
        return k;
    }

    // The open sky over the surface at lattice points two cells of a level apart, and between them. A vertex under other
    // matter is asked for by itself.
    struct SkyMap
    {
        i32 x0, z0, spacing;
        float at[kChunk / 2 + 4][kChunk / 2 + 4];
    };
    SkyMap skies[2];
    void clear_sky()
    {
        for (u32 i = 0; i < 2; ++i)
        {
            SkyMap& s = skies[i];
            s.spacing = step * 2 << i;
            s.x0 = cx * kChunk * step - s.spacing * 2;
            s.z0 = cz * kChunk * step - s.spacing * 2;
            for (auto& row : s.at)
                std::fill(std::begin(row), std::end(row), -1.f);
        }
    }
    void light(CellVertex& c, u32 level)
    {
        if (c.lit)
            return;
        c.lit = true;
        const float k = float(step) / float(kUnit);
        const float p[3] = {float(cx * kChunk * step) + float(c.p[0]) * k, float(c.p[1]) * k, float(cz * kChunk * step) + float(c.p[2]) * k};
        float sky;
        if (p[1] < float(f->height(i32(std::lround(p[0])), i32(std::lround(p[2])))) / float(kUnit) - 1.5f)
        {
            float n[3];
            unpack_normal(c.n, n);
            sky = sky_at(*f, p, n);
        }
        else
        {
            SkyMap& s = skies[level];
            const float u = (p[0] - float(s.x0)) / float(s.spacing), v = (p[2] - float(s.z0)) / float(s.spacing);
            const i32 x = i32(u), z = i32(v);
            const float tx = u - float(x), tz = v - float(z);
            const auto point = [&](i32 i, i32 j) {
                float& o = s.at[j][i];
                if (o < 0.f)
                    o = sky_over(*f, s.x0 + i * s.spacing, s.z0 + j * s.spacing);
                return o;
            };
            sky = (point(x, z) * (1.f - tx) + point(x + 1, z) * tx) * (1.f - tz) + (point(x, z + 1) * (1.f - tx) + point(x + 1, z + 1) * tx) * tz;
        }
        c.sky = u8(std::lround(sky * 255.f));
    }
};

thread_local Builder t_builder;

// ---- the open sky ---------------------------------------------------------------------------------------------------

struct Direction
{
    float x, y, z;
};
constexpr i32 kAround[8][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}};
constexpr i32 kReach[5] = {2, 5, 11, 24, 50}; // voxels

// The open share of the sky over a height (parts of a voxel) at a column: by the horizon round it.
float horizon(const Field& f, i32 x, i32 z, float y)
{
    float sum = 0.f;
    for (const auto& a : kAround)
    {
        const bool diagonal = a[0] && a[1];
        float rise = 0.f;
        for (const i32 reach : kReach)
        {
            const i32 t = diagonal ? (reach * 181 + 128) >> 8 : reach; // along a diagonal as far in metres
            rise = std::max(rise, (float(f.height(x + a[0] * t, z + a[1] * t)) - y - 0.35f * float(kUnit)) / float(reach * kUnit));
        }
        sum += 1.f / (1.f + rise * rise);
    }
    return sum / 8.f;
}

float sky_over(const Field& f, i32 x, i32 z) { return horizon(f, x, z, float(f.height(x, z))); }

const std::array<Direction, 13>& dome()
{
    static const std::array<Direction, 13> dirs = [] {
        std::array<Direction, 13> d{};
        d[0] = {0.f, 1.f, 0.f};
        for (u32 i = 0; i < 5; ++i)
        {
            const float a = float(i) * 1.2566371f;
            d[1 + i] = {std::cos(a) * 0.6293f, 0.7772f, std::sin(a) * 0.6293f};
        }
        for (u32 i = 0; i < 7; ++i)
        {
            const float a = float(i) * 0.8975979f + 0.3f;
            d[6 + i] = {std::cos(a) * 0.9135f, 0.4067f, std::sin(a) * 0.9135f};
        }
        return d;
    }();
    return dirs;
}
} // namespace

float sky_at(const Field& f, const float p[3], const float n[3])
{
    const i32 x = i32(std::lround(p[0])), z = i32(std::lround(p[2]));
    if (p[1] >= float(f.height(x, z)) / float(kUnit) - 1.5f)
        return horizon(f, x, z, p[1] * float(kUnit));
    // Under matter: rays through the field.
    const float start[3] = {p[0] + n[0] * 1.2f, p[1] + n[1] * 1.2f, p[2] + n[2] * 1.2f};
    const float roof = float(f.hi) / float(kUnit) + 1.f;
    float open = 0.f, all = 0.f;
    for (const Direction& d : dome())
    {
        const float w = std::max(d.y, 0.1f);
        all += w;
        if (d.x * n[0] + d.y * n[1] + d.z * n[2] <= 0.f)
            continue;
        float t = 0.5f;
        bool free = true;
        while (t < 96.f)
        {
            const float y = start[1] + d.y * t;
            if (y >= roof)
                break;
            const i32 v = f.density(i32(std::lround(start[0] + d.x * t)), i32(std::lround(y)), i32(std::lround(start[2] + d.z * t)));
            if (v < 0)
            {
                free = false;
                break;
            }
            t += std::clamp(float(v) / float(kUnit) * 0.6f, 1.f, 12.f);
        }
        if (free)
            open += w;
    }
    return open / all;
}

void build_mesh(const Field& f, u32 level, i32 cx, i32 cz, u32 flags, Mesh& out)
{
    out.vertices.clear();
    out.indices.clear();
    out.box = {{1.f, 1.f, 1.f}, {0.f, 0.f, 0.f}};
    Builder& b = t_builder;
    b.f = &f;
    b.step = 1 << level;
    b.cx = cx;
    b.cz = cz;
    const bool plain = flags & MeshPlain, sky = flags & MeshSky;
    b.gather();
    b.find_cells(plain);
    b.parents.clear();
    if (!plain)
        b.parent_index.assign(size_t(b.rows / 2 + 1) * (kCells / 2) * (kCells / 2), kNoCell);
    if (b.cells.empty())
        return;
    if (sky)
        b.clear_sky();
    out.vertices.reserve(b.cells.size() + 64);
    out.indices.reserve(b.cells.size() * 6);

    i32 lo[3] = {INT32_MAX, INT32_MAX, INT32_MAX}, hi[3] = {INT32_MIN, INT32_MIN, INT32_MIN};
    struct Corner
    {
        u32 cell;
        i32 j, z, x;
    };
    const auto add = [&](const Corner& c, const u8 materials[3], u32 corner) {
        CellVertex& own = b.cells[c.cell];
        vox_vertex v{};
        for (int a = 0; a < 3; ++a)
        {
            v.p[a] = i16(a == 1 ? own.p[1] - 32768 : own.p[a]);
            lo[a] = std::min(lo[a], own.p[a]);
            hi[a] = std::max(hi[a], own.p[a]);
        }
        std::memcpy(v.n, own.n, 2);
        std::memcpy(v.material, materials, 3);
        v.corner = u16(corner);
        if (!plain)
        {
            CellVertex& next = b.parents[b.parent(c.j, c.z, c.x)];
            for (int a = 0; a < 3; ++a)
            {
                v.morph_p[a] = i16(a == 1 ? next.p[1] - 32768 : next.p[a]);
                lo[a] = std::min(lo[a], next.p[a]);
                hi[a] = std::max(hi[a], next.p[a]);
            }
            std::memcpy(v.morph_n, next.n, 2);
            if (sky)
            {
                b.light(own, 0);
                b.light(next, 1);
                v.sky = own.sky;
                v.morph_sky = next.sky;
            }
            else
                v.sky = v.morph_sky = 255;
        }
        out.vertices.push_back(v);
        return u16(out.vertices.size() - 1);
    };
    const auto triangle = [&](const Corner& p, const Corner& q, const Corner& r) {
        if (out.vertices.size() + 3 > 0xFFFF)
            return; // a chunk of more surface than sixteen bits name: no real ground comes near
        // Two corners in one place are no face - unless they part on the way to the next level.
        const auto meet = [&](const Corner& i, const Corner& k) {
            if (std::memcmp(b.cells[i.cell].p, b.cells[k.cell].p, sizeof(CellVertex::p)))
                return false;
            if (plain)
                return true;
            // Both numbers first: a parent met for the first time may move the others.
            const u32 one = b.parent(i.j, i.z, i.x), other = b.parent(k.j, k.z, k.x);
            return !std::memcmp(b.parents[one].p, b.parents[other].p, sizeof(CellVertex::p));
        };
        if (meet(p, q) || meet(q, r) || meet(p, r))
            return;
        const CellVertex &a = b.cells[p.cell], &e = b.cells[q.cell], &g = b.cells[r.cell];
        const u8 materials[3] = {a.material, e.material, g.material};
        if (plain || (materials[0] == materials[1] && materials[1] == materials[2]))
            for (const Corner* c : {&p, &q, &r})
            {
                const u8 own = b.cells[c->cell].material, same[3] = {own, own, own};
                if (b.cells[c->cell].vertex == kNoCell)
                {
                    const u32 v = add(*c, same, 0);
                    b.cells[c->cell].vertex = v;
                }
                out.indices.push_back(u16(b.cells[c->cell].vertex));
            }
        else
        {
            const u16 i0 = add(p, materials, 0), i1 = add(q, materials, 1), i2 = add(r, materials, 2);
            out.indices.insert(out.indices.end(), {i0, i1, i2});
        }
    };
    const auto corner = [&](i32 j, i32 z, i32 x) { return Corner{b.index[(size_t(j) * kCells + z) * kCells + x], j, z, x}; };
    const auto distance = [&](const Corner& p, const Corner& q) {
        i64 sum = 0;
        for (int a = 0; a < 3; ++a)
        {
            const i64 t = b.cells[p.cell].p[a] - b.cells[q.cell].p[a];
            sum += t * t;
        }
        return sum;
    };
    const auto quad = [&](const Corner& p, Corner q, const Corner& r, Corner s, bool flip) {
        if (p.cell == kNoCell || q.cell == kNoCell || r.cell == kNoCell || s.cell == kNoCell)
            return;
        if (flip)
            std::swap(q, s);
        if (distance(p, r) <= distance(q, s))
        {
            triangle(p, q, r);
            triangle(p, r, s);
        }
        else
        {
            triangle(p, q, s);
            triangle(q, r, s);
        }
    };
    // The points past the field's edge repeat it: they hold no surface of their own.
    u64 own = kOwnMask;
    for (i32 x = kOwn; x < kOwn + kChunk; ++x)
        if ((cx * kChunk + x - kOwn) * b.step >= f.nx)
            own &= ~(u64(1) << x);
    for (i32 z = kOwn; z < kOwn + kChunk; ++z)
    {
        if ((cz * kChunk + z - kOwn) * b.step >= f.nz)
            break;
        for (i32 j = 1; j + 1 < b.rows; ++j)
        {
            const u64 s = b.solid[size_t(j) * kSide + z];
            for (u64 e = (s ^ (s >> 1)) & own; e; e &= e - 1)
            {
                const i32 x = std::countr_zero(e);
                quad(corner(j - 1, z - 1, x), corner(j, z - 1, x), corner(j, z, x), corner(j - 1, z, x), !((s >> x) & 1));
            }
            for (u64 e = (s ^ b.solid[size_t(j + 1) * kSide + z]) & own; e; e &= e - 1)
            {
                const i32 x = std::countr_zero(e);
                quad(corner(j, z - 1, x - 1), corner(j, z, x - 1), corner(j, z, x), corner(j, z - 1, x), !((s >> x) & 1));
            }
            for (u64 e = (s ^ b.solid[size_t(j) * kSide + z + 1]) & own; e; e &= e - 1)
            {
                const i32 x = std::countr_zero(e);
                quad(corner(j - 1, z, x - 1), corner(j - 1, z, x), corner(j, z, x), corner(j, z, x - 1), !((s >> x) & 1));
            }
        }
    }
    if (out.indices.empty())
    {
        out.vertices.clear();
        return;
    }
    const float k = f.desc.voxel * float(b.step) / float(kUnit);
    const float base[3] = {f.desc.origin[0] + float(cx * kChunk * b.step) * f.desc.voxel, f.desc.origin[1],
        f.desc.origin[2] + float(cz * kChunk * b.step) * f.desc.voxel};
    for (int a = 0; a < 3; ++a)
    {
        out.box.lo[a] = base[a] + float(lo[a]) * k;
        out.box.hi[a] = base[a] + float(hi[a]) * k;
    }
}
} // namespace vox

using namespace vox;

namespace
{
struct OwnMesh : vox_mesh
{
    Mesh data;
};
} // namespace

vox_mesh* vox_build_mesh(const vox_field* field, uint32_t level, int32_t x, int32_t z, int with_sky)
{
    if (!field || level >= VOX_MAX_LEVELS || x < 0 || z < 0 || ((x * kChunk) << level) >= field->nx || ((z * kChunk) << level) >= field->nz)
    {
        set_error("no such chunk");
        return nullptr;
    }
    auto out = std::make_unique<OwnMesh>();
    build_mesh(*field, level, x, z, with_sky ? MeshSky : 0, out->data);
    static_cast<vox_mesh&>(*out) = {0, level, x, z, out->data.vertices.data(), out->data.indices.data(), u32(out->data.vertices.size()),
        u32(out->data.indices.size()), out->data.box};
    return out.release();
}

void vox_mesh_free(vox_mesh* mesh) { delete static_cast<OwnMesh*>(mesh); }
