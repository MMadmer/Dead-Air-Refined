// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The field's storage. A field is a table of pages of 8 x 8 tiles, a tile 16 x 16 columns: the height and the material of
// the topmost surface of each, and - only where the matter is no longer one surface per column - bricks of 16 voxels cubed
// with a density and a material each. All three are immutable and shared by reference: an edit copies what it touches.
#pragma once

#include "xrVoxel.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace vox
{
using i8 = int8_t;
using u8 = uint8_t;
using i16 = int16_t;
using u16 = uint16_t;
using i32 = int32_t;
using u32 = uint32_t;
using i64 = int64_t;
using u64 = uint64_t;

constexpr i32 kUnit = i32(VOX_UNIT);
constexpr i32 kTile = 16;                 // columns along a tile, voxels along a brick
constexpr i32 kPage = 8;                  // tiles along a page
constexpr i32 kRows = i32(VOX_HEIGHT) / kTile;
constexpr i32 kChunk = i32(VOX_CHUNK);
constexpr i32 kFar = 32767;               // the largest density kept
constexpr i32 kTopSolid = 2;              // voxels of the surface layer over the material below it

void set_error(const char* text);

// An intrusive reference to an immutable object.
template <class T>
class Ref
{
public:
    Ref() = default;
    Ref(std::nullptr_t) {}
    explicit Ref(T* adopted) : m_ptr(adopted) {}
    Ref(const Ref& o) : m_ptr(o.m_ptr)
    {
        if (m_ptr)
            m_ptr->refs.fetch_add(1, std::memory_order_relaxed);
    }
    Ref(Ref&& o) noexcept : m_ptr(std::exchange(o.m_ptr, nullptr)) {}
    Ref& operator=(Ref o) noexcept
    {
        std::swap(m_ptr, o.m_ptr);
        return *this;
    }
    ~Ref()
    {
        if (m_ptr && m_ptr->refs.fetch_sub(1, std::memory_order_acq_rel) == 1)
            delete m_ptr;
    }
    static Ref share(const T* p)
    {
        if (p)
            p->refs.fetch_add(1, std::memory_order_relaxed);
        return Ref(const_cast<T*>(p));
    }
    T* get() const { return m_ptr; }
    T* operator->() const { return m_ptr; }
    T& operator*() const { return *m_ptr; }
    explicit operator bool() const { return m_ptr != nullptr; }
    T* detach() { return std::exchange(m_ptr, nullptr); }
    bool unique() const { return m_ptr && m_ptr->refs.load(std::memory_order_acquire) == 1; }
    // The object alone in this reference's hands: itself, or a copy of what others hold too.
    T& own()
    {
        if (!unique())
            *this = Ref(new T(*m_ptr));
        return *m_ptr;
    }

private:
    T* m_ptr = nullptr;
};

struct Counted
{
    mutable std::atomic<u32> refs{1};
    Counted() = default;
    Counted(const Counted&) {}
    Counted& operator=(const Counted&) { return *this; }
};

// The cells of a brick: x fastest, then z, then y.
constexpr u32 brick_at(i32 x, i32 y, i32 z) { return u32((y << 8) | (z << 4) | x); }

struct Brick : Counted
{
    i16 d[kTile * kTile * kTile];
    u8 m[kTile * kTile * kTile];
};

// A brick of a tile: its matter, or all of it solid or air.
struct Slot
{
    u8 row = 0;
    enum Kind : u8
    {
        Mixed,
        Solid,
        Air
    } kind = Mixed;
    u8 material = 0; // of a solid one
    Ref<Brick> brick;
};

struct Tile : Counted
{
    u16 h[kTile * kTile]; // the topmost surface, parts of a voxel over the field's lowest y
    u8 m[kTile * kTile];
    u16 lo = 0, hi = 0;   // of h
    u16 floor = 0;        // the lowest surface, caves too
    bool edited = false;  // not the base's (vox_as_base)
    std::vector<Slot> bricks; // by row, ascending

    const Slot* slot(i32 row) const
    {
        for (const Slot& s : bricks)
            if (s.row == row)
                return &s;
        return nullptr;
    }
    void measure();
};

struct Page : Counted
{
    Ref<Tile> t[kPage * kPage];
    u16 lo = 0, hi = 0, floor = 0;
    bool bricks = false;
    void measure();
};

struct Palette : Counted
{
    struct Entry
    {
        std::string name, texture, game_material;
        float tile;
        u32 under, steep, flags;
    };
    std::vector<Entry> entries;
};
} // namespace vox

