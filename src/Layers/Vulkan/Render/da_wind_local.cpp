// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// da_wind_local.h. A volume is 128 x 128 cells round the camera and 16 or 32 high, addressed by the world's own
// coordinates wrapped, so nothing moves when the camera does. It is worked in bricks of 8 x 4 x 8 cells: only those a
// source reaches, and of the plants' for two seconds after the last one those that still swing; the rest hold zeros and
// cost nothing. The plants' state is read from one copy and written to the other: the older one is what the motion
// vectors of the frame bend by. The air has no state and one copy.
#include "stdafx.h"
#include "da_wind_local.h"
#include "da_veg_internal.h"
#include "xrEngine/env/EnvironmentFrame.h"
#include "xrEngine/env/WindSources.h"

namespace xray::render
{
namespace
{
// (The numbers of the volumes in da_wind_local.cs.)
enum : u32
{
    volNear, // the plants' springs, cells of half a metre
    volFar, // and of two metres
    volAir, // what flies in the air
    volCount
};
constexpr u32 kSprings = volAir;
constexpr int kBricksXZ = 16; // of a volume
struct VolumeShape
{
    float brick, brick_y; // a brick's sides, m
    int bricks_y; // of the volume
    u32 first; // its first slot
};
constexpr VolumeShape kVolume[volCount] = {{4.f, 8.f, 4, 0}, {16.f, 16.f, 4, 1024}, {8.f, 8.f, 8, 2048}};
constexpr u32 kSlots = kVolume[volAir].first + u32(kBricksXZ * kBricksXZ * kVolume[volAir].bricks_y);
constexpr u32 kMaxItems = 32768;
constexpr u32 kBricksAt = env::WindField::max_rows * sizeof(env::WindSourceRow);
constexpr u32 kItemsAt = kBricksAt + kSlots * 16;

struct PlantSwing
{
    float frequency, damping, rest;

    void Read(const Tuning::Section& in)
    {
        in(frequency, "frequency", 0.01f);
        in(damping, "damping", 0.f);
        in(rest, "rest", 0.f);
    }
};
const Tuning::Table<PlantSwing> g_plant_swing{"engine_plants_swing"};

// A brick of the world as a slot's content; besides it a slot holds zeros or, in a volume nobody has cleared, anything.
constexpr u64 kZeros = 0, kAnything = 1;
struct BrickPlace
{
    int x, y, z;
    u64 key() const { return (u64(1) << 63) | u64(u16(x)) | (u64(u16(y)) << 16) | (u64(u16(z)) << 32); }
};
bool is_brick(u64 content) { return content >> 63; }

struct WindVolumes
{
    gvk::Texture3D* tex[volCount][2]{};
    gvk::UnorderedAccessView* uav[volCount][2]{};
    ref_texture named[volCount][2]; // [volume][as this frame has it | a frame back]; of the air the first alone
    ref_shader shader;
    da_veg::GpuBuffer data;
    u32 cur{}; // the copy of the springs the frame writes
    bool failed{};

    u64 holds[2][kSlots]{};
    float until[kSlots]{}; // the springs swing
    bool dirty{}; // a copy holds something
    Fvector4 place[2]{}; // of the springs: now, a frame back
    Fvector4 air{};
    u32 frame{u32(-1)};
    bool planned{}; // not run yet

