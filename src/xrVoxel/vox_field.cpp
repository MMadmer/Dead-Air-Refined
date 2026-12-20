// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "vox_core.h"

#include <thread>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace vox
{
namespace
{
thread_local std::string g_error;
}

void set_error(const char* text) { g_error = text; }

void Tile::measure()
{
    const auto [a, b] = std::minmax_element(std::begin(h), std::end(h));
    lo = *a;
    hi = *b;
    floor = lo;
    for (const Slot& s : bricks)
        if (s.kind != Slot::Solid)
        {
            floor = std::min<u16>(floor, u16(std::max(s.row * kTile - 1, 0) * kUnit));
            break;
        }
}

void Page::measure()
{
    lo = floor = 0xFFFF;
    hi = 0;
    bricks = false;
    for (const Ref<Tile>& x : t)
    {
        lo = std::min(lo, x->lo);
        hi = std::max(hi, x->hi);
        floor = std::min(floor, x->floor);
        bricks |= !x->bricks.empty();
    }
}
} // namespace vox

using namespace vox;

void vox_field::measure()
{
    lo = floor = 0xFFFF;
    hi = 0;
    for (const Ref<Page>& p : pages)
    {
        lo = std::min(lo, p->lo);
        hi = std::max(hi, p->hi);
        floor = std::min(floor, p->floor);
    }
}

i32 vox_field::density(i32 x, i32 y, i32 z, u8* brick_material) const
{
    x = std::clamp(x, 0, nx - 1);
    z = std::clamp(z, 0, nz - 1);
    const Tile& t = tile(x >> 4, z >> 4);
    if (brick_material)
        *brick_material = VOX_NO_MATERIAL;
    if (!t.bricks.empty())
    {
        const i32 cy = std::clamp(y, 0, ny - 1);
        if (const Slot* s = t.slot(cy >> 4))
        {
            if (s->kind != Slot::Mixed)
            {
                if (brick_material)
                    *brick_material = s->material;
                return s->kind == Slot::Solid ? -kFar : kFar;
            }
            const u32 at = brick_at(x & 15, cy & 15, z & 15);
            if (brick_material)
                *brick_material = s->brick->m[at];
            return s->brick->d[at];
        }
    }
    return clamp_density(y * kUnit - i32(t.h[((z & 15) << 4) | (x & 15)]));
}

u8 vox_field::material(i32 x, i32 y, i32 z) const
{
    u8 m;
    density(x, y, z, &m);
    if (m != VOX_NO_MATERIAL)
        return m;
    x = std::clamp(x, 0, nx - 1);
    z = std::clamp(z, 0, nz - 1);
    const Tile& t = tile(x >> 4, z >> 4);
    const u32 c = u32((z & 15) << 4) | u32(x & 15);
    return material_under(*palette, t.m[c], (i32(t.h[c]) - y * kUnit) / kUnit);
}

// ---- editing ----------------------------------------------------------------------------------------------------