struct vox_field : vox::Counted
{
    vox_desc desc{};
    vox::i32 nx = 0, nz = 0, ny = 0; // columns and voxels
    vox::i32 tx = 0, tz = 0;         // tiles
    vox::i32 px = 0, pz = 0;         // pages
    std::vector<vox::Ref<vox::Page>> pages;
    vox::Ref<vox::Palette> palette;
    vox::u16 lo = 0, hi = 0, floor = 0;

    const vox::Page& page(vox::i32 x, vox::i32 z) const { return *pages[size_t(z) * px + x]; }
    const vox::Tile& tile(vox::i32 x, vox::i32 z) const
    {
        return *page(x / vox::kPage, z / vox::kPage).t[(z % vox::kPage) * vox::kPage + x % vox::kPage];
    }
    vox::u16 height(vox::i32 x, vox::i32 z) const // a column, clamped to the field
    {
        x = std::clamp(x, 0, nx - 1);
        z = std::clamp(z, 0, nz - 1);
        return tile(x >> 4, z >> 4).h[((z & 15) << 4) | (x & 15)];
    }
    // The density at a lattice point and the material of the brick it lies in (VOX_NO_MATERIAL outside one).
    vox::i32 density(vox::i32 x, vox::i32 y, vox::i32 z, vox::u8* brick_material = nullptr) const;
    vox::u8 material(vox::i32 x, vox::i32 y, vox::i32 z) const;
    void measure();
};

namespace vox
{
using Field = vox_field;

inline i32 clamp_density(i32 d) { return std::clamp(d, -kFar, kFar); }

// The density of a cell of a tile (x and z in it).
inline i32 density_of(const Tile& t, i32 x, i32 y, i32 z)
{
    if (const Slot* s = t.slot(y >> 4))
        return s->kind == Slot::Mixed ? s->brick->d[brick_at(x, y & 15, z)] : s->kind == Slot::Solid ? -kFar : kFar;
    return clamp_density(y * kUnit - i32(t.h[(z << 4) | x]));
}

// The material `depth` voxels under a surface of `top`.
inline u8 material_under(const Palette& p, u8 top, i32 depth)
{
    u32 m = top;
    for (i32 at = kTopSolid; depth >= at && m < p.entries.size(); at = at * 4)
    {
        const u32 next = p.entries[m].under;
        if (next == m || next >= p.entries.size())
            break;
        m = next;
    }
    return u8(m);
}

// A tile's brick, made from its surface when it has none.
Brick& open_brick(const Palette& p, Tile& tile, i32 row);

// A tile whose columns each hold one surface again needs no bricks; a brick all of one kind no cells.
void simplify(const Field& f, Tile& t);

// The bit patterns of a chunk's solids and what the mesher makes of them (vox_mesh.cpp).
struct Mesh
{
    std::vector<vox_vertex> vertices;
    std::vector<u16> indices;
    vox_box box{{1, 1, 1}, {0, 0, 0}};
    bool empty() const { return indices.empty(); }
};
enum MeshFlags : u32
{
    MeshSky = 1,   // compute the open sky
    MeshPlain = 2, // for collision: one vertex a cell, every vertex with its material, no next level
};
void build_mesh(const Field& f, u32 level, i32 cx, i32 cz, u32 flags, Mesh& out);

float sky_at(const Field& f, const float p[3], const float n[3]); // p in voxels from the origin

// `work(0..count-1)` on as many threads as the machine has.
void parallel_run(u32 count, void (*work)(void* ctx, u32 i), void* ctx);
template <class F>
void parallel(u32 count, F&& work)
{
    parallel_run(count, [](void* ctx, u32 i) { (*static_cast<std::remove_reference_t<F>*>(ctx))(i); }, &work);
}

// splitmix64
inline u64 mix(u64 h)
{
    h ^= h >> 30;
    h *= 0xbf58476d1ce4e5b9ull;
    h ^= h >> 27;
    h *= 0x94d049bb133111ebull;
    return h ^ (h >> 31);
}
inline u64 hash_bytes(const void* data, size_t size, u64 h)
{
    const u8* p = static_cast<const u8*>(data);
    for (; size >= 8; p += 8, size -= 8)
    {
        u64 v;
        std::memcpy(&v, p, 8);
        h = mix(h ^ v) + 0x9E3779B97F4A7C15ull;
    }
    u64 v = 0;
    std::memcpy(&v, p, size);
    return mix(h ^ v ^ (u64(size) << 56));
}
} // namespace vox