    // The frame's plan as the shader reads it.
    xr_vector<u32> pairs; // slot << 16 | row, as they are found
    u32 first[kSlots + 1]{}; // of a slot's items
    xr_vector<u32> bricks; // four words each
    xr_vector<u32> items;
    u32 rows{};
};
WindVolumes g_volumes;

class CBlender_da_wind_local : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: the plants under the local wind"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override
    {
        IBlender::Compile(C);
        if (C.iElement > 0)
            return;
        C.r_ComputePass("da_wind_local");
        C.r_End();
    }
};

void forget(WindVolumes& v)
{
    for (auto& copy : v.holds)
        std::fill(std::begin(copy), std::end(copy), kAnything);
    v.dirty = v.planned = false;
    v.place[0].set(0.f, 0.f, 0.f, 0.f);
    v.air = v.place[0];
}

bool allocate(WindVolumes& v)
{
    if (v.data.buf || v.failed)
        return !v.failed;
    static constexpr pcstr names[volCount][2] = {{"$user$wind_local0", "$user$wind_local0_prev"},
        {"$user$wind_local1", "$user$wind_local1_prev"}, {"$user$wind_air", nullptr}};
    gvk::Texture3DDesc desc{};
    desc.Width = desc.Depth = kBricksXZ * 8;
    desc.MipLevels = 1;
    desc.Format = gvk::FORMAT_R16G16B16A16_FLOAT;
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE | gvk::BIND_UNORDERED_ACCESS;
    bool made = v.shader && v.shader->E[0] && da_veg::make_buffer(v.data, kItemsAt + kMaxItems * 4, nullptr);
    for (u32 level = 0; level < volCount; ++level)
        for (u32 copy = 0; copy < 2 && names[level][copy]; ++copy)
        {
            desc.Height = u32(kVolume[level].bricks_y) * 4;
            made = made && gvk::Succeeded(HW.pDevice->CreateTexture3D(&desc, nullptr, &v.tex[level][copy])) &&
                gvk::Succeeded(HW.pDevice->CreateUnorderedAccessView(v.tex[level][copy], nullptr, &v.uav[level][copy]));
            v.named[level][copy] = RImplementation.Resources->_CreateTexture(names[level][copy]);
        }
    if (!made)
    {
        Msg("! [wind] no room for the volumes: the local sources move neither the plants nor what is in the air");
        da_wind_local_destroy();
        v.failed = true;
        return false;
    }
    v.named[volAir][0]->surface_set(v.tex[volAir][0]);
    forget(v);
    return true;
}

u32 slot_of(u32 level, const BrickPlace& b)
{
    const VolumeShape& volume = kVolume[level];
    return volume.first +
        u32((((b.z & (kBricksXZ - 1)) * volume.bricks_y) + (b.y & (volume.bricks_y - 1))) * kBricksXZ + (b.x & (kBricksXZ - 1)));
}

// The bricks of a window a sphere may touch, along one axis: the squares of the least and of the most way into each.
struct BrickSpan
{
    float from, size; // of the first brick, from the sphere's middle
    int first, count;
    float nearest[kBricksXZ], farthest[kBricksXZ];

    BrickSpan(float middle, float bound, float brick, int window, int bricks)
        : size(brick), first(std::max(iFloor((middle - bound) / brick), window)),
          count(std::min(iFloor((middle + bound) / brick), window + bricks - 1) - first + 1)
    {
        from = float(first) * brick - middle;
    }
    void Measure()
    {
        for (int i = 0; i < count; ++i)
        {
            const float lo = from + float(i) * size, hi = lo + size;
            nearest[i] = _sqr(std::max(std::max(lo, -hi), 0.f));
            farthest[i] = _sqr(std::max(-lo, hi));
        }
    }
};

// Calls fn(slot) for the bricks of the volumes' windows (the first brick of each: `origin`) a source pushes this frame.
template <typename Fn>
void bricks_of(const env::WindSourceRow& row, const BrickPlace (&origin)[volCount], const Fn& fn)
{
    const bool blast = row.shape == float(env::WindSource::Shape::blast);
    // (A front's push on a spring is over two of its widths away from it; the air swings on behind it.)
    const float margin = 2.5f * row.size;
    const float bound = blast ? std::min(row.Bound(), row.to + margin) : row.Bound();
    for (u32 level = 0; level < volCount; ++level)
    {
        const VolumeShape& volume = kVolume[level];
        const BrickPlace& o = origin[level];
        const float passed = blast && level != volAir ? _sqr(std::max(row.from - margin, 0.f)) : 0.f;
        BrickSpan x(row.pos.x, bound, volume.brick, o.x, kBricksXZ);
        BrickSpan y(row.pos.y, bound, volume.brick_y, o.y, volume.bricks_y);
        BrickSpan z(row.pos.z, bound, volume.brick, o.z, kBricksXZ);
        if (x.count <= 0 || y.count <= 0 || z.count <= 0)
            continue;
        for (BrickSpan* span : {&x, &y, &z})
            span->Measure();
        for (int k = 0; k < z.count; ++k)
            for (int j = 0; j < y.count; ++j)
            {
                const float nearest = z.nearest[k] + y.nearest[j], farthest = z.farthest[k] + y.farthest[j];
                for (int i = 0; i < x.count; ++i)
                    if (nearest + x.nearest[i] < _sqr(bound) && farthest + x.farthest[i] >= passed)
                        fn(slot_of(level, {x.first + i, y.first + j, z.first + k}));
            }
    }
}
} // namespace

