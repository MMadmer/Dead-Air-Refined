// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// da_prints.h. Two toroidal maps in the snow's encoding (r3\da_snow_trail.h; the high half falls from 0xFFFF at level ground
// to 0 at k_cap under it, the low half is 0 where something pressed): L0 of 2.3 cm round the camera and L1 of 19 cm, which
// keeps what L0 leaves behind, and what is far. The terrain reads $user$da_prints: height, slopes, hollow.
//
// A frame, for the tiles of 1.5 m that have something to do and no others:
//   1. the windows move by whole tiles; L0 takes from L1 what it enters;
//   2. wet ground closes over the prints of a tile once two seconds of it have passed, and before the tile is seen or
//      pressed again; a tile whose prints are gone is cleared;
//   3. the new prints are stamped, near ones into L0 and far ones into L1;
//   4. the tiles that changed are pooled into L1 and drawn into the texture of the terrain.

#include "stdafx.h"

#include "da_prints.h"
#include "da_prints_land.h"
#include "da_snow_gpu.h"

#include "xrEngine/IGame_Level.h"
#include "xrEngine/env/EnvironmentFrame.h"
#include "xrEngine/env/GroundPrints.h"

namespace xray::render
{
namespace prints
{
namespace
{
using da_snow_gpu::Buffer;
using da_snow_gpu::Compute;
using da_snow_gpu::Rect;
using da_snow_gpu::Texture;
using env::ground::Print;
namespace trails = da_snow_gpu::trails;
using trails::k_pool;
using trails::k_tile;
using trails::Map;

constexpr pcstr k_name = "$user$da_prints";
constexpr pcstr k_name_l0 = "$user$da_prints_l0";
constexpr pcstr k_name_l1 = "$user$da_prints_l1";

// configs\engine\tracks.ltx
struct Drawn
{
    float texel, reach_radii, reach_more, fade;
    u32 steps_a_frame, kept;
    std::array<float, trails::k_presets> parallax;

    void Read(const Tuning::Section& in)
    {
        in(texel, "texel", 0.005f, 0.05f);
        in(reach_radii, "reach_radii");
        in(reach_more, "reach_more");
        in(fade, "fade", 0.001f, 1.f);
        in(steps_a_frame, "steps_a_frame", 1, 4096);
        in(kept, "kept");
        in(parallax, "parallax");
    }

    [[nodiscard]] float coarse_texel() const { return texel * float(k_pool); }
    [[nodiscard]] float tile_side() const { return texel * float(k_tile); }
    // (What is narrower is spread to this in L1, and as much shallower.)
    [[nodiscard]] float far_radius() const { return trails::g_maps->far_least_radius * coarse_texel(); }
};
const Tuning::Table<Drawn> g_drawn{"engine_tracks_ground_maps"};

// What da_prints_ooze.cs reads of a tile.
struct Closing
{
    u32 tile;
    float left, run;
    u32 unused;
};

struct State
{
    Map l0, l1;
    Texture product;
    Compute clear, scroll, stamp, ooze, pool, composite;
    Buffer stamp_buffer, closing_buffer, tile_buffer;
    Land land;

    // This frame's: the prints that leave something, two words each, the near ones first, and the tiles they press.
    struct Mark
    {
        u32 tile;
        float depth;
    };
    xr_vector<Fvector4> near_prints, far_prints;
    xr_vector<Mark> near_marks, far_marks;
    xr_vector<Land::Due> dues;
    xr_vector<Closing> closings;
    xr_vector<u32> tiles, changed;

