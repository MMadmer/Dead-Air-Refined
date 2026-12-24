// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The edits. A surface operation moves heights and, where a tile has bricks, the matter between the old surface and the
// new one; a body operation joins a distance field with the tile's bricks, which it makes where it needs them.
#include "vox_core.h"

#include <cfloat>

namespace vox
{
namespace
{
constexpr float kU = float(kUnit);

float smooth01(float t)
{
    t = std::clamp(t, 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

float lattice(i32 x, i32 z, u32 seed)
{
    const u64 h = mix((u64(u32(x)) << 32 | u32(z)) ^ (u64(seed) * 0x9E3779B97F4A7C15ull));
    return float(u32(h >> 40)) * (2.f / 16777215.f) - 1.f;
}

// Smooth value noise, -1..1.
float noise(float x, float z, u32 seed)
{
    const float fx = std::floor(x), fz = std::floor(z), tx = smooth01(x - fx), tz = smooth01(z - fz);
    const i32 ix = i32(fx), iz = i32(fz);
    const float a = lattice(ix, iz, seed) * (1.f - tx) + lattice(ix + 1, iz, seed) * tx;
    const float b = lattice(ix, iz + 1, seed) * (1.f - tx) + lattice(ix + 1, iz + 1, seed) * tx;
    return a * (1.f - tz) + b * tz;
}

// Five octaves, the first of a wave of the length given; none shorter than three voxels, which the grid would show as dots.
float fractal(float x, float z, float wave, u32 seed)
{
    x /= wave;
    z /= wave;
    float sum = 0.f, k = 0.5f;
    for (u32 i = 0; i < 5 && (!i || wave >= 3.f); ++i, k *= 0.5f, wave *= 0.5f)
    {
        sum += noise(x, z, seed + i) * k;
        const float rx = x * 1.6f - z * 1.2f; // turned by the 3-4-5 angle and doubled: no octave repeats another's grid
        z = x * 1.2f + z * 1.6f;
        x = rx;
    }
    return sum * 1.6f;
}

// A leg of a path, in voxels from the field's origin.
struct Leg
{
    float x, y, z, ux, uy, uz;
    float across, along; // 1 / the length squared, seen from above and in space; 0 for a point
};

// The operation in voxels from the field's origin.
struct Op
{
    const vox_op* src;
    std::vector<Leg> path; // VOX_PATH; a tile works on those that reach it
    float ax, ay, az, bx, by, bz;
    float sx, sy, sz, edge, c, s, value, wave;
    i32 x0, x1, z0, z1;  // the columns it reaches, inclusive
    float y0, y1;        // a body's reach
    bool box() const { return src->shape == VOX_RECT; }

    // The share of the operation a column takes: 1 inside, falling over the edge.
    float share(float inside) const { return inside <= 0.f ? 0.f : edge > 0.f ? smooth01(inside / edge) : 1.f; }
    // The same beside the path, and the height of the path there.
    float weight(const std::vector<Leg>& legs, float x, float z, float& y) const
    {
        float best = FLT_MAX;
        for (const Leg& l : legs)
        {
            const float px = x - l.x, pz = z - l.z, t = std::clamp((px * l.ux + pz * l.uz) * l.across, 0.f, 1.f);
            const float qx = px - l.ux * t, qz = pz - l.uz * t, d = qx * qx + qz * qz;
            if (d < best)
                best = d, y = l.y + l.uy * t;
        }
        return share(sx - std::sqrt(best));
    }
    float weight(float x, float z) const
    {
        const float dx = x - ax, dz = z - az;
        float inside;
        if (box())
            inside = std::min(sx - std::abs(dx * c - dz * s), sz - std::abs(dx * s + dz * c));
        else
            inside = sx - std::sqrt(dx * dx + dz * dz);
        return share(inside);
    }
    // Voxels to the body's surface, below zero inside.
    float body(const std::vector<Leg>& legs, float x, float y, float z) const
    {
        if (!legs.empty())
        {
            float best = FLT_MAX;
            for (const Leg& l : legs)
            {
                const float px = x - l.x, py = y - l.y, pz = z - l.z;
                const float t = std::clamp((px * l.ux + py * l.uy + pz * l.uz) * l.along, 0.f, 1.f);
                const float qx = px - l.ux * t, qy = py - l.uy * t, qz = pz - l.uz * t;
                best = std::min(best, qx * qx + qy * qy + qz * qz);
            }
            return std::sqrt(best) - sx;
        }
        if (box())
        {
            const float dx = x - ax, dz = z - az;
            const float qx = std::abs(dx * c - dz * s) - sx, qy = std::abs(y - ay) - sy, qz = std::abs(dx * s + dz * c) - sz;
            const float ox = std::max(qx, 0.f), oy = std::max(qy, 0.f), oz = std::max(qz, 0.f);
            return std::sqrt(ox * ox + oy * oy + oz * oz) + std::min(std::max({qx, qy, qz}), 0.f);
        }
        const float ux = bx - ax, uy = by - ay, uz = bz - az, px = x - ax, py = y - ay, pz = z - az;
        const float len = ux * ux + uy * uy + uz * uz;
        const float t = len > 1e-6f ? std::clamp((px * ux + py * uy + pz * uz) / len, 0.f, 1.f) : 0.f;
        const float qx = px - ux * t, qy = py - uy * t, qz = pz - uz * t;
        return std::sqrt(qx * qx + qy * qy + qz * qz) - sx;
    }
};

bool masked(const vox_op& o) { return o.kind == VOX_PAINT && o.shape == VOX_RECT && o.data; }

bool prepare(const Field& f, const vox_op& o, Op& r)
{
    const float k = 1.f / f.desc.voxel;
    const float all[] = {o.a[0], o.a[1], o.a[2], o.b[0], o.b[1], o.b[2], o.size[0], o.size[1], o.size[2], o.heading, o.edge, o.value,
        o.strength, o.wave};
    for (const float v : all)
        if (!std::isfinite(v))
        {
            set_error("an operation holds a number that is none");
            return false;
        }
    if (o.kind > VOX_SOFTEN || (o.kind > VOX_IMPRINT && o.kind < VOX_DIG) || o.shape > VOX_PATH)
    {
        set_error("an unknown kind or shape of operation");
        return false;
    }
    if (o.material != VOX_NO_MATERIAL && o.material >= f.palette->entries.size())
    {
        set_error("an operation names a material the field has not");
        return false;
    }
    if (o.kind == VOX_IMPRINT && (!o.data || o.data_size[0] < 2 || o.data_size[1] < 2))
    {
        set_error("an imprint needs its heights");
        return false;
    }
    if (masked(o) && (o.data_size[0] < 2 || o.data_size[1] < 2))
    {
        set_error("a mask is two values wide and two high at least");
        return false;
    }
    const bool path = o.shape == VOX_PATH && o.kind != VOX_IMPRINT;
    if (path && (!o.data || !o.data_size[0] || o.data_size[0] > VOX_MAX_PATH || o.data_size[1] != 3))
    {
        set_error("a path is a list of points");
        return false;
    }
    if (path && std::any_of(o.data, o.data + size_t(o.data_size[0]) * 3, [](float v) { return !std::isfinite(v); }))
    {
        set_error("a path holds a number that is none");
        return false;
    }
    r.src = &o;
    r.ax = (o.a[0] - f.desc.origin[0]) * k;
    r.ay = (o.a[1] - f.desc.origin[1]) * k;
    r.az = (o.a[2] - f.desc.origin[2]) * k;
    r.bx = (o.b[0] - f.desc.origin[0]) * k;
    r.by = (o.b[1] - f.desc.origin[1]) * k;
    r.bz = (o.b[2] - f.desc.origin[2]) * k;
    r.sx = std::abs(o.size[0]) * k;
    r.sy = std::abs(o.size[1]) * k;
    r.sz = std::abs(o.size[2]) * k;
    r.edge = std::max(o.edge, 0.f) * k;
    r.c = std::cos(o.heading);
    r.s = std::sin(o.heading);
    r.value = o.value * k;
    r.wave = std::max(o.wave * k, 1.f);
    float ex, ez;
    const bool round = o.shape != VOX_RECT && o.kind != VOX_IMPRINT;
    if (round)
        ex = ez = r.sx;
    else
    {
        ex = r.sx * std::abs(r.c) + r.sz * std::abs(r.s);
        ez = r.sx * std::abs(r.s) + r.sz * std::abs(r.c);
    }
    float lx = r.ax, hx = r.ax, lz = r.az, hz = r.az;
    r.y0 = r.y1 = r.ay;
    if ((round && o.kind >= VOX_DIG) || o.kind == VOX_RAMP)
    {
        lx = std::min(lx, r.bx), hx = std::max(hx, r.bx);
        lz = std::min(lz, r.bz), hz = std::max(hz, r.bz);
        r.y0 = std::min(r.ay, r.by), r.y1 = std::max(r.ay, r.by);
        if (o.kind == VOX_RAMP)
            ex = ez = r.sx;
    }
    if (path)
    {
        lx = lz = r.y0 = FLT_MAX;
        hx = hz = r.y1 = -FLT_MAX;
        ex = ez = r.sx;
        const u32 n = o.data_size[0];
        for (u32 i = 0; i < n; ++i)
        {
            const float* p = o.data + size_t(i) * 3;
            const float* q = i + 1 < n ? p + 3 : p;
            Leg l{(p[0] - f.desc.origin[0]) * k, (p[1] - f.desc.origin[1]) * k, (p[2] - f.desc.origin[2]) * k, (q[0] - p[0]) * k,
                (q[1] - p[1]) * k, (q[2] - p[2]) * k, 0.f, 0.f};
            const float across = l.ux * l.ux + l.uz * l.uz, along = across + l.uy * l.uy;
            l.across = across > 1e-6f ? 1.f / across : 0.f;
            l.along = along > 1e-6f ? 1.f / along : 0.f;
            lx = std::min(lx, l.x), hx = std::max(hx, l.x);
            lz = std::min(lz, l.z), hz = std::max(hz, l.z);
            r.y0 = std::min(r.y0, l.y), r.y1 = std::max(r.y1, l.y);
            if (i + 1 < n || n == 1)
                r.path.push_back(l);
        }
    }
    // A body's blend reaches past it.
    const float grow = o.kind >= VOX_DIG ? r.edge + 2.f : 0.f;
    r.y0 -= (round ? r.sx : r.sy) + grow;
    r.y1 += (round ? r.sx : r.sy) + grow;
    const auto floor_to = [](float v, i32 n) { return i32(std::clamp(std::floor(v), -1.f, float(n))); };
    r.x0 = std::max(floor_to(lx - ex - grow, f.nx), 0);
    r.x1 = std::min(floor_to(hx + ex + grow, f.nx) + 1, f.nx - 1);
    r.z0 = std::max(floor_to(lz - ez - grow, f.nz), 0);
    r.z1 = std::min(floor_to(hz + ez + grow, f.nz) + 1, f.nz - 1);
    return true;
}

// The legs of the path that reach a tile.
std::vector<Leg> reaching(const Op& op, i32 tx, i32 tz)
{
    std::vector<Leg> out;
    const float reach = op.sx + (op.src->kind >= VOX_DIG ? op.edge + 2.f : 0.f) + 1.f;
    const float x0 = float(tx * kTile) - reach, x1 = float(tx * kTile + kTile) + reach;
    const float z0 = float(tz * kTile) - reach, z1 = float(tz * kTile + kTile) + reach;
    for (const Leg& l : op.path)
        if (std::max(l.x, l.x + l.ux) >= x0 && std::min(l.x, l.x + l.ux) <= x1 && std::max(l.z, l.z + l.uz) >= z0 &&
            std::min(l.z, l.z + l.uz) <= z1)
            out.push_back(l);
    return out;
}

float occupancy(i32 d) { return std::clamp(0.5f - float(d) / kU, 0.f, 1.f); }

struct Count
{
    float removed_of[VOX_MAX_MATERIALS]{};
    float added = 0.f;
};

// ---- surface operations ------------------------------------------------------------------------------------------

// The data of an operation at a place of its own rectangle, both 0..1.
float sample(const vox_op& o, float u, float v)
{
    const float x = std::clamp(u, 0.f, 1.f) * float(o.data_size[0] - 1), z = std::clamp(v, 0.f, 1.f) * float(o.data_size[1] - 1);
    const u32 ix = std::min(u32(x), o.data_size[0] - 2), iz = std::min(u32(z), o.data_size[1] - 2);
    const float tx = x - float(ix), tz = z - float(iz);
    const float* r = o.data + size_t(iz) * o.data_size[0] + ix;
    const float* q = r + o.data_size[0];
    return (r[0] * (1.f - tx) + r[1] * tx) * (1.f - tz) + (q[0] * (1.f - tx) + q[1] * tx) * tz;
}

float sample(const Op& op, i32 x, i32 z)
{
    // The data lies within the fall-off, where the operation has its whole weight; its border goes on over the fall-off.
    const float dx = float(x) - op.ax, dz = float(z) - op.az;
    const float u = (dx * op.c - dz * op.s) / std::max(op.sx - op.edge, 0.5f), v = (dx * op.s + dz * op.c) / std::max(op.sz - op.edge, 0.5f);
    return sample(*op.src, u * 0.5f + 0.5f, v * 0.5f + 0.5f);
}

// The height (voxels) the operation wants of a column of height h, before its weight.
float wanted(const Field& before, const Op& op, i32 x, i32 z, float h)
{
    const vox_op& o = *op.src;
    switch (o.kind)
    {
    case VOX_RAISE: return h + op.value;
    case VOX_LEVEL: return (o.value - before.desc.origin[1]) / before.desc.voxel;
    case VOX_NOISE: return h + op.value * fractal(float(x), float(z), op.wave, o.seed);
    case VOX_SMOOTH: {
        // A binomial blur of five columns, its reach growing with the brush so that a large one flattens more than grain.
        const i32 step = std::clamp(i32(std::max(op.sx, 1.f) / 8.f), 1, 8);
        constexpr float k[5] = {1.f / 16, 4.f / 16, 6.f / 16, 4.f / 16, 1.f / 16};
        float sum = 0.f;
        for (i32 j = -2; j <= 2; ++j)
            for (i32 i = -2; i <= 2; ++i)
                sum += k[i + 2] * k[j + 2] * float(before.height(x + i * step, z + j * step));
        return sum / kU;
    }
    case VOX_IMPRINT: return (sample(op, x, z) - before.desc.origin[1]) / before.desc.voxel;
    default: return h;
    }
}

// The tile the operation makes of one of the field's, null when it changes nothing.
Ref<Tile> surface_tile(const Field& f, const Op& op, i32 tx, i32 tz, Count& count)
{
    const vox_op& o = *op.src;
    const i32 x0 = std::max(op.x0, tx * kTile), x1 = std::min(op.x1, tx * kTile + kTile - 1);
    const i32 z0 = std::max(op.z0, tz * kTile), z1 = std::min(op.z1, tz * kTile + kTile - 1);
    const std::vector<Leg> legs = reaching(op, tx, tz);
    if (legs.empty() && !op.path.empty())
        return nullptr;
    const Tile& was = f.tile(tx, tz);
    const float ux = op.bx - op.ax, uz = op.bz - op.az, len = std::max(ux * ux + uz * uz, 1e-6f);
    u16 h[kTile * kTile];
    std::memcpy(h, was.h, sizeof(h));
    u8 m[kTile * kTile];
    std::memcpy(m, was.m, sizeof(m));
    bool moved = false, painted = false;
    const float strength = std::clamp(o.strength, 0.f, 1.f);
    for (i32 z = z0; z <= z1; ++z)
        for (i32 x = x0; x <= x1; ++x)
        {
            const i32 c = ((z & 15) << 4) | (x & 15);
            const float now = float(was.h[c]) / kU;
            float w, to;
            if (!legs.empty())
            {
                float y = 0.f;
                w = op.weight(legs, float(x), float(z), y);
                to = w <= 0.f ? now : o.kind == VOX_RAMP ? y : wanted(f, op, x, z, now);
            }
            else if (o.kind == VOX_RAMP)
            {
                const float px = float(x) - op.ax, pz = float(z) - op.az, t = (px * ux + pz * uz) / len;
                if (t < 0.f || t > 1.f)
                    continue;
                const float side = std::abs(px * uz - pz * ux) / std::sqrt(len), inside = op.sx - side;
                w = op.share(inside);
                to = op.ay + (op.by - op.ay) * t;
            }
            else
            {
                w = op.weight(float(x), float(z));
                to = w > 0.f ? wanted(f, op, x, z, now) : now;
            }
            if (w <= 0.f)
                continue;
            if (o.kind == VOX_PAINT)
            {
                if (masked(o))
                    w *= std::clamp(sample(op, x, z), 0.f, 1.f);
                const float grain = noise(float(x) * 0.37f, float(z) * 0.37f, o.seed) * 0.35f + 0.5f;
                if (w * strength > (w * strength >= 1.f ? 0.f : grain) && o.material != VOX_NO_MATERIAL && m[c] != o.material)
                {
                    m[c] = u8(o.material);
                    painted = true;
                }
                continue;
            }
            const float k = o.kind == VOX_LEVEL || o.kind == VOX_SMOOTH || o.kind == VOX_IMPRINT || o.kind == VOX_RAMP ? w * strength : w;
            const i32 next = std::clamp(i32(std::lround((now + (to - now) * k) * kU)), kUnit, (f.ny - 2) * kUnit);
            if (next == was.h[c])
                continue;
            if ((o.flags & VOX_OP_RUNTIME) && next < was.h[c] && (f.palette->entries[m[c]].flags & VOX_MATERIAL_FIXED))
                continue;
            h[c] = u16(next);
            moved = true;
            if (next < was.h[c])
                count.removed_of[m[c]] += float(was.h[c] - next) / kU;
            else
                count.added += float(next - was.h[c]) / kU;
            if (o.material != VOX_NO_MATERIAL && w >= 0.5f)
            {
                m[c] = u8(o.material);
                painted = true;
            }
        }
    if (!moved && !painted)
        return nullptr;
    Ref<Tile> made(new Tile(was));
    Tile& t = *made;
    t.edited = true;
    if (!t.bricks.empty())
    {
        // The rows between the old surface and the new one as cells, then the matter cut to the new height or filled up to it.
        i32 lo = 0xFFFF, hi = 0;
        for (i32 c = 0; c < kTile * kTile; ++c)
            if (h[c] != was.h[c] || m[c] != was.m[c])
            {
                lo = std::min<i32>({lo, h[c], was.h[c]});
                hi = std::max<i32>({hi, h[c], was.h[c]});
            }
        for (i32 row = std::max(lo / kUnit - 2, 0) >> 4; row <= std::min(hi / kUnit + 2, f.ny - 1) >> 4; ++row)
        {
            Brick& b = open_brick(*f.palette, t, row);
            for (i32 c = 0; c < kTile * kTile; ++c)
            {
                if (h[c] == was.h[c] && m[c] == was.m[c])
                    continue;
                for (i32 y = 0; y < kTile; ++y)
                {
                    const i32 wy = (row * kTile + y) * kUnit;
                    i16& d = b.d[(y << 8) | c];
                    u8& cell = b.m[(y << 8) | c];
                    if (h[c] < was.h[c])
                        d = i16(std::max<i32>(d, clamp_density(wy - h[c])));
                    else if (h[c] > was.h[c] && wy > i32(was.h[c]) - kUnit)
                    {
                        if (d >= 0)
                            cell = m[c];
                        d = i16(std::min<i32>(d, clamp_density(wy - h[c])));
                    }
                    if (m[c] != was.m[c] && d < 0 && i32(h[c]) - wy < kTopSolid * kUnit)
                        cell = m[c];
                }
            }
        }
    }
    std::memcpy(t.h, h, sizeof(h));
    std::memcpy(t.m, m, sizeof(m));
    return made;
}

// ---- body operations ---------------------------------------------------------------------------------------------

// The larger of two distances, rounded over k where they meet (polynomial).
float smooth_max(float a, float b, float k)
{
    if (k <= 0.f)
        return std::max(a, b);
    const float h = std::max(k - std::abs(a - b), 0.f) / k;
    return std::max(a, b) + h * h * k * 0.25f;
}

Ref<Tile> body_tile(const Field& f, const Op& op, i32 tx, i32 tz, Count& count)
{
    const vox_op& o = *op.src;
    const std::vector<Leg> legs = reaching(op, tx, tz);
    if (legs.empty() && !op.path.empty())
        return nullptr;
    const Tile& was = f.tile(tx, tz);
    const i32 x0 = std::max(op.x0 - tx * kTile, 0), x1 = std::min(op.x1 - tx * kTile, kTile - 1);
    const i32 z0 = std::max(op.z0 - tz * kTile, 0), z1 = std::min(op.z1 - tz * kTile, kTile - 1);
    const i32 r0 = i32(std::clamp(op.y0, 1.f, float(f.ny - 2))) >> 4, r1 = i32(std::clamp(op.y1, 1.f, float(f.ny - 2))) >> 4;
    const bool runtime = o.flags & VOX_OP_RUNTIME;
    const std::vector<Palette::Entry>& mats = f.palette->entries;
    const float strength = std::clamp(o.strength, 0.f, 1.f), round = op.edge * kU;
    const bool guarded = runtime && std::any_of(mats.begin(), mats.end(), [](const Palette::Entry& m) { return m.flags & VOX_MATERIAL_FIXED; });
    // What the air at a point lies beside: nothing solid (0), matter (1), matter that stays (2).
    const auto beside = [&](i32 x, i32 y, i32 z) {
        constexpr i32 steps[6][3] = {{0, -1, 0}, {1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}, {0, 1, 0}};
        u32 found = 0;
        for (const auto& s : steps)
        {
            if (f.density(x + s[0], y + s[1], z + s[2]) >= 0)
                continue;
            found = 1;
            if (!guarded)
                break;
            const u8 m = f.material(x + s[0], y + s[1], z + s[2]);
            if (m < mats.size() && (mats[m].flags & VOX_MATERIAL_FIXED))
                return 2u;
        }
        return found;
    };
    Ref<Tile> made;
    for (i32 row = r0; row <= r1; ++row)
    {
        const Slot* s = was.slot(row);
        const bool air = s ? s->kind == Slot::Air : row * kTile * kUnit >= i32(was.hi) + kUnit;
        const bool solid = s ? s->kind == Slot::Solid : (row + 1) * kTile * kUnit <= i32(was.lo);
        if ((air && o.kind != VOX_FILL) || (solid && o.kind == VOX_FILL))
            continue;
        // The cells of the row the body changes, before a brick is made for none.
        struct Change
        {
            u16 at;
            i16 d;
            u8 m;
        };
        Change list[kTile * kTile * kTile];
        u32 n = 0;
        for (i32 y = 0; y < kTile; ++y)
        {
            const i32 wy = row * kTile + y;
            if (wy < 1 || wy > f.ny - 2)
                continue;
            for (i32 z = z0; z <= z1; ++z)
                for (i32 x = x0; x <= x1; ++x)
                {
                    const i32 wx = tx * kTile + x, wz = tz * kTile + z;
                    const float body = op.body(legs, float(wx), float(wy), float(wz));
                    if (body > op.edge + 1.f + (o.kind == VOX_FILL || o.kind == VOX_DIG ? 1.f : 0.f))
                        continue;
                    const u32 at = brick_at(x, y, z);
                    const i32 c = (z << 4) | x;
                    i32 d;
                    u8 m;
                    if (s && s->kind == Slot::Mixed)
                        d = s->brick->d[at], m = s->brick->m[at];
                    else if (s)
                        d = s->kind == Slot::Solid ? -kFar : kFar, m = s->material;
                    else
                    {
                        d = clamp_density(wy * kUnit - i32(was.h[c]));
                        m = material_under(*f.palette, was.m[c], -d / kUnit);
                    }
                    i32 nd = d;
                    u8 nm = m;
                    // Air away from matter holds no surface, and the surface of matter that stays is not moved.
                    const u32 near_by = d >= 0 && (o.kind == VOX_DIG || guarded) ? beside(wx, wy, wz) : 1;
                    const bool fixed = d < 0 ? guarded && m < mats.size() && (mats[m].flags & VOX_MATERIAL_FIXED) : near_by == 2;
                    switch (o.kind)
                    {
                    case VOX_DIG:
                        if (fixed || !near_by)
                            break;
                        nd = clamp_density(i32(std::lround(smooth_max(float(d), -body * kU, round))));
                        break;
                    case VOX_FILL:
                        nd = clamp_density(i32(std::lround(-smooth_max(-float(d), -body * kU, round))));
                        if (d >= 0 && nd < 0)
                            nm = o.material != VOX_NO_MATERIAL ? u8(o.material) : was.m[c];
                        break;
                    case VOX_COAT:
                        if (body < 0.5f && d < 0 && o.material != VOX_NO_MATERIAL)
                            nm = u8(o.material);
                        break;
                    default: {
                        const float w = smooth01(op.edge > 0.f ? -body / op.edge : (body < 0.f ? 1.f : 0.f)) * strength;
                        if (w <= 0.f || fixed)
                            break;
                        float sum = 0.f;
                        for (i32 k = -1; k <= 1; ++k)
                            for (i32 j = -1; j <= 1; ++j)
                                for (i32 i = -1; i <= 1; ++i)
                                    // Clamped near the surface: a vertical distance far from it says nothing of the shape.
                                    sum += float(std::clamp(f.density(wx + i, wy + j, wz + k), -3 * kUnit, 3 * kUnit));
                        const i32 near_d = std::clamp(d, -3 * kUnit, 3 * kUnit);
                        if (std::abs(d) <= 3 * kUnit)
                            nd = i32(std::lround(float(near_d) + (sum / 27.f - float(near_d)) * w));
                        if (d >= 0 && nd < 0 && m >= mats.size())
                            nm = was.m[c];
                        break;
                    }
                    }
                    if (nd == d && nm == m)
                        continue;
                    const float change = occupancy(nd) - occupancy(d);
                    if (change < 0.f)
                        count.removed_of[std::min<u32>(m, VOX_MAX_MATERIALS - 1)] -= change;
                    else
                        count.added += change;
                    list[n++] = {u16(at), i16(nd), nm};
                }
        }
        if (!n)
            continue;
        if (!made)
        {
            made = Ref<Tile>(new Tile(was));
            made->edited = true;
        }
        Brick& b = open_brick(*f.palette, *made, row);
        for (u32 i = 0; i < n; ++i)
        {
            b.d[list[i].at] = list[i].d;
            b.m[list[i].at] = list[i].m;
        }
    }
    return made;
}

// ---- after an operation -----------------------------------------------------------------------------------------

// A tile an operation may change: the operation's new one, null for the field's own.
struct Work
{
    i32 tx, tz;
    Ref<Tile> tile;
};

// The tiles of one operation over the field before it, `nx` of them a row.
struct Patch
{
    const Field& before;
    std::vector<Work>& work;
    i32 tx, tz, nx;

    i32 density(i32 x, i32 y, i32 z) const
    {
        x = std::clamp(x, 0, before.nx - 1);
        z = std::clamp(z, 0, before.nz - 1);
        const i32 i = (x >> 4) - tx, j = (z >> 4) - tz;
        if (i >= 0 && j >= 0 && i < nx && size_t(j) * size_t(nx) < work.size())
            if (const Ref<Tile>& t = work[size_t(j * nx + i)].tile)
                return density_of(*t, x & 15, std::clamp(y, 0, before.ny - 1), z & 15);
        return before.density(x, y, z);
    }
};

// The air beside matter holds the distance to it. With the matter gone that distance would lift the ground under it by up
// to a voxel: such air tells of the ground alone from now on.
void settle(const Patch& patch, const Work& w, std::vector<std::pair<u32, i16>>& cells)
{
    const Field& f = patch.before;
    const Tile& t = w.tile ? *w.tile : f.tile(w.tx, w.tz);
    for (size_t k = 0; k < t.bricks.size(); ++k)
    {
        const Slot& s = t.bricks[k];
        if (s.kind != Slot::Mixed)
            continue;
        for (u32 at = 0; at < u32(kTile * kTile * kTile); ++at)
        {
            const i32 d = s.brick->d[at];
            if (d < 0 || d >= kUnit)
                continue;
            const i32 x = w.tx * kTile + i32(at & 15), z = w.tz * kTile + i32((at >> 4) & 15), y = s.row * kTile + i32(at >> 8);
            bool lost = false, held = false;
            for (i32 n = 0; n < 18 && !held; ++n) // beside it and above, the corners too
            {
                const i32 nx = x + n % 3 - 1, ny = y + n / 9, nz = z + n / 3 % 3 - 1;
                held = patch.density(nx, ny, nz) < 0;
                lost |= f.density(nx, ny, nz) < 0;
            }
            if (held || !lost)
                continue;
            const i32 under = std::min(patch.density(x, y - 1, z), 0) + kUnit;
            if (under > d)
                cells.emplace_back(u32(k) << 16 | at, i16(under));
        }
    }
}
} // namespace
} // namespace vox

using namespace vox;

vox_field* vox_edit(const vox_field* field, const vox_op* ops, uint32_t count, vox_edit_info* info)
{
    if (info)
    {
        *info = {};
        info->box = {{1.f, 1.f, 1.f}, {0.f, 0.f, 0.f}};
    }
    if (!field || (count && !ops))
    {
        set_error("no field or no operations");
        return nullptr;
    }
    std::vector<Op> list(count);
    for (u32 i = 0; i < count; ++i)
        if (!prepare(*field, ops[i], list[i]))
            return nullptr;
    Ref<Field> out = Ref<Field>::share(field);
    Count sum;
    i32 x0 = field->nx, x1 = -1, z0 = field->nz, z1 = -1;
    std::vector<Work> work;
    std::vector<std::vector<std::pair<u32, i16>>> settled;
    std::vector<u32> pages;
    for (const Op& op : list)
    {
        if (op.x0 > op.x1 || op.z0 > op.z1)
            continue;
        work.clear();
        // with the columns beside: the matter they leaned on may go
        const i32 tx0 = std::max(op.x0 - 1, 0) / kTile, tx1 = std::min(op.x1 + 1, field->nx - 1) / kTile;
        const i32 tz0 = std::max(op.z0 - 1, 0) / kTile, tz1 = std::min(op.z1 + 1, field->nz - 1) / kTile;
        for (i32 tz = tz0; tz <= tz1; ++tz)
            for (i32 tx = tx0; tx <= tx1; ++tx)
                work.push_back({tx, tz, nullptr});
        const Field& before = *out;
        constexpr u32 kBatch = 32; // tiles: less than a thread is worth starting for
        const u32 batches = work.size() <= 2 * kBatch ? 1 : u32((work.size() + kBatch - 1) / kBatch);
        const auto each = [&](auto&& act) {
            auto batch = [&](u32 i) {
                for (size_t k = size_t(i) * kBatch; k < (batches == 1 ? work.size() : std::min<size_t>(work.size(), size_t(i + 1) * kBatch)); ++k)
                    act(k, i);
            };
            if (batches == 1)
                batch(0);
            else
                parallel(batches, batch);
        };
        std::vector<Count> counts(batches);
        each([&](size_t k, u32 batch) {
            Work& w = work[k];
            if (w.tx * kTile > op.x1 || w.tx * kTile + kTile <= op.x0 || w.tz * kTile > op.z1 || w.tz * kTile + kTile <= op.z0)
                return;
            w.tile = op.src->kind >= VOX_DIG ? body_tile(before, op, w.tx, w.tz, counts[batch]) : surface_tile(before, op, w.tx, w.tz, counts[batch]);
        });
        if (std::none_of(work.begin(), work.end(), [](const Work& w) { return bool(w.tile); }))
            continue;
        bool cut = false;
        for (const Count& c : counts)
        {
            sum.added += c.added;
            for (u32 i = 0; i < VOX_MAX_MATERIALS; ++i)
            {
                sum.removed_of[i] += c.removed_of[i];
                cut |= c.removed_of[i] > 0.f;
            }
        }
        settled.assign(work.size(), {});
        if (cut)
            each([&, patch = Patch{before, work, tx0, tz0, tx1 - tx0 + 1}](size_t k, u32) { settle(patch, work[k], settled[k]); });
        each([&](size_t k, u32) {
            Work& w = work[k];
            if (!w.tile && settled[k].empty())
                return;
            if (!w.tile)
            {
                w.tile = Ref<Tile>(new Tile(before.tile(w.tx, w.tz)));
                w.tile->edited = true;
            }
            for (const auto& [at, d] : settled[k])
                w.tile->bricks[at >> 16].brick.own().d[at & 0xFFFF] = d;
            simplify(before, *w.tile);
        });
        Field& f = out.own();
        for (Work& w : work)
        {
            if (!w.tile)
                continue;
            const u32 p = u32(w.tz / kPage) * u32(f.px) + u32(w.tx / kPage);
            if (std::find(pages.rbegin(), pages.rend(), p) == pages.rend())
                pages.push_back(p);
            f.pages[p].own().t[(w.tz % kPage) * kPage + w.tx % kPage] = std::move(w.tile);
            x0 = std::min(x0, std::max(op.x0 - 1, w.tx * kTile));
            x1 = std::max(x1, std::min(op.x1 + 1, w.tx * kTile + kTile - 1));
            z0 = std::min(z0, std::max(op.z0 - 1, w.tz * kTile));
            z1 = std::max(z1, std::min(op.z1 + 1, w.tz * kTile + kTile - 1));
        }
    }
    if (x1 < x0)
        return out.detach();
    for (const u32 p : pages)
        out->pages[p]->measure();
    out->measure();
    if (info)
    {
        const vox_desc& d = field->desc;
        const float cube = d.voxel * d.voxel * d.voxel;
        for (u32 i = 0; i < VOX_MAX_MATERIALS; ++i)
        {
            info->removed_of[i] = sum.removed_of[i] * cube;
            info->removed += info->removed_of[i];
        }
        info->added = sum.added * cube;
        vox_box a, b;
        vox_bounds(field, &a);
        vox_bounds(out.get(), &b);
        info->box.lo[0] = d.origin[0] + float(x0) * d.voxel;
        info->box.hi[0] = d.origin[0] + float(x1) * d.voxel;
        info->box.lo[1] = std::min(a.lo[1], b.lo[1]);
        info->box.hi[1] = std::max(a.hi[1], b.hi[1]);
        info->box.lo[2] = d.origin[2] + float(z0) * d.voxel;
        info->box.hi[2] = d.origin[2] + float(z1) * d.voxel;
    }
    return out.detach();
}

namespace
{
bool same(const Tile& a, const Tile& b)
{
    if (std::memcmp(a.h, b.h, sizeof(a.h)) || std::memcmp(a.m, b.m, sizeof(a.m)) || a.bricks.size() != b.bricks.size())
        return false;
    for (size_t i = 0; i < a.bricks.size(); ++i)
    {
        const Slot &x = a.bricks[i], &y = b.bricks[i];
        if (x.row != y.row || x.kind != y.kind || x.material != y.material)
            return false;
        if (x.kind == Slot::Mixed && x.brick.get() != y.brick.get() && std::memcmp(x.brick->d, y.brick->d, sizeof(x.brick->d) + sizeof(x.brick->m)))
            return false;
    }
    return true;
}
} // namespace

void vox_diff(const vox_field* a, const vox_field* b, vox_box* box)
{
    const vox_desc& d = b->desc;
    i32 x0 = b->nx, x1 = -1, z0 = b->nz, z1 = -1;
    if (std::memcmp(&a->desc, &d, sizeof(d)))
        x0 = z0 = 0, x1 = b->nx - 1, z1 = b->nz - 1;
    else if (a != b)
        for (u32 p = 0; p < b->pages.size(); ++p)
        {
            if (a->pages[p].get() == b->pages[p].get())
                continue;
            for (i32 k = 0; k < kPage * kPage; ++k)
            {
                const i32 tx = i32(p) % b->px * kPage + k % kPage, tz = i32(p) / b->px * kPage + k / kPage;
                const Tile *s = a->pages[p]->t[k].get(), *t = b->pages[p]->t[k].get();
                if (s == t || tx >= b->tx || tz >= b->tz || same(*s, *t))
                    continue;
                x0 = std::min(x0, tx * kTile), x1 = std::max(x1, tx * kTile + kTile - 1);
                z0 = std::min(z0, tz * kTile), z1 = std::max(z1, tz * kTile + kTile - 1);
            }
        }
    *box = {{1.f, 1.f, 1.f}, {0.f, 0.f, 0.f}};
    if (x1 < x0)
        return;
    vox_box was, is;
    vox_bounds(a, &was);
    vox_bounds(b, &is);
    box->lo[0] = d.origin[0] + float(x0) * d.voxel, box->hi[0] = d.origin[0] + float(x1) * d.voxel;
    box->lo[1] = std::min(was.lo[1], is.lo[1]), box->hi[1] = std::max(was.hi[1], is.hi[1]);
    box->lo[2] = d.origin[2] + float(z0) * d.voxel, box->hi[2] = d.origin[2] + float(z1) * d.voxel;
}
