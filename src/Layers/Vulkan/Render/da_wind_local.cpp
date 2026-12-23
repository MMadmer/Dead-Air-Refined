// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// da_wind_local.h. A volume is 128 x 16 x 128 cells round the camera, addressed by the world's own coordinates wrapped,
// so nothing moves when the camera does. It is worked in bricks of 8 x 4 x 8 cells: only those a source reaches, and
// for two seconds after the last one those that still swing; the rest hold zeros and cost nothing. The state is read
// from one copy and written to the other: the older one is what the motion vectors of the frame bend by.
#include "stdafx.h"
#include "da_wind_local.h"
#include "da_veg_internal.h"
#include "xrEngine/env/EnvironmentFrame.h"
#include "xrEngine/env/WindSources.h"

namespace xray::render
{
namespace
{
constexpr u32 kLevels = 2;
constexpr int kBricksXZ = 16, kBricksY = 4; // of a volume
constexpr u32 kSlots = u32(kBricksXZ * kBricksXZ * kBricksY);
constexpr float kBrickXZ[kLevels] = {4.f, 16.f}, kBrickY[kLevels] = {8.f, 16.f};
constexpr u32 kMaxItems = 16384;
constexpr u32 kBricksAt = env::WindField::max_rows * sizeof(env::WindSourceRow);
constexpr u32 kItemsAt = kBricksAt + kLevels * kSlots * 16;
constexpr float kRest = 2.f; // seconds from the last push until a spring is still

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
    gvk::Texture3D* tex[kLevels][2]{};
    gvk::UnorderedAccessView* uav[kLevels][2]{};
    ref_texture named[kLevels][2]; // [level][as this frame has it | a frame back]
    ref_shader shader;
    da_veg::GpuBuffer data;
    u32 cur{}; // the copy the frame writes
    bool failed{};

    u64 holds[2][kLevels][kSlots]{};
    float until[kLevels][kSlots]{};
    bool dirty{}; // a copy holds something
    Fvector4 place[2]{}; // now, a frame back
    u32 frame{u32(-1)};
    bool planned{}; // not run yet