namespace vox
{
void parallel_run(u32 count, void (*work)(void* ctx, u32 i), void* ctx)
{
    struct Run
    {
        void (*work)(void*, u32);
        void* ctx;
        u32 count;
        std::atomic<u32> next{0};
        void go()
        {
            for (u32 i; (i = next.fetch_add(1, std::memory_order_relaxed)) < count;)
                work(ctx, i);
        }
    } run{work, ctx, count};
    // The process's own pool: a thread made for this would first wait for whatever library the process is loading. A helper
    // that has not begun by the time the work is out is not waited for.
    const u32 helpers = std::min(count, std::max(std::thread::hardware_concurrency(), 1u)) - 1;
    const PTP_WORK pool = count > 1 && helpers ?
        CreateThreadpoolWork([](PTP_CALLBACK_INSTANCE, void* r, PTP_WORK) { static_cast<Run*>(r)->go(); }, &run, nullptr) : nullptr;
    for (u32 i = 0; pool && i < helpers; ++i)
        SubmitThreadpoolWork(pool);
    run.go();
    if (pool)
    {
        WaitForThreadpoolWorkCallbacks(pool, TRUE);
        CloseThreadpoolWork(pool);
    }
}

Brick& open_brick(const Palette& p, Tile& t, i32 row)
{
    auto it = std::find_if(t.bricks.begin(), t.bricks.end(), [row](const Slot& s) { return s.row >= row; });
    if (it == t.bricks.end() || it->row != row)
    {
        // The rows between two bricks stay the surface's: their signs are its own (simplify holds h to the topmost one).
        Slot s;
        s.row = u8(row);
        s.brick = Ref<Brick>(new Brick);
        Brick& b = *s.brick;
        for (i32 y = 0; y < kTile; ++y)
            for (i32 c = 0; c < kTile * kTile; ++c)
            {
                const i32 wy = row * kTile + y, d = wy * kUnit - i32(t.h[c]);
                b.d[(y << 8) | c] = i16(clamp_density(d));
                b.m[(y << 8) | c] = material_under(p, t.m[c], -d / kUnit);
            }
        it = t.bricks.insert(it, std::move(s));
    }
    else if (it->kind != Slot::Mixed)
    {
        it->brick = Ref<Brick>(new Brick);
        std::fill(std::begin(it->brick->d), std::end(it->brick->d), i16(it->kind == Slot::Solid ? -kFar : kFar));
        std::memset(it->brick->m, it->material, sizeof(it->brick->m));
        it->kind = Slot::Mixed;
    }
    return it->brick.own();
}

void simplify(const Field& f, Tile& t)
{
    if (t.bricks.empty())
    {
        t.measure();
        return;
    }
    for (Slot& s : t.bricks)
    {
        if (s.kind != Slot::Mixed)
            continue;
        const auto [a, b] = std::minmax_element(std::begin(s.brick->d), std::end(s.brick->d));
        // A brick next to a surface keeps its cells: a crossing to a neighbour reads their densities.
        const i32 margin = 2 * kUnit;
        if (*a >= margin)
            s.kind = Slot::Air;
        else if (*b < -margin && std::all_of(std::begin(s.brick->m), std::end(s.brick->m), [&](u8 m) { return m == s.brick->m[0]; }))
            s.kind = Slot::Solid;
        else
            continue;
        s.material = s.kind == Slot::Solid ? s.brick->m[0] : u8(VOX_NO_MATERIAL);
        s.brick = nullptr;
    }

    // Each column from the top down: its topmost surface, and whether it is its only one.
    u16 h[kTile * kTile];
    u8 m[kTile * kTile];
    bool single = true;
    const i32 first = t.bricks.front().row * kTile, last = std::min((t.bricks.back().row + 1) * kTile, f.ny);
    const auto at = [&](i32 c, i32 y) -> i32 {
        if (const Slot* s = t.slot(y >> 4))
            return s->kind == Slot::Mixed ? s->brick->d[((y & 15) << 8) | c] : s->kind == Slot::Solid ? -kFar : kFar;
        return clamp_density(y * kUnit - i32(t.h[c]));
    };
    for (i32 c = 0; c < kTile * kTile; ++c)
    {
        // Over the bricks and under them the surface's own signs hold.
        i32 above = last < f.ny ? at(c, last) : kFar;
        i32 top = -1, surfaces = 0;
        if (above < 0)
        {
            h[c] = t.h[c]; // the surface lies over every brick
            top = last;
            surfaces = 1;
            m[c] = t.m[c];
        }
        for (i32 y = last - 1; y >= std::max(first - 1, 0); --y)
        {
            const i32 d = at(c, y);
            if (d < 0 && above >= 0)
            {
                ++surfaces;
                if (top < 0)
                {
                    top = y;
                    // Where a row is told by the height itself, the height is the one that gives the crossing back: taken
                    // from the two densities it would creep with every edit of the tile.
                    const Slot* s = t.slot(y >> 4);
                    const bool next = t.slot((y + 1) >> 4);
                    const i32 rise = s && !next ? std::min(-d, kUnit) : !s && next ? std::max(kUnit - above, 1) :
                        i32(std::lround(float(kUnit) * float(d) / float(d - above)));
                    h[c] = u16(std::clamp(y * kUnit + rise, 1, 0xFFFF));
                    m[c] = !s ? t.m[c] : s->kind == Slot::Mixed ? s->brick->m[((y & 15) << 8) | c] : s->material;
                }
            }
            above = d;
        }
        if (top < 0) // all air down to a row under the bricks: the surface lies deeper, or nothing is left over the floor
        {
            h[c] = first > 0 ? t.h[c] : u16(1);
            m[c] = t.m[c];
            surfaces = std::max(surfaces, 1);
        }
        single &= surfaces == 1;
    }
    // A wall steeper than this is told by the crossings of its sides, which heights do not keep.
    constexpr i32 kSteep = kUnit + kUnit / 4;
    for (i32 c = 0; single && c < kTile * kTile; ++c)
    {
        const i32 x = c & 15, z = c >> 4;
        single = (x == 15 || std::abs(i32(h[c]) - i32(h[c + 1])) <= kSteep) && (z == 15 || std::abs(i32(h[c]) - i32(h[c + 16])) <= kSteep);
    }
    // A shelf over the ground lifts its columns' tops: a row without cells that the new tops would tell as matter, or as
    // air, where the old ones told the other, is told by cells of its own from now on - with the layer under the surface,
    // which keeps its material.
    if (!single)
    {
        i32 lowest = 0xFFFF, highest = 0, roof = 0;
        for (i32 c = 0; c < kTile * kTile; ++c)
        {
            roof = std::max<i32>(roof, t.h[c]);
            if (h[c] == t.h[c])
                continue;
            lowest = std::min<i32>({lowest, h[c], t.h[c]});
            lowest = std::max(lowest - (kTopSolid + 1) * kUnit, 0);
            highest = std::max<i32>({highest, h[c], t.h[c]});
        }
        for (i32 row = lowest / kUnit / kTile; lowest <= highest && row <= std::min(highest / kUnit, f.ny - 1) / kTile; ++row)
        {
            if (t.slot(row))
                continue;
            const i32 bottom = row * kTile, over = bottom + kTile;
            bool turned = false;
            for (i32 c = 0; !turned && c < kTile * kTile; ++c)
            {
                const i32 a = std::min(h[c], t.h[c]), b = std::max(h[c], t.h[c]), y = std::max((a + kUnit - 1) / kUnit - kTopSolid - 1, bottom);
                turned = y < over && y * kUnit < b;
            }
            if (!turned)
                continue;
            if (bottom * kUnit - roof >= 2 * kUnit)
            {
                Slot air;
                air.row = u8(row);
                air.kind = Slot::Air;
                air.material = u8(VOX_NO_MATERIAL);
                t.bricks.insert(std::find_if(t.bricks.begin(), t.bricks.end(), [row](const Slot& s) { return s.row > row; }), std::move(air));
            }
            else
                open_brick(*f.palette, t, row);
        }
    }
    std::memcpy(t.h, h, sizeof(h));
    std::memcpy(t.m, m, sizeof(m));
    if (single)
        t.bricks.clear();
    t.measure();
    std::erase_if(t.bricks, [&](const Slot& s) { return s.kind == Slot::Air && s.row * kTile * kUnit >= i32(t.hi); });
}
} // namespace vox