    Fvector4 xf{0.f, 0.f, 0.f, 0.f}, look{k_cap, k_slope_cap, 0.f, 0.f};
    u32 preset{trails::k_presets - 1}, preset_wanted{trails::k_presets - 1};
    u32 publish_frame{u32(-1)};
    u32 used_ms{};
    bool live{}, on{};
    bool shaders_tried{}, shaders_ok{};
};
State g;

bool ensure_shaders()
{
    if (g.shaders_tried)
        return g.shaders_ok;
    g.shaders_tried = true;
    g.shaders_ok = g.clear.create("da_snow_clear", {}) && g.scroll.create("da_snow_scroll", {{"s_da_sn_l1", k_name_l1}}) &&
        g.stamp.create("da_prints_stamp", {}) && g.ooze.create("da_prints_ooze", {}) &&
        g.pool.create("da_prints_pool", {{"s_da_pr_l0", k_name_l0}}) &&
        g.composite.create("da_prints_composite", {{"s_da_pr_l0", k_name_l0}});
    if (!g.shaders_ok)
        Msg("! [prints] the shaders of the prints are missing from the content: soft ground keeps none");
    return g.shaders_ok;
}

void placeholders()
{
    g.product.placeholder(k_name, gvk::FORMAT_R8G8B8A8_SNORM);
    g.l0.tex.placeholder(k_name_l0, gvk::FORMAT_R32_UINT);
    g.l1.tex.placeholder(k_name_l1, gvk::FORMAT_R32_UINT);
}

void blank()
{
    g.land.clear();
    g.l0.valid = g.l1.valid = false;
}

void switch_off()
{
    g.on = false;
    g.xf.set(0.f, 0.f, 0.f, 0.f);
}

void release_maps()
{
    if (g.live)
        placeholders();
    g.live = false;
    blank();
    switch_off();
}

bool create_maps()
{
    const u32 l0 = trails::g_maps->near_map[g.preset], l1 = trails::g_maps->far_map[g.preset];
    g.live = true;
    if (g.l0.tex.create(k_name_l0, l0, l0, gvk::FORMAT_R32_UINT, true) &&
        g.l1.tex.create(k_name_l1, l1, l1, gvk::FORMAT_R32_UINT, true) &&
        g.product.create(k_name, l0, l0, gvk::FORMAT_R8G8B8A8_SNORM, true))
        return true;
    Msg("! [prints] the maps (%u / %u) could not be created", l0, l1);
    release_maps();
    return false;
}

int tile_x(u32 tile) { return int(tile & 0xFFFFu) - 32768; }
int tile_z(u32 tile) { return int(tile >> 16) - 32768; }

// Whether a tile lies in the window that starts at a texel; `side` is the texels of the map to a tile.
bool window_holds(int first_x, int first_z, u32 n, int side, u32 tile)
{
    const int x = tile_x(tile) * side - first_x, z = tile_z(tile) * side - first_z;
    return x >= 0 && z >= 0 && x < int(n) && z < int(n);
}

// The prints that fall into this frame's windows, as the shader takes them.
void gather(float thaw)
{
    g.near_prints.clear();
    g.far_prints.clear();
    g.near_marks.clear();
    g.far_marks.clear();
    const Drawn& drawn = *g_drawn;
    const float tile_side = drawn.tile_side();
    const auto meets = [](const Map& map, const Fvector2& lo, const Fvector2& hi) {
        const float x = float(map.next_x) * map.texel, z = float(map.next_z) * map.texel, side = float(map.n) * map.texel;
        return hi.x >= x && hi.y >= z && lo.x < x + side && lo.y < z + side;
    };
    for (const Print& print : env::ground::prints())
    {
        const float soak = da_rain_in_ground({print.from.x, 0.f, print.from.y}).soak;
        const float depth = std::min(print.depth(soak, thaw), k_cap);
        if (depth < g_ground->seen_depth || print.radius <= 0.f)
            continue;
        const auto bounds = [&](float radius, Fvector2& lo, Fvector2& hi) {
            const float reach = drawn.reach_radii * radius + drawn.reach_more;
            lo.set(std::min(print.from.x, print.to.x) - reach, std::min(print.from.y, print.to.y) - reach);
            hi.set(std::max(print.from.x, print.to.x) + reach, std::max(print.from.y, print.to.y) + reach);
        };
        Fvector2 lo, hi;
        bounds(print.radius, lo, hi);
        const bool is_near = meets(g.l0, lo, hi);
        const Map& map = is_near ? g.l0 : g.l1;
        if (!is_near)
        {
            bounds(std::max(print.radius, drawn.far_radius()), lo, hi);
            if (!meets(g.l1, lo, hi))
                continue;
        }
        xr_vector<Fvector4>& words = is_near ? g.near_prints : g.far_prints;
        words.push_back({print.from.x, print.from.y, print.to.x, print.to.y});
        words.push_back({print.radius, depth, print.wall(soak), float(print.form)});

        xr_vector<State::Mark>& marks = is_near ? g.near_marks : g.far_marks;
        const int side = is_near ? k_tile : k_tile / k_pool;
        for (int z = int(std::floor(lo.y / tile_side)); z <= int(std::floor(hi.y / tile_side)); ++z)
        {
            for (int x = int(std::floor(lo.x / tile_side)); x <= int(std::floor(hi.x / tile_side)); ++x)
            {
                const u32 tile = trails::pack_tile(x, z);
                if (window_holds(map.next_x, map.next_z, map.n, side, tile))
                    marks.push_back({tile, depth});
            }
        }
    }
}

void publish()
{
    if (!g_pWorld || g.publish_frame == Device.dwFrame)
        return;
    g.publish_frame = Device.dwFrame;
    if (!g.product.named)
        placeholders();
    if (g.preset != g.preset_wanted)
    {
        g.preset = g.preset_wanted;
        release_maps();
    }
    const Drawn& drawn = *g_drawn;
    g.l0.n = trails::g_maps->near_map[g.preset];
    g.l0.texel = drawn.texel;
    g.l1.n = trails::g_maps->far_map[g.preset];
    g.l1.texel = drawn.coarse_texel();
    trails::place_window(g.l0, k_tile);
    trails::place_window(g.l1, k_tile / k_pool);

    const GroundRain rain = da_rain_in_ground(Device.vCameraPosition);
    const float thaw = env::ground::thawed(env::frame().precipitation.air_temp);
    g.land.advance(Device.fTimeDelta, flow(rain.soak, thaw));
    gather(thaw);
    if (g.land.empty() && g.near_prints.empty() && g.far_prints.empty())
    {
        switch_off();
        if (g.live && Device.dwTimeGlobal - g.used_ms > drawn.kept)
            release_maps();
        return;
    }
    if (!ensure_shaders() || (!g.live && !create_maps()))
    {
        switch_off();
        return;
    }
    g.on = true;
    g.used_ms = Device.dwTimeGlobal;

    // (The window moves by whole tiles: at its far sides it may end a tile nearer to the camera.)
    const float side = float(g.l0.n) * drawn.texel;
    const float reach = 0.5f * side - drawn.tile_side() - 0.1f;
    g.xf.set(1.f / side, reach, 1.f / (drawn.fade * reach), drawn.parallax[g.preset]);
    g.look.set(k_cap, k_slope_cap, water_level(rain.standing), water_share(rain.standing, rain.soak));
}

void set_map(CBackend& cmd, ConstantName name, const Map& map) { cmd.set_c(name, map.xf()); }

void set_rect(CBackend& cmd, const Rect& r)
{
    cmd.set_c("da_sn_rect", float(r.x0), float(r.z0), float(r.width()), float(r.height()));
}

void clear_rect(CBackend& cmd, const Map& map, const Rect& r)
{
    da_snow_gpu::dispatch(cmd, g.clear, u32(r.width() + 7) / 8, u32(r.height() + 7) / 8, 1, {}, {map.tex.uav}, [&] {
        set_rect(cmd, r);
        cmd.set_c("da_sn_clear", float(map.n), 1.f, 0.f, 0.f);
    });
}

// 1. The windows where the publish placed them. Blank maps stay blank wherever they lie.
void move_windows(CBackend& cmd)
{
    const bool is_blank = g.l0.valid && g.land.empty();
    Rect entered[2];
    const u32 far_count = trails::move_window(g.l1, entered);
    for (u32 i = 0; i < far_count && !is_blank; ++i)
        clear_rect(cmd, g.l1, entered[i]);
    const u32 near_count = trails::move_window(g.l0, entered);
    for (u32 i = 0; i < near_count && !is_blank; ++i)
    {
        const Rect& r = entered[i];
        da_snow_gpu::dispatch(cmd, g.scroll, u32(r.width() + 7) / 8, u32(r.height() + 7) / 8, 1, {}, {g.l0.tex.uav}, [&] {
            set_rect(cmd, r);
            set_map(cmd, "da_sn_map", g.l0);
            set_map(cmd, "da_sn_map1", g.l1);
        });
        trails::add_rect_tiles(r, g.tiles);
    }
    g.land.keep([](u32 tile) { return window_holds(g.l1.org_x, g.l1.org_z, g.l1.n, k_tile / k_pool, tile); });
}

// 2. What closed since a tile was last worked on.
void close_over(CBackend& cmd)
{
    const auto settle = [](u32 tile) {
        Land::Due due{};
        if (g.land.settle(tile, due))
            g.dues.push_back(due);
    };
    g.dues.clear();
    for (const u32 tile : g.tiles)
        settle(tile);
    for (const State::Mark& mark : g.near_marks)
        settle(mark.tile);
    const auto is_near = [](u32 tile) { return window_holds(g.l0.org_x, g.l0.org_z, g.l0.n, k_tile, tile); };
    g.land.step(is_near, g_drawn->steps_a_frame, g.dues);

    g.closings.clear();
    for (const Land::Due& due : g.dues)
    {
        if (is_near(due.tile))
        {
            g.closings.push_back({due.tile, due.gone ? 0.f : left_after(due.seconds), run_after(due.seconds), 0});
            g.changed.push_back(due.tile);
            continue;
        }
        constexpr int side = k_tile / k_pool;
        const int x = tile_x(due.tile) * side, z = tile_z(due.tile) * side;
        clear_rect(cmd, g.l1, {x, z, x + side, z + side});
    }
    const u32 count = u32(g.closings.size());
    if (!count || !g.closing_buffer.reserve(count, sizeof(Closing), false))
        return;
    g.closing_buffer.upload(cmd, g.closings.data(), count);
    da_snow_gpu::dispatch(cmd, g.ooze, 8, 8, count, {{8, g.closing_buffer.srv}}, {g.l0.tex.uav},
        [&] { set_map(cmd, "da_pr_map", g.l0); });
}

// 3. The new prints.
void press(CBackend& cmd)
{
    const auto stamp = [&](const Map& map, const xr_vector<Fvector4>& words, float least_radius) {
        const u32 count = u32(words.size() / 2);
        if (!count || !g.stamp_buffer.reserve(count * 2, sizeof(Fvector4), false))
            return;
        g.stamp_buffer.upload(cmd, words.data(), count * 2);
        da_snow_gpu::dispatch(cmd, g.stamp, std::min(count, 1024u), (count + 1023) / 1024, 1, {{8, g.stamp_buffer.srv}},
            {map.tex.uav}, [&] {
                set_map(cmd, "da_pr_map", map);
                cmd.set_c("da_pr_stamp", float(count), map.texel, least_radius, 0.f);
            });
    };
    stamp(g.l0, g.near_prints, 0.f);
    stamp(g.l1, g.far_prints, g_drawn->far_radius());
    for (const State::Mark& mark : g.near_marks)
    {
        g.land.press(mark.tile, mark.depth);
        g.changed.push_back(mark.tile);
    }
    for (const State::Mark& mark : g.far_marks)
        g.land.press(mark.tile, mark.depth);
}

// 4. The tiles that changed go into L1, and with those that were entered into the terrain's texture.
void draw(CBackend& cmd)
{
    const auto upload = [&](const xr_vector<u32>& tiles) {
        const u32 count = u32(tiles.size());
        if (!count || !g.tile_buffer.reserve(count, sizeof(u32), false))
            return 0u;
        g.tile_buffer.upload(cmd, tiles.data(), count);
        return count;
    };
    trails::unique(g.changed);
    const u32 pooled = upload(g.changed);
    da_snow_gpu::dispatch(cmd, g.pool, pooled, 1, 1, {{8, g.tile_buffer.srv}}, {g.l1.tex.uav}, [&] {
        set_map(cmd, "da_pr_map", g.l0);
        set_map(cmd, "da_pr_map1", g.l1);
    });
    g.tiles.insert(g.tiles.end(), g.changed.begin(), g.changed.end());
    trails::unique(g.tiles);
    const u32 drawn = upload(g.tiles);
    da_snow_gpu::dispatch(cmd, g.composite, 8, 8, drawn, {{8, g.tile_buffer.srv}}, {g.product.uav},
        [&] { set_map(cmd, "da_pr_map", g.l0); });
}

void prepare(CBackend& cmd)
{
    if (g.publish_frame != Device.dwFrame)
    {
        publish();
        ConstantEpoch::frame_changed();
    }
    if (!g.on)
        return;
    GPU_MARK_CTX(cmd, DA_prints_prepare);
    g.tiles.clear();
    g.changed.clear();
    move_windows(cmd);
    close_over(cmd);
    press(cmd);
    draw(cmd);
}

void stats()
{
    Msg("* [prints] maps %s, L0 %u @ %.4f m, L1 %u @ %.3f m, %u tiles hold prints; the last frame drew %u tiles, stamped %u near "
        "and %u far, closed %u",
        g.live ? "live" : "not needed", g.l0.n, g.l0.texel, g.l1.n, g.l1.texel, g.land.size(), g.on ? u32(g.tiles.size()) : 0u,
        u32(g.near_prints.size() / 2), u32(g.far_prints.size() / 2), g.on ? u32(g.closings.size()) : 0u);
}

void destroy()
{
    g.product.destroy();
    g.l0.tex.destroy();
    g.l1.tex.destroy();
    for (Buffer* const buffer : {&g.stamp_buffer, &g.closing_buffer, &g.tile_buffer})
        buffer->destroy();
    for (Compute* const pass : {&g.clear, &g.scroll, &g.stamp, &g.ooze, &g.pool, &g.composite})
        pass->destroy();
    g.live = false;
    g.shaders_tried = g.shaders_ok = false;
    g.publish_frame = u32(-1);
    blank();
    switch_off();
}
} // namespace
} // namespace prints

void da_prints_level_load()
{
    prints::placeholders();
    prints::ensure_shaders();
    prints::g.publish_frame = u32(-1);
}

void da_prints_level_unload() { prints::release_maps(); }

void da_prints_forget() { prints::blank(); }

void da_prints_frame_publish() { prints::publish(); }

void da_prints_frame_prepare(CBackend& cmd_list) { prints::prepare(cmd_list); }

void da_prints_apply_preset(u32 preset) { prints::g.preset_wanted = std::min(preset, da_snow_gpu::trails::k_presets - 1); }

void da_prints_destroy() { prints::destroy(); }

void da_prints_stats() { prints::stats(); }

Fvector4 da_prints_xf() { return prints::g.xf; }

Fvector4 da_prints_look() { return prints::g.look; }
} // namespace xray::render