void da_wind_local_level_load()
{
    static CBlender_da_wind_local blender;
    g_volumes.shader.create(&blender, "r2" DELIMITER "da_wind_local");
}

void da_wind_local_begin()
{
    WindVolumes& v = g_volumes;
    if (v.frame == Device.dwFrame)
        return;
    // A frame nobody drew leaves the copies out of step with what is kept about them.
    if (v.frame + 1 != Device.dwFrame || v.planned)
        forget(v);
    v.frame = Device.dwFrame;
    v.place[1] = v.place[0];
    v.place[0].w = v.air.w = 0.f;

    const xr_vector<env::WindSourceRow>& rows = env::frame().wind.sources.rows;
    if ((rows.empty() && !v.dirty) || !allocate(v))
        return;

    v.cur ^= 1;
    for (u32 level = 0; level < kSprings; ++level)
        for (u32 back = 0; back < 2; ++back)
            v.named[level][back]->surface_set(v.tex[level][v.cur ^ back]);

    const Fvector& eye = Device.vCameraPosition;
    BrickPlace origin[volCount];
    for (u32 level = 0; level < volCount; ++level)
    {
        const VolumeShape& volume = kVolume[level];
        origin[level] = {iFloor(eye.x / volume.brick + 0.5f) - kBricksXZ / 2,
            iFloor(eye.y / volume.brick_y + 0.5f) - volume.bricks_y / 2, iFloor(eye.z / volume.brick + 0.5f) - kBricksXZ / 2};
    }

    // Who pushes what: the nearest sources first, so past the lists' room the farthest go.
    v.rows = u32(rows.size());
    v.pairs.clear();
    std::fill(std::begin(v.first), std::end(v.first), 0u);
    for (u32 i = 0; i < v.rows; ++i)
        bricks_of(rows[i], origin, [&](u32 slot)
        {
            if (v.pairs.size() == kMaxItems)
                return;
            ++v.first[slot];
            v.pairs.push_back(slot << 16 | i);
        });
    // Dealt out from the last, so that a slot's sources keep their order.
    u32 total = 0;
    for (u32& first : v.first)
    {
        total += first;
        first = total;
    }
    v.items.resize(v.pairs.size());
    for (size_t i = v.pairs.size(); i--;)
        v.items[--v.first[v.pairs[i] >> 16]] = v.pairs[i] & 0xFFFFu;

    v.bricks.clear();
    v.dirty = false;
    const float now = Device.fTimeGlobal;
    bool any[volCount]{};
    for (u32 level = 0; level < volCount; ++level)
    {
        const VolumeShape& volume = kVolume[level];
        const int layers = volume.bricks_y;
        const BrickPlace& o = origin[level];
        for (int cell = 0; cell < kBricksXZ * kBricksXZ * layers; ++cell)
        {
            const u32 slot = volume.first + u32(cell);
            const int sx = cell % kBricksXZ, sy = cell / kBricksXZ % layers, sz = cell / (kBricksXZ * layers);
            const BrickPlace b{o.x + ((sx - o.x) & (kBricksXZ - 1)), o.y + ((sy - o.y) & (layers - 1)),
                o.z + ((sz - o.z) & (kBricksXZ - 1))};
            const u64 key = b.key();
            const u32 first = v.first[slot], pushed = v.first[slot + 1] - first;

            const bool spring = level < kSprings;
            u64& holds = v.holds[spring ? v.cur : 0][slot];
            const u64 was = spring ? v.holds[v.cur ^ 1][slot] : kZeros;
            if (pushed)
                v.until[slot] = now + g_plant_swing->rest;
            const bool moves = pushed || (spring && was == key && now < v.until[slot]);
            if (moves || holds != kZeros)
            {
                const u32 fresh = was != key && was != kZeros ? 1u << 18 : 0u;
                v.bricks.insert(v.bricks.end(), {u32(u16(b.x)) | (u32(u16(b.z)) << 16),
                    u32(u16(b.y)) | (level << 16) | fresh | (moves ? 0u : 1u << 19), first, pushed});
                holds = moves ? key : kZeros;
            }
            any[level] |= moves;
            v.dirty |= is_brick(holds) || is_brick(was);
        }
    }
    v.planned = !v.bricks.empty();
    v.place[0].set(eye.x, eye.y, eye.z, any[volNear] || any[volFar] ? 1.f : 0.f);
    v.air.set(eye.x, eye.y, eye.z, any[volAir] ? 1.f : 0.f);
}