// ---- the interface ----------------------------------------------------------------------------------------------

uint32_t vox_abi(void) { return VOX_ABI; }
const char* vox_error(void) { return g_error.c_str(); }

namespace
{
Ref<Palette> make_palette(const vox_material* materials, u32 count)
{
    if (!materials || !count || count > VOX_MAX_MATERIALS)
    {
        set_error("a field has 1 to 32 materials");
        return nullptr;
    }
    Ref<Palette> p(new Palette);
    for (u32 i = 0; i < count; ++i)
    {
        const vox_material& m = materials[i];
        const auto text = [](const char* s) { return std::string(s ? s : ""); };
        p->entries.push_back({text(m.name), text(m.texture), text(m.game_material), m.tile > 0.01f ? m.tile : 2.f,
            m.under < count ? m.under : i, m.steep < count ? m.steep : i, m.flags});
    }
    return p;
}

bool right_voxel(float v) { return v == 0.25f || v == 0.5f || v == 1.f; }
} // namespace

vox_field* vox_create(const vox_desc* desc, const vox_material* materials, uint32_t count, float level)
{
    if (!desc || !right_voxel(desc->voxel) || !desc->size[0] || !desc->size[1] || desc->size[0] % VOX_CHUNK ||
        desc->size[1] % VOX_CHUNK || desc->size[0] > 32768 || desc->size[1] > 32768 || desc->height < 32 ||
        desc->height > VOX_HEIGHT || desc->height % 16)
    {
        set_error("a field's voxel is 0.25, 0.5 or 1 m, its sides are multiples of 32 voxels and its height is one of 16, 32 to 512");
        return nullptr;
    }
    Ref<Palette> palette = make_palette(materials, count);
    if (!palette)
        return nullptr;
    Ref<Field> f(new Field);
    f->desc = *desc;
    // Corners on the lattice of whole voxels keep every position exact.
    for (float& o : f->desc.origin)
        o = std::round(o / desc->voxel) * desc->voxel;
    f->nx = i32(desc->size[0]);
    f->nz = i32(desc->size[1]);
    f->ny = i32(desc->height);
    f->tx = f->nx / kTile;
    f->tz = f->nz / kTile;
    f->px = (f->tx + kPage - 1) / kPage;
    f->pz = (f->tz + kPage - 1) / kPage;
    f->palette = std::move(palette);
    const i32 h = std::clamp(i32(std::lround(level / desc->voxel * float(kUnit))), kUnit, (f->ny - 2) * kUnit);
    Ref<Tile> tile(new Tile);
    std::fill(std::begin(tile->h), std::end(tile->h), u16(h));
    std::memset(tile->m, 0, sizeof(tile->m));
    tile->measure();
    Ref<Page> page(new Page);
    for (Ref<Tile>& t : page->t)
        t = tile;
    page->measure();
    f->pages.assign(size_t(f->px) * f->pz, page);
    f->measure();
    return f.detach();
}