    // The frame's plan as the shader reads it.
    xr_vector<u32> pairs; // slot of both levels << 16 | row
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
        for (auto& level : copy)
            std::fill(std::begin(level), std::end(level), kAnything);
    v.dirty = v.planned = false;
    v.place[0].set(0.f, 0.f, 0.f, 0.f);
}

bool allocate(WindVolumes& v)
{
    if (v.data.buf || v.failed)
        return !v.failed;
    static constexpr pcstr names[kLevels][2] = {
        {"$user$wind_local0", "$user$wind_local0_prev"}, {"$user$wind_local1", "$user$wind_local1_prev"}};
    gvk::Texture3DDesc desc{};
    desc.Width = desc.Depth = kBricksXZ * 8;
    desc.Height = kBricksY * 4;
    desc.MipLevels = 1;
    desc.Format = gvk::FORMAT_R16G16B16A16_FLOAT;
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE | gvk::BIND_UNORDERED_ACCESS;
    bool made = v.shader && v.shader->E[0] && da_veg::make_buffer(v.data, kItemsAt + kMaxItems * 4, nullptr);
    for (u32 level = 0; level < kLevels; ++level)
        for (u32 copy = 0; copy < 2; ++copy)
        {
            made = made && SUCCEEDED(HW.pDevice->CreateTexture3D(&desc, nullptr, &v.tex[level][copy])) &&
                SUCCEEDED(HW.pDevice->CreateUnorderedAccessView(v.tex[level][copy], nullptr, &v.uav[level][copy]));
            v.named[level][copy] = RImplementation.Resources->_CreateTexture(names[level][copy]);
        }
    if (!made)
    {
        Msg("! [wind] no room for the plants' volumes: the local sources do not bend them");
        da_wind_local_destroy();
        v.failed = true;
        return false;
    }
    forget(v);
    return true;
}

// The bricks of the volumes' window (its first one: `origin`) a source pushes this frame.
template <typename Fn>
void bricks_of(const env::WindSourceRow& row, const BrickPlace (&origin)[kLevels], const Fn& fn)
{
    const float bound = row.Bound();
    const bool blast = row.shape == float(env::WindSource::Shape::blast);
    for (u32 level = 0; level < kLevels; ++level)
    {
        const float sx = kBrickXZ[level], sy = kBrickY[level];
        const BrickPlace& o = origin[level];
        const auto range = [bound](float at, float size, int first, int count)
        {
            return std::pair{std::max(iFloor((at - bound) / size), first), std::min(iFloor((at + bound) / size), first + count - 1)};
        };
        const auto [x0, x1] = range(row.pos.x, sx, o.x, kBricksXZ);
        const auto [y0, y1] = range(row.pos.y, sy, o.y, kBricksY);
        const auto [z0, z1] = range(row.pos.z, sx, o.z, kBricksXZ);
        for (int z = z0; z <= z1; ++z)
            for (int y = y0; y <= y1; ++y)
                for (int x = x0; x <= x1; ++x)
                {
                    const Fvector lo{float(x) * sx, float(y) * sy, float(z) * sx};
                    float nearest = 0.f, farthest = 0.f;
                    for (const auto [at, from, size] : {std::tuple{row.pos.x, lo.x, sx}, std::tuple{row.pos.y, lo.y, sy},
                             std::tuple{row.pos.z, lo.z, sx}})
                    {
                        nearest += _sqr(std::max({from - at, at - from - size, 0.f}));
                        farthest += _sqr(std::max(_abs(from - at), _abs(from + size - at)));
                    }
                    if (nearest >= _sqr(bound))
                        continue;
                    // (A front's push is over two of its widths away from it.)
                    if (blast && (_sqrt(nearest) > row.to + 2.5f * row.size || _sqrt(farthest) < row.from - 2.5f * row.size))
                        continue;
                    fn(level, BrickPlace{x, y, z});
                }
    }
}

u32 slot_of(const BrickPlace& b)
{
    return u32((((b.z & (kBricksXZ - 1)) * kBricksY) + (b.y & (kBricksY - 1))) * kBricksXZ + (b.x & (kBricksXZ - 1)));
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
    v.place[0].w = 0.f;

    const xr_vector<env::WindSourceRow>& rows = env::frame().wind.sources.rows;
    if ((rows.empty() && !v.dirty) || !allocate(v))
        return;

    v.cur ^= 1;
    for (u32 level = 0; level < kLevels; ++level)
        for (u32 back = 0; back < 2; ++back)
            v.named[level][back]->surface_set(v.tex[level][v.cur ^ back]);

    const Fvector& eye = Device.vCameraPosition;
    BrickPlace origin[kLevels];
    for (u32 level = 0; level < kLevels; ++level)
        origin[level] = {iFloor(eye.x / kBrickXZ[level] + 0.5f) - kBricksXZ / 2, iFloor(eye.y / kBrickY[level] + 0.5f) - kBricksY / 2,
            iFloor(eye.z / kBrickXZ[level] + 0.5f) - kBricksXZ / 2};

    // Who pushes what: the nearest sources first, so past the lists' room the farthest go.
    v.rows = u32(rows.size());
    v.pairs.clear();
    for (u32 i = 0; i < v.rows; ++i)
        bricks_of(rows[i], origin, [&](u32 level, const BrickPlace& b)
        {
            if (v.pairs.size() < kMaxItems)
                v.pairs.push_back((level * kSlots + slot_of(b)) << 16 | i);
        });
    std::sort(v.pairs.begin(), v.pairs.end());
    v.items.resize(v.pairs.size());
    std::transform(v.pairs.begin(), v.pairs.end(), v.items.begin(), [](u32 pair) { return pair & 0xFFFFu; });

    v.bricks.clear();
    v.dirty = false;
    const float now = Device.fTimeGlobal;
    u32 first = 0;
    bool any = false;
    for (u32 level = 0; level < kLevels; ++level)
        for (u32 slot = 0; slot < kSlots; ++slot)
        {
            const BrickPlace& o = origin[level];
            const int sx = int(slot) % kBricksXZ, sy = int(slot) / kBricksXZ % kBricksY, sz = int(slot) / (kBricksXZ * kBricksY);
            const BrickPlace b{o.x + ((sx - o.x) & (kBricksXZ - 1)), o.y + ((sy - o.y) & (kBricksY - 1)),
                o.z + ((sz - o.z) & (kBricksXZ - 1))};
            const u64 key = b.key();
            u32 last = first;
            while (last < v.pairs.size() && v.pairs[last] >> 16 == level * kSlots + slot)
                ++last;
            const u32 pushed = last - first;

            u64& holds = v.holds[v.cur][level][slot];
            const u64 was = v.holds[v.cur ^ 1][level][slot];
            if (pushed)
                v.until[level][slot] = now + kRest;
            const bool moves = pushed || (was == key && now < v.until[level][slot]);
            if (moves || holds != kZeros)
            {
                const u32 fresh = was != key && was != kZeros ? 1u << 17 : 0u;
                v.bricks.insert(v.bricks.end(), {u32(u16(b.x)) | (u32(u16(b.z)) << 16),
                    u32(u16(b.y)) | (level << 16) | fresh | (moves ? 0u : 1u << 18), first, pushed});
                holds = moves ? key : kZeros;
            }
            any |= moves;
            v.dirty |= is_brick(holds) || is_brick(was);
            first = last;
        }
    v.planned = !v.bricks.empty();
    v.place[0].set(eye.x, eye.y, eye.z, any ? 1.f : 0.f);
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

    // The damped spring over the step: nine radians a second, dying by e every 0.29 s.
    constexpr float omega = 9.f, decay = 3.5f;
    const float dt = std::max(Device.fTimeDelta, 0.f);
    const float e = expf(-decay * dt), c = _cos(omega * dt), s = _sin(omega * dt);

    SPass& S = *v.shader->E[0]->passes[0];
    cmd.set_States(S.state);
    cmd.set_CS(S.cs);
    cmd.set_Constants(S.constants);
    cmd.set_c("da_wl_spring", e * (c + decay / omega * s), e * s / omega, -e * s * (omega * omega + decay * decay) / omega,
        e * (c - decay / omega * s));
    cmd.set_c("da_wl_layout", float(kBricksAt), float(kItemsAt), dt > 1e-5f ? 1.f / dt : 0.f, 0.f);
    cmd.SRVSManager.SetCSResource(0, v.data.srv);
    for (u32 level = 0; level < kLevels; ++level)
        cmd.SRVSManager.SetCSResource(1 + level, v.named[level][1]->get_SRView());
    gvk::UnorderedAccessView* uavs[kLevels]{v.uav[0][v.cur], v.uav[1][v.cur]};
    gvk::UnorderedAccessView* none[kLevels]{};
    const UINT initial[kLevels]{~0u, ~0u};
    ctx->CSSetUnorderedAccessViews(0, kLevels, uavs, initial);
    cmd.Compute(u32(v.bricks.size() / 4), 1, 1);
    ctx->CSSetUnorderedAccessViews(0, kLevels, none, initial);
    for (u32 slot = 0; slot < 1 + kLevels; ++slot)
        cmd.SRVSManager.SetCSResource(slot, nullptr);
    cmd.SRVSManager.Apply(cmd.context_id);
    cmd.clear_CS_resources();
}

void da_wind_local_destroy()
{
    WindVolumes& v = g_volumes;
    for (u32 level = 0; level < kLevels; ++level)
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
    v.place[1] = v.place[0];
    v.dirty = v.planned = v.failed = false;
}

Fvector4 da_wind_local_place(bool prev) { return g_volumes.place[prev]; }

bool da_wind_local_reaches(const Fvector& pos, float radius, bool prev)
{
    const WindVolumes& v = g_volumes;
    if (v.place[prev].w < 0.5f)
        return false;
    // The coarse volume's bricks: whatever pushes the fine one pushes it too.
    const auto& holds = v.holds[v.cur ^ u32(prev)][1];
    const auto first = [radius](float at, float size) { return iFloor((at - radius) / size); };
    const auto last = [radius](float at, float size) { return iFloor((at + radius) / size); };
    for (int z = first(pos.z, kBrickXZ[1]); z <= last(pos.z, kBrickXZ[1]); ++z)
        for (int y = first(pos.y, kBrickY[1]); y <= last(pos.y, kBrickY[1]); ++y)
            for (int x = first(pos.x, kBrickXZ[1]); x <= last(pos.x, kBrickXZ[1]); ++x)
            {
                const BrickPlace b{x, y, z};
                if (holds[slot_of(b)] == b.key())
                    return true;
            }
    return false;
}
} // namespace xray::render