void da_wind_local_run(CBackend& cmd)
{
    WindVolumes& v = g_volumes;
    if (!v.planned)
        return;
    v.planned = false;
    gvk::Context* ctx = HW.get_context(cmd.context_id);
    const auto upload = [&](u32 at, const void* data, size_t bytes)
    {
        if (!bytes)
            return;
        const gvk::Box box{at, 0, 0, at + u32(bytes), 1, 1};
        ctx->UpdateSubresource(v.data.buf, 0, &box, data, 0, 0);
    };
    upload(0, env::frame().wind.sources.rows.data(), v.rows * sizeof(env::WindSourceRow));
    upload(kBricksAt, v.bricks.data(), v.bricks.size() * 4);
    upload(kItemsAt, v.items.data(), v.items.size() * 4);

    // The damped spring over the step.
    const float omega = g_plant_swing->frequency, decay = g_plant_swing->damping;
    const float dt = std::max(Device.fTimeDelta, 0.f);
    const float e = expf(-decay * dt), c = _cos(omega * dt), s = _sin(omega * dt);

    cmd.set_Shader(v.shader);
    cmd.set_c("da_wl_spring", e * (c + decay / omega * s), e * s / omega, -e * s * (omega * omega + decay * decay) / omega,
        e * (c - decay / omega * s));
    cmd.set_c("da_wl_layout", float(kBricksAt), float(kItemsAt), dt > 1e-5f ? 1.f / dt : 0.f, 0.f);
    cmd.set_Resource(gvk::Stage::CS, 0, v.data.srv);
    for (u32 level = 0; level < kSprings; ++level)
        cmd.set_Resource(gvk::Stage::CS, 1 + level, v.named[level][1]->get_SRView());
    gvk::UnorderedAccessView* uavs[volCount]{v.uav[volNear][v.cur], v.uav[volFar][v.cur], v.uav[volAir][0]};
    gvk::UnorderedAccessView* none[volCount]{};
    const u32 initial[volCount]{~0u, ~0u, ~0u};
    ctx->CSSetUnorderedAccessViews(0, volCount, uavs, initial);
    cmd.Compute(u32(v.bricks.size() / 4), 1, 1);
    ctx->CSSetUnorderedAccessViews(0, volCount, none, initial);
}

void da_wind_local_destroy()
{
    WindVolumes& v = g_volumes;
    for (u32 level = 0; level < volCount; ++level)
        for (u32 copy = 0; copy < 2; ++copy)
        {
            if (v.named[level][copy])
                v.named[level][copy]->surface_set(nullptr);
            v.named[level][copy] = nullptr;
            _RELEASE(v.uav[level][copy]);
            _RELEASE(v.tex[level][copy]);
        }
    v.shader.destroy();
    v.data.release();
    v.place[0].set(0.f, 0.f, 0.f, 0.f);
    v.place[1] = v.air = v.place[0];
    v.dirty = v.planned = v.failed = false;
}

Fvector4 da_wind_local_place(bool prev) { return g_volumes.place[prev]; }
Fvector4 da_wind_air_place() { return g_volumes.air; }
gvk::ShaderResourceView* da_wind_air_view() { return g_volumes.named[volAir][0] ? g_volumes.named[volAir][0]->get_SRView() : nullptr; }

bool da_wind_local_reaches(const Fvector& pos, float radius, bool prev)
{
    const WindVolumes& v = g_volumes;
    if (v.place[prev].w < 0.5f)
        return false;
    // The coarse volume's bricks: whatever pushes the fine one pushes it too.
    const auto& holds = v.holds[v.cur ^ u32(prev)];
    const float side = kVolume[volFar].brick, side_y = kVolume[volFar].brick_y;
    const auto first = [radius](float at, float size) { return iFloor((at - radius) / size); };
    const auto last = [radius](float at, float size) { return iFloor((at + radius) / size); };
    for (int z = first(pos.z, side); z <= last(pos.z, side); ++z)
        for (int y = first(pos.y, side_y); y <= last(pos.y, side_y); ++y)
            for (int x = first(pos.x, side); x <= last(pos.x, side); ++x)
            {
                const BrickPlace b{x, y, z};
                if (holds[slot_of(volFar, b)] == b.key())
                    return true;
            }
    return false;
}
} // namespace xray::render