void vox_retain(const vox_field* field)
{
    if (field)
        field->refs.fetch_add(1, std::memory_order_relaxed);
}

void vox_release(const vox_field* field)
{
    if (field && field->refs.fetch_sub(1, std::memory_order_acq_rel) == 1)
        delete field;
}

void vox_get_desc(const vox_field* field, vox_desc* out) { *out = field->desc; }
uint32_t vox_material_count(const vox_field* field) { return u32(field->palette->entries.size()); }

void vox_get_material(const vox_field* field, uint32_t index, vox_material* out)
{
    const Palette::Entry& e = field->palette->entries[std::min<size_t>(index, field->palette->entries.size() - 1)];
    *out = {e.name.c_str(), e.texture.c_str(), e.game_material.c_str(), e.tile, e.under, e.steep, e.flags};
}

vox_field* vox_with_materials(const vox_field* field, const vox_material* materials, uint32_t count)
{
    Ref<Palette> palette = make_palette(materials, count);
    if (!palette)
        return nullptr;
    Ref<Field> f(new Field(*field));
    f->palette = std::move(palette);
    return f.detach();
}

vox_field* vox_as_base(const vox_field* field)
{
    Ref<Field> f(new Field(*field));
    for (Ref<Page>& page : f->pages)
    {
        if (std::none_of(std::begin(page->t), std::end(page->t), [](const Ref<Tile>& t) { return t->edited; }))
            continue;
        for (Ref<Tile>& t : page.own().t)
            if (t->edited)
                t.own().edited = false;
    }
    return f.detach();
}

int vox_tile_edited(const vox_field* field, uint32_t x, uint32_t z)
{
    return x < u32(field->tx) && z < u32(field->tz) && field->tile(i32(x), i32(z)).edited;
}

