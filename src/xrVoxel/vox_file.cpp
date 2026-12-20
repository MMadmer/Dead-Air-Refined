// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The file. A header, the palette and a directory of regions - a page of tiles each - coded apart, so that they are
// packed and read on every core. A region is predicted from its neighbours and coded by an adaptive binary coder.
#include "vox_core.h"

#include <mutex>
#include <unordered_map>

namespace vox
{
namespace
{
constexpr u32 kMagic = 0x584F5647; // "GVOX"
constexpr u32 kVersion = 1;
enum FileKind : u32
{
    WholeField,
    Edits,
};

struct Header
{
    u32 magic, version, kind, regions;
    vox_desc desc;
    u32 materials, palette_size, reserved;
};
static_assert(sizeof(Header) == 56);

struct Region
{
    u32 page, size;
    u64 mask; // of the tiles it holds
    u32 check, reserved;
};
static_assert(sizeof(Region) == 24);

// ---- the coder -------------------------------------------------------------------------------------------------------

// A bit's chance to be one, by a fast and a slow estimate.
struct Bit
{
    u16 fast = 0x8000, slow = 0x8000;
    u32 p() const { return std::clamp((u32(fast) + slow) >> 1, 64u, 65472u); }
    void learn(u32 bit)
    {
        if (bit)
        {
            fast = u16(fast + ((0xFFFF - fast) >> 4));
            slow = u16(slow + ((0xFFFF - slow) >> 7));
        }
        else
        {
            fast = u16(fast - (fast >> 4));
            slow = u16(slow - (slow >> 7));
        }
    }
};

class Encoder
{
public:
    static constexpr bool reading = false;
    std::vector<u8> out;

    u32 bit(Bit& m, u32 b)
    {
        split(m.p(), b);
        m.learn(b);
        return b;
    }
    u32 raw(u32 b)
    {
        split(0x8000, b);
        return b;
    }
    void finish()
    {
        for (u32 i = 0; i < 4; ++i, m_lo <<= 8)
            out.push_back(u8(m_lo >> 24));
    }
    bool good() const { return true; }

private:
    u32 m_lo = 0, m_hi = ~0u;
    void split(u32 p, u32 b)
    {
        const u32 range = m_hi - m_lo, mid = m_lo + (range >> 16) * p + (((range & 0xFFFF) * p) >> 16);
        if (b)
            m_hi = mid;
        else
            m_lo = mid + 1;
        while (!((m_lo ^ m_hi) & 0xFF000000))
        {
            out.push_back(u8(m_hi >> 24));
            m_lo <<= 8;
            m_hi = (m_hi << 8) | 255;
        }
    }
};

class Decoder
{
public:
    static constexpr bool reading = true;
    Decoder(const u8* data, size_t size) : m_at(data), m_end(data + size)
    {
        for (u32 i = 0; i < 4; ++i)
            m_value = (m_value << 8) | next();
    }
    u32 bit(Bit& m, u32)
    {
        const u32 b = split(m.p());
        m.learn(b);
        return b;
    }
    u32 raw(u32) { return split(0x8000); }
    bool good() const { return m_past <= 4; } // what was written ends with the bytes the first step reads ahead

private:
    const u8 *m_at, *m_end;
    u32 m_lo = 0, m_hi = ~0u, m_value = 0, m_past = 0;
    u8 next()
    {
        if (m_at < m_end)
            return *m_at++;
        ++m_past;
        return 0;
    }
    u32 split(u32 p)
    {
        const u32 range = m_hi - m_lo, mid = m_lo + (range >> 16) * p + (((range & 0xFFFF) * p) >> 16);
        const u32 b = m_value <= mid;
        if (b)
            m_hi = mid;
        else
            m_lo = mid + 1;
        while (!((m_lo ^ m_hi) & 0xFF000000))
        {
            m_lo <<= 8;
            m_hi = (m_hi << 8) | 255;
            m_value = (m_value << 8) | next();
        }
        return b;
    }
};

// ---- what is coded with it ---------------------------------------------------------------------------------------------

// A whole number near zero: how many bits it takes, then the bits, the top two of them by their own chances.
struct Number
{
    Bit size[17][2], sign[3], top[17][4];