uint64_t vox_hash(const vox_field* field)
{
    u64 h = hash_bytes(&field->desc, sizeof(field->desc), 1);
    for (i32 z = 0; z < field->tz; ++z)
        for (i32 x = 0; x < field->tx; ++x)
        {
            const Tile& t = field->tile(x, z);
            h = hash_bytes(t.m, sizeof(t.m), hash_bytes(t.h, sizeof(t.h), h));
            for (const Slot& s : t.bricks)
            {
                h = mix(h ^ (u64(s.row) | u64(s.kind) << 8 | u64(s.material) << 16));
                if (s.brick)
                    h = hash_bytes(s.brick->m, sizeof(s.brick->m), hash_bytes(s.brick->d, sizeof(s.brick->d), h));
            }
        }
    for (const Palette::Entry& e : field->palette->entries)
    {
        h = hash_bytes(e.name.data(), e.name.size(), h);
        h = hash_bytes(e.texture.data(), e.texture.size(), h);
        h = hash_bytes(e.game_material.data(), e.game_material.size(), h);
        const float tile = e.tile;
        const u32 rest[4] = {std::bit_cast<u32>(tile), e.under, e.steep, e.flags};
        h = hash_bytes(rest, sizeof(rest), h);
    }
    return h;
}

void vox_get_stats(const vox_field* field, vox_stats* out)
{
    *out = {};
    std::vector<const void*> seen;
    out->bytes = sizeof(Field) + field->pages.size() * sizeof(void*);
    for (const Ref<Page>& p : field->pages)
        seen.push_back(p.get());
    std::sort(seen.begin(), seen.end());
    seen.erase(std::unique(seen.begin(), seen.end()), seen.end());
    out->bytes += seen.size() * sizeof(Page);
    seen.clear();
    for (i32 z = 0; z < field->tz; ++z)
        for (i32 x = 0; x < field->tx; ++x)
        {
            const Tile& t = field->tile(x, z);
            ++out->tiles;
            out->edited_tiles += t.edited;
            seen.push_back(&t);
        }
    std::sort(seen.begin(), seen.end());
    seen.erase(std::unique(seen.begin(), seen.end()), seen.end());
    out->shared_tiles = out->tiles - u32(seen.size());
    for (const void* p : seen)
    {
        const Tile& t = *static_cast<const Tile*>(p);
        out->bytes += sizeof(Tile) + t.bricks.capacity() * sizeof(Slot);
        for (const Slot& s : t.bricks)
            if (s.brick)
            {
                ++out->bricks;
                out->bytes += sizeof(Brick);
            }
    }
}

uint64_t vox_bytes(const vox_field* field)
{
    vox_stats s;
    vox_get_stats(field, &s);
    return s.bytes;
}

void vox_bounds(const vox_field* field, vox_box* out)
{
    const vox_desc& d = field->desc;
    const float cell = d.voxel / float(kUnit);
    for (int i = 0; i < 3; i += 2)
    {
        out->lo[i] = d.origin[i];
        out->hi[i] = d.origin[i] + float(d.size[i / 2]) * d.voxel;
    }
    out->lo[1] = d.origin[1] + float(field->floor) * cell;
    out->hi[1] = d.origin[1] + float(field->hi) * cell;
}

// ---- questions --------------------------------------------------------------------------------------------------

namespace
{
// A point in voxels from the origin.
struct Point
{
    float x, y, z;
    Point(const Field& f, float wx, float wy, float wz)
    {
        const float s = 1.f / f.desc.voxel;
        x = (wx - f.desc.origin[0]) * s;
        y = (wy - f.desc.origin[1]) * s;
        z = (wz - f.desc.origin[2]) * s;
    }
};
} // namespace

float vox_height_at(const vox_field* field, float wx, float wz)
{
    const Point p(*field, wx, 0.f, wz);
    const float fx = std::floor(p.x), fz = std::floor(p.z), tx = p.x - fx, tz = p.z - fz;
    const i32 x = i32(fx), z = i32(fz);
    const float a = float(field->height(x, z)) * (1.f - tx) + float(field->height(x + 1, z)) * tx;
    const float b = float(field->height(x, z + 1)) * (1.f - tx) + float(field->height(x + 1, z + 1)) * tx;
    return field->desc.origin[1] + (a * (1.f - tz) + b * tz) * field->desc.voxel / float(kUnit);
}

float vox_density_at(const vox_field* field, const float w[3])
{
    const Point p(*field, w[0], w[1], w[2]);
    const float fx = std::floor(p.x), fy = std::floor(p.y), fz = std::floor(p.z);
    const float tx = p.x - fx, ty = p.y - fy, tz = p.z - fz;
    float sum = 0.f;
    for (i32 i = 0; i < 8; ++i)
    {
        const i32 dx = i & 1, dy = (i >> 1) & 1, dz = i >> 2;
        const float k = (dx ? tx : 1.f - tx) * (dy ? ty : 1.f - ty) * (dz ? tz : 1.f - tz);
        sum += k * float(field->density(i32(fx) + dx, i32(fy) + dy, i32(fz) + dz));
    }
    return sum * field->desc.voxel / float(kUnit);
}

uint32_t vox_material_at(const vox_field* field, const float w[3])
{
    const Point p(*field, w[0], w[1], w[2]);
    const i32 x = i32(std::lround(p.x)), z = i32(std::lround(p.z));
    for (i32 y = std::min(i32(std::ceil(p.y)), field->ny - 1); y >= 0; --y)
        if (field->density(x, y, z) < 0)
            return field->material(x, y, z);
    return VOX_NO_MATERIAL;
}

void vox_read_top(const vox_field* field, uint32_t x0, uint32_t z0, uint32_t w, uint32_t h, uint16_t* heights, uint8_t* materials)
{
    for (u32 z = 0; z < h; ++z)
    {
        const i32 wz = std::clamp(i32(z0 + z), 0, field->nz - 1);
        for (u32 x = 0; x < w;)
        {
            const i32 wx = std::clamp(i32(x0 + x), 0, field->nx - 1);
            const Tile& t = field->tile(wx >> 4, wz >> 4);
            const u32 run = x0 + x < u32(field->nx) ? std::min(u32(kTile - (wx & 15)), w - x) : 1u;
            const u32 at = u32((wz & 15) << 4) | u32(wx & 15);
            if (heights)
                std::memcpy(heights + size_t(z) * w + x, t.h + at, run * sizeof(u16));
            if (materials)
                std::memcpy(materials + size_t(z) * w + x, t.m + at, run);
            x += run;
        }
    }
}

uint32_t vox_floors(const vox_field* field, float wx, float wz, float clearance, float* out, uint32_t cap)
{
    const Point p(*field, wx, 0.f, wz);
    const i32 x = std::clamp(i32(std::lround(p.x)), 0, field->nx - 1), z = std::clamp(i32(std::lround(p.z)), 0, field->nz - 1);
    const Tile& t = field->tile(x >> 4, z >> 4);
    const float unit = field->desc.voxel / float(kUnit), base = field->desc.origin[1];
    if (!cap)
        return 0;
    if (t.bricks.empty())
    {
        out[0] = vox_height_at(field, wx, wz);
        return 1;
    }
    u32 n = 0;
    i32 above = kFar;
    float ceiling = 1e9f; // the lowest matter met over the air the walk is in
    const i32 top = std::min((t.bricks.back().row + 1) * kTile, field->ny - 1);
    const i32 first = std::min(top, i32(t.h[((z & 15) << 4) | (x & 15)]) / kUnit + 1);
    for (i32 y = std::max(first, 1); y >= 0 && n < cap; --y)
    {
        const i32 d = field->density(x, y, z);
        const float crossing = base + (float(y) * float(kUnit) + float(kUnit) * float(d) / float(d - above)) * unit;
        if (d < 0 && above >= 0)
        {
            if (ceiling - crossing >= clearance)
                out[n++] = crossing;
        }
        else if (d >= 0 && above < 0)
            ceiling = crossing;
        above = d;
    }
    return n;
}

float vox_sky(const vox_field* field, const float w[3], const float n[3])
{
    const Point p(*field, w[0], w[1], w[2]);
    const float q[3] = {p.x, p.y, p.z};
    return sky_at(*field, q, n);
}