    template <class C>
    i32 code(C& c, i32 v, u32 sign_context)
    {
        const u32 a = u32(std::abs(v)), bits = u32(std::bit_width(a));
        u32 n = 0;
        while (n < 17 && c.bit(size[n][0], bits > n))
            ++n;
        if (!n)
            return 0;
        const u32 negative = c.bit(sign[sign_context], v < 0);
        u32 value = 1;
        for (u32 i = n - 1, depth = 0; i--; ++depth)
        {
            const u32 b = (a >> i) & 1;
            value = value << 1 | (depth < 2 ? c.bit(top[n - 1][depth ? 2 + (value & 1) : 0], b) : c.raw(b));
        }
        return negative ? -i32(value) : i32(value);
    }
};

inline u32 magnitude_context(i32 a, i32 b) { return std::min<u32>(u32(std::bit_width(u32(std::abs(a) + std::abs(b)))), 11); }
inline u32 sign_context(i32 a) { return a < 0 ? 0 : a > 0 ? 2 : 1; }

struct Symbol
{
    Bit tree[256];
    template <class C>
    u8 code(C& c, u8 v)
    {
        u32 node = 1;
        for (u32 i = 8; i--;)
            node = node << 1 | c.bit(tree[node], (v >> i) & 1);
        return u8(node);
    }
};

struct Models
{
    Bit flat[2], has_bricks, slot[2], mixed, solid, same_w[9], same_n[2], brick_w[8], brick_z[4], brick_y[4];
    Number height[12], first, density[12];
    Symbol material, brick_material, slot_material;
};

constexpr i32 kImage = kTile * kPage;

bool even(const Tile& t)
{
    return std::all_of(std::begin(t.h), std::end(t.h), [&](u16 v) { return v == t.h[0]; }) &&
        std::all_of(std::begin(t.m), std::end(t.m), [&](u8 v) { return v == t.m[0]; });
}

// The bricks of cut and built matter a file holds at most, 3 GB of them in memory. A damaged file says any number in a few
// bytes.
constexpr u32 kMaxBricks = 1u << 18;

// One page's tiles, coded or decoded by the same steps. `t` holds the tiles of the mask, `bricks` counts those of the file.
template <class C>
bool code_region(C& c, u64 mask, Ref<Tile> t[kPage * kPage], i32 ny, u32 materials, std::atomic<u32>& bricks)
{
    const auto models = std::make_unique<Models>();
    Models& M = *models;
    std::vector<i32> h(size_t(kImage + 1) * (kImage + 1), 0), r(h.size(), 0);
    std::vector<u8> m(h.size(), 0);
    const auto at = [](i32 x, i32 z) { return size_t(z + 1) * (kImage + 1) + size_t(x) + 1; };
    const auto has = [mask](i32 x, i32 z) { return x >= 0 && z >= 0 && (mask >> ((z >> 4) * kPage + (x >> 4)) & 1); };
    i32 last_height = 0;
    u32 before_flat = 0;
    for (i32 i = 0; i < kPage * kPage; ++i)
    {
        if (!(mask >> i & 1))
            continue;
        if (!c.good())
            return false;
        const i32 x0 = (i % kPage) * kTile, z0 = (i / kPage) * kTile;
        if constexpr (C::reading)
        {
            t[i] = Ref<Tile>(new Tile);
            std::memset(t[i]->h, 0, sizeof(t[i]->h));
            std::memset(t[i]->m, 0, sizeof(t[i]->m));
        }
        Tile* tile = t[i].get();
        const u32 flat = c.bit(M.flat[before_flat], !C::reading && even(*tile));
        before_flat = flat;
        for (i32 z = 0; z < kTile; ++z)
            for (i32 x = 0; x < kTile; ++x)
            {
                const i32 k = (z << 4) | x, wx = x0 + x, wz = z0 + z;
                const size_t o = at(wx, wz), w = o - 1, n = o - (kImage + 1);
                if (flat && k)
                {
                    h[o] = h[at(x0, z0)];
                    m[o] = m[at(x0, z0)];
                }
                else
                {
                    const bool west = has(wx - 1, wz), north = has(wx, wz - 1), corner = west && north && has(wx - 1, wz - 1);
                    i32 guess;
                    if (corner)
                    {
                        // The gradient, half held between its neighbours.
                        const i32 a = h[w], b = h[n], d = h[n - 1], even_on = a + b - d;
                        const i32 held = d >= std::max(a, b) ? std::min(a, b) : d <= std::min(a, b) ? std::max(a, b) : even_on;
                        guess = (held + even_on) >> 1;
                    }
                    else
                        guess = west ? h[w] : north ? h[n] : last_height;
                    const i32 rw = west ? r[w] : 0, rn = north ? r[n] : 0;
                    Number& model = west || north ? M.height[magnitude_context(rw, rn)] : M.first;
                    const i32 e = model.code(c, C::reading ? 0 : i32(tile->h[k]) - guess, sign_context(rw + rn));
                    r[o] = e;
                    h[o] = guess + e;
                    const u8 v = C::reading ? u8(0) : tile->m[k];
                    const u32 agree = u32(west) + (north ? (west && m[w] == m[n] ? 2u : 1u) * 3u : 0u);
                    if (west && c.bit(M.same_w[agree], v == m[w]))
                        m[o] = m[w];
                    else if (north && (!west || m[n] != m[w]) && c.bit(M.same_n[west], v == m[n]))
                        m[o] = m[n];
                    else
                        m[o] = M.material.code(c, v);
                }
                if constexpr (C::reading)
                {
                    if (h[o] < 1 || h[o] > ny * kUnit || h[o] > 0xFFFF || m[o] >= materials)
                        return false;
                    tile->h[k] = u16(h[o]);
                    tile->m[k] = m[o];
                }
            }
        last_height = h[at(x0, z0)];

        if (!c.bit(M.has_bricks, !tile->bricks.empty()))
            continue;
        size_t next = 0;
        const Brick* below = nullptr;
        i32 below_row = -2;
        for (i32 row = 0; row < ny / kTile; ++row)
        {
            const bool here = !C::reading && next < tile->bricks.size() && tile->bricks[next].row == row;
            if (!c.bit(M.slot[below_row == row - 1], here))
                continue;
            if constexpr (C::reading)
            {
                tile->bricks.emplace_back();
                tile->bricks.back().row = u8(row);
            }
            Slot& s = tile->bricks[next++];
            if (!c.bit(M.mixed, s.kind == Slot::Mixed))
            {
                const bool solid = c.bit(M.solid, s.kind == Slot::Solid);
                const u8 material = solid ? M.slot_material.code(c, s.material) : u8(VOX_NO_MATERIAL);
                if constexpr (C::reading)
                {
                    if (solid && material >= materials)
                        return false;
                    s.kind = solid ? Slot::Solid : Slot::Air;
                    s.material = material;
                }
                continue;
            }
            if (!c.good() || bricks.fetch_add(1, std::memory_order_relaxed) >= kMaxBricks)
                return false;
            if constexpr (C::reading)
                s.brick = Ref<Brick>(new Brick);
            Brick& b = *s.brick;
            i32 err[2][kTile * kTile]{};
            const Brick* under = below_row == row - 1 ? below : nullptr;
            const auto d = [&](i32 x, i32 y, i32 z) -> i32 {
                if (y >= 0)
                    return b.d[brick_at(x, y, z)];
                return under ? i32(under->d[brick_at(x, kTile - 1, z)]) : clamp_density((row * kTile - 1) * kUnit - i32(tile->h[z << 4 | x]));
            };
            for (i32 y = 0; y < kTile; ++y)
                for (i32 z = 0; z < kTile; ++z)
                    for (i32 x = 0; x < kTile; ++x)
                    {
                        const u32 k = brick_at(x, y, z), p = u32(z << 4 | x);
                        // The density below, gone on as the neighbours did.
                        i32 guess = d(x, y - 1, z);
                        if (x && z)
                            guess += d(x - 1, y, z) - d(x - 1, y - 1, z) + d(x, y, z - 1) - d(x, y - 1, z - 1) - d(x - 1, y, z - 1) + d(x - 1, y - 1, z - 1);
                        else if (x)
                            guess += d(x - 1, y, z) - d(x - 1, y - 1, z);
                        else if (z)
                            guess += d(x, y, z - 1) - d(x, y - 1, z - 1);
                        else
                            guess += kUnit;
                        guess = clamp_density(guess);
                        const i32 ea = x ? err[y & 1][p - 1] : 0, eb = err[(y & 1) ^ 1][p], ec = z ? err[y & 1][p - 16] : 0;
                        const i32 e = M.density[magnitude_context(ea + ec, eb)].code(c, C::reading ? 0 : i32(b.d[k]) - guess, sign_context(ea + eb + ec));
                        err[y & 1][p] = e;
                        const u8 v = C::reading ? u8(0) : b.m[k];
                        const u8 mw = x ? b.m[k - 1] : u8(0), mz = z ? b.m[k - 16] : u8(0), my = y ? b.m[k - 256] : u8(0);
                        u8 material;
                        if (x && c.bit(M.brick_w[u32(z && mw == mz) | u32(y && mw == my) << 1 | u32(guess < 0) << 2], v == mw))
                            material = mw;
                        else if (y && (!x || my != mw) && c.bit(M.brick_y[u32(x != 0) | u32(z && mz == my) << 1], v == my))
                            material = my;
                        else if (z && (!x || mz != mw) && (!y || mz != my) && c.bit(M.brick_z[u32(x != 0) | u32(y != 0) << 1], v == mz))
                            material = mz;
                        else
                            material = M.brick_material.code(c, v);
                        if constexpr (C::reading)
                        {
                            const i32 value = guess + e;
                            if (value < -kFar || value > kFar || (material >= materials && material != VOX_NO_MATERIAL))
                                return false;
                            b.d[k] = i16(value);
                            b.m[k] = material;
                        }
                    }
            below = &b;
            below_row = row;
        }
    }
    return c.good();
}

// ---- the parts of the file ---------------------------------------------------------------------------------------------

void put_text(std::vector<u8>& out, const std::string& s)
{
    const u16 n = u16(std::min<size_t>(s.size(), 1024));
    out.push_back(u8(n));
    out.push_back(u8(n >> 8));
    out.insert(out.end(), s.begin(), s.begin() + n);
}
void put_u32(std::vector<u8>& out, u32 v)
{
    for (u32 i = 0; i < 4; ++i)
        out.push_back(u8(v >> (i * 8)));
}

struct Reader
{
    const u8* p;
    const u8* end;
    bool good = true;
    bool take(void* to, size_t n)
    {
        if (!good || size_t(end - p) < n)
            return good = false;
        std::memcpy(to, p, n);
        p += n;
        return true;
    }
    std::string text()
    {
        u16 n = 0;
        if (!take(&n, 2) || n > 1024 || size_t(end - p) < n)
        {
            good = false;
            return {};
        }
        std::string s(reinterpret_cast<const char*>(p), n);
        p += n;
        return s;
    }
    u32 number()
    {
        u32 v = 0;
        take(&v, 4);
        return v;
    }
};

int save(const Field& f, FileKind kind, vox_sink sink, void* ctx)
{
    struct Work
    {
        Region region;
        Encoder coder;
    };
    std::vector<Work> work;
    for (u32 p = 0; p < f.pages.size(); ++p)
    {
        u64 mask = 0;
        for (i32 i = 0; i < kPage * kPage; ++i)
        {
            const i32 tx = i32(p % u32(f.px)) * kPage + i % kPage, tz = i32(p / u32(f.px)) * kPage + i / kPage;
            if (tx < f.tx && tz < f.tz && (kind == WholeField || f.pages[p]->t[i]->edited))
                mask |= u64(1) << i;
        }
        if (mask)
            work.push_back({{p, 0, mask, 0, 0}, {}});
    }
    const u32 materials = u32(f.palette->entries.size());
    std::atomic<u32> bricks{0};
    std::atomic<bool> good{true};
    parallel(u32(work.size()), [&](u32 i) {
        Work& w = work[i];
        if (!good.load(std::memory_order_relaxed))
            return;
        if (!code_region(w.coder, w.region.mask, f.pages[w.region.page].get()->t, f.ny, materials, bricks))
        {
            good = false;
            return;
        }
        w.coder.finish();
        w.region.size = u32(w.coder.out.size());
        w.region.check = u32(hash_bytes(w.coder.out.data(), w.coder.out.size(), w.region.page));
    });
    if (!good)
    {
        set_error("the voxel terrain holds more cut and built matter than a file takes");
        return 0;
    }
    std::vector<u8> palette;
    for (const Palette::Entry& e : f.palette->entries)
    {
        put_text(palette, e.name);
        put_text(palette, e.texture);
        put_text(palette, e.game_material);
        put_u32(palette, std::bit_cast<u32>(e.tile));
        put_u32(palette, e.under);
        put_u32(palette, e.steep);
        put_u32(palette, e.flags);
    }
    const Header header{kMagic, kVersion, kind, u32(work.size()), f.desc, materials, u32(palette.size()), 0};
    sink(ctx, &header, sizeof(header));
    sink(ctx, palette.data(), palette.size());
    for (const Work& w : work)
        sink(ctx, &w.region, sizeof(w.region));
    for (const Work& w : work)
        sink(ctx, w.coder.out.data(), w.coder.out.size());
    return 1;
}

vox_box box_of(const Field& f, const Field& base, const std::vector<Region>& regions)
{
    i32 x0 = f.nx, x1 = -1, z0 = f.nz, z1 = -1;
    for (const Region& region : regions)
        for (i32 k = 0; k < kPage * kPage; ++k)
            if (region.mask >> k & 1)
            {
                const i32 tx = i32(region.page % u32(f.px)) * kPage + k % kPage, tz = i32(region.page / u32(f.px)) * kPage + k / kPage;
                x0 = std::min(x0, tx * kTile);
                x1 = std::max(x1, tx * kTile + kTile);
                z0 = std::min(z0, tz * kTile);
                z1 = std::max(z1, tz * kTile + kTile);
            }
    if (x1 < 0)
        return {{1.f, 1.f, 1.f}, {0.f, 0.f, 0.f}};
    const vox_desc& d = f.desc;
    vox_box box, was;
    vox_bounds(&f, &box);
    vox_bounds(&base, &was);
    return {{d.origin[0] + float(x0) * d.voxel, std::min(box.lo[1], was.lo[1]), d.origin[2] + float(z0) * d.voxel},
        {d.origin[0] + float(x1) * d.voxel, std::max(box.hi[1], was.hi[1]), d.origin[2] + float(z1) * d.voxel}};
}

// The materials of a tile under another palette's numbers; air beside nothing keeps its mark.
void rename(Tile& t, const u8 (&now)[VOX_MAX_MATERIALS])
{
    const auto turn = [&now](u8& m) {
        if (m < VOX_MAX_MATERIALS)
            m = now[m];
    };
    for (u8& m : t.m)
        turn(m);
    for (Slot& s : t.bricks)
    {
        if (s.kind == Slot::Solid)
            turn(s.material);
        else if (s.kind == Slot::Mixed)
            for (u8& m : s.brick->m)
                turn(m);
    }
}

Ref<Field> load(const Field* base, const void* data, u64 size, vox_box* box)
{
    const auto refuse = [](const char* why) {
        set_error(why);
        return Ref<Field>();
    };
    Reader in{static_cast<const u8*>(data), static_cast<const u8*>(data) + size};
    Header header{};
    if (!data || !in.take(&header, sizeof(header)) || header.magic != kMagic)
        return refuse("this is no voxel terrain file");
    if (header.version > kVersion)
        return refuse("the voxel terrain file is of a newer version");
    if (header.kind != u32(base ? Edits : WholeField))
        return refuse(base ? "the file holds a whole field, not edits" : "the file holds edits of a field, not a field");
    if (u64(in.end - in.p) < u64(header.palette_size) + u64(header.regions) * sizeof(Region) || !header.materials || header.materials > VOX_MAX_MATERIALS)
        return refuse("the voxel terrain file is cut short");
    Reader names{in.p, in.p + header.palette_size};
    std::vector<std::array<std::string, 3>> texts(header.materials);
    std::vector<vox_material> materials(header.materials);
    for (u32 i = 0; i < header.materials; ++i)
    {
        for (std::string& s : texts[i])
            s = names.text();
        vox_material& m = materials[i];
        m = {texts[i][0].c_str(), texts[i][1].c_str(), texts[i][2].c_str(), std::bit_cast<float>(names.number()), 0, 0, 0};
        m.under = names.number();
        m.steep = names.number();
        m.flags = names.number();
        names.good &= std::isfinite(m.tile);
    }
    if (!names.good)
        return refuse("the voxel terrain file's materials do not read");
    in.p += header.palette_size;

    Ref<Field> f;
    if (base)
    {
        if (std::memcmp(&header.desc, &base->desc, sizeof(vox_desc)))
            return refuse("the edits were made over another grid");
        f = Ref<Field>(new Field(*base));
    }
    else
    {
        for (const float v : header.desc.origin)
            if (!std::isfinite(v) || std::abs(v) > 1e5f)
                return refuse("the voxel terrain file's place does not read");
        f = Ref<Field>(vox_create(&header.desc, materials.data(), header.materials, 0.f));
        if (!f)
            return nullptr;
    }
    std::vector<Region> regions(header.regions);
    in.take(regions.data(), regions.size() * sizeof(Region));
    std::vector<const u8*> at(regions.size());
    std::vector<bool> seen(f->pages.size());
    for (size_t i = 0; i < regions.size(); ++i)
    {
        if (regions[i].page >= f->pages.size() || seen[regions[i].page] || u64(in.end - in.p) < regions[i].size)
            return refuse("the voxel terrain file is cut short");
        seen[regions[i].page] = true;
        at[i] = in.p;
        in.p += regions[i].size;
    }
    if (!base && std::find(seen.begin(), seen.end(), false) != seen.end())
        return refuse("the voxel terrain file lacks a part of its field");

    // Even tiles of one height and material are one tile.
    std::mutex lock;
    std::unordered_map<u32, Ref<Tile>> shared;
    std::atomic<u32> bricks{0};
    std::atomic<bool> good{true}, room{true};
    // A base's palette may have changed since: a material is known by its name, else by what it is to the game.
    u8 now[VOX_MAX_MATERIALS];
    bool moved = false;
    for (u32 i = 0; i < header.materials; ++i)
    {
        const auto& own = f->palette->entries;
        auto it = std::find_if(own.begin(), own.end(), [&](const Palette::Entry& e) { return e.name == texts[i][0]; });
        if (it == own.end())
            it = std::find_if(own.begin(), own.end(), [&](const Palette::Entry& e) { return e.game_material == texts[i][2]; });
        now[i] = it == own.end() ? 0 : u8(it - own.begin());
        moved |= now[i] != i;
    }
    const auto read = [&](u32 i) {
        const Region& region = regions[i];
        Ref<Tile> tiles[kPage * kPage];
        Decoder coder(at[i], region.size);
        if (region.check != u32(hash_bytes(at[i], region.size, region.page)) ||
            !code_region(coder, region.mask, tiles, f->ny, header.materials, bricks))
        {
            good = false;
            return;
        }
        Ref<Page> page(new Page(*f->pages[region.page]));
        for (i32 k = 0; k < kPage * kPage; ++k)
        {
            if (!tiles[k])
                continue;
            tiles[k]->edited = base != nullptr;
            if (moved)
                rename(*tiles[k], now);
            tiles[k]->measure();
            if (!base && tiles[k]->bricks.empty() && even(*tiles[k]))
            {
                std::lock_guard guard(lock);
                tiles[k] = shared.try_emplace(u32(tiles[k]->h[0]) << 8 | tiles[k]->m[0], tiles[k]).first->second;
            }
            page->t[k] = std::move(tiles[k]);
        }
        page->measure();
        f->pages[region.page] = std::move(page);
    };
    parallel(u32(regions.size()), [&](u32 i) {
        if (!good.load(std::memory_order_relaxed))
            return;
        // No exception may leave the pool's callback.
        try
        {
            read(i);
        }
        catch (const std::bad_alloc&)
        {
            good = room = false;
        }
    });
    if (!room)
        return refuse("there is no memory for the voxel terrain of the file");
    if (!good)
        return refuse("the voxel terrain file is damaged");
    f->measure();
    if (box && base)
        *box = box_of(*f, *base, regions);
    return f;
}
} // namespace
} // namespace vox

using namespace vox;

int vox_save(const vox_field* field, vox_sink sink, void* ctx) { return save(*field, WholeField, sink, ctx); }
int vox_save_edits(const vox_field* field, vox_sink sink, void* ctx) { return save(*field, Edits, sink, ctx); }
vox_field* vox_load(const void* data, uint64_t size) { return load(nullptr, data, size, nullptr).detach(); }
vox_field* vox_load_edits(const vox_field* base, const void* data, uint64_t size, vox_box* box)
{
    if (!base)
    {
        set_error("edits need the field they were made of");
        return nullptr;
    }
    return load(base, data, size, box).detach();
}
