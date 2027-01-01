// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Procedural blade grass after Ghost of Tsushima (docs/dead-air/GRASS.md).
//
// Level load: the detail slots, the species and community tables, the CDB triangles bucketed into 4 m cells
// for the ground bake, the grass cover map of the terrain tint. Per frame: the season keys of every species
// at D and D_prev and the camera (main thread, da_grass_frame_latch), the tiles of the quincunx lattice and
// their compute groups (detail calc task, da_grass_calc), then on the immediate context the ground window
// strips the camera moved into, the push field of every creature, the generation pass, the argument pass
// and the readback that sizes the bins; the G-buffer and the sun cascades draw the bins indirectly.

#include "stdafx.h"
#include "xrCommon/xr_hash_map.h"
#include "da_grass_blades.h"
#include "da_grass_data.h"
#include "da_hzb.h"
#include "da_ground.h"
#include "da_voxel.h"
#include "DetailManager.h"
#include "Layers/Vulkan/Backend/BufferUtils.h"
#include "da_temporal.h"
#include "ResourceManager.h"
#include "xrRender_console.h"
#include "xrEngine/da_season.h"
#include "xrEngine/da_snow_field.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/Environment.h"
#include "xrCore/Memory/Scratch.h"
#include "xrCore/Tuning.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "blenders/uber_deffer.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <functional>

namespace xray::render
{
// ======================================================================================================
// Season data (dead_air_x64_seasons.ltx)
// ======================================================================================================
namespace
{
DaSeasonData g_data;

float srgb_to_linear(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }
float linear_to_srgb(float c)
{
    c = std::clamp(c, 0.f, 1.f);
    return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.f / 2.4f) - 0.055f;
}

// "#RRGGBB" (sRGB) as linear rgb.
bool parse_colour(pcstr s, Fvector3& linear)
{
    s = skip_space(s);
    if (*s == '#')
        ++s;
    u32 v = 0;
    int digits = 0;
    for (; *s && digits < 6; ++s, ++digits)
    {
        const char c = *s;
        const int d = (c >= '0' && c <= '9') ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
        if (d < 0)
            return false;
        v = v * 16 + u32(d);
    }
    if (digits != 6)
        return false;
    linear.set(srgb_to_linear(float((v >> 16) & 255u) / 255.f), srgb_to_linear(float((v >> 8) & 255u) / 255.f),
        srgb_to_linear(float(v & 255u) / 255.f));
    return true;
}

// Every "day:value" item of a key list ("14.5:0.3, 45.5:#88785F, ...").
template <typename Fn>
void for_each_key(pcstr list, Fn&& fn)
{
    string256 item;
    for (u32 i = 0, n = _GetItemCount(list); i < n; ++i)
    {
        _GetItem(list, i, item);
        pcstr colon = strchr(item, ':');
        if (!colon)
            continue;
        fn(float(atof(item)), colon + 1);
    }
}

void parse_curve(pcstr list, DaSeasonCurve& curve)
{
    curve.clear();
    for_each_key(list, [&curve](float day, pcstr value) { curve.add(day, float(atof(skip_space(value)))); });
    curve.build();
}

void parse_colour_curve(pcstr list, DaColourCurve& curve)
{
    for (DaSeasonCurve& c : curve.c)
        c.clear();
    for_each_key(list, [&curve](float day, pcstr value) {
        Fvector3 linear;
        if (parse_colour(value, linear))
            curve.add(day, linear);
    });
    curve.build();
}

// The value of `key` in a section (keys compared case-insensitively), or null.
pcstr find_value(const CInifile::Sect& sect, pcstr key)
{
    for (const CInifile::Item& item : sect.Data)
        if (item.first.c_str() && !xr_stricmp(item.first.c_str(), key))
            return item.second.c_str() ? item.second.c_str() : "";
    return nullptr;
}

void read_float(const CInifile::Sect& sect, pcstr key, float& out)
{
    if (pcstr v = find_value(sect, key))
        out = float(atof(v));
}

void read_pair(const CInifile::Sect& sect, pcstr key, float (&out)[2])
{
    pcstr v = find_value(sect, key);
    if (!v)
        return;
    string64 item;
    const u32 n = _GetItemCount(v);
    if (n >= 1)
        out[0] = out[1] = float(atof(_GetItem(v, 0, item)));
    if (n >= 2)
        out[1] = float(atof(_GetItem(v, 1, item)));
}

void read_vector(const CInifile::Sect& sect, pcstr key, Fvector3& out)
{
    pcstr v = find_value(sect, key);
    if (!v || _GetItemCount(v) < 3)
        return;
    string64 item;
    out.set(float(atof(_GetItem(v, 0, item))), float(atof(_GetItem(v, 1, item))), float(atof(_GetItem(v, 2, item))));
}

EDetailClass class_by_name(pcstr name)
{
    struct Entry
    {
        pcstr name;
        EDetailClass cls;
    };
    static constexpr Entry table[] = {{"PG_BUNCH", dcBunch}, {"PG_FINE", dcFine}, {"PG_LEAFY", dcLeafy},
        {"PG_PLUME", dcPlume}, {"PG_TUFT", dcTuft}, {"PG_RUSH", dcRush}, {"PG_DRY", dcDry}, {"FIX_EMPTY", dcBunch},
        {"KS_FORB", dcForb}, {"KS_HERB", dcHerb}, {"KS_FERN", dcFern}, {"KS_HORSETAIL", dcHorsetail},
        {"KS_SHRUB", dcShrub}, {"KS_LITTER", dcLitter}, {"KS_DECAL", dcDecal}};
    name = skip_space(name);
    for (const Entry& e : table)
        if (!xr_strnicmp(name, e.name, xr_strlen(e.name)))
            return e.cls;
    return dcUnknown;
}

// configs\engine\grass.ltx: what a section of the season's data does not say.
struct GrassPlant
{
    DaGrassProfile plant;

    void Read(const Tuning::Section& in)
    {
        const auto pair = [&in](float (&out)[2], pcstr key) {
            std::array<float, 2> v{};
            in(v, key);
            out[0] = v[0];
            out[1] = v[1];
        };
        pair(plant.leaf_h, "leaf_h");
        pair(plant.leaf_w, "leaf_w");
        pair(plant.leaf_tilt, "leaf_tilt");
        pair(plant.leaf_bend, "leaf_bend");
        in(plant.leaf_stiff, "leaf_stiff");
        pair(plant.culm_h, "culm_h");
        pair(plant.culm_w, "culm_w");
        pair(plant.culm_tilt, "culm_tilt");
        pair(plant.culm_bend, "culm_bend");
        in(plant.culm_stiff, "culm_stiff");
        pair(plant.cauline_h, "cauline_h");
        pair(plant.cauline_w, "cauline_w");
        pair(plant.cauline_tilt, "cauline_tilt");
        pair(plant.cauline_span, "cauline_span");
        in(plant.cauline_bend, "cauline_bend");
        in(plant.cauline_droop, "cauline_droop");
        pair(plant.basal_h, "basal_h");
        pair(plant.basal_w, "basal_w");
        pair(plant.basal_tilt, "basal_tilt");
        pair(plant.basal_bend, "basal_bend");
        pair(plant.basal_droop, "basal_droop");
        in(plant.clump_cell, "clump_cell");
        in(plant.clump_pull, "clump_pull");
        in(plant.density_leaf, "density_leaf");
        in(plant.density_culm, "density_culm");
        in(plant.density_cal, "density_cal");
        in(plant.head_type, "head_type", 1.f, float(da_head_types - 1));
        pair(plant.head_len, "head_len");
        pair(plant.head_w, "head_w");
        in(plant.fold_h, "fold_h");
        in(plant.water_depth, "water_depth");
        pair(plant.leaf_splay, "leaf_splay");
        pair(plant.leaf_fold, "leaf_fold");
        in(plant.leaf_twist, "leaf_twist");
        in(plant.leaf_curl, "leaf_curl");
        in(plant.leaf_sweep, "leaf_sweep");
        in(plant.leaf_arch, "leaf_arch");
        pair(plant.culm_lean, "culm_lean");
        in(plant.culm_snap, "culm_snap");
        in(plant.culm_wave, "culm_wave");
        in(plant.height_var, "height_var", 0.f, 0.45f);
        in(plant.runts, "runts", 0.f, 0.5f);
        in(plant.laid, "laid_depth");
        in(plant.stand_set, "stand_set");
        std::array<float, 3> seed{};
        in(seed, "seed_color", 0.f, 1.f);
        for (Fvector3& c : plant.seed_ramp)
            c.set(srgb_to_linear(seed[0]), srgb_to_linear(seed[1]), srgb_to_linear(seed[2]));
    }
};
const Tuning::Table<GrassPlant> g_grass_plant{"engine_grass_plant"};

struct GrassCommunity
{
    DaGrassCommunity community;
    float most_forbs;

    void Read(const Tuning::Section& in)
    {
        in(community.forb_patch, "forb_patch");
        in(community.patch, "patch");
        in(community.scattered, "scattered");
        in(community.presence, "presence");
        std::array<float, 2> litter{};
        in(litter, "litter_h");
        community.litter_h[0] = litter[0];
        community.litter_h[1] = litter[1];
        in(community.litter_w, "litter_w");
        in(most_forbs, "most_forbs", 0.f, 1.f);
    }
};
const Tuning::Table<GrassCommunity> g_grass_community{"engine_grass_community"};

struct GrassStock
{
    float hide_abs, hide_margin;

    void Read(const Tuning::Section& in)
    {
        in(hide_abs, "hide_abs");
        in(hide_margin, "hide_margin");
    }
};
const Tuning::Table<GrassStock> g_grass_stock{"engine_grass_stock"};

// The reference days by the folders of the terrain's textures ("ref_<folder>"), the first the base set's.
constexpr pcstr kTintRefs[5] = {"ref_autumn", "ref_spring_early", "ref_spring_mid", "ref_spring_late", "ref_summer"};
struct GrassGround
{
    DaGroundTintData tint;
    float litter_fades, mixed_again, dead_yellowing, dead_straw;

    void Read(const Tuning::Section& in)
    {
        in(tint.near_k, "near");
        in(tint.far_k, "far");
        in(tint.start, "start");
        in(tint.end, "end");
        in(tint.end_margin, "end_margin");
        for (u32 i = 0; i < 5; ++i)
            in(tint.ref[i], kTintRefs[i]);
        in(litter_fades, "litter_fades");
        in(mixed_again, "mixed_again");
        in(dead_yellowing, "dead_yellowing");
        in(dead_straw, "dead_straw");
    }
};
const Tuning::Table<GrassGround> g_grass_ground{"engine_grass_ground"};

// The keys of [grass_keys_N] (the research names are accepted beside the short ones).
constexpr pcstr kKeyNames[gkCount][2] = {{"new_growth_h", "new_growth_height"}, {"green", "green_fraction"},
    {"cohort_green", "cohort_green"}, {"thatch", "thatch_fraction"}, {"thatch_lodge", "thatch_lodging"},
    {"straw_lodge", "straw_lodging"}, {"heads", "seed_heads"}, {"seed_stage", "seed_stage"},
    {"tip_dry", "tip_dryness"}, {"wet", "wetness"}, {"frost", "frost"}, {"density", "density"}, {"flood", "flood"},
    {"flood_ice", "flood_ice"}, {"wear", "wear"}, {"laid", "laid"}};
constexpr pcstr kColourNames[gcCount] = {"live", "yellowing", "straw", "thatch", "seed"};

void parse_profile(const CInifile::Sect& s, DaGrassProfile& p)
{
    p.used = true;
    read_float(s, "form", p.form);
    read_float(s, "outline", p.outline);
    read_pair(s, "leaf_h", p.leaf_h);
    read_pair(s, "leaf_w", p.leaf_w);
    read_pair(s, "leaf_tilt", p.leaf_tilt);
    read_pair(s, "leaf_bend", p.leaf_bend);
    read_pair(s, "leaf_droop", p.leaf_droop);
    read_float(s, "leaf_stiff", p.leaf_stiff);
    read_pair(s, "culm_h", p.culm_h);
    read_pair(s, "culm_w", p.culm_w);
    read_pair(s, "culm_tilt", p.culm_tilt);
    read_pair(s, "culm_bend", p.culm_bend);
    read_float(s, "culm_stiff", p.culm_stiff);
    read_float(s, "culm_knee", p.culm_knee);
    read_float(s, "culm_leaves", p.culm_leaves);
    read_pair(s, "cauline_h", p.cauline_h);
    read_pair(s, "cauline_w", p.cauline_w);
    read_pair(s, "cauline_tilt", p.cauline_tilt);
    read_pair(s, "cauline_span", p.cauline_span);
    read_float(s, "cauline_taper", p.cauline_taper);
    read_float(s, "cauline_arrange", p.cauline_arrange);
    read_float(s, "cauline_bend", p.cauline_bend);
    read_float(s, "cauline_droop", p.cauline_droop);
    read_pair(s, "basal_h", p.basal_h);
    read_pair(s, "basal_w", p.basal_w);
    read_pair(s, "basal_tilt", p.basal_tilt);
    read_pair(s, "basal_bend", p.basal_bend);
    read_pair(s, "basal_droop", p.basal_droop);
    read_float(s, "clump_cell", p.clump_cell);
    read_float(s, "clump_pull", p.clump_pull);
    read_float(s, "clump_face_away", p.clump_face_away);
    read_float(s, "clump_lean", p.clump_lean);
    read_float(s, "density_leaf", p.density_leaf);
    read_float(s, "density_culm", p.density_culm);
    read_float(s, "density_basal", p.density_basal);
    read_float(s, "density_cal", p.density_cal);
    read_float(s, "cover", p.cover);
    read_float(s, "shade_density", p.shade_density);
    read_float(s, "shade_height", p.shade_height);
    read_float(s, "head_share", p.head_share);
    read_pair(s, "head_nod", p.head_nod);
    read_float(s, "head_type", p.head_type);
    p.head_type = float(std::clamp(iFloor(p.head_type + 0.5f), 1, int(da_head_types) - 1));
    read_pair(s, "head_len", p.head_len);
    read_pair(s, "head_w", p.head_w);
    read_float(s, "head_branches", p.head_branches);
    read_pair(s, "head_open", p.head_open);
    read_float(s, "head_grain", p.head_grain);
    read_float(s, "head_petals", p.head_petals);
    p.head_petals = float(std::clamp(iFloor(p.head_petals + 0.5f), 0, 8));
    read_float(s, "fold_h", p.fold_h);
    read_pair(s, "tussock_h", p.tussock_h);
    read_float(s, "tussock_share", p.tussock_share);
    read_float(s, "tussock_r", p.tussock_r);
    read_vector(s, "stem_tint", p.stem_tint);
    read_float(s, "winter_stand", p.winter_stand);
    read_float(s, "dead_vary", p.dead_vary);
    read_float(s, "head_velvet", p.head_velvet);
    read_float(s, "water_depth", p.water_depth);
    read_pair(s, "leaf_splay", p.leaf_splay);
    read_pair(s, "leaf_fold", p.leaf_fold);
    read_float(s, "leaf_twist", p.leaf_twist);
    read_float(s, "leaf_curl", p.leaf_curl);
    read_float(s, "leaf_sweep", p.leaf_sweep);
    read_float(s, "leaf_arch", p.leaf_arch);
    read_pair(s, "culm_lean", p.culm_lean);
    read_float(s, "culm_snap", p.culm_snap);
    read_float(s, "culm_wave", p.culm_wave);
    read_float(s, "height_var", p.height_var);
    p.height_var = std::clamp(p.height_var, 0.f, 0.45f);
    read_float(s, "runts", p.runts);
    p.runts = std::clamp(p.runts, 0.f, 0.5f);
    read_float(s, "laid_depth", p.laid);
    read_float(s, "stand_set", p.stand_set);
    // Seed or flower colour ramp "stage:#RRGGBB" at 0.25, 0.5, 0.75, 1.
    if (pcstr ramp = find_value(s, "seed_ramp"))
        for_each_key(ramp, [&p](float stage, pcstr colour) {
            const int i = std::clamp(iFloor(stage * 4.f + 0.5f) - 1, 0, 3);
            parse_colour(colour, p.seed_ramp[i]);
        });
}

// The species index of a name, or -1.
s32 species_by_name(pcstr name)
{
    for (u32 sp = 0; sp < da_grass_species; ++sp)
        if (g_data.profiles[sp].used && g_data.species_names[sp].size() && !xr_stricmp(g_data.species_names[sp].c_str(), name))
            return s32(sp);
    return -1;
}

// A community: "species = name:share, ..." the graminoids (and rushes) with their cover shares (renormalised),
// "forbs = name:scattered:area:dense, ..." the forbs among them (the share of the lanes scattered everywhere,
// the share of the area of their clonal patches, the share of the lanes inside them), "forb_patch" the patch
// size (m). Unknown names are skipped.
void parse_community(const CInifile::Sect& s, DaGrassCommunity& c)
{
    c = g_grass_community->community;
    string256 item;
    if (pcstr list = find_value(s, "species"))
        for (u32 i = 0, n = _GetItemCount(list); i < n && c.count < da_community_species; ++i)
        {
            _GetItem(list, i, item);
            pstr colon = strchr(item, ':');
            if (!colon)
                continue;
            *colon = 0;
            const s32 sp = species_by_name(skip_space(item));
            const float share = std::max(float(atof(colon + 1)), 0.f);
            if (sp < 0 || share <= 0.f)
                continue;
            c.species[c.count] = u8(sp);
            c.share[c.count] = share;
            ++c.count;
        }
    if (pcstr list = find_value(s, "forbs"))
        for (u32 i = 0, n = _GetItemCount(list); i < n && c.forbs < da_community_forbs; ++i)
        {
            _GetItem(list, i, item);
            float v[3]{};
            u32 fields = 0;
            pstr cur = strchr(item, ':');
            if (!cur)
                continue;
            *cur++ = 0;
            while (cur && fields < 3)
            {
                v[fields++] = std::clamp(float(atof(cur)), 0.f, 1.f);
                cur = strchr(cur, ':');
                cur = cur ? cur + 1 : nullptr;
            }
            const s32 sp = species_by_name(skip_space(item));
            if (sp < 0)
                continue;
            c.forb[c.forbs] = u8(sp);
            c.forb_scattered[c.forbs] = v[0];
            c.forb_area[c.forbs] = v[1];
            c.forb_dense[c.forbs] = v[2];
            ++c.forbs;
        }
    read_float(s, "forb_patch", c.forb_patch);
    read_float(s, "cover", c.cover);
    float total = 0.f;
    for (u32 i = 0; i < c.count; ++i)
        total += c.share[i];
    for (u32 i = 0; i < c.count; ++i)
        c.share[i] /= total;
    // The forbs' patches share the area, their scattered plants a part of the lanes: the stand stays a sward.
    const float most = g_grass_community->most_forbs;
    float area = 0.f, scattered = 0.f;
    for (u32 f = 0; f < c.forbs; ++f)
    {
        area += c.forb_area[f];
        scattered += c.forb_scattered[f];
    }
    for (u32 f = 0; f < c.forbs; ++f)
    {
        c.forb_area[f] *= area > 1.f ? 1.f / area : 1.f;
        c.forb_scattered[f] *= scattered > most ? most / scattered : 1.f;
    }
    c.used = c.count > 0;
    read_float(s, "patch", c.patch);
    read_float(s, "scattered", c.scattered);
    read_float(s, "presence", c.presence);
    read_float(s, "litter", c.litter);
    read_pair(s, "litter_h", c.litter_h);
    read_float(s, "litter_w", c.litter_w);
}
} // namespace

void da_parse_curve(pcstr list, DaSeasonCurve& curve) { parse_curve(list, curve); }
void da_parse_colour_curve(pcstr list, DaColourCurve& curve) { parse_colour_curve(list, curve); }
pcstr da_ini_value(const CInifile::Sect& sect, pcstr key) { return find_value(sect, key); }

const DaSeasonData& da_season_data() { return g_data; }

void da_season_data_reload()
{
    // In place: the data of 48 species is over half a megabyte, too much for a temporary on the stack.
    g_data.~DaSeasonData();
    new (&g_data) DaSeasonData();
    for (s8& community : g_data.class_community)
        community = -1;
    // Defaults where the data says nothing: the stock look of a species is a mid-summer meadow.
    std::fill(std::begin(g_data.profiles), std::end(g_data.profiles), g_grass_plant->plant);
    std::fill(std::begin(g_data.communities), std::end(g_data.communities), g_grass_community->community);
    for (DaStockSeason& k : g_data.stock)
    {
        k.hide_abs = g_grass_stock->hide_abs;
        k.hide_margin = g_grass_stock->hide_margin;
    }
    g_data.tint = g_grass_ground->tint;
    if (!FS.exist("$game_config$", "dead_air_x64_seasons.ltx"))
    {
        Msg("! [grass] dead_air_x64_seasons.ltx not found: every detail object stays a stock card");
        return;
    }
    string_path fn;
    FS.update_path(fn, "$game_config$", "dead_air_x64_seasons.ltx");
    CInifile ini(fn, TRUE);
    g_data.file = true;

    if (ini.section_exist("detail_types"))
        for (const CInifile::Item& item : ini.r_section("detail_types").Data)
        {
            if (!item.first.c_str() || !item.second.c_str())
                continue;
            const EDetailClass cls = class_by_name(item.second.c_str());
            if (cls == dcUnknown)
                continue;
            g_data.detail_types[u64(strtoull(item.first.c_str(), nullptr, 16))] = cls;
        }

    static constexpr pcstr stock_sections[da_season_classes] = {"stock_keys_grass_legacy", "stock_keys_ks_forb",
        "stock_keys_ks_herb", "stock_keys_ks_fern", "stock_keys_ks_horsetail", "stock_keys_ks_shrub",
        "stock_keys_ks_litter", "stock_keys_ks_decal"};
    for (u32 c = 0; c < da_season_classes; ++c)
    {
        if (!ini.section_exist(stock_sections[c]))
            continue;
        const CInifile::Sect& s = ini.r_section(stock_sections[c]);
        DaStockSeason& k = g_data.stock[c];
        if (pcstr v = find_value(s, "keep"))
            parse_curve(v, k.keep);
        if (pcstr v = find_value(s, "height"))
            parse_curve(v, k.height);
        if (pcstr v = find_value(s, "hide_rel"))
            parse_curve(v, k.hide_rel);
        read_float(s, "hide_abs", k.hide_abs);
        read_float(s, "hide_margin", k.hide_margin);
        float visible = 0.f;
        read_float(s, "grass_visible", visible);
        k.grass_visible = visible > 0.5f;
    }

    // The species and their season keys.
    for (u32 p = 0; p < da_grass_species; ++p)
    {
        string64 name;
        xr_sprintf(name, "grass_species_%u", p + 1);
        if (!ini.section_exist(name))
            continue;
        const CInifile::Sect& sp = ini.r_section(name);
        parse_profile(sp, g_data.profiles[p]);
        pcstr id = find_value(sp, "name");
        g_data.species_names[p] = id ? skip_space(id) : name;
        xr_sprintf(name, "grass_keys_%u", p + 1);
        if (!ini.section_exist(name))
            continue;
        const CInifile::Sect& s = ini.r_section(name);
        DaGrassKeys& keys = g_data.keys[p];
        for (u32 k = 0; k < gkCount; ++k)
        {
            pcstr v = find_value(s, kKeyNames[k][0]);
            v = v ? v : find_value(s, kKeyNames[k][1]);
            // "thatch" is a scalar list; a colour list under that name is the thatch colour.
            if (v && !strchr(v, '#'))
                parse_curve(v, keys.s[k]);
        }
        for (u32 c = 0; c < gcCount; ++c)
        {
            string64 key;
            xr_sprintf(key, "%s_color", kColourNames[c]);
            pcstr v = find_value(s, key);
            if (!v)
            {
                xr_sprintf(key, "%s_colour", kColourNames[c]);
                v = find_value(s, key);
            }
            if (!v)
            {
                v = find_value(s, kColourNames[c]);
                v = (v && strchr(v, '#')) ? v : nullptr;
            }
            if (v)
                parse_colour_curve(v, keys.c[c]);
        }
    }

    // The communities (by the species names read above), and which detail class grows which of them.
    shared_str (&community_names)[da_grass_communities] = g_data.community_names;
    for (u32 c = 0; c < da_grass_communities; ++c)
    {
        string64 name;
        xr_sprintf(name, "grass_community_%u", c + 1);
        if (!ini.section_exist(name))
            continue;
        const CInifile::Sect& s = ini.r_section(name);
        parse_community(s, g_data.communities[c]);
        pcstr id = find_value(s, "name");
        community_names[c] = id ? skip_space(id) : name;
    }
    if (ini.section_exist("grass_class_community"))
        for (const CInifile::Item& item : ini.r_section("grass_class_community").Data)
        {
            if (!item.first.c_str() || !item.second.c_str())
                continue;
            const EDetailClass cls = class_by_name(item.first.c_str());
            pcstr value = skip_space(item.second.c_str());
            if (cls == dcUnknown)
                continue;
            for (u32 c = 0; c < da_grass_communities; ++c)
                if (g_data.communities[c].used && community_names[c].size() && !xr_stricmp(community_names[c].c_str(), value))
                    g_data.class_community[cls] = s8(c);
        }

    if (ini.section_exist("ground_tint"))
    {
        const CInifile::Sect& s = ini.r_section("ground_tint");
        DaGroundTintData& t = g_data.tint;
        read_float(s, "near", t.near_k);
        read_float(s, "far", t.far_k);
        read_float(s, "start", t.start);
        read_float(s, "end", t.end);
        read_float(s, "end_margin", t.end_margin);
        for (u32 i = 0; i < 5; ++i)
            read_float(s, kTintRefs[i], t.ref[i]);
    }

    u32 species = 0, communities = 0;
    for (const DaGrassProfile& p : g_data.profiles)
        species += p.used ? 1 : 0;
    for (const DaGrassCommunity& c : g_data.communities)
        communities += c.used ? 1 : 0;
    Msg("* [grass] season data: %u detail keys, %u species in %u communities", u32(g_data.detail_types.size()), species,
        communities);
}

s32 da_grass_community_at(float x, float z)
{
    CDetailManager* dm = RImplementation.Details;
    if (!dm || !dm->dtSlots)
        return -1;
    const int sx = iFloor(x / DETAIL_SLOT_SIZE) + int(dm->dtH.x_offs()), sz = iFloor(z / DETAIL_SLOT_SIZE) + int(dm->dtH.z_offs());
    if (sx < 0 || sz < 0 || sx >= int(dm->dtH.x_size()) || sz >= int(dm->dtH.z_size()))
        return -1;
    // The slot's four objects by the mean alpha of their palette.
    const DetailSlot& s = dm->dtSlots[size_t(sz) * dm->dtH.x_size() + size_t(sx)];
    const u32 ids[4] = {s.id0, s.id1, s.id2, s.id3};
    float best = 0.f;
    s32 out = -1;
    for (u32 k = 0; k < 4; ++k)
    {
        if (ids[k] == DetailSlot::ID_Empty || ids[k] >= dm->objects.size())
            continue;
        const s32 c = da_grass_object_profile(*dm->objects[ids[k]]);
        const DetailPalette& pal = s.palette[k];
        const float a = float(pal.a0 + pal.a1 + pal.a2 + pal.a3);
        if (c >= 0 && a > best)
        {
            best = a;
            out = c;
        }
    }
    return out;
}

s32 da_grass_object_profile(const CDetail& object)
{
    if (object.m_class == dcUnknown || object.m_class >= dcCount)
        return -1;
    const s32 c = g_data.class_community[object.m_class];
    return (c >= 0 && g_data.communities[c].used) ? c : -1;
}

// ======================================================================================================
// Blades
// ======================================================================================================
namespace
{
// The layout of the shaders' buffers (r3\da_grass_common.h).
constexpr u32 kBins = 18;
constexpr u32 kViewBins = 9;
constexpr u32 kBinLod0 = 0, kBinLod1 = 2, kBinLod2 = 5, kBinShNear = 9, kBinShMid = 10;
constexpr u32 kBinHead0 = 11, kBinHead1 = 12, kBinHeadSh = 14, kBinShort = 15;
// The middle lanes' stem leaves (a triangle each) and the middle cascade's casters that stand for several blades
// (da_grass_common.h).
constexpr u32 kBinShort3 = 16, kBinShMidX = 17;
constexpr u32 kRec = 64, kHeadRec = 16;
constexpr u32 kProfF4 = 32, kSeasF4 = 9, kCommF4 = 19, kCommRows = 16;
constexpr u32 kTabSeas = da_grass_species * kProfF4;
constexpr u32 kTabSeasPrev = kTabSeas + da_grass_species * kSeasF4;
constexpr u32 kTabComm = kTabSeasPrev + da_grass_species * kSeasF4;
constexpr u32 kTabIds = kTabComm + kCommRows * kCommF4;
constexpr u32 kTabTotal = kTabIds + 16;
// A community's row of $user$grass_clumps: its patch block, the cumulative shares, two texels per graminoid.
constexpr u32 kClumpTexels = 3 + 2 * da_community_species;
constexpr u32 kLmax = 24;
constexpr float kBand = 0.3f;
// Compute groups of a frame (64 lanes each): 3 M lanes, far beyond what the presets ask.
constexpr u32 kMaxGroups = 49152;
// The communities in whole registers.
constexpr u32 kCommunityLanes = (da_grass_communities + 3) / 4 * 4;
// A group's record (da_grass_gen.cs): its tile, level, flags and lanes; the level and flags the tile keeps hidden from the
// view (its shadow's, Tile::level_alt), the tile's height range for the depth test of its box.
// The counters after the bins' written and drawn records: the groups this frame's depth hid.
constexpr u32 kCountHidden = 2 * kBins;
// Then the lanes the select kernel listed for the evaluate kernel (da_grass_select.cs).
constexpr u32 kCountList = kCountHidden + 1;
constexpr u32 kCountWords = kCountList + 1;
// The evaluate kernel's list: a lane of every group at the most.
constexpr u32 kMaxList = kMaxGroups * 64;
// Deformer stamps the push field takes per frame, 32 bytes each.
constexpr u32 kMaxStamps = 4096;
constexpr u32 kStampBytes = 32;
// The ground bake's triangle cells (m).
constexpr float kCell = 4.f;
// Far records stand for several blades (da_grass_common.h grass_copies): one lane in kCopies is grown, and the draw
// puts its blade up with kCopies - 1 copies beside it, each of its own place, turn and height (GrassCopies).
constexpr u32 kCopies = 4;
// The corner of the square the copies fill against its disc's radius (GRASS_COPY_CORNER), and the tallest copy of a
// record (grass_copy_place).
constexpr float kCopyCorner = 1.2534f, kCopyTall = 1.15f;
// Staging copies of the bin counts in flight: enough for a GPU-bound frame queue of any depth to keep
// one free for the next copy.
constexpr u32 kReadbacks = 5;


// Vertex classes of the index buffer, 32 blades (or heads) per instance: 13 / 7 / 3-vertex strips, a far record's
// kCopies triangles, the 43-vertex near head (core 13 + 6 branches of 5) and the 13-vertex middle head (core 7 + 2 of 3).
enum : u32
{
    vc13,
    vc7,
    vc3,
    vc3x,
    vcH43,
    vcH13,
    vcCount
};
struct VertexClass
{
    u32 verts, indices, first;
};
VertexClass g_vclass[vcCount]{};
constexpr u32 kBinClass[kBins] = {vc13, vc13, vc7, vc7, vc7, vc3, vc3, vc3, vc3, vc7, vc3, vcH43, vcH13, vcH13, vcH13, vc7,
    vc3, vc3};
// LOD each bin draws with (da_grass_draw.w: 0..2 view, 3 near cascade, 4 middle cascade).
constexpr u32 kBinLod[kBins] = {0, 0, 1, 1, 1, 2, 2, 2, 2, 3, 4, 0, 1, 1, 3, 1, 1, 4};
// Each bin's first share of its buffer, before the readback has measured anything.
constexpr float kBinShare[kBins] = {0.05f, 0.06f, 0.08f, 0.07f, 0.07f, 0.05f, 0.05f, 0.04f, 0.04f, 0.1f, 0.1f,
    0.25f, 0.30f, 0.30f, 0.15f, 0.14f, 0.06f, 0.04f};
bool bin_is_head(u32 b) { return b >= kBinHead0 && b <= kBinHeadSh; }
// The vertex class a bin draws with: the far bins from copy_bin on and, with copies_sh, the middle cascade's second bin
// draw a record as kCopies triangles; the middle lanes' stem leaves are a triangle each, or (QA: r__dbg_grass 8192,
// leaf_tris off) the strips of their level of detail.
u32 bin_class(u32 b, u32 copy_bin, bool copies_sh, bool leaf_tris)
{
    if ((b >= copy_bin && b < kViewBins) || (b == kBinShMidX && copies_sh))
        return vc3x;
    return b == kBinShort3 && !leaf_tris ? vc7 : kBinClass[b];
}

// The grass columns of preset 0..4 (minimum..extreme): pixel floor k_px (render pixels), LOD switch
// distances d1/d2 (m), blades in the middle sun cascade, blade and head records.
struct PresetColumns
{
    float kpx, d1, d2;
    bool shadow_mid;
    u32 records, heads;
};
// The record budgets hold a full stand (the palette's weight no longer thins it), its basal pairs and litter and
// the forbs' leaves: a field of 1.6.0's first species round needed about 1.6 times the old windows at Extreme.
constexpr size_t kTiers = 5;
struct GrassPresets
{
    PresetColumns columns[kTiers];

    void Read(const Tuning::Section& in)
    {
        std::array<float, kTiers> kpx{}, d1{}, d2{};
        std::array<u32, kTiers> shadow{}, blades{}, heads{};
        in(kpx, "blade_pixels", 0.1f, 64.f);
        in(d1, "near_to", 1.f, 1000.f);
        in(d2, "middle_to", 1.f, 1000.f);
        in(shadow, "middle_shadow", 0, 1);
        in(blades, "blades", 16, 16384);
        in(heads, "heads", 1, 16384);
        for (size_t i = 0; i < kTiers; ++i)
            columns[i] = {kpx[i], d1[i], d2[i], shadow[i] != 0, blades[i] << 10, heads[i] << 10};
    }
};
const Tuning::Table<GrassPresets> g_grass_presets{"engine_grass_presets"};

// The whole stand is drawn up to d1, whatever its blades measure on the screen; past it their share falls as
// 1 / (1 + x^2), to a half thins_over x d1 further on, until the pixel rule's is the larger one (da_grass_gen.cs
// grass_stand). The blades reach farther than the detail radius: past d2 their cover thins (blade_reach) down to
// cover_at_radius there and on to the reach, too slowly for the eye to see the field thin, so the longer reach costs the
// records the radius alone did. The tiers differ by their reach alone.
struct GrassReach
{
    float of_radius, least_radius, thins_over, cover_at_radius, fade_from, fade_least, spacing;
    Fvector2 density;
    float typical_leaf, typical_caster, without_smoothing, longest_shadow, still_pixel, ground_texel;

    void Read(const Tuning::Section& in)
    {
        in(of_radius, "of_radius", 1.f, 8.f);
        in(least_radius, "least_radius", 1.f);
        in(thins_over, "thins_over", 0.01f);
        in(cover_at_radius, "cover_at_radius", 0.01f, 1.f);
        in(fade_from, "fade_from", 0.f, 1.f);
        in(fade_least, "fade_least", 0.01f);
        in(spacing, "spacing", 0.01f);
        in(density, "density", 0.01f, 16.f);
        in(typical_leaf, "typical_leaf", 0.0001f);
        in(typical_caster, "typical_caster", 0.0001f);
        in(without_smoothing, "without_smoothing", 0.1f);
        in(longest_shadow, "longest_shadow", 0.f);
        in(still_pixel, "still_pixel", 0.001f);
        in(ground_texel, "ground_texel", 0.05f, 4.f);
    }
};
const Tuning::Table<GrassReach> g_grass_reach{"engine_grass_reach"};

// The view's copies begin with the far triangles at d2 (never nearer than `from`: a blade there is a line a pixel wide and
// a dozen tall) and grow in over a share of that distance, one after another, as the lanes they stand for go. The middle
// sun cascade's casters do the same from where the near cascade's reach ends: a caster there is a stroke some texels long
// in a map of several centimetres a texel. A copy stands within `spread` of the way between two records of the typical
// leaf (the pixel rule's spacing, the middle cascade's keep), so the copies fill the ground between the records instead of
// standing as knots on them.
struct GrassCopies
{
    float from, grow, shadow_grow, spread;

    void Read(const Tuning::Section& in)
    {
        in(from, "from", 1.f);
        in(grow, "grow", 0.001f);
        in(shadow_grow, "shadow_grow", 0.001f);
        in(spread, "spread", 0.f);
    }
};
const Tuning::Table<GrassCopies> g_grass_copies{"engine_grass_copies"};

struct GrassBudget
{
    float full, aim, overflow_step, growth, widest, spare, recovery;

    void Read(const Tuning::Section& in)
    {
        in(full, "full", 0.f, 1.f);
        in(aim, "aim", 0.01f, 1.f);
        in(overflow_step, "overflow_step", 1.f);
        in(growth, "growth", 0.f);
        in(widest, "widest", 1.f);
        in(spare, "spare", 0.f, 1.f);
        in(recovery, "recovery", 0.f, 1.f);
    }
};
const Tuning::Table<GrassBudget> g_grass_budget{"engine_grass_budget"};

// The flutter is the vertex shader's bob (da_grass_shape.h grass_curve_frame), the gains the generation's.
struct GrassMotion
{
    float flutter, forb_flutter, flutter_rate, wind, bend, push, downhill;

    void Read(const Tuning::Section& in)
    {
        in(flutter, "flutter");
        in(forb_flutter, "forb_flutter");
        in(flutter_rate, "flutter_rate");
        in(wind, "wind");
        in(bend, "bend");
        in(push, "push");
        in(downhill, "downhill");
    }
};
const Tuning::Table<GrassMotion> g_grass_motion{"engine_grass_motion"};

// The push field. It is at rest `forgotten` seconds after the last stamp (under a thousandth of the strongest push):
// neither resolved nor read until the next one.
struct GrassPress
{
    u32 side;
    float texel, attack, release, forgotten, foot_radius, foot_least, body_least, body_press;

    void Read(const Tuning::Section& in)
    {
        in(side, "side", 64, 4096);
        side -= side % 8;
        in(texel, "texel", 0.01f, 4.f);
        in(attack, "attack", 0.001f);
        in(release, "release", 0.001f);
        in(forgotten, "forgotten");
        in(foot_radius, "foot_radius");
        in(foot_least, "foot_least", 0.01f);
        in(body_least, "body_least", 0.01f);
        in(body_press, "body_press", 0.f, 1.f);
    }
};
const Tuning::Table<GrassPress> g_grass_press{"engine_grass_press"};

struct GrassLight
{
    float gloss, gloss_dead, through_root, through_tip, fold, facing, even_height;

    void Read(const Tuning::Section& in)
    {
        in(gloss, "gloss");
        in(gloss_dead, "gloss_dead");
        in(through_root, "through_root");
        in(through_tip, "through_tip");
        in(fold, "fold");
        in(facing, "facing", 0.f, 1.f);
        in(even_height, "even_height", 0.f, 1.f);
    }
};
const Tuning::Table<GrassLight> g_grass_light{"engine_grass_light"};

// The tufts' window (da_grass_tufts.cs): a tuft's foot is a few of its texels across.
struct GrassShade
{
    float thatch, stem_leaves, full_height, tuft, spread;
    u32 side;
    float texel;

    void Read(const Tuning::Section& in)
    {
        in(thatch, "thatch");
        in(stem_leaves, "stem_leaves");
        in(full_height, "full_height", 0.01f);
        in(tuft, "tuft");
        in(spread, "spread");
        in(side, "side", 128, 8192);
        side -= side % 32;
        in(texel, "texel", 0.01f, 4.f);
    }
};
const Tuning::Table<GrassShade> g_grass_shade{"engine_grass_shade"};

struct GrassReedBeds
{
    float whole_within, edge, sunk, least_height;
    u32 open_sky;

    void Read(const Tuning::Section& in)
    {
        in(whole_within, "whole_within", 0.f, 1.f);
        in(edge, "edge", 0.01f);
        in(sunk, "sunk", 0.f);
        in(least_height, "least_height", 0.f);
        in(open_sky, "open_sky", 0, 15);
    }
};
const Tuning::Table<GrassReedBeds> g_grass_reed_beds{"engine_grass_reed_beds"};

struct GrassHeard
{
    float least_visible, least_cover, thatch_from, thatch_height, blade_height, snowed_under;
    int around;

    void Read(const Tuning::Section& in)
    {
        in(least_visible, "least_visible");
        in(least_cover, "least_cover");
        in(thatch_from, "thatch_from");
        in(thatch_height, "thatch_height");
        in(blade_height, "blade_height");
        in(snowed_under, "snowed_under");
        in(around, "around", 0, 64);
    }
};
const Tuning::Table<GrassHeard> g_grass_heard{"engine_grass_heard"};

struct GpuBuffer
{
    gvk::Buffer* buf{};
    gvk::ShaderResourceView* srv{};
    gvk::UnorderedAccessView* uav{};
    u32 bytes{};
    void release()
    {
        _RELEASE(srv);
        _RELEASE(uav);
        _RELEASE(buf);
        bytes = 0;
    }
};

struct GpuTexture
{
    gvk::Texture2D* tex{};
    gvk::ShaderResourceView* srv{};
    gvk::UnorderedAccessView* uav{};
    u32 size{};
    void release()
    {
        _RELEASE(srv);
        _RELEASE(uav);
        _RELEASE(tex);
        size = 0;
    }
};

// The compute passes: a CS, the season snow textures where the pass reads them, the samplers by name
// (each binding returns silently where the shader does not use it).
class CBlender_da_grass_compute : public IBlender
{
    pcstr m_cs;
    bool m_snow;

public:
    CBlender_da_grass_compute(pcstr cs, bool snow) : m_cs(cs), m_snow(snow) {}
    LPCSTR getComment() override { return "INTERNAL: blade grass, compute"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override
    {
        IBlender::Compile(C);
        if (C.iElement > 0)
            return;
        C.r_ComputePass(m_cs);
        if (m_snow)
        {
            C.r_Texture("s_da_snow_fine", "$user$da_snow_fine");
            C.r_Texture("s_da_snow_level", "$user$da_snow_level");
            // (The generation: the water over a lane's root, r3\da_water_field.h.)
            C.r_Texture("s_water_field", r2_RT_water_field);
        }
        C.r_SamplerState("smp_linear");
        C.r_SamplerState("smp_rtlinear");
        C.r_SamplerState("smp_nofilter");
        C.r_End();
    }
};

// The draws: the G-buffer pass (stencil like every deferred surface, no culling: blades are two-sided)
// and the sun cascades (depth only).
class CBlender_da_grass_draw : public IBlender
{
    pcstr m_vs, m_ps;
    bool m_shadow;

public:
    CBlender_da_grass_draw(pcstr vs, pcstr ps, bool shadow) : m_vs(vs), m_ps(ps), m_shadow(shadow) {}
    LPCSTR getComment() override { return "INTERNAL: blade grass, draw"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override
    {
        IBlender::Compile(C);
        if (C.iElement > 0)
            return;
        if (m_shadow)
        {
            C.r_Pass(m_vs, "null", FALSE, TRUE, TRUE, FALSE);
            C.r_CullMode(gvk::LEGACY_CULL_NONE);
        }
        else
        {
            C.r_Pass(m_vs, m_ps, FALSE, TRUE, TRUE);
            C.r_Stencil(TRUE, gvk::CMP_ALWAYS, 0xff, 0x7f, gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_REPLACE, gvk::LEGACY_STENCILOP_KEEP);
            C.r_StencilRef(k_stencil_grass);
            C.r_CullMode(gvk::LEGACY_CULL_NONE);
        }
        C.r_End();
    }
};

// What the main thread latches once per frame for the calc task and the passes of the frame.
struct Latch
{
    u32 frame{u32(-1)};
    Fvector cam{}, fwd{}, sun{};
    Fvector lod{}; // where the density and the levels of detail are worked out from: the eye (QA: r__dbg_grass_eye ahead)
    CFrustum view;
    Fvector4 planes[6]{};
    float R{}, d1{}, d2{}, kpx{}, wmin_per_m{};
    // 1 / the distance the stand's lanes thin out over past d1 (shorter over the record budget).
    float stand_inv{};
    // Past d2 the cover thins as 1 / sqrt(1 + x^2), x = (d - d2) x taper_inv (0 = no thinning, the stock reach).
    float taper_inv{};
    // The sun's share of the light on the grass (0 without a sun this frame) and how far the blades cast into its
    // cascades: past that the canopy shades itself analytically (da_grass_blade_vs.h, grass_canopy_sun).
    float sun_share{}, caster_reach{};
    float s0{}, dlat{}, density_scale{}, height{};
    float near_texel{}, mid_reach{}, mid_texel{};
    bool shadow_near{}, shadow_mid{};
    float time{}, time_prev{};
    bool motion{};
    bool snow{};
    float grass_visible{1.f};
    // Render density of each community's densest species now (1/m2): the tiles' density bound.
    float dens_now[kCommunityLanes]{};
    Fvector4 wave[4]{}, wave_prev[4]{};
    float bin_far[12]{};
    u32 base[kBins]{}, cap[kBins]{};
    u32 frame_mod{};
    // A middle lane's stem leaves are drawn as a triangle each: a few pixels long there.
    bool leaf_tris{};
    // grass_copies' argument (da_grass_common.h) for the view's records and for the middle cascade's casters: where the
    // copies begin, 1 / the metres they grow in over, the copies of a record (0: none), their spread.
    Fvector4 copy{}, copy_sh{};
    // The bins' vertex classes of the frame (bin_class).
    u32 cls[kBins]{};
};

// The blades a far record stands for at d (da_grass_common.h grass_copies) and how wide round it they stand.
float copies_at(const Fvector4& copy, float d) { return 1.f + copy.z * std::clamp((d - copy.x) * copy.y, 0.f, 1.f); }
float copy_reach(const Fvector4& copy, float d) { return copy.z > 0.f && d > copy.x ? copy.w * std::sqrt(d) : 0.f; }
// The farthest any copy of the frame stands from its record.
float copy_reach_max(const Latch& L)
{
    return kCopyCorner * std::max(copy_reach(L.copy, L.R), copy_reach(L.copy_sh, L.mid_reach));
}

// What a tile's slots hold for the blades, the same in every frame (build_tiles): per community the most presence x
// cover of its slots (the frame's density of the community multiplies it), the slots' heights. Ghost of Tsushima's grass
// tiles carry their height range from the data; worked out over every slot of a tile each frame, the tiles of a 300 m
// reach were some 70 000 slots of the calc task's work a frame (four milliseconds of a core).
struct TileSummary
{
    float pc[kCommunityLanes]{};
    float ymin{flt_max}, ymax{-flt_max};
    bool any{};
    // The walk that last asked for it (State::tile_epoch).
    u32 seen{};
};

// A tile of the frame's blade grass (build_tiles), nearest first.
struct Tile
{
    float dn;
    int x, z;
    u32 level, k, flags, lanes;
    // The tile behind an occluder (expand_tiles): only what its shadow wants, at the shadow's coarser level.
    u32 level_alt, flags_alt, lanes_alt;
    Fbox box;
};

// Of a tile, 64 lanes at most: what da_grass_gen.cs reads as eight numbers.
struct TileGroup
{
    int x, z;
    u32 level; // level, k << 8, flags << 16
    u32 lanes; // the first of its lanes, the tile's lanes << 16
    u32 alt; // level_alt, flags_alt << 8
    u32 bottom, top; // floats
    u32 unused;
};

struct State
{
    bool loaded{}, failed{}, active{};
    // The level: its detail slots, copied (a renderer reset recreates the detail manager and its file
    // mapping).
    xr_vector<DetailSlot> slot_copy;
    const DetailSlot* slots{};
    u32 size_x{}, size_z{};
    int offs_x{}, offs_z{};
    u8 id_profile[dm_max_objects]{}; // community + 1, 0 = not grown as blades
    // Per slot: 4 x (community + 1 in 4 bits | the id's highest palette corner in 4 bits).
    xr_vector<u32> slot_info;
    float profile_dens[da_grass_communities]{}; // the densest species' (leaves + culms) x calibration, 1/m2
    float level_hmax{};
    float max_area_width{};
    // Shaders.
    ref_shader s_args, s_ground, s_stamp, s_resolve, s_tufts, s_blade, s_blade_cut, s_head, s_shadow, s_head_shadow;
    ref_shader s_select, s_eval, s_split_args;
    // Buffers and textures.
    GpuBuffer slots_b, tables_b, groups_b, stamps_b, cells_b, refs_b, verts_b, tris_b, blades_b, heads_b, counts_b, args_b;
    // The lanes the select kernel listed and the evaluate kernel's dispatch.
    GpuBuffer list_b, split_args_b;
    gvk::ShaderResourceView* cdb_verts{};
    gvk::ShaderResourceView* cdb_tris{};
    // The counts' readback ring: written in order at staging_next, a slot pending until it is read.
    gvk::Buffer* staging[kReadbacks]{};
    bool staging_pending[kReadbacks]{};
    // The sun cascades each copy's frame generated records for (bit 0 the near one, bit 1 the middle one).
    u32 staging_cascades[kReadbacks]{};
    // This frame's (da_sun_cascade_renders: a cascade whose kept map is sampled takes no record).
    u32 cascades{3u};
    u32 staging_next{};
    u32 rebalance_frame{};
    GpuTexture ground, push[2], stamp, tufts;
    // The frame whose blades were prepared (da_grass_frame_prepare) and generated (da_grass_generate).
    u32 prepared_frame{u32(-1)}, generated_frame{u32(-1)};
    VertexStagingBuffer vb;
    IndexStagingBuffer ib;
    ref_geom geom;
    // The ground bake's cells over the slot area.
    u32 cells_x{}, cells_z{};
    Fvector2 cells_origin{};
    // The ground window: first world texel, size, texel; its contents are valid.
    int gx{}, gz{};
    u32 gsize{};
    float gtexel{1.f};
    // The ground window's heights: the lowest and their span (sixteen bits a texel, da_grass_common.h).
    float gy_lo{}, gy_span{1.f};
    bool gvalid{};
    // The tufts' window (update_tufts): first world texel; its contents are valid (false: the clumps changed).
    int tx{}, tz{};
    bool tvalid{};
    // The voxel terrain's change each of the two windows holds (da_voxel.h da_voxel_changed).
    u32 gvoxel{}, tvoxel{};
    // The push window, this frame's and the previous (ping-pong).
    int px[2]{}, pz[2]{};
    u32 pcur{};
    bool pvalid{};
    // Seconds since the last stamp, and which of the two fields holds nothing (at rest: not read).
    float pquiet{};
    bool pzero[2]{true, true};
    // Records of the bins.
    u32 records{}, heads{};
    u32 base[kBins]{}, cap[kBins]{};
    float need[kBins]{};
    bool rebalance{};
    // The frame.
    Latch latch;
    Fvector4 tables[kTabTotal]{};
    xr_vector<Tile> tiles, tiles_build; // the calc task's output and the one it builds next
    // The tiles' summaries by level and place (the calc task's), on the lattice of tile_s0.
    xr_flat_hash_map<u64, TileSummary> tile_cache;
    float tile_s0{};
    u32 tile_epoch{};
    size_t tile_kept{};
    xr_vector<TileGroup> groups; // the tiles as compute groups (expand_tiles)
    u32 group_count{}, lane_count{};
    u32 hidden{}; // the tiles in view the main view's occlusion hid this frame
    std::atomic<float> green{0.f};
    u32 preset{2};
    // The grass distance selector (r__grass_distance, the same tiers as the quality preset): with the quality preset,
    // the record budget.
    u32 distance{2};
    u32 counts_seen[kBins]{};
    u32 groups_hidden{};
    u32 overflow_frames{};
    // The record budget's pixel floor: over the buffer the blades of the whole view grow fewer and wider (the
    // pixel rule of the far field moved nearer), never dropped by the bins' windows in rings.
    float floor_k{1.f};
    // The ground tint of the frame (the terrain binders read it from any context).
    bool tint_on{};
    Fvector4 tint_xf{}, tint{}, tint2{}, canopy[16]{}, canopy_ref[16]{};
    // QA: the species every lane grows (species + 1, 0 = the communities decide).
    u32 pin{};
    // The communities' canopy colours are mixed again only when the day moves.
    float tint_day{-1000.f}, tint_ref_day{-1.f}, tint_height{-1.f}, canopy_shade[16]{};
    // The tables were filled for this day, previous day, height setting and grass visibility; upload pending.
    float tab_day{-1000.f}, tab_day_prev{-1000.f}, tab_height{-1.f}, tab_visible{-1.f};
    bool tab_upload{};
    // $user$grass_clumps (fill_clumps): filled with the canopy colours, uploaded at the next frame's prepare.
    Fvector4 clumps[16][kClumpTexels]{};
    gvk::Texture2D* clump_tex{};
    bool clump_upload{};
};

State g;

// A new table buffer (a level load) is filled and uploaded at the next latch.
bool reset_tables()
{
    g.tab_day = g.tab_day_prev = -1000.f;
    g.tab_height = g.tab_visible = -1.f;
    g.tab_upload = false;
    return true;
}
// $user$grass_cover: one CTexture for the renderer's lifetime (compiled passes keep pointers to it), its
// surface replaced per level (the water field's rule, r4_water_field.cpp).
ref_texture g_cover;
// $user$grass_clumps and $user$grass_tufts: the same rule, textures of the level's own (fill_clumps, update_tufts).
ref_texture g_clumps, g_tufts;

bool make_buffer(GpuBuffer& b, u32 bytes, u32 bind, u32 misc, const void* init)
{
    b.release();
    gvk::BufferDesc desc{};
    desc.ByteWidth = std::max((bytes + 15) & ~15u, 16u);
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.BindFlags = bind;
    desc.MiscFlags = gvk::RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS | misc;
    xr_vector<u8> padded;
    gvk::SubresourceData data{};
    if (init)
    {
        padded.assign(desc.ByteWidth, 0);
        memcpy(padded.data(), init, bytes);
        data.pSysMem = padded.data();
    }
    if (gvk::Failed(HW.pDevice->CreateBuffer(&desc, init ? &data : nullptr, &b.buf)))
        return false;
    b.bytes = desc.ByteWidth;
    if (bind & gvk::BIND_SHADER_RESOURCE)
    {
        gvk::ShaderResourceViewDesc view{};
        view.Format = gvk::FORMAT_R32_TYPELESS;
        view.ViewDimension = gvk::SRV_DIMENSION_BUFFEREX;
        view.BufferEx.Flags = gvk::BUFFEREX_SRV_FLAG_RAW;
        view.BufferEx.NumElements = desc.ByteWidth / 4;
        if (gvk::Failed(HW.pDevice->CreateShaderResourceView(b.buf, &view, &b.srv)))
            return false;
    }
    if (bind & gvk::BIND_UNORDERED_ACCESS)
    {
        gvk::UnorderedAccessViewDesc view{};
        view.Format = gvk::FORMAT_R32_TYPELESS;
        view.ViewDimension = gvk::UAV_DIMENSION_BUFFER;
        view.Buffer.Flags = gvk::BUFFER_UAV_FLAG_RAW;
        view.Buffer.NumElements = desc.ByteWidth / 4;
        if (gvk::Failed(HW.pDevice->CreateUnorderedAccessView(b.buf, &view, &b.uav)))
            return false;
    }
    return true;
}

bool make_texture(GpuTexture& t, u32 size, gvk::Format format, u32 texel_bytes, bool zero)
{
    t.release();
    gvk::Texture2DDesc desc{};
    desc.Width = desc.Height = size;
    desc.MipLevels = desc.ArraySize = 1;
    desc.Format = format;
    desc.SampleDesc.Count = 1;
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE | gvk::BIND_UNORDERED_ACCESS;
    xr_vector<u8> init;
    gvk::SubresourceData data{};
    if (zero)
    {
        init.assign(size_t(size) * size * texel_bytes, 0);
        data.pSysMem = init.data();
        data.SysMemPitch = size * texel_bytes;
    }
    if (gvk::Failed(HW.pDevice->CreateTexture2D(&desc, zero ? &data : nullptr, &t.tex)))
        return false;
    if (gvk::Failed(HW.pDevice->CreateShaderResourceView(t.tex, nullptr, &t.srv)) ||
        gvk::Failed(HW.pDevice->CreateUnorderedAccessView(t.tex, nullptr, &t.uav)))
        return false;
    t.size = size;
    return true;
}

bool compute_ready(const ref_shader& s)
{
    return s && s->E[0] && !s->E[0]->passes.empty() && s->E[0]->passes[0]->compute();
}

bool draw_ready(const ref_shader& s)
{
    return s && s->E[0] && !s->E[0]->passes.empty() && s->E[0]->passes[0]->program->sh;
}

// Every shader of the blades ships with the content: an install with older shaders has none of them,
// and compiling a missing file is fatal.
constexpr pcstr kShaderFiles[] = {"da_grass_gen.cs", "da_grass_select.cs", "da_grass_eval.cs", "da_grass_split_args.cs",
    "da_grass_args.cs", "da_grass_ground.cs", "da_grass_tufts.cs",
    "da_grass_push_stamp.cs", "da_grass_push_resolve.cs", "da_grass_blade.vs", "da_grass_head.vs", "da_grass_shadow.vs",
    "da_grass_head_shadow.vs", "da_grass_blade.ps", "da_grass_blade_cut.ps", "da_grass_head.ps"};

bool shaders_present()
{
    for (pcstr file : kShaderFiles)
        if (!shader_file_exists(file))
            return false;
    return true;
}

bool create_shaders()
{
    static CBlender_da_grass_compute b_args("da_grass_args", false),
        b_ground("da_grass_ground", false), b_tufts("da_grass_tufts", false), b_stamp("da_grass_push_stamp", false),
        b_resolve("da_grass_push_resolve", false), b_select("da_grass_select", true), b_eval("da_grass_eval", true),
        b_split_args("da_grass_split_args", false);
    static CBlender_da_grass_draw b_blade("da_grass_blade", "da_grass_blade", false),
        b_blade_cut("da_grass_blade", "da_grass_blade_cut", false), b_head("da_grass_head", "da_grass_head", false),
        b_shadow("da_grass_shadow", "null", true), b_head_shadow("da_grass_head_shadow", "null", true);
    g.s_args.create(&b_args, "r2" DELIMITER "da_grass_args");
    g.s_select.create(&b_select, "r2" DELIMITER "da_grass_select");
    g.s_eval.create(&b_eval, "r2" DELIMITER "da_grass_eval");
    g.s_split_args.create(&b_split_args, "r2" DELIMITER "da_grass_split_args");
    g.s_ground.create(&b_ground, "r2" DELIMITER "da_grass_ground");
    g.s_tufts.create(&b_tufts, "r2" DELIMITER "da_grass_tufts");
    g.s_stamp.create(&b_stamp, "r2" DELIMITER "da_grass_push_stamp");
    g.s_resolve.create(&b_resolve, "r2" DELIMITER "da_grass_push_resolve");
    g.s_blade.create(&b_blade, "r2" DELIMITER "da_grass_blade");
    g.s_blade_cut.create(&b_blade_cut, "r2" DELIMITER "da_grass_blade_cut");
    g.s_head.create(&b_head, "r2" DELIMITER "da_grass_head");
    g.s_shadow.create(&b_shadow, "r2" DELIMITER "da_grass_shadow");
    g.s_head_shadow.create(&b_head_shadow, "r2" DELIMITER "da_grass_head_shadow");
    return compute_ready(g.s_select) && compute_ready(g.s_eval) && compute_ready(g.s_split_args) &&
        compute_ready(g.s_args) && compute_ready(g.s_ground) && compute_ready(g.s_tufts) &&
        compute_ready(g.s_stamp) && compute_ready(g.s_resolve) && draw_ready(g.s_blade) && draw_ready(g.s_blade_cut) &&
        draw_ready(g.s_head) && draw_ready(g.s_shadow) && draw_ready(g.s_head_shadow);
}

// A strip of `pairs` pairs and a tip as a triangle list (local vertex ids).
void strip_triangles(xr_vector<u16>& out, u32 first_vertex, u32 pairs)
{
    for (u32 p = 0; p + 1 < pairs; ++p)
    {
        const u16 a = u16(first_vertex + 2 * p);
        out.insert(out.end(), {a, u16(a + 1), u16(a + 2), u16(a + 1), u16(a + 3), u16(a + 2)});
    }
    const u16 last = u16(first_vertex + 2 * (pairs - 1));
    out.insert(out.end(), {last, u16(last + 1), u16(first_vertex + 2 * pairs)});
}

// The static geometry of every vertex class: an index list of 32 blades each, values blade x V + local;
// the vertex stream is a placeholder (the vertex shaders read SV_VertexID only).
bool create_geometry()
{
    struct Shape
    {
        u32 verts;
        u32 core_pairs;
        u32 branches, branch_pairs;
    };
    constexpr Shape shapes[vcCount] = {{13, 6, 0, 0}, {7, 3, 0, 0}, {3, 1, 0, 0}, {3 * kCopies, 1, kCopies - 1, 1},
        {43, 6, 6, 2}, {13, 3, 2, 1}};
    xr_vector<u16> indices;
    for (u32 c = 0; c < vcCount; ++c)
    {
        xr_vector<u16> one;
        strip_triangles(one, 0, shapes[c].core_pairs);
        const u32 core_v = 2 * shapes[c].core_pairs + 1;
        for (u32 j = 0; j < shapes[c].branches; ++j)
            strip_triangles(one, core_v + j * (2 * shapes[c].branch_pairs + 1), shapes[c].branch_pairs);
        g_vclass[c] = {shapes[c].verts, u32(one.size()) * 32, u32(indices.size())};
        for (u32 blade = 0; blade < 32; ++blade)
            for (const u16 i : one)
                indices.push_back(u16(blade * shapes[c].verts + i));
    }
    static const VertexElement decl[] = {{0, 0, gvk::DECLTYPE_FLOAT1, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_POSITION, 0}, gvk::DECL_END()};
    const u32 verts = 32 * 43;
    const xr_vector<float> zero(verts, 0.f);
    g.vb.Create(verts * sizeof(float));
    memcpy(g.vb.Map(), zero.data(), verts * sizeof(float));
    g.vb.Unmap(true);
    g.ib.Create(indices.size() * sizeof(u16));
    memcpy(g.ib.Map(), indices.data(), indices.size() * sizeof(u16));
    g.ib.Unmap(true);
    g.geom.create(decl, g.vb, g.ib);
    return bool(g.geom);
}

// The bins' windows of the blade and head buffers: shares of each buffer by what the bins needed.
void layout_bins(const float (&need)[kBins])
{
    float sum_b = 0.f, sum_h = 0.f;
    for (u32 b = 0; b < kBins; ++b)
        (bin_is_head(b) ? sum_h : sum_b) += need[b];
    u32 at_b = 0, at_h = 0;
    for (u32 b = 0; b < kBins; ++b)
    {
        const bool head = bin_is_head(b);
        const u32 total = head ? g.heads : g.records;
        const float sum = head ? sum_h : sum_b;
        u32 cap = sum <= 0.f ? 0u : u32(float(total) * need[b] / sum);
        cap &= ~31u;
        u32& at = head ? at_h : at_b;
        g.base[b] = at;
        g.cap[b] = cap;
        at += cap;
    }
}

// The record budget: a longer reach than the quality preset's needs its distance tier's windows.
const PresetColumns& budget_columns() { return g_grass_presets->columns[std::max(g.preset, g.distance)]; }

bool create_bins()
{
    const PresetColumns& p = budget_columns();
    g.records = p.records;
    g.heads = p.heads;
    if (!make_buffer(g.blades_b, g.records * kRec, gvk::BIND_SHADER_RESOURCE | gvk::BIND_UNORDERED_ACCESS, 0, nullptr) ||
        !make_buffer(g.heads_b, g.heads * kHeadRec, gvk::BIND_SHADER_RESOURCE | gvk::BIND_UNORDERED_ACCESS, 0, nullptr))
        return false;
    for (u32 b = 0; b < kBins; ++b)
        g.need[b] = kBinShare[b];
    layout_bins(g.need);
    g.rebalance = false;
    g.floor_k = 1.f;
    return true;
}

void release_all()
{
    g.s_select.destroy();
    g.s_eval.destroy();
    g.s_split_args.destroy();
    g.s_args.destroy();
    g.s_ground.destroy();
    g.s_tufts.destroy();
    g.s_stamp.destroy();
    g.s_resolve.destroy();
    g.s_blade.destroy();
    g.s_blade_cut.destroy();
    g.s_head.destroy();
    g.s_shadow.destroy();
    g.s_head_shadow.destroy();
    for (GpuBuffer* b : {&g.slots_b, &g.tables_b, &g.groups_b, &g.stamps_b, &g.cells_b, &g.refs_b, &g.verts_b, &g.tris_b,
             &g.blades_b, &g.heads_b, &g.counts_b, &g.args_b, &g.list_b, &g.split_args_b})
        b->release();
    for (gvk::Buffer*& s : g.staging)
        _RELEASE(s);
    g.ground.release();
    g.push[0].release();
    g.push[1].release();
    g.stamp.release();
    g.tufts.release();
    if (g.geom)
        g.geom.destroy();
    if (g.ib.IsValid())
        g.ib.Release();
    if (g.vb.IsValid())
        g.vb.Release();
    if (g_cover)
        g_cover->surface_set(nullptr);
    if (g_clumps)
        g_clumps->surface_set(nullptr);
    if (g_tufts)
        g_tufts->surface_set(nullptr);
    _RELEASE(g.clump_tex);
    // Every file-scope value belongs to one level (second-load bugs): the next one starts from scratch.
    const u32 preset = g.preset, distance = g.distance;
    const bool failed = g.failed;
    g.~State();
    new (&g) State();
    g.preset = preset;
    g.distance = distance;
    g.failed = failed;
}

// The level's collision triangles that can be grass ground (up-facing, not passable) bucketed into
// 4 m cells over the slots that hold blade grass; the triangle SRVs of da_ground (one upload for snow
// and grass) when they are the CDB's, else an upload of our own in the same format.
bool create_ground_cells()
{
    CDB::MODEL* model = g_pWorld->ObjectSpace.GetStaticModel();
    const CDB::TRI* tris = g_pWorld->ObjectSpace.GetStaticTris();
    const Fvector* verts = g_pWorld->ObjectSpace.GetStaticVerts();
    if (!model || !tris || !verts)
        return false;
    const u32 tri_count = u32(model->get_tris_count());
    const u32 vert_count = u32(model->get_verts_count());

    g.cells_origin.set(-float(g.offs_x) * DETAIL_SLOT_SIZE, -float(g.offs_z) * DETAIL_SLOT_SIZE);
    g.cells_x = std::max(u32(std::ceil(float(g.size_x) * DETAIL_SLOT_SIZE / kCell)), 1u);
    g.cells_z = std::max(u32(std::ceil(float(g.size_z) * DETAIL_SLOT_SIZE / kCell)), 1u);
    xr_vector<u8> cell_grass(size_t(g.cells_x) * g.cells_z, 0);
    for (u32 z = 0; z < g.size_z; ++z)
        for (u32 x = 0; x < g.size_x; ++x)
        {
            if ((g.slot_info[size_t(z) * g.size_x + x] & 0x0F0F0F0Fu) == 0)
                continue;
            const u32 cx = std::min(u32(float(x) * DETAIL_SLOT_SIZE / kCell), g.cells_x - 1);
            const u32 cz = std::min(u32(float(z) * DETAIL_SLOT_SIZE / kCell), g.cells_z - 1);
            cell_grass[size_t(cz) * g.cells_x + cx] = 1;
        }

    xr_vector<u8> passable(1u << 14, 0);
    const u32 materials = std::min(u32(GMLib.CountMaterial()), u32(passable.size()));
    for (u32 m = 0; m < materials; ++m)
        if (const SGameMtl* mtl = GMLib.GetMaterialByIdx(u16(m)))
            passable[m] = mtl->Flags.test(SGameMtl::flPassable) ? 1 : 0;

    xr_vector<u32> cells(size_t(g.cells_x) * g.cells_z * 2, 0);
    const auto for_cells = [&](u32 t, const auto& fn) {
        const CDB::TRI& T = tris[t];
        if (passable[T.face.material])
            return;
        const Fvector &a = verts[T.verts[0]], &b = verts[T.verts[1]], &c = verts[T.verts[2]];
        // The culled downward ray of the stock rule hits up-facing triangles only.
        const float ny = (b.z - a.z) * (c.x - a.x) - (b.x - a.x) * (c.z - a.z);
        if (ny <= 1e-5f)
            return;
        const float x0 = std::min({a.x, b.x, c.x}) - g.cells_origin.x, x1 = std::max({a.x, b.x, c.x}) - g.cells_origin.x;
        const float z0 = std::min({a.z, b.z, c.z}) - g.cells_origin.y, z1 = std::max({a.z, b.z, c.z}) - g.cells_origin.y;
        const int cx0 = std::max(iFloor(x0 / kCell), 0), cx1 = std::min(iFloor(x1 / kCell), int(g.cells_x) - 1);
        const int cz0 = std::max(iFloor(z0 / kCell), 0), cz1 = std::min(iFloor(z1 / kCell), int(g.cells_z) - 1);
        for (int cz = cz0; cz <= cz1; ++cz)
            for (int cx = cx0; cx <= cx1; ++cx)
            {
                const size_t cell = size_t(cz) * g.cells_x + size_t(cx);
                if (cell_grass[cell])
                    fn(cell);
            }
    };
    for (u32 t = 0; t < tri_count; ++t)
        for_cells(t, [&cells](size_t cell) { ++cells[cell * 2 + 1]; });
    u32 refs_total = 0;
    for (size_t i = 0; i < cells.size() / 2; ++i)
    {
        cells[i * 2] = refs_total;
        refs_total += cells[i * 2 + 1];
        cells[i * 2 + 1] = 0;
    }
    xr_vector<u32> refs(std::max(refs_total, 1u), 0);
    for (u32 t = 0; t < tri_count; ++t)
        for_cells(t, [&cells, &refs, t](size_t cell) { refs[cells[cell * 2] + cells[cell * 2 + 1]++] = t; });
    if (!make_buffer(g.cells_b, u32(cells.size() * 4), gvk::BIND_SHADER_RESOURCE, 0, cells.data()) ||
        !make_buffer(g.refs_b, u32(refs.size() * 4), gvk::BIND_SHADER_RESOURCE, 0, refs.data()))
        return false;

    DaGroundCdb cdb;
    if (da_ground_cdb(cdb) && cdb.verts && cdb.tris && cdb.tri_count == tri_count)
    {
        g.cdb_verts = cdb.verts;
        g.cdb_tris = cdb.tris;
    }
    else
    {
        xr_vector<u32> tri_rows(size_t(tri_count) * 4);
        for (u32 t = 0; t < tri_count; ++t)
        {
            const CDB::TRI& T = tris[t];
            tri_rows[size_t(t) * 4 + 0] = T.verts[0];
            tri_rows[size_t(t) * 4 + 1] = T.verts[1];
            tri_rows[size_t(t) * 4 + 2] = T.verts[2];
            tri_rows[size_t(t) * 4 + 3] = T.face.material | (passable[T.face.material] ? (1u << 16) : 0u);
        }
        if (!make_buffer(g.verts_b, vert_count * 12, gvk::BIND_SHADER_RESOURCE, 0, verts) ||
            !make_buffer(g.tris_b, u32(tri_rows.size() * 4), gvk::BIND_SHADER_RESOURCE, 0, tri_rows.data()))
            return false;
        g.cdb_verts = g.verts_b.srv;
        g.cdb_tris = g.tris_b.srv;
    }
    Msg("* [grass] ground bake: %u x %u cells of %.0f m, %u triangle references", g.cells_x, g.cells_z, kCell, refs_total);
    return true;
}

// The grass cover map of the terrain tint: per slot r = blade grass (the stand's presence: its palette weight
// against the community's full-presence alpha), g = herbs and b = shrubs still drawn as cards, a = the dominant
// community / 15. Unknown content contributes nothing, so a mod's grass is never tinted.
void publish_cover(const CDetailManager& dm)
{
    xr_vector<u32> texels(size_t(g.size_x) * g.size_z, 0);
    for (size_t i = 0; i < texels.size(); ++i)
    {
        const DetailSlot& s = g.slots[i];
        const u32 ids[4] = {s.id0, s.id1, s.id2, s.id3};
        float r = 0.f, gr = 0.f, b = 0.f, best = 0.f;
        u32 dominant = 0;
        for (u32 k = 0; k < 4; ++k)
        {
            if (ids[k] == DetailSlot::ID_Empty || ids[k] >= dm.objects.size())
                continue;
            const DetailPalette& pal = s.palette[k];
            const float a = float(pal.a0 + pal.a1 + pal.a2 + pal.a3) / 60.f;
            const u32 cls = dm.objects[ids[k]]->m_class;
            if (const u32 c1 = g.id_profile[ids[k]])
            {
                const DaGrassCommunity& C = da_season_data().communities[c1 - 1u];
                r += a / std::max(C.presence, 0.05f) * C.cover;
                if (a > best)
                {
                    best = a;
                    dominant = c1 - 1u;
                }
            }
            else if (cls == dcForb || cls == dcHerb || cls == dcFern || cls == dcHorsetail)
                gr += a;
            else if (cls == dcShrub)
                b += a;
        }
        const auto q = [](float v) { return u32(std::clamp(v, 0.f, 1.f) * 255.f + 0.5f); };
        texels[i] = q(r) | (q(gr) << 8) | (q(b) << 16) | (q(float(dominant) / 15.f) << 24);
    }
    gvk::Texture2DDesc desc{};
    desc.Width = g.size_x;
    desc.Height = g.size_z;
    desc.MipLevels = desc.ArraySize = 1;
    desc.Format = gvk::FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = gvk::USAGE_IMMUTABLE;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE;
    const gvk::SubresourceData data{texels.data(), g.size_x * 4, 0};
    gvk::Texture2D* surface = nullptr;
    if (gvk::Failed(HW.pDevice->CreateTexture2D(&desc, &data, &surface)) || !surface)
        return;
    if (!g_cover)
        g_cover = RImplementation.Resources->_CreateTexture("$user$grass_cover");
    g_cover->surface_set(surface);
    _RELEASE(surface);

    // The clumps' table, one row per community; filled by fill_tint, uploaded by the frame's prepare.
    desc.Width = kClumpTexels;
    desc.Height = 16;
    desc.Format = gvk::FORMAT_R32G32B32A32_FLOAT;
    desc.Usage = gvk::USAGE_DEFAULT;
    _RELEASE(g.clump_tex);
    if (gvk::Failed(HW.pDevice->CreateTexture2D(&desc, nullptr, &g.clump_tex)) || !g.clump_tex)
        return;
    if (!g_clumps)
        g_clumps = RImplementation.Resources->_CreateTexture("$user$grass_clumps");
    g_clumps->surface_set(g.clump_tex);
    g.clump_upload = true;
}
} // namespace

namespace
{
// ---- Tables of the frame -----------------------------------------------------------------------------
float curve_or(const DaSeasonCurve& c, float day, float fallback) { return c.n ? c.at(day) : fallback; }

Fvector3 linear_of(u32 srgb)
{
    return {srgb_to_linear(float((srgb >> 16) & 255u) / 255.f), srgb_to_linear(float((srgb >> 8) & 255u) / 255.f),
        srgb_to_linear(float(srgb & 255u) / 255.f)};
}

// A season key list the data does not have: a summer meadow.
struct GrassSeason
{
    float key[gkCount];
    Fvector3 colour[gcCount]; // linear
    float old_heads_from, old_heads_last, old_heads_lost;

    void Read(const Tuning::Section& in)
    {
        for (u32 k = 0; k < gkCount; ++k)
            in(key[k], kKeyNames[k][0]);
        for (u32 c = 0; c < gcCount; ++c)
        {
            string64 name;
            xr_sprintf(name, "%s_color", kColourNames[c]);
            xr_string srgb;
            in(srgb, name);
            colour[c] = linear_of(u32(strtoul(srgb.c_str(), nullptr, 0)));
        }
        in(old_heads_from, "old_heads_from");
        in(old_heads_last, "old_heads_last");
        in(old_heads_lost, "old_heads_lost");
    }
};
const Tuning::Table<GrassSeason> g_grass_season{"engine_grass_season"};

// The season block of profile p at `day` (r3\da_grass_common.h grass_seas).
void fill_season(u32 p, float day, Fvector4* rows, float grass_visible)
{
    const DaGrassKeys& k = g_data.keys[p];
    const GrassSeason& plain = *g_grass_season;
    float v[gkCount];
    for (u32 i = 0; i < gkCount; ++i)
        v[i] = std::max(curve_or(k.s[i], day, plain.key[i]), 0.f);
    // Old heads ride on last season's thatch culms after the rollover: the December head share, weathering
    // away month by month (the window ends with the new season's heads).
    const float since_dec = da_season_wrap(day - plain.old_heads_from) / 30.42f;
    const float old_heads = since_dec < plain.old_heads_last ? curve_or(k.s[gkHeads], plain.old_heads_from, 0.f) *
            std::min(v[gkThatch], 1.f) * std::max(1.f - plain.old_heads_lost * since_dec, 0.f) : 0.f;
    rows[0].set(std::min(v[gkNewGrowth], 1.f), std::min(v[gkGreen], 1.f), std::min(v[gkCohortGreen], 1.f), std::min(v[gkThatch], 1.f));
    rows[1].set(std::min(v[gkThatchLodge], 1.f), std::min(v[gkStrawLodge], 1.f), std::min(v[gkHeads], 1.f), std::min(v[gkSeedStage], 1.f));
    rows[2].set(std::min(v[gkTipDry], 1.f), std::min(v[gkWet], 1.f), std::min(v[gkFrost], 1.f), v[gkDensity]);
    rows[3].set(std::min(v[gkFlood], 1.f), std::min(v[gkFloodIce], 1.f),
        g_data.profiles[p].winter_stand > 0.5f ? 1.f : grass_visible, old_heads);
    for (u32 c = 0; c < gcCount; ++c)
    {
        const Fvector3 col = k.c[c].empty() ? plain.colour[c] : k.c[c].at(day);
        rows[4 + c].set(std::max(col.x, 0.f), std::max(col.y, 0.f), std::max(col.z, 0.f), 0.f);
    }
    // The stand's disorder rides in the colour rows' spare lanes.
    rows[4].w = std::min(v[gkWear], 1.f);
    rows[5].w = std::min(v[gkLaid], 1.f);
}

// How far a tile's blades reach past it (m): the lanes' jitter and clump pull, and a laid blade's length (the tallest
// of the level's, hmax, at the steepest it is laid).
float tile_margin(float hmax) { return 1.f + 0.8f * hmax; }

// Short or fine graminoid leaves fold two into one strip (GoT); r__detail_height enters, low grass folds more.
bool species_folds(const DaGrassProfile& P, float height) { return P.form < 0.5f && P.leaf_h[1] * height < P.fold_h; }

// The lanes per m2 a species needs at full density (a folded strip is one lane for two leaves), calibrated.
float species_lanes(const DaGrassProfile& P, float height)
{
    return std::max(P.density_leaf * (species_folds(P, height) ? 0.5f : 1.f) + P.density_culm, 0.f) * P.density_cal;
}

// The species block p (r3\da_grass_common.h grass_prof).
void fill_profile(u32 p, Fvector4* r, float height)
{
    const DaGrassProfile& P = g_data.profiles[p];
    for (u32 i = 0; i < kProfF4; ++i)
        r[i].set(0.f, 0.f, 0.f, 0.f);
    if (!P.used)
        return;
    const GrassLight& light = *g_grass_light;
    const GrassMotion& motion = *g_grass_motion;
    const bool graminoid = P.form < 0.5f;
    r[0].set(P.leaf_h[0], P.leaf_h[1], P.leaf_w[0], P.leaf_w[1]);
    r[1].set(P.culm_h[0], P.culm_h[1], P.culm_w[0], P.culm_w[1]);
    r[2].set(deg2rad(P.leaf_tilt[0]), deg2rad(P.leaf_tilt[1]), deg2rad(P.culm_tilt[0]), deg2rad(P.culm_tilt[1]));
    r[3].set(P.leaf_bend[0], P.leaf_bend[1], P.culm_bend[0], P.culm_bend[1]);
    r[4].set(P.leaf_droop[0], P.leaf_droop[1], P.leaf_stiff, P.culm_stiff);
    r[5].set(P.clump_cell, P.clump_pull, P.clump_face_away, P.cover);
    // Lanes per m2 and the culms' share of them: a folded strip is one lane for two leaves.
    const bool folded = species_folds(P, height);
    const float lanes = std::max(P.density_leaf * (folded ? 0.5f : 1.f) + P.density_culm, 0.f);
    r[6].set(lanes * P.density_cal, lanes > 0.f ? P.density_culm / lanes : 0.f, P.culm_leaves, folded ? 1.f : 0.f);
    r[7].set(P.head_share, deg2rad(P.head_nod[0]), deg2rad(P.head_nod[1]), P.culm_knee);
    // Fold yaw, shade response, clump facing coherence.
    r[8].set(deg2rad(light.fold), P.shade_density, P.shade_height, light.facing);
    r[9].set(P.tussock_h[0], P.tussock_h[1], P.tussock_share, P.tussock_r);
    r[10].set(P.head_type, P.head_len[0], P.head_len[1], P.head_grain);
    r[11].set(P.head_w[0], P.head_w[1], P.head_branches, P.head_petals);
    // Head opening (degrees, the head vertex shader converts), bob of the vertex shader (amplitude per unit of
    // wind, rad/s): a light flutter on top of the lean (the old 0.12 at 4.5 rad/s read as the whole meadow
    // rocking); a forb's stem is stiffer still.
    r[12].set(P.head_open[0], P.head_open[1], graminoid ? motion.flutter : motion.forb_flutter, motion.flutter_rate);
    // Wind gain on the stock tuft bend, bend gain, push gain, downhill lean. The stock wave was tuned for
    // short wide tufts; tall thin blades carry less of it.
    r[13].set(motion.wind, motion.bend, motion.push, motion.downhill);
    // Gloss live / dead, translucency root / tip (GoT slide 38 read). The gloss scales the sun's specular
    // five times over (combine_1.ps) on a dark albedo: above a few hundredths it paints the blades white.
    r[14].set(light.gloss, light.gloss_dead, light.through_root, light.through_tip);
    for (u32 i = 0; i < 4; ++i)
        r[15 + i].set(P.seed_ramp[i].x, P.seed_ramp[i].y, P.seed_ramp[i].z, 0.f);
    r[19].set(light.even_height, P.outline, P.form, P.head_velvet);
    // The basal pairs: shape, and how many a leaf lane carries (leaf lanes are records of one leaf, or of
    // two in a folded profile; a basal record is always a pair).
    r[20].set(P.basal_h[0], P.basal_h[1], P.basal_w[0], P.basal_w[1]);
    r[21].set(deg2rad(P.basal_tilt[0]), deg2rad(P.basal_tilt[1]), P.basal_bend[0], P.basal_bend[1]);
    const float leaf_records = P.density_leaf * (folded ? 0.5f : 1.f);
    const float basal_per_leaf = (graminoid && leaf_records > 0.f) ? std::max(P.density_basal, 0.f) * 0.5f / leaf_records : 0.f;
    r[22].set(P.basal_droop[0], P.basal_droop[1], std::min(basal_per_leaf, 3.f), deg2rad(P.clump_lean));
    r[23].set(P.cauline_h[0], P.cauline_h[1], P.cauline_w[0], P.cauline_w[1]);
    r[24].set(deg2rad(P.cauline_tilt[0]), deg2rad(P.cauline_tilt[1]), P.cauline_span[0], P.cauline_span[1]);
    r[25].set(P.cauline_taper, P.cauline_arrange, P.cauline_bend, P.cauline_droop);
    r[26].set(P.stem_tint.x, P.stem_tint.y, P.stem_tint.z, P.dead_vary);
    // The widest a lane of the species can be for the pixel rule (da_grass_gen.cs's early out): a leaf, or a stem
    // with its leaves and head over its shortest height (a head over a third of it, the stem growing in spring).
    // (The shortest stem: a runt of the lowest tuft of the lowest patch, da_grass_gen.cs's spread of the heights.)
    const float stem_h = std::max(P.culm_h[0] * 0.6f * (1.f - P.height_var) * (1.f - 0.6f * P.height_var), 0.05f);
    const float stem = P.culm_w[1] + P.culm_leaves * P.cauline_h[1] * P.cauline_w[1] / stem_h +
        P.head_w[1] * 0.6f * P.head_len[1] / std::max(0.3f * stem_h, 0.05f);
    r[27].set(1.2f * std::max(P.leaf_w[1], P.density_culm > 0.f ? stem : 0.f), std::max(P.water_depth, 0.f),
        deg2rad(P.leaf_arch), 0.f);
    // The stand's disorder.
    r[28].set(P.leaf_splay[0], deg2rad(P.leaf_splay[1]), P.leaf_fold[0], P.leaf_fold[1]);
    r[29].set(P.leaf_twist, deg2rad(P.leaf_curl), P.leaf_sweep, 0.f);
    r[30].set(P.culm_lean[0], deg2rad(P.culm_lean[1]), P.culm_snap, P.culm_wave);
    r[31].set(P.height_var, P.runts, P.laid, deg2rad(P.stand_set));
}

// The community block c (r3\da_grass_common.h grass_comm): the species ids ride as raw bits.
void fill_community(u32 c, Fvector4* r)
{
    for (u32 i = 0; i < kCommF4; ++i)
        r[i].set(0.f, 0.f, 0.f, 0.f);
    if (c >= da_grass_communities || !g_data.communities[c].used)
        return;
    const DaGrassCommunity& C = g_data.communities[c];
    r[0].set(C.patch, C.scattered, float(C.count), C.presence);
    float cum[da_community_species];
    float acc = 0.f;
    for (u32 i = 0; i < da_community_species; ++i)
    {
        acc += i < C.count ? C.share[i] : 0.f;
        cum[i] = i + 1 >= C.count ? 1.f : acc;
    }
    r[1].set(cum[0], cum[1], cum[2], cum[3]);
    r[2].set(cum[4], cum[5], cum[6], cum[7]);
    // The forbs' block: cumulative scattered shares and patch areas (the generation finds a lane's forb in them),
    // the share of the lanes each takes in its patches, and the largest of those (lanes above it skip the patch).
    float scattered[da_community_forbs], area[da_community_forbs], dense[da_community_forbs], dense_max = 0.f;
    float sum_s = 0.f, sum_a = 0.f;
    u32 forb_ids[4]{};
    for (u32 f = 0; f < da_community_forbs; ++f)
    {
        const bool used = f < C.forbs;
        sum_s += used ? C.forb_scattered[f] : 0.f;
        sum_a += used ? C.forb_area[f] : 0.f;
        scattered[f] = used ? sum_s : 2.f;
        area[f] = used ? sum_a : 2.f;
        dense[f] = used ? C.forb_dense[f] : 0.f;
        dense_max = std::max(dense_max, dense[f]);
        if (used)
            forb_ids[f >> 2] |= u32(C.forb[f]) << ((f & 3) * 8);
    }
    u32 words[4]{};
    for (u32 i = 0; i < C.count; ++i)
        words[i >> 2] |= u32(C.species[i]) << ((i & 3) * 8);
    words[2] = C.forbs;
    memcpy(&words[3], &dense_max, sizeof(float));
    memcpy(&r[3], words, sizeof(words));
    r[4].set(C.litter, C.litter_h[0], C.litter_h[1], C.litter_w);
    r[5].set(C.forb_patch, std::clamp(C.cover, 0.f, 1.f), sum_s, sum_a);
    memcpy(&r[6], forb_ids, sizeof(forb_ids));
    for (u32 i = 0; i < 4; ++i)
    {
        r[7 + i].set(scattered[4 * i], scattered[4 * i + 1], scattered[4 * i + 2], scattered[4 * i + 3]);
        r[11 + i].set(area[4 * i], area[4 * i + 1], area[4 * i + 2], area[4 * i + 3]);
        r[15 + i].set(dense[4 * i], dense[4 * i + 1], dense[4 * i + 2], dense[4 * i + 3]);
    }
}

void fill_tables(float day, float day_prev, float height, float grass_visible)
{
    for (u32 p = 0; p < da_grass_species; ++p)
    {
        fill_profile(p, &g.tables[p * kProfF4], height);
        fill_season(p, day, &g.tables[kTabSeas + p * kSeasF4], grass_visible);
        fill_season(p, day_prev, &g.tables[kTabSeasPrev + p * kSeasF4], grass_visible);
    }
    for (u32 c = 0; c < kCommRows; ++c)
        fill_community(c, &g.tables[kTabComm + c * kCommF4]);
    u32 ids[dm_max_objects]{};
    for (u32 i = 0; i < dm_max_objects; ++i)
        ids[i] = g.id_profile[i];
    memcpy(&g.tables[kTabIds], ids, sizeof(ids));
}

// The canopy colour of species p at the day (linear): its live, thatch and dead shares.
Fvector3 species_canopy(u32 p, float day)
{
    const DaGrassKeys& k = g_data.keys[p];
    const float green = std::clamp(curve_or(k.s[gkGreen], day, 1.f), 0.f, 1.f);
    const float thatch = std::clamp(curve_or(k.s[gkThatch], day, 0.f), 0.f, 1.f - green);
    const float dead = std::max(1.f - green - thatch, 0.f);
    const auto colour = [&k, day](u32 c) { return k.c[c].empty() ? g_grass_season->colour[c] : k.c[c].at(day); };
    const Fvector3 live = colour(gcLive), th = colour(gcThatch), ye = colour(gcYellowing), st = colour(gcStraw);
    const float yellowing = g_grass_ground->dead_yellowing, straw = g_grass_ground->dead_straw;
    Fvector3 c;
    c.set(green * live.x + thatch * th.x + dead * (yellowing * ye.x + straw * st.x),
        green * live.y + thatch * th.y + dead * (yellowing * ye.y + straw * st.y),
        green * live.z + thatch * th.z + dead * (yellowing * ye.z + straw * st.z));
    return c;
}

// The blades' reach for the detail radius R_detail: of_radius x R_detail, the cover thinning past d2 as 1 / sqrt(1 + x^2)
// down to cover_at_radius at R_detail: smooth at d2, no step anywhere, a long gentle tail. r__dbg_grass 256: the stock
// reach (QA).
struct Reach
{
    float R, d2, taper_inv;
};

float taper_cover(float d, float d2, float inv)
{
    const float x = std::max(d - d2, 0.f) * inv;
    return 1.f / std::sqrt(1.f + x * x);
}

// The radius is the console's, not the loaded detail manager's: the grass distance row moves the blades at once, the
// stock cards at their next reload.
Reach blade_reach()
{
    const GrassReach& rules = *g_grass_reach;
    const float R = std::max(dm_current_fade, rules.least_radius);
    const PresetColumns& preset = g_grass_presets->columns[g.preset];
    const float d2 = std::clamp(preset.d2, std::min(preset.d1, R) + 1.f, std::max(R, std::min(preset.d1, R) + 1.f));
    if (ps_r__dbg_grass & 256)
        return {R, d2, 0.f};
    const float x = std::sqrt(1.f / (rules.cover_at_radius * rules.cover_at_radius) - 1.f);
    return {rules.of_radius * R, d2, R > d2 ? x / (R - d2) : 0.f};
}

// The clumps of every community's graminoids for the sky occlusion of the ground at the foot of the tufts
// (deffer_impl_flat.ps s_grass_clumps): the patch size, scattered share and species count with the mean occlusion
// of the ground under the stand, the cumulative shares (fill_community's), and per species its clump cell, cover,
// the reach of a tuft's shade (the clump's lanes pulled into it, its leaves spreading over a part of their height)
// and its depth (the standing growth or lodged thatch against a full sward, as the litter's shade), its index.
void fill_clumps(float day, float height)
{
    const GrassShade& rules = *g_grass_shade;
    for (u32 c = 0; c < 16; ++c)
    {
        Fvector4* row = g.clumps[c];
        for (u32 i = 0; i < kClumpTexels; ++i)
            row[i].set(0.f, 0.f, 0.f, 0.f);
        if (c >= da_grass_communities || !g_data.communities[c].used)
            continue;
        const DaGrassCommunity& C = g_data.communities[c];
        float acc = 0.f, mean = 0.f;
        float cum[da_community_species];
        for (u32 i = 0; i < da_community_species; ++i)
        {
            acc += i < C.count ? C.share[i] : 0.f;
            cum[i] = i + 1 >= C.count ? 1.f : acc;
        }
        for (u32 i = 0; i < C.count; ++i)
        {
            const u32 p = C.species[i];
            const DaGrassProfile& P = g_data.profiles[p];
            const DaGrassKeys& k = g_data.keys[p];
            const float growth = std::max(curve_or(k.s[gkNewGrowth], day, 1.f), rules.thatch * curve_or(k.s[gkThatch], day, 0.f));
            const float top = (P.form < 0.5f ? P.leaf_h[1] : rules.stem_leaves * P.culm_h[1]) * growth * height;
            const float cell = std::max(P.clump_cell, 0.02f);
            const float reach = std::max(rules.tuft * cell * (1.f - P.clump_pull) + rules.spread * top, 0.02f);
            const float depth = std::clamp(top / rules.full_height, 0.f, 1.f);
            row[3 + 2 * i].set(cell, std::clamp(P.cover, 0.f, 1.f), reach, depth);
            row[4 + 2 * i].set(float(p), 0.f, 0.f, 0.f);
            // A grown clump's (1 - (d / reach)^2)^2 over its cell: pi reach^2 / 3 of it.
            mean += C.share[i] * std::clamp(P.cover, 0.f, 1.f) * depth * std::min(PI * reach * reach / (3.f * cell * cell), 1.f);
        }
        row[0].set(C.patch, C.scattered, float(C.count), mean * (1.f - C.forb_total()));
        row[1].set(cum[0], cum[1], cum[2], cum[3]);
        row[2].set(cum[4], cum[5], cum[6], cum[7]);
    }
    g.clump_upload = true;
    g.tvalid = false;
}

// The ground tint of the frame: cover map transform, strength and fade, where the basal pairs fade out
// (the ground under the blades turns from their litter to the stand's under-layer there), the canopy colour
// of every community at the day (its species by their shares; w = grass_visible) and at the reference day of
// the latched terrain folder (G-buffer albedo space, as the terrain textures store it; w = how deep the shade
// under the community's blades is now: their standing growth or lodged thatch against a full sward, times
// their cover).
void fill_tint(float day, float R, float grass_visible, float height)
{
    g.tint_on = g.loaded && g_cover;
    if (!g.tint_on)
        return;
    g.tint_xf.set(0.5f / float(g.size_x), 0.5f / float(g.size_z), float(g.offs_x) / float(g.size_x),
        float(g.offs_z) / float(g.size_z));
    const DaGroundTintData& t = g_data.tint;
    g.tint.set(t.near_k, t.far_k, t.start * R, t.end * R + t.end_margin);
    const GrassShade& rules = *g_grass_shade;
    // The frame latch's LOD distances (da_grass_frame_latch); da_grass_gen.cs fades the basal pairs over them.
    const PresetColumns& preset = g_grass_presets->columns[g.preset];
    const float d1 = std::min(preset.d1, R);
    const float d2 = std::clamp(preset.d2, d1 + 1.f, std::max(R, d1 + 1.f));
    const Reach reach = blade_reach();
    g.tint2.set(d1, d1 + g_grass_ground->litter_fades * (d2 - d1), reach.d2, reach.taper_inv);
    // Autumn is the base set (no folder): ref[0].
    float ref = t.ref[0];
    if (pcstr folder = da_season_folder())
    {
        for (u32 i = 1; i < 5; ++i)
            if (!xr_strcmp(folder, kTintRefs[i] + xr_strlen("ref_")))
                ref = t.ref[i];
    }
    // The mix moves with the day: a few hundredths of a day are not worth the curves of every species.
    const bool same = std::abs(da_season_wrap(day - g.tint_day + 182.5f) - 182.5f) < g_grass_ground->mixed_again &&
        ref == g.tint_ref_day && height == g.tint_height;
    if (!same)
    {
        g.tint_day = day;
        g.tint_ref_day = ref;
        g.tint_height = height;
        Fvector3 now[da_grass_species]{}, then[da_grass_species]{};
        for (u32 p = 0; p < da_grass_species; ++p)
            if (g_data.profiles[p].used)
            {
                now[p] = species_canopy(p, day);
                then[p] = species_canopy(p, ref);
            }
        for (u32 c = 0; c < 16; ++c)
        {
            g.canopy[c].set(0.f, 0.f, 0.f, 0.f);
            g.canopy_ref[c].set(0.f, 0.f, 0.f, 0.f);
            if (c >= da_grass_communities || !g_data.communities[c].used)
                continue;
            const DaGrassCommunity& C = g_data.communities[c];
            Fvector3 a{}, b{};
            float shade = 0.f;
            const float forbs = C.forb_total();
            for (u32 i = 0; i < C.count + C.forbs; ++i)
            {
                const u32 p = i < C.count ? C.species[i] : C.forb[i - C.count];
                const float w = i < C.count ? C.share[i] * (1.f - forbs) : C.forb_lanes(i - C.count);
                a.mad(now[p], w);
                b.mad(then[p], w);
                const DaGrassProfile& P = g_data.profiles[p];
                const DaGrassKeys& k = g_data.keys[p];
                const float growth = std::max(curve_or(k.s[gkNewGrowth], day, 1.f), rules.thatch * curve_or(k.s[gkThatch], day, 0.f));
                const float top = P.form < 0.5f ? P.leaf_h[1] : rules.stem_leaves * P.culm_h[1];
                shade += w * std::clamp(top * growth * height / rules.full_height, 0.f, 1.f) * P.cover;
            }
            g.canopy[c].set(linear_to_srgb(a.x), linear_to_srgb(a.y), linear_to_srgb(a.z), 1.f);
            g.canopy_ref[c].set(linear_to_srgb(b.x), linear_to_srgb(b.y), linear_to_srgb(b.z), shade);
            g.canopy_shade[c] = shade;
        }
        fill_clumps(day, height);
    }
    // grass_visible moves every frame (the snow): only the w columns follow it.
    for (u32 c = 0; c < 16; ++c)
    {
        const bool used = c < da_grass_communities && g_data.communities[c].used;
        g.canopy[c].w = used ? grass_visible : 0.f;
        g.canopy_ref[c].w = used ? g.canopy_shade[c] * grass_visible : 0.f;
    }
}

// ---- Tiles of the frame (detail calc task) -----------------------------------------------------------
// The lattice level that still holds every lane the view keeps at d: the stand's share, or the typical leaf's by the
// pixel rule, over the blades a record stands for there.
// How many times a share of one halves down to this one.
u32 halvings(const float share)
{
    return share >= 1.f ? 0u : (std::bit_cast<u32>(1.f / share) >> 23) - 127u;
}

u32 ring_level(const Latch& L, float d)
{
    const float x = std::max(d - L.d1, 0.f) * L.stand_inv;
    const float share =
        std::max(1.f / (1.f + x * x), g_grass_reach->typical_leaf / std::max(L.wmin_per_m * d, 1e-6f)) * (1.f + kBand) /
        copies_at(L.copy, d);
    return halvings(share);
}
// The levels the middle cascade's keep loses at d to the blades its records stand for.
u32 copy_levels(const Latch& L, float d) { return u32(std::floor(std::log2(copies_at(L.copy_sh, d)))); }

int floor_div(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

float box_distance_2d(const Fvector& c, float x0, float z0, float x1, float z1)
{
    const float dx = std::max({x0 - c.x, 0.f, c.x - x1});
    const float dz = std::max({z0 - c.z, 0.f, c.z - z1});
    return std::sqrt(dx * dx + dz * dz);
}

// The shadow of a box (grass on it, the sun's direction) can fall into the view - with `turn`, radians, into the view
// turned that far every way: a plane through the eye moves a point no farther than its distance from the eye times
// the turn.
bool casts_into_view(const Latch& L, Fbox box, float turn = 0.f)
{
    Fvector ld;
    ld.invert(L.sun);
    const float down = std::max(-ld.y, 0.1f);
    Fvector offset;
    offset.mul(ld, std::min((box.vMax.y - box.vMin.y) / down, g_grass_reach->longest_shadow));
    Fbox shifted = box;
    shifted.vMin.add(offset);
    shifted.vMax.add(offset);
    box.merge(shifted);
    if (turn > 0.f)
    {
        Fvector far_corner;
        far_corner.set(std::max(_abs(box.vMin.x - L.cam.x), _abs(box.vMax.x - L.cam.x)), std::max(_abs(box.vMin.y - L.cam.y), _abs(box.vMax.y - L.cam.y)),
            std::max(_abs(box.vMin.z - L.cam.z), _abs(box.vMax.z - L.cam.z)));
        box.grow(turn * far_corner.magnitude());
    }
    u32 mask = L.view.getMask();
    return L.view.testAABB(box.data(), mask) != fcvNone;
}

// A slot's presence: the summed weight of its blade objects (da_grass_gen.cs).
float slot_total(u32 info)
{
    float total = 0.f;
    for (u32 id = 0; id < 4; ++id)
        total += ((info >> (8 * id)) & 15u) ? float((info >> (8 * id + 4)) & 15u) / 15.f : 0.f;
    return total;
}

// The summary of the tile at lattice place (x, z) and level k over [x0, x1] x [z0, z1] metres, worked out once (the slots
// and the communities' presence and cover are the level's; a new lattice spacing - the height setting - starts over).
const TileSummary& tile_summary(int x, int z, u32 k, float x0, float z0, float x1, float z1)
{
    if (g.tile_s0 != g.latch.s0)
    {
        g.tile_cache.clear();
        g.tile_kept = 0;
        g.tile_s0 = g.latch.s0;
    }
    const u64 key = (u64(k) << 60) | (u64(u32(x) & 0x3FFFFFFFu) << 30) | u64(u32(z) & 0x3FFFFFFFu);
    const auto [it, fresh] = g.tile_cache.try_emplace(key);
    TileSummary& S = it->second;
    S.seen = g.tile_epoch;
    if (!fresh)
        return S;
    const int sx0 = std::max(iFloor(x0 / DETAIL_SLOT_SIZE) + g.offs_x, 0);
    const int sx1 = std::min(iFloor(x1 / DETAIL_SLOT_SIZE) + g.offs_x, int(g.size_x) - 1);
    const int sz0 = std::max(iFloor(z0 / DETAIL_SLOT_SIZE) + g.offs_z, 0);
    const int sz1 = std::min(iFloor(z1 / DETAIL_SLOT_SIZE) + g.offs_z, int(g.size_z) - 1);
    for (int sz = sz0; sz <= sz1; ++sz)
        for (int sx = sx0; sx <= sx1; ++sx)
        {
            const size_t i = size_t(sz) * g.size_x + size_t(sx);
            const u32 info = g.slot_info[i];
            if (!(info & 0x0F0F0F0Fu))
                continue;
            const float total = slot_total(info);
            for (u32 id = 0; id < 4; ++id)
            {
                const u32 comm = (info >> (8 * id)) & 15u;
                if (!comm)
                    continue;
                const DaGrassCommunity& C = g_data.communities[comm - 1];
                S.pc[comm - 1] = std::max(S.pc[comm - 1], std::min(total / std::max(C.presence, 0.05f), 1.f) * C.cover);
            }
            const DetailSlot& s = g.slots[i];
            S.ymin = std::min(S.ymin, s.r_ybase());
            S.ymax = std::max(S.ymax, s.r_ybase() + s.r_yheight());
            S.any = true;
        }
    return S;
}

void build_tiles()
{
    const Latch& L = g.latch;
    // (Under the winter's snow no meadow grows - its communities' densities are zero - but a reed bed stands.)
    if (L.dlat <= 0.f)
    {
        g.tiles.clear();
        g.green.store(0.f, std::memory_order_relaxed);
        return;
    }
    // The summaries the walk has left behind go once the cache is twice what the last sweep kept: a walk across a level
    // left tens of thousands of tiles in it. Those behind the back stay for the seconds a turn of the head takes.
    ++g.tile_epoch;
    if (g.tile_cache.size() > std::max<size_t>(16384, 2 * g.tile_kept))
    {
        phmap::erase_if(g.tile_cache, [](const auto& e) { return e.second.seen + 300 < g.tile_epoch; });
        g.tile_kept = g.tile_cache.size();
    }
    const float s0 = L.s0;
    const float near_reach = L.shadow_near ? da_sun_cascade_size(0) : 0.f;
    const float mid_turn = da_sun_maps_kept() ? g_sky_map_sun->turn : 0.f;
    const float reach = std::max({L.R, near_reach, L.shadow_mid ? L.mid_reach : 0.f});
    const u32 k_max = std::min(ring_level(L, reach) / 2u, 6u);
    const float hmax = g.level_hmax * L.height;
    const float tall = L.copy.z > 0.f || L.copy_sh.z > 0.f ? kCopyTall : 1.f;
    // Shadow-only tiles start at the level their (coarser) shadow keep needs.
    const auto shadow_level = [](float texel) {
        return halvings(std::min(1.f, g.max_area_width / std::max(texel, 1e-4f)) * (1.f + kBand));
    };
    // The casters' widths of da_grass_gen.cs: 2 texels of the near cascade, 3 of the middle one.
    const u32 level_near = shadow_level(2.f * L.near_texel), level_mid = shadow_level(3.f * L.mid_texel);

    // Lanes leave their lattice cell by the jitter and the clump pull, and a laid culm reaches out of it by most
    // of its length: the box takes them in.
    const float reach_out = tile_margin(hmax) + copy_reach_max(L);
    const auto box_of = [&](float x0, float z0, float x1, float z1, float ymin, float ymax) {
        Fbox box;
        box.vMin.set(x0 - reach_out, ymin, z0 - reach_out);
        box.vMax.set(x1 + reach_out, ymax + hmax * tall, z1 + reach_out);
        return box;
    };
    const auto in_view = [&](const Fbox& box) {
        u32 mask = L.view.getMask();
        return L.view.testAABB(box.data(), mask) != fcvNone;
    };
    const bool any_shadow = near_reach > 0.f || L.shadow_mid;

    xr_vector<Tile>& tiles = g.tiles_build;
    struct Square
    {
        int x, z;
        u32 k;
    };
    const ScratchScope scratch;
    ScratchVector<Square> squares(scratch); // to look at yet, the last first
    tiles.clear();
    const int top = 32 << k_max;
    const int x_lo = floor_div(iFloor((L.lod.x - reach) / s0), top) * top, x_hi = iFloor((L.lod.x + reach) / s0);
    const int z_lo = floor_div(iFloor((L.lod.z - reach) / s0), top) * top, z_hi = iFloor((L.lod.z + reach) / s0);
    for (int z = z_lo; z <= z_hi; z += top)
        for (int x = x_lo; x <= x_hi; x += top)
            squares.push_back({x, z, k_max});
    while (!squares.empty())
    {
        const auto [x, z, k] = squares.back();
        squares.pop_back();
        const int T = 32 << k;
        const float x0 = float(x) * s0, z0 = float(z) * s0, x1 = float(x + T) * s0, z1 = float(z + T) * s0;
        const float dn = box_distance_2d(L.lod, x0, z0, x1, z1);
        if (dn > reach)
            continue;
        const u32 ring = ring_level(L, dn);
        if (k > 0 && ring < 2 * k)
        {
            // What a square's own box is neither seen nor casts into the view, no tile of it is or does.
            const TileSummary& S = tile_summary(x, z, k, x0, z0, x1, z1);
            if (!S.any)
                continue;
            const Fbox box = box_of(x0, z0, x1, z1, S.ymin, S.ymax);
            if (!in_view(box) && !(any_shadow && casts_into_view(L, box, mid_turn)))
                continue;
            const int h = T / 2;
            for (int c = 0; c < 4; ++c)
                squares.push_back({x + (c & 1) * h, z + (c >> 1) * h, k - 1});
            continue;
        }
        // The densest blade grass the tile's slots can grow now, and their height range.
        float dmax = 0.f, ymin = flt_max, ymax = -flt_max;
        // (The full stand at any distance; r__dbg_grass 512, QA: 1.6.1's palette weight from d1 to d2 on, by the tile's
        // distance - no summary.)
        if (!(ps_r__dbg_grass & 512))
        {
            const TileSummary& S = tile_summary(x, z, k, x0, z0, x1, z1);
            if (!S.any)
                continue;
            __m128 densest = _mm_setzero_ps();
            for (u32 c = 0; c < kCommunityLanes; c += 4)
                densest = _mm_max_ps(densest, _mm_mul_ps(_mm_loadu_ps(S.pc + c), _mm_loadu_ps(L.dens_now + c)));
            densest = _mm_max_ps(densest, _mm_movehl_ps(densest, densest));
            dmax = _mm_cvtss_f32(_mm_max_ss(densest, _mm_shuffle_ps(densest, densest, _MM_SHUFFLE(1, 1, 1, 1))));
            ymin = S.ymin;
            ymax = S.ymax;
        }
        else
        {
            const int sx0 = std::max(iFloor(x0 / DETAIL_SLOT_SIZE) + g.offs_x, 0);
            const int sx1 = std::min(iFloor(x1 / DETAIL_SLOT_SIZE) + g.offs_x, int(g.size_x) - 1);
            const int sz0 = std::max(iFloor(z0 / DETAIL_SLOT_SIZE) + g.offs_z, 0);
            const int sz1 = std::min(iFloor(z1 / DETAIL_SLOT_SIZE) + g.offs_z, int(g.size_z) - 1);
            const float far_k = std::clamp((dn - 0.75f * L.d1) / std::max(L.d2 - 0.75f * L.d1, 1.f), 0.f, 1.f);
            for (int sz = sz0; sz <= sz1; ++sz)
                for (int sx = sx0; sx <= sx1; ++sx)
                {
                    const size_t i = size_t(sz) * g.size_x + size_t(sx);
                    const u32 info = g.slot_info[i];
                    if (!(info & 0x0F0F0F0Fu))
                        continue;
                    const float total = slot_total(info);
                    for (u32 id = 0; id < 4; ++id)
                    {
                        const u32 comm = (info >> (8 * id)) & 15u;
                        if (!comm)
                            continue;
                        const DaGrassCommunity& C = g_data.communities[comm - 1];
                        const float near_p = std::min(total / std::max(C.presence, 0.05f), 1.f);
                        const float presence = near_p + (std::min(total, 1.f) - near_p) * far_k;
                        dmax = std::max(dmax, presence * C.cover * L.dens_now[comm - 1]);
                    }
                    const DetailSlot& s = g.slots[i];
                    ymin = std::min(ymin, s.r_ybase());
                    ymax = std::max(ymax, s.r_ybase() + s.r_yheight());
                }
        }
        if (dmax <= 0.f)
            continue;
        const u32 j = halvings(dmax / L.dlat);
        // The view's cover thins past d2 (the tile's nearest point bounds it); the casters keep the full stand.
        const float dmax_view = dmax * taper_cover(dn, L.d2, L.taper_inv);
        const u32 jv = halvings(dmax_view / L.dlat);
        const Fbox box = box_of(x0, z0, x1, z1, ymin, ymax);
        const bool view = dn < L.R && in_view(box);
        const bool want_near = near_reach > 0.f && dn < near_reach;
        const bool want_mid = L.shadow_mid && dn < L.mid_reach;
        // (The middle cascade's kept map is sampled by later views: its casters are the turned view's, mid_turn.)
        const bool cast = !view && (want_near || (want_mid && mid_turn <= 0.f)) && casts_into_view(L, box);
        const bool cast_mid = !view && want_mid && (mid_turn > 0.f ? casts_into_view(L, box, mid_turn) : cast);
        const bool sh_near = want_near && (view || cast), sh_mid = want_mid && (view || cast_mid);
        if (!view && !sh_near && !sh_mid)
            continue;
        // (A middle cascade's caster stands for as many blades as a record of the view there.)
        const u32 level_cast = level_mid + copy_levels(L, dn);
        u32 level = view ? ring + (sh_near || sh_mid ? j : jv) : (sh_near ? level_near : level_cast) + j;
        level = std::min({level, 2 * k + 9, kLmax - 1});
        const u32 n = u32(32 << k) >> (level >> 1);
        const u32 lanes = (level & 1) ? n * (n / 2) : n * n;
        const u32 flags = (view ? 1u : 0u) | (sh_near ? 2u : 0u) | (sh_mid ? 4u : 0u);
        Tile tile{dn, x, z, level, k, flags, lanes, level, flags, lanes, box};
        if (view)
        {
            // Hidden from the eye it keeps the shadow it casts into the view, as a shadow-only tile would.
            const bool cast_alt = (want_near || (want_mid && mid_turn <= 0.f)) && casts_into_view(L, box);
            const bool near_alt = want_near && cast_alt;
            const bool mid_alt = want_mid && (mid_turn > 0.f ? casts_into_view(L, box, mid_turn) : cast_alt);
            tile.flags_alt = (near_alt ? 2u : 0u) | (mid_alt ? 4u : 0u);
            // Never finer than the view's own level: far off the view's rings are coarser than a shadow's keep.
            tile.level_alt = std::max(level, std::min({(near_alt ? level_near : level_cast) + j, 2 * k + 9, kLmax - 1}));
            const u32 na = u32(32 << k) >> (tile.level_alt >> 1);
            tile.lanes_alt = tile.flags_alt ? ((tile.level_alt & 1) ? na * (na / 2) : na * na) : 0u;
        }
        tiles.push_back(tile);
    }
    // Nearest tiles first: over the group budget, and in a bin that overflows (the records go out in about the
    // order of the groups), the far ones lose. They become groups on the main thread, behind the main view's
    // occlusion (expand_tiles).
    ScratchVector<u64> order(scratch);
    order.reserve(tiles.size());
    for (u32 i = 0; i < tiles.size(); ++i)
        order.push_back(u64(std::bit_cast<u32>(tiles[i].dn)) << 32 | i);
    std::sort(order.begin(), order.end());
    g.tiles.clear();
    g.tiles.reserve(tiles.size());
    for (const u64 key : order)
        g.tiles.push_back(tiles[u32(key)]);

    // How much blade grass grows around the camera now (the vegetation audio's "green").
    float green = 0.f, slots = 0.f;
    const int cx = iFloor(L.cam.x / DETAIL_SLOT_SIZE) + g.offs_x, cz = iFloor(L.cam.z / DETAIL_SLOT_SIZE) + g.offs_z;
    const int around = g_grass_heard->around;
    for (int sz = cz - around; sz <= cz + around; ++sz)
        for (int sx = cx - around; sx <= cx + around; ++sx)
        {
            slots += 1.f;
            if (sx < 0 || sz < 0 || sx >= int(g.size_x) || sz >= int(g.size_z))
                continue;
            const u32 info = g.slot_info[size_t(sz) * g.size_x + size_t(sx)];
            float best = 0.f;
            for (u32 id = 0; id < 4; ++id)
            {
                const u32 comm = (info >> (8 * id)) & 15u;
                if (comm && g.profile_dens[comm - 1] > 0.f)
                    best = std::max(best, std::min(float((info >> (8 * id + 4)) & 15u) / 15.f /
                        std::max(g_data.communities[comm - 1].presence, 0.05f), 1.f) * L.dens_now[comm - 1] /
                        (g.profile_dens[comm - 1] * L.density_scale));
            }
            green += std::min(best, 1.f);
        }
    g.green.store(slots > 0.f ? green / slots : 0.f, std::memory_order_relaxed);
}

// da_grass_frame_ensure_latch's worker turning the tiles into groups; da_grass_frame_prepare joins it.
TaskHandle g_expand_task;

// The frame's tiles as compute groups, once the main view's occlusion (HOM) is drawn, after DOOM Eternal's culling of
// its GPU-driven geometry by the occlusion buffer: a meadow behind a house or a hill grows only the shadow it casts,
// at the shadow's coarser level, or nothing. The budget goes to what is left, nearest first.
void expand_tiles()
{
    g.groups.clear();
    g.group_count = g.lane_count = g.hidden = 0;
    const bool hom = (ps_r__grass_occlusion & 1) != 0;
    for (const Tile& t : g.tiles)
    {
        u32 level = t.level, flags = t.flags, lanes = t.lanes;
        if (hom && (flags & 1u) && !RImplementation.HOM.visible(t.box))
        {
            ++g.hidden;
            level = t.level_alt;
            flags = t.flags_alt;
            lanes = t.lanes_alt;
            if (!flags)
                continue;
        }
        const u32 alt = t.level_alt | (t.flags_alt << 8), y0 = std::bit_cast<u32>(t.box.vMin.y), y1 = std::bit_cast<u32>(t.box.vMax.y);
        const u32 groups = (lanes + 63) / 64;
        if (g.group_count + groups > kMaxGroups)
            break;
        TileGroup* const added = &*g.groups.insert(g.groups.end(), groups, TileGroup{t.x, t.z, level | (t.k << 8) | (flags << 16), lanes << 16, alt, y0, y1, 0u});
        for (u32 i = 0; i < groups; ++i)
            added[i].lanes |= i * 64;
        g.group_count += groups;
        g.lane_count += lanes;
    }
}

// ---- Compute and draw helpers --------------------------------------------------------------------------
using SrvBinding = std::pair<u32, gvk::ShaderResourceView*>;

// (indirect: the group counts are the GPU's, in that buffer.)
void dispatch(CBackend& cmd, const ref_shader& shader, u32 gx, u32 gy, std::initializer_list<SrvBinding> srvs,
    std::initializer_list<gvk::UnorderedAccessView*> uavs, const std::function<void()>& constants, gvk::Buffer* indirect = nullptr)
{
    cmd.set_Shader(&*shader);
    constants();
    for (const auto& [slot, srv] : srvs)
        cmd.set_Resource(gvk::Stage::CS, slot, srv);
    gvk::Context* ctx = HW.get_context(cmd.context_id);
    gvk::UnorderedAccessView* bound[8]{};
    const u32 initial[8] = {~0u, ~0u, ~0u, ~0u, ~0u, ~0u, ~0u, ~0u};
    u32 count = 0;
    for (gvk::UnorderedAccessView* uav : uavs)
        bound[count++] = uav;
    ctx->CSSetUnorderedAccessViews(0, count, bound, initial);
    if (indirect)
        cmd.ComputeIndirect(indirect, 0);
    else
        cmd.Compute(gx, gy, 1);
    gvk::UnorderedAccessView* none[8]{};
    ctx->CSSetUnorderedAccessViews(0, count, none, initial);
}

void set_bins(CBackend& cmd, ConstantName name, const u32 (&values)[kBins])
{
    for (u32 i = 0; i < (kBins + 3) / 4; ++i)
    {
        float row[4]{};
        for (u32 j = 0; j < 4 && i * 4 + j < kBins; ++j)
            row[j] = float(values[i * 4 + j]);
        cmd.set_ca(name, i, row[0], row[1], row[2], row[3]);
    }
}

// The reed beds' rise (defined with them below).
extern float s_reed_emerge_max;

// The vertex shaders' constants and resources, then the bins [first, last] near to far.
void draw_bins(CBackend& cmd, const ref_shader& shader, u32 first, u32 last, float texel)
{
    const Latch& L = g.latch;
    cmd.set_Element(shader->E[0]);
    cmd.set_Geometry(g.geom);
    cmd.set_c("da_grass_vcam", L.cam.x, L.cam.y, L.cam.z, L.wmin_per_m);
    cmd.set_c("da_grass_vfwd", L.fwd.x, L.fwd.y, L.fwd.z, L.R);
    cmd.set_c("da_grass_vlod", L.d1, L.d2, L.time, L.time_prev);
    cmd.set_c("da_grass_vsun", L.sun.x, L.sun.y, L.sun.z, texel);
    cmd.set_c("da_grass_vmisc", float(L.frame_mod), L.motion ? (da_temporal_active() ? 2.f : 1.f) : 0.f, L.height,
        float(ps_r__dbg_grass));
    cmd.set_c("da_grass_vshade", L.caster_reach, L.sun_share, 0.f, 0.f);
    // (A cascade's draw: the casters' copies.)
    cmd.set_c("da_grass_vcopy", texel > 0.f ? L.copy_sh : L.copy);
    cmd.set_c("da_grass_veye", L.lod.x, L.lod.y, L.lod.z, 0.f);
    cmd.set_Resource(gvk::Stage::VS, 0, g.blades_b.srv);
    cmd.set_Resource(gvk::Stage::VS, 1, g.tables_b.srv);
    cmd.set_Resource(gvk::Stage::VS, 2, g.counts_b.srv);
    cmd.set_Resource(gvk::Stage::VS, 3, g.heads_b.srv);
    // Past d2 a blade's previous shape differs from this one by the bob alone (da_grass_gen.cs takes this frame's forces
    // for both past halfway to d2), whose tip moves at most the flutter x its rate x its height a second (the wind saturates
    // at 1). From the distance where that is under a part of the output's pixel in this frame's time, the far bins
    // draw this shape at the previous view for the previous position.
    const float px_at_1m = 2.f * std::tan(deg2rad(Device.fFOV) * 0.5f) / float(std::max(Device.dwHeight, 1u));
    const float tallest = g.level_hmax * L.height + s_reed_emerge_max;
    const float still_from = g_grass_motion->flutter * g_grass_motion->flutter_rate * tallest * std::max(Device.fTimeDelta, 0.f) /
        (g_grass_reach->still_pixel * px_at_1m);
    for (u32 b = first; b <= last; ++b)
    {
        if (!L.cap[b])
            continue;
        const VertexClass& vc = g_vclass[L.cls[b]];
        cmd.set_c("da_grass_draw", float(L.base[b]), float(b), float(vc.verts), float(kBinLod[b]));
        // Where the bin's strips turn into the next coarser ones (da_grass_draw2 yz: the morph's metres; w below zero:
        // onto the far triangle and its plain warp): the near blades into 7 vertices by d1, the middle ones and the
        // stem leaves' triangles into the far triangle by d2, a stem's leaves of the short bin into their triangles
        // by d1.
        float at = 0.f, plain = 1.f;
        if (b < kBinLod1 || (b == kBinShort && L.leaf_tris))
            at = L.d1;
        else if (b < kBinLod2 || b == kBinShort3)
            at = L.d2, plain = -1.f;
        cmd.set_c("da_grass_draw2", L.cls[b] == vc3x ? float(kCopies) : 1.f, 0.8f * at, at, plain);
        const bool still = kBinLod[b] == 2 && b < kViewBins && L.bin_far[b - 1] >= still_from;
        cmd.set_c("da_grass_vshade", L.caster_reach, L.sun_share, still ? 1.f : 0.f, 0.f);
        cmd.RenderIndirect(g.args_b.buf, b * 20, 1);
    }
}

// ---- The ground window and the push field -----------------------------------------------------------
struct WindowRect
{
    int x, z, w, h;
};

// What was dug of the voxel terrain since a window was baked, as a rectangle of its texels.
bool dug_rect(u32& serial, float texel, float edge, int ox, int oz, int size, WindowRect& r)
{
    Fbox box;
    if (!da_voxel_changed(serial, box))
        return false;
    const int x0 = std::max(iFloor((box.vMin.x - edge) / texel), ox), z0 = std::max(iFloor((box.vMin.z - edge) / texel), oz);
    const int x1 = std::min(iFloor((box.vMax.x + edge) / texel) + 1, ox + size);
    const int z1 = std::min(iFloor((box.vMax.z + edge) / texel) + 1, oz + size);
    r = {x0, z0, x1 - x0, z1 - z0};
    return r.w > 0 && r.h > 0;
}

void update_ground(CBackend& cmd)
{
    const Latch& L = g.latch;
    // The texel is the same at any reach: at half a metre a slope of 27 degrees already reads as a kerb (grass_ground's
    // 0.25 m step), and a hillside lost its grass at the eye. The longest reach the console allows (r__detail_radius 300)
    // fits 4096 texels of a quarter metre.
    const float texel = g_grass_reach->ground_texel;
    const float span = 2.f * (L.R + 16.f) / texel;
    const u32 size = span <= 1024.f ? 1024u : (span <= 2048.f ? 2048u : 4096u);
    if (g.ground.size != size || g.gtexel != texel)
    {
        if (!make_texture(g.ground, size, gvk::FORMAT_R16_UNORM, 2, false))
            return;
        g.gtexel = texel;
        g.gvalid = false;
    }
    // The window moves in steps of 32 texels; what it moved onto is baked, the rest stays.
    const int nx = floor_div(iFloor(L.cam.x / texel), 32) * 32 - int(size / 2);
    const int nz = floor_div(iFloor(L.cam.z / texel), 32) * 32 - int(size / 2);
    WindowRect rects[3]{};
    u32 count = 0;
    const int S = int(size);
    if (!g.gvalid || std::abs(nx - g.gx) >= S || std::abs(nz - g.gz) >= S)
        rects[count++] = {nx, nz, S, S};
    else
    {
        const int dx = nx - g.gx, dz = nz - g.gz;
        if (dx > 0)
            rects[count++] = {g.gx + S, nz, dx, S};
        else if (dx < 0)
            rects[count++] = {nx, nz, -dx, S};
        const int xs = std::max(nx, g.gx), xe = std::min(nx, g.gx) + S;
        if (dz > 0 && xe > xs)
            rects[count++] = {xs, g.gz + S, xe - xs, dz};
        else if (dz < 0 && xe > xs)
            rects[count++] = {xs, nz, xe - xs, -dz};
    }
    DaVoxelMaps voxel;
    da_voxel_maps(voxel);
    if (dug_rect(g.gvoxel, texel, voxel.voxel, nx, nz, S, rects[count]) && g.gvalid)
        ++count;
    g.gx = nx;
    g.gz = nz;
    g.gvalid = true;
    for (u32 i = 0; i < count; ++i)
    {
        const WindowRect& r = rects[i];
        dispatch(cmd, g.s_ground, u32(r.w + 7) / 8, u32(r.h + 7) / 8,
            {{0, g.slots_b.srv}, {1, g.tables_b.srv}, {2, g.cdb_verts}, {3, g.cdb_tris}, {4, g.cells_b.srv}, {5, g.refs_b.srv},
                {kVoxelHeightsSlot, voxel.heights}, {kVoxelIdsSlot, voxel.ids}},
            {g.ground.uav}, [&] {
                da_voxel_ground_constants(cmd, voxel);
                cmd.set_c("da_gg_rect", float(r.x), float(r.z), float(r.w), float(r.h));
                cmd.set_c("da_gg_win", texel, float(size), kCell, 0.f);
                cmd.set_c("da_grass_gy", g.gy_lo, g.gy_span, 0.f, 0.f);
                cmd.set_c("da_gg_grid", g.cells_origin.x, g.cells_origin.y, float(g.cells_x), float(g.cells_z));
                cmd.set_c("da_grass_slot", float(g.offs_x), float(g.offs_z), float(g.size_x), float(g.size_z));
            });
    }
}

// The tufts' shade on the ground (da_grass_tufts.cs), a toroidal window that moves like the ground's: what it moved
// onto is baked, the rest stays; all of it when the season's clumps changed (a level, a step of the day).
void update_tufts(CBackend& cmd)
{
    if (!g_clumps || !g_clumps->get_SRView())
        return;
    const u32 side = g_grass_shade->side;
    const float texel = g_grass_shade->texel;
    if (g.tufts.size != side)
    {
        if (!make_texture(g.tufts, side, gvk::FORMAT_R8_UNORM, 1, false))
            return;
        if (!g_tufts)
            g_tufts = RImplementation.Resources->_CreateTexture("$user$grass_tufts");
        g_tufts->surface_set(g.tufts.tex);
        g.tvalid = false;
    }
    const Latch& L = g.latch;
    const int S = int(side);
    const int nx = floor_div(iFloor(L.cam.x / texel), 32) * 32 - S / 2;
    const int nz = floor_div(iFloor(L.cam.z / texel), 32) * 32 - S / 2;
    WindowRect rects[3]{};
    u32 count = 0;
    if (!g.tvalid || std::abs(nx - g.tx) >= S || std::abs(nz - g.tz) >= S)
        rects[count++] = {nx, nz, S, S};
    else
    {
        const int dx = nx - g.tx, dz = nz - g.tz;
        if (dx > 0)
            rects[count++] = {g.tx + S, nz, dx, S};
        else if (dx < 0)
            rects[count++] = {nx, nz, -dx, S};
        const int xs = std::max(nx, g.tx), xe = std::min(nx, g.tx) + S;
        if (dz > 0 && xe > xs)
            rects[count++] = {xs, g.tz + S, xe - xs, dz};
        else if (dz < 0 && xe > xs)
            rects[count++] = {xs, nz, xe - xs, -dz};
    }
    DaVoxelMaps voxel;
    da_voxel_maps(voxel);
    if (dug_rect(g.tvoxel, texel, voxel.voxel, nx, nz, S, rects[count]) && g.tvalid)
        ++count;
    g.tx = nx;
    g.tz = nz;
    g.tvalid = true;
    for (u32 i = 0; i < count; ++i)
    {
        const WindowRect& r = rects[i];
        dispatch(cmd, g.s_tufts, u32(r.w + 7) / 8, u32(r.h + 7) / 8,
            {{0, g.slots_b.srv}, {1, g.tables_b.srv}, {2, g_clumps->get_SRView()}, {kVoxelHeightsSlot, voxel.heights},
                {kVoxelIdsSlot, voxel.ids}},
            {g.tufts.uav}, [&] {
                da_voxel_ground_constants(cmd, voxel);
                cmd.set_c("da_gt_rect", float(r.x), float(r.z), float(r.w), float(r.h));
                cmd.set_c("da_gt_win", texel, float(side), 0.f, 0.f);
                cmd.set_c("da_grass_slot", float(g.offs_x), float(g.offs_z), float(g.size_x), float(g.size_z));
            });
    }
}

Fvector4 push_window(u32 i)
{
    const float side = float(g.push[i].size), texel = g_grass_press->texel;
    const float extent = side * texel;
    // A field that holds nothing is not read (da_grass_gen.cs grass_push_at: every point lies outside it).
    return {1.f / extent, g.pzero[i] ? -1.f : 0.5f * extent - texel, (float(g.px[i]) + 0.5f * side) * texel,
        (float(g.pz[i]) + 0.5f * side) * texel};
}

void update_push(CBackend& cmd)
{
    const Latch& L = g.latch;
    const GrassPress& press = *g_grass_press;
    const u32 cur = g.pcur ^ 1u, prev = g.pcur;
    const u32 side = g.push[cur].size; // as the level's load made it
    g.px[cur] = iFloor(L.cam.x / press.texel) - int(side / 2);
    g.pz[cur] = iFloor(L.cam.z / press.texel) - int(side / 2);
    const float half = 0.5f * float(side) * press.texel;
    // This frame's deformers: feet push the grass around the legs, bodies and settled objects flatten it.
    using Stamp = std::array<float, kStampBytes / sizeof(float)>;
    const ScratchScope scratch;
    ScratchVector<Stamp> rows(scratch);
    for (const SSnowStamp& s : da_snow_stamps())
    {
        if (s.kind == 3 || rows.size() >= kMaxStamps)
            continue;
        if (std::abs(s.xz.x - L.cam.x) > half + 2.f || std::abs(s.xz.y - L.cam.z) > half + 2.f)
            continue;
        const float radius = s.kind == 0 ? std::max(s.radius * press.foot_radius, press.foot_least) : std::max(s.radius, press.body_least);
        const float strength = s.kind == 1 ? press.body_press : 1.f;
        rows.push_back({s.xz.x, s.xz.y, s.foot_y, radius, s.push.x, s.push.y, strength, 0.f});
    }
    const u32 stamps = u32(rows.size());
    g.pquiet = stamps ? 0.f : g.pquiet + Device.fTimeDelta;
    if (g.pquiet > press.forgotten)
    {
        g.pzero[0] = g.pzero[1] = true;
        return;
    }
    gvk::Context* ctx = HW.get_context(cmd.context_id);
    const Fvector4 win_cur{press.texel, float(side), float(g.px[cur]), float(g.pz[cur])};
    if (stamps)
    {
        const gvk::Box box{0, 0, 0, stamps * kStampBytes, 1, 1};
        ctx->UpdateSubresource(g.stamps_b.buf, 0, &box, rows.data(), 0, 0);
        dispatch(cmd, g.s_stamp, stamps, 1, {{0, g.stamps_b.srv}, {3, g.ground.srv}}, {g.stamp.uav}, [&] {
            cmd.set_c("da_gp_win", win_cur);
            cmd.set_c("da_gp_count", float(stamps), 0.f, 0.f, 0.f);
            cmd.set_c("da_grass_gwin", float(g.gx), float(g.gz), float(g.ground.size), g.gtexel);
            cmd.set_c("da_grass_gy", g.gy_lo, g.gy_span, 0.f, 0.f);
        });
    }
    const float decay = std::exp(-Device.fTimeDelta / press.release);
    dispatch(cmd, g.s_resolve, side / 8, side / 8, {{0, g.push[prev].srv}}, {g.stamp.uav, g.push[cur].uav}, [&] {
        cmd.set_c("da_gp_win", win_cur);
        cmd.set_c("da_gp_win_prev", press.texel, float(side), float(g.px[prev]), float(g.pz[prev]));
        cmd.set_c("da_gp_decay", decay, g.pvalid && !g.pzero[prev] ? 1.f : 0.f, 1.f - std::exp(-Device.fTimeDelta / press.attack), 0.f);
    });
    g.pcur = cur;
    g.pvalid = true;
    g.pzero[cur] = false;
}

// The counts of earlier frames: the bins' windows follow what they needed (overflow at once, the rest
// every few seconds), applied at the next latch so a frame never mixes two layouts. Every finished copy is
// read, oldest first (the GPU finishes them in order, so the first busy one ends the poll), and this
// frame's counts go to the next free slot, so the readback keeps up however far the GPU runs behind.
void read_back(gvk::Context* ctx)
{
    const u32 frame = Device.dwFrame;
    for (u32 n = 0; n < kReadbacks; ++n)
    {
        const u32 slot = (g.staging_next + n) % kReadbacks;
        if (!g.staging_pending[slot])
            continue;
        gvk::MappedSubresource mapped{};
        if (gvk::Failed(ctx->Map(g.staging[slot], 0, gvk::MAP_READ, gvk::MAP_FLAG_DO_NOT_WAIT, &mapped)))
            break;
        // A sun cascade's bins keep the counts of the last frame that generated them.
        const u32 cascades = g.staging_cascades[slot];
        const auto written = [cascades](u32 b) {
            return b == kBinShNear ? (cascades & 1u) != 0u
                : (b == kBinShMid || b == kBinShMidX) ? (cascades & 2u) != 0u
                : b == kBinHeadSh ? cascades == 3u
                                  : true;
        };
        for (u32 b = 0; b < kBins; ++b)
            if (written(b))
                g.counts_seen[b] = static_cast<const u32*>(mapped.pData)[b];
        g.groups_hidden = static_cast<const u32*>(mapped.pData)[kCountHidden];
        ctx->Unmap(g.staging[slot], 0);
        g.staging_pending[slot] = false;
        bool overflow = false;
        float blades = 0.f, asked[2]{};
        for (u32 b = 0; b < kBins; ++b)
            asked[bin_is_head(b)] += g.need[b];
        // A window keeps the most its bin ever asked for and gives way only when the windows do not all fit: one that
        // had shrunk while the player looked at a wall lost its last blades for two frames at the turn back to the field.
        const float keep[2]{asked[0] > float(g.records) ? 0.995f : 1.f, asked[1] > float(g.heads) ? 0.995f : 1.f};
        for (u32 b = 0; b < kBins; ++b)
        {
            if (!written(b))
                continue;
            const float want = std::max(float(g.counts_seen[b]) * 1.3f, 256.f);
            g.need[b] = std::max(want, g.need[b] * keep[bin_is_head(b)]);
            overflow = overflow || g.counts_seen[b] > g.cap[b];
            if (!bin_is_head(b))
                blades += float(g.counts_seen[b]);
        }
        if (overflow)
            ++g.overflow_frames;
        // The floor follows the blades' share of their buffer towards the aim: at once when a window overflows (a dense
        // forb stand comes into view), over seconds before that, down more slowly still - every blade's survival hangs
        // on it, and the field would thin and grow again under the player's eyes with each turn of the head.
        const float fill = blades / float(std::max(g.records, 1u));
        const float dt = std::min(Device.fTimeDelta, 0.1f);
        const GrassBudget& budget = *g_grass_budget;
        if (fill > budget.full)
            g.floor_k = std::min(g.floor_k * std::min(std::sqrt(fill / budget.aim), overflow ? budget.overflow_step :
                1.f + budget.growth * dt), budget.widest);
        else if (fill < budget.spare)
            g.floor_k = std::max(g.floor_k * (1.f - budget.recovery * dt), 1.f);
        if (overflow || frame - g.rebalance_frame >= 240)
        {
            g.rebalance = true;
            g.rebalance_frame = frame;
        }
    }
    if (g.staging_pending[g.staging_next])
        return;
    g.staging_cascades[g.staging_next] = g.cascades;
    ctx->CopyResource(g.staging[g.staging_next], g.counts_b.buf);
    g.staging_pending[g.staging_next] = true;
    g.staging_next = (g.staging_next + 1) % kReadbacks;
}
} // namespace

// ======================================================================================================
// Interface
// ======================================================================================================
bool da_grass_blades_available()
{
    static const bool present = shaders_present();
    return present && !g.failed;
}

bool da_grass_active() { return g.active && psDeviceFlags.is(rsDrawDetails); }

void da_grass_apply_preset(u32 preset) { g.preset = std::min(preset, 4u); }

void da_grass_apply_distance(u32 distance) { g.distance = std::min(distance, 4u); }

float da_grass_reach() { return blade_reach().R; }

void da_grass_level_unload()
{
    release_all();
    g.failed = false;
}

void da_grass_destroy()
{
    release_all();
    g.failed = false;
    // The CTexture outlives levels (compiled terrain passes point at it), never the resource manager.
    g_cover = nullptr;
    g_clumps = nullptr;
    g_tufts = nullptr;
}

namespace
{
// The level's reed beds (da_grass_set_reed_beds): they outlive a reload of the blades (a renderer reset).
xr_vector<DaReedBed> s_reed_beds;
// Metres the culms of a reed bed stand taller for the water they root under (the slot's emergence bits).
float s_reed_emerge_max = 0.f;
// How far the culms rise per metre of water over their roots (dead_air_x64_reeds.ltx [reed_beds] emerge).
float s_reed_emerge_k = 1.f;

// The reed beds into the blades' copy of the slots. A community the beds grow takes a free object id of the level's
// (from the top of the table down past its own objects); a slot under a bed carries that id with the beds' cover at
// its four corners (soft edges, the bed's own patches do the rest), its other objects giving way by as much; its box
// reaches down to the bed, so the ground window finds it under the water (the water mesh is passable); its colour bits
// carry how far the culms rise for the water (red: 0.1 m units, the deepest bed's), which of its four objects are the
// beds' (green: a mask) and how far the box went down (blue: 0.2 m units - the meadow's objects keep to the stock box,
// or they grew up through the water from the bed). The stock decompress never sees the copy.
void apply_reed_beds(const CDetailManager& dm)
{
    s_reed_emerge_max = 0.f;
    if (s_reed_beds.empty())
        return;
    u8 vid_of[da_grass_communities];
    std::fill(std::begin(vid_of), std::end(vid_of), u8(DetailSlot::ID_Empty));
    u32 next = DetailSlot::ID_Empty - 1;
    for (const DaReedBed& b : s_reed_beds)
    {
        if (b.community < 0 || b.community >= s32(da_grass_communities) || !g_data.communities[b.community].used ||
            vid_of[b.community] != DetailSlot::ID_Empty)
            continue;
        if (next < dm.objects.size())
        {
            Msg("! [grass] no free detail id for the reed community '%s'", da_grass_community_name(u32(b.community)));
            continue;
        }
        vid_of[b.community] = u8(next);
        g.id_profile[next] = u8(b.community + 1);
        --next;
    }
    const GrassReedBeds& rules = *g_grass_reed_beds;
    // Cover of a community at a point: full within a share of a bed's radius, nothing an edge past it (a slot's corner is
    // two metres from the next).
    const auto cover = [&rules](const DaReedBed& b, float x, float z) {
        const float d = _sqrt((x - b.x) * (x - b.x) + (z - b.z) * (z - b.z));
        const float r_in = rules.whole_within * b.r, r_out = b.r + rules.edge;
        return d <= r_in ? 1.f : d >= r_out ? 0.f : 1.f - (d - r_in) / (r_out - r_in);
    };
    const auto q = [](float v) { return u16(std::clamp(iFloor(v * 15.f + 0.5f), 0, 15)); };
    u32 slots = 0;
    for (const DaReedBed& b : s_reed_beds)
    {
        if (b.community < 0 || b.community >= s32(da_grass_communities) || vid_of[b.community] == DetailSlot::ID_Empty)
            continue;
        const float reach = b.r + rules.edge;
        const int sx0 = std::max(iFloor((b.x - reach) / DETAIL_SLOT_SIZE) + g.offs_x, 0);
        const int sx1 = std::min(iFloor((b.x + reach) / DETAIL_SLOT_SIZE) + g.offs_x, int(g.size_x) - 1);
        const int sz0 = std::max(iFloor((b.z - reach) / DETAIL_SLOT_SIZE) + g.offs_z, 0);
        const int sz1 = std::min(iFloor((b.z + reach) / DETAIL_SLOT_SIZE) + g.offs_z, int(g.size_z) - 1);
        const u8 vid = vid_of[b.community];
        for (int sz = sz0; sz <= sz1; ++sz)
            for (int sx = sx0; sx <= sx1; ++sx)
            {
                DetailSlot& S = g.slot_copy[size_t(sz) * g.size_x + size_t(sx)];
                const float x0 = float(sx - g.offs_x) * DETAIL_SLOT_SIZE, z0 = float(sz - g.offs_z) * DETAIL_SLOT_SIZE;
                const float x1 = x0 + DETAIL_SLOT_SIZE, z1 = z0 + DETAIL_SLOT_SIZE;
                // Corners in the order of the palette's nibbles (r3 da_grass_gen.cs: a0 (x0, z0), a1 (x1, z0),
                // a2 (x0, z1), a3 (x1, z1)).
                const float cv[4] = {cover(b, x0, z0), cover(b, x1, z0), cover(b, x0, z1), cover(b, x1, z1)};
                if (std::max({cv[0], cv[1], cv[2], cv[3]}) <= 0.f)
                    continue;
                // Its entry: the community's own, else an empty one, else the weakest of the slot's.
                u32 k = 4, weakest = 0, weakest_sum = ~0u;
                bool bare = true;
                for (u32 e = 0; e < 4; ++e)
                {
                    const u32 id = S.r_id(e);
                    if (id == vid)
                        k = e;
                    const DetailPalette& pal = S.palette[e];
                    const u32 sum = id == DetailSlot::ID_Empty ? 0u : u32(pal.a0 + pal.a1 + pal.a2 + pal.a3);
                    bare = bare && sum == 0u;
                    if (sum < weakest_sum)
                    {
                        weakest_sum = sum;
                        weakest = e;
                    }
                }
                const bool fresh = k == 4;
                if (fresh)
                    k = weakest;
                DetailPalette& P = S.palette[k];
                const float was[4] = {fresh ? 0.f : P.a0 / 15.f, fresh ? 0.f : P.a1 / 15.f, fresh ? 0.f : P.a2 / 15.f,
                    fresh ? 0.f : P.a3 / 15.f};
                S.w_id(k, vid);
                P.a0 = q(std::max(was[0], cv[0]));
                P.a1 = q(std::max(was[1], cv[1]));
                P.a2 = q(std::max(was[2], cv[2]));
                P.a3 = q(std::max(was[3], cv[3]));
                // The meadow gives way under the reeds (the beds' own entries keep theirs).
                for (u32 e = 0; e < 4; ++e)
                {
                    const u32 id = S.r_id(e);
                    if (e == k || id == DetailSlot::ID_Empty || (id > next && id < DetailSlot::ID_Empty))
                        continue;
                    DetailPalette& O = S.palette[e];
                    O.a0 = q(O.a0 / 15.f * (1.f - cv[0]));
                    O.a1 = q(O.a1 / 15.f * (1.f - cv[1]));
                    O.a2 = q(O.a2 / 15.f * (1.f - cv[2]));
                    O.a3 = q(O.a3 / 15.f * (1.f - cv[3]));
                }
                // The box down to the bed, a hand over it at least; a slot the level left bare gets the bed's alone.
                // (Its stock base: the box as an earlier bed left it, raised by what that bed took.)
                const float base = S.r_ybase(), top = base + S.r_yheight(), stock_base = base + float(S.c_b) * 0.2f;
                const float nb = bare ? b.y_bed - rules.sunk : std::min(base, b.y_bed - rules.sunk);
                const float nt = bare ? b.y_bed + rules.least_height : std::max(top, b.y_bed + rules.least_height);
                S.w_y(nb, nt - nb);
                S.c_b = bare ? 0u : u32(std::clamp(iFloor((stock_base - S.r_ybase()) / 0.2f + 0.5f), 0, 15));
                // A slot the level left bare has no sky term of its own: an open marsh.
                if (bare && u32(S.c_hemi) < rules.open_sky)
                    S.c_hemi = rules.open_sky;
                const u32 emerge = u32(std::clamp(iFloor(b.depth / 0.1f + 0.5f), 0, 15));
                S.c_r = std::max(u32(S.c_r), emerge);
                // (green: which of the slot's four objects are beds)
                S.c_g = S.c_g | (1u << k);
                s_reed_emerge_max = std::max(s_reed_emerge_max, float(S.c_r) * 0.1f);
                ++slots;
            }
    }
    Msg("* [grass] %u reed beds grow in %u slot touches (deepest emergence %.1f m)", u32(s_reed_beds.size()), slots,
        s_reed_emerge_max);
}
} // namespace

void da_grass_species_rows(u32 species, DaGrassRows& out)
{
    static_assert(std::size(DaGrassRows{}.prof) == kProfF4 && std::size(DaGrassRows{}.seas) == kSeasF4);
    fill_profile(species, out.prof, ps_r__Detail_height);
    fill_season(species, da_season_day(), out.seas, 1.f);
}

gvk::Buffer* da_grass_tables() { return g.tables_b.buf; }

float da_grass_sky_at(float x, float z)
{
    CDetailManager* dm = RImplementation.Details;
    if (!dm || !dm->dtSlots)
        return 1.f;
    const int sx = iFloor(x / DETAIL_SLOT_SIZE) + int(dm->dtH.x_offs()), sz = iFloor(z / DETAIL_SLOT_SIZE) + int(dm->dtH.z_offs());
    if (sx < 0 || sz < 0 || sx >= int(dm->dtH.x_size()) || sz >= int(dm->dtH.z_size()))
        return 1.f;
    const DetailSlot& s = dm->dtSlots[size_t(sz) * dm->dtH.x_size() + size_t(sx)];
    return std::clamp(s.r_qclr(s.c_hemi, 15) * 1.6f, 0.f, 1.f);
}

void da_grass_set_reed_beds(xr_vector<DaReedBed>&& beds, bool reload, float emerge)
{
    s_reed_beds = std::move(beds);
    s_reed_emerge_k = emerge;
    if (reload && RImplementation.Details && RImplementation.Details->m_blades && g_pWorld && !g.failed)
    {
        // In a running level the detail calc task builds this frame's tiles from the slots on a worker: done first.
        RImplementation.Details->WaitForCalc();
        da_grass_level_load();
    }
}

void da_grass_level_load()
{
    release_all();
    g.failed = false;
    CDetailManager* dm = RImplementation.Details;
    if (!dm || !dm->m_blades || !dm->dtSlots || !g_pWorld)
        return;
    const auto fail = [dm](pcstr why) {
        Msg("! [grass] the blade grass is off on this level (%s): the detail cards draw every class", why);
        release_all();
        g.failed = true;
        dm->SetBladesActive(false);
    };
    if (!shaders_present())
        return fail("the compute shaders are missing");
    if (!create_shaders())
        return fail("the shaders failed to compile");

    g.size_x = dm->dtH.x_size();
    g.size_z = dm->dtH.z_size();
    g.offs_x = int(dm->dtH.x_offs());
    g.offs_z = int(dm->dtH.z_offs());
    g.slot_copy.assign(dm->dtSlots, dm->dtSlots + size_t(g.size_x) * g.size_z);
    g.slots = g.slot_copy.data();
    // The stock colour bits mean nothing to the blades; red, green and blue carry the reed beds' water, mask and the
    // box's drop below.
    for (DetailSlot& S : g.slot_copy)
    {
        S.c_r = 0;
        S.c_g = 0;
        S.c_b = 0;
    }
    for (u32 i = 0; i < dm->objects.size() && i < dm_max_objects; ++i)
        g.id_profile[i] = u8(da_grass_object_profile(*dm->objects[i]) + 1);
    apply_reed_beds(*dm);
    g.level_hmax = 0.3f;
    g.max_area_width = g_grass_reach->typical_leaf;
    for (u32 c = 0; c < da_grass_communities; ++c)
    {
        const DaGrassCommunity& C = g_data.communities[c];
        bool used = false;
        for (u32 i = 0; i < dm_max_objects; ++i)
            used = used || g.id_profile[i] == c + 1;
        g.profile_dens[c] = 0.f;
        if (!used || !C.used)
            continue;
        for (u32 i = 0; i < C.count + C.forbs; ++i)
        {
            const DaGrassProfile& P = g_data.profiles[i < C.count ? C.species[i] : C.forb[i - C.count]];
            g.profile_dens[c] = std::max(g.profile_dens[c], species_lanes(P, ps_r__Detail_height));
            // (The tallest tuft of the tallest patch: da_grass_gen.cs spreads the heights by the species' height_var
            // and makes up for its runts; a leaf that turns over is up to 1.6 times its length, grass_warp_of.)
            const float tall = (1.f + 0.6f * P.height_var) * (1.f + P.height_var) / (1.f - 0.375f * P.runts);
            g.level_hmax = std::max({g.level_hmax, P.leaf_h[1] * tall * 1.6f, (P.culm_h[1] + P.head_len[1]) * tall});
            g.max_area_width = std::max({g.max_area_width, P.leaf_w[1], P.culm_w[1] * 2.f});
        }
    }
    // A reed bed's culms stand that much taller for the water over their roots.
    g.level_hmax += s_reed_emerge_max;
    g.slot_info.assign(size_t(g.size_x) * g.size_z, 0);
    g.tile_cache.clear();
    g.tile_kept = 0;
    bool any = false;
    float y_lo = flt_max, y_hi = -flt_max;
    for (size_t i = 0; i < g.slot_info.size(); ++i)
    {
        const DetailSlot& s = g.slots[i];
        const u32 ids[4] = {s.id0, s.id1, s.id2, s.id3};
        u32 info = 0;
        for (u32 k = 0; k < 4; ++k)
        {
            if (ids[k] == DetailSlot::ID_Empty || ids[k] >= dm_max_objects || !g.id_profile[ids[k]])
                continue;
            const DetailPalette& pal = s.palette[k];
            const u32 amax = std::max({u32(pal.a0), u32(pal.a1), u32(pal.a2), u32(pal.a3)});
            if (amax)
                info |= (u32(g.id_profile[ids[k]]) | (amax << 4)) << (8 * k);
        }
        g.slot_info[i] = info;
        any = any || info;
        if (info)
        {
            y_lo = std::min(y_lo, s.r_ybase());
            y_hi = std::max(y_hi, s.r_ybase() + s.r_yheight());
        }
    }
    if (!any)
        return fail("no slot of the level grows blade grass");
    // The ground window's heights lie in the boxes of the slots that grow blades (da_grass_ground.cs): sixteen bits
    // over their span, a metre of margin each side.
    g.gy_lo = y_lo - 1.f;
    g.gy_span = std::max(y_hi - y_lo + 2.f, 1.f);

    const u32 srv = gvk::BIND_SHADER_RESOURCE, uav = gvk::BIND_UNORDERED_ACCESS;
    const u32 zero_counts[kCountWords]{};
    const u32 zero_args[kBins * 5]{};
    const u32 zero_split[4]{};
    if (!make_buffer(g.slots_b, u32(g.slot_info.size() * sizeof(DetailSlot)), srv, 0, g.slots) ||
        !make_buffer(g.tables_b, kTabTotal * 16, srv, 0, nullptr) || !reset_tables() ||
        !make_buffer(g.groups_b, kMaxGroups * sizeof(TileGroup), srv, 0, nullptr) ||
        !make_buffer(g.stamps_b, kMaxStamps * kStampBytes, srv, 0, nullptr) ||
        !make_buffer(g.counts_b, sizeof(zero_counts), srv | uav, 0, zero_counts) ||
        !make_buffer(g.args_b, sizeof(zero_args), uav, gvk::RESOURCE_MISC_DRAWINDIRECT_ARGS, zero_args) ||
        !make_buffer(g.list_b, kMaxList * 4, srv | uav, 0, nullptr) ||
        !make_buffer(g.split_args_b, sizeof(zero_split), uav, gvk::RESOURCE_MISC_DRAWINDIRECT_ARGS, zero_split))
        return fail("the buffers could not be created");
    for (gvk::Buffer*& staging : g.staging)
    {
        gvk::BufferDesc desc{};
        desc.ByteWidth = g.counts_b.bytes;
        desc.Usage = gvk::USAGE_STAGING;
        desc.CPUAccessFlags = gvk::CPU_ACCESS_READ;
        if (gvk::Failed(HW.pDevice->CreateBuffer(&desc, nullptr, &staging)))
            return fail("the readback buffers could not be created");
    }
    if (!create_ground_cells())
        return fail("the collision mesh is not available");
    const u32 press_side = g_grass_press->side;
    if (!make_texture(g.push[0], press_side, gvk::FORMAT_R16G16_FLOAT, 4, true) ||
        !make_texture(g.push[1], press_side, gvk::FORMAT_R16G16_FLOAT, 4, true) ||
        !make_texture(g.stamp, press_side, gvk::FORMAT_R32_UINT, 4, true))
        return fail("the push field could not be created");
    if (!create_bins())
        return fail("the blade buffers could not be created");
    if (!create_geometry())
        return fail("the blade geometry could not be created");
    publish_cover(*dm);
    g.loaded = g.active = true;
    fill_tint(da_season_day(), blade_reach().R, std::clamp(da_snow_frame().grass_visible, 0.f, 1.f), ps_r__Detail_height);
    Msg("* [grass] blades on: %u x %u slots, %u MB of records", g.size_x, g.size_z,
        (g.records * kRec + g.heads * kHeadRec) >> 20);
}

void da_grass_frame_latch()
{
    if (!g.active)
        return;
    Latch& L = g.latch;
    if (L.frame == Device.dwFrame)
        return;
    CDetailManager* dm = RImplementation.Details;
    if (!dm)
        return;
    const bool continuous = L.frame + 1 == Device.dwFrame && !da_history_reset();
    L.frame = Device.dwFrame;
    L.frame_mod = da_dither_frame();
    L.cam = Device.vCameraPosition;
    L.lod.mad(L.cam, Fvector{Device.vCameraDirection.x, 0.f, Device.vCameraDirection.z}.normalize_safe(), ps_r__dbg_grass_eye);
    L.fwd = Device.vCameraDirection;
    L.view.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);
    for (u32 i = 0; i < 6; ++i)
    {
        if (i < L.view.p_count)
            L.planes[i].set(L.view.planes[i].n.x, L.view.planes[i].n.y, L.view.planes[i].n.z, L.view.planes[i].d);
        else
            L.planes[i].set(0.f, 0.f, 0.f, -1e30f);
    }
    const PresetColumns& preset = g_grass_presets->columns[g.preset];
    const GrassReach& rules = *g_grass_reach;
    // A preset with other buffer sizes: the new buffers before anything of this frame records a draw.
    if (g.records != budget_columns().records && !create_bins())
    {
        Msg("! [grass] the blade buffers could not be resized");
        g.active = false;
        return;
    }
    // The LOD distances follow the detail radius, the reach goes past it (blade_reach).
    const float R_detail = std::max(dm_current_fade, rules.least_radius);
    const Reach reach = blade_reach();
    L.R = reach.R;
    L.d1 = std::min(preset.d1, R_detail);
    L.d2 = reach.d2;
    L.taper_inv = reach.taper_inv;
    L.stand_inv = g.floor_k / (rules.thins_over * L.d1);
    L.kpx = preset.kpx;
    // One render pixel per metre of view depth (the upscaler's input height).
    const float render_h = float(std::max(Device.dwRenderHeight ? Device.dwRenderHeight : Device.dwHeight, 1u));
    // Without TAA or an upscaler nothing resolves a blade under two pixels wide: the far field shimmered and flickered
    // with every sway (SMAA works on edges within one frame). The floor widens then: fewer, wider blades, the same
    // coverage.
    const float no_temporal_k = da_temporal_active() ? 1.f : rules.without_smoothing;
    L.wmin_per_m = L.kpx * g.floor_k * no_temporal_k * 2.f * std::tan(deg2rad(Device.fFOV) * 0.5f) / render_h;
    // r__detail_density (a spacing) linear in 1/spacing (D4); r__detail_height scales lengths and the fold.
    L.density_scale = std::clamp(rules.spacing / std::max(ps_current_detail_density, 0.05f), rules.density.x, rules.density.y);
    L.height = ps_r__Detail_height;
    // The lattice holds the densest species of the level's communities at the height setting (it decides the folds).
    float dlat = 0.f;
    for (u32 c = 0; c < da_grass_communities; ++c)
    {
        if (!g.profile_dens[c])
            continue;
        const DaGrassCommunity& C = g_data.communities[c];
        float lanes = 0.f;
        for (u32 i = 0; i < C.count + C.forbs; ++i)
            lanes = std::max(lanes, species_lanes(g_data.profiles[i < C.count ? C.species[i] : C.forb[i - C.count]], L.height));
        g.profile_dens[c] = std::max(lanes, 1e-3f);
        dlat = std::max(dlat, lanes * L.density_scale);
    }
    L.dlat = dlat;
    L.s0 = dlat > 0.f ? 1.f / std::sqrt(dlat) : 1.f;
    const float smap = float(std::max(u32(RImplementation.o.smapsize), 256u));
    // No sun this frame (night, the static sun): no blade is made for its cascades.
    const bool sun = RImplementation.sun_cascades_this_frame();
    L.shadow_near = sun;
    L.shadow_mid = sun && preset.shadow_mid;
    // A cascade's ortho box spans its size (render_phase_sun.cpp: +/- size / 2): one texel is size / smap.
    const float near_box = da_sun_cascade_size(0);
    L.near_texel = g.floor_k * near_box / smap;
    L.mid_reach = float(ps_r__grass_shadow_dist);
    L.mid_texel = g.floor_k * std::max(da_sun_cascade_size(1), 1.f) / smap;
    L.sun_share = 0.f;
    L.caster_reach = L.shadow_mid ? L.mid_reach : (L.shadow_near ? near_box : 0.f);
    if (g_pGamePersistent)
    {
        const env::WeatherFrame& weather = env::frame().weather;
        if (sun)
        {
            const auto lum = [](float r, float g, float b) { return 0.2126f * r + 0.7152f * g + 0.0722f * b; };
            const float ls = lum(weather.sun_color.x, weather.sun_color.y, weather.sun_color.z);
            const float lh = lum(weather.hemi_color.x, weather.hemi_color.y, weather.hemi_color.z);
            L.sun_share = std::clamp(ls / std::max(ls + lh, 1e-4f), 0.f, 1.f);
        }
        L.sun = env::frame().weather.sun_dir;
        L.sun.invert();
        if (L.sun.square_magnitude() < 1e-6f)
            L.sun.set(0.f, 1.f, 0.f);
        L.sun.normalize();
    }
    const float now = Device.clock.waves[0];
    L.time_prev = continuous ? L.time : now;
    L.time = now;
    L.motion = da_motion_vectors_active() || ps_r__motion_vectors;
    const SSnowFrame& snow = da_snow_frame();
    L.snow = snow.active;
    L.grass_visible = std::clamp(snow.grass_visible, 0.f, 1.f);
    const float day = da_season_day(), day_prev = continuous ? da_season_day_prev() : day;
    // Each community's densest species at the day (its season density), the tiles' bound.
    for (u32 c = 0; c < da_grass_communities; ++c)
    {
        L.dens_now[c] = 0.f;
        if (!g.profile_dens[c])
            continue;
        const DaGrassCommunity& C = g_data.communities[c];
        for (u32 i = 0; i < C.count + C.forbs; ++i)
        {
            const u32 p = i < C.count ? C.species[i] : C.forb[i - C.count];
            const DaGrassProfile& P = g_data.profiles[p];
            L.dens_now[c] = std::max(L.dens_now[c], species_lanes(P, L.height) * L.density_scale *
                std::max(curve_or(g_data.keys[p].s[gkDensity], day, 1.f), 0.f) * (P.winter_stand > 0.5f ? 1.f : L.grass_visible));
        }
    }
    for (u32 i = 0; i < 2; ++i)
    {
        const CDetailManager::DumpInputs in = dm->hw_DumpInputs(i);
        L.wave[i * 2] = in.wave;
        L.wave[i * 2 + 1] = in.wind;
        L.wave_prev[i * 2] = in.wave_prev;
        L.wave_prev[i * 2 + 1] = in.wind_prev;
    }
    // The far records' copies: none where the reach ends before they would begin (QA: r__dbg_grass 4096 none at all).
    // A copy stands within the spread of the way between two records: of the view by the pixel rule's share of the
    // lanes, sqrt(d) apart; of the middle cascade by its keep, the same all the way, taken at its reach.
    const GrassCopies& several = *g_grass_copies;
    const bool copies_on = !(ps_r__dbg_grass & 4096);
    const float copy_from = std::max(L.d2, several.from);
    const bool copies = copies_on && copy_from < L.R;
    L.copy = {copies ? copy_from : flt_max, 1.f / (several.grow * copy_from), copies ? float(kCopies - 1) : 0.f,
        several.spread * L.s0 * std::sqrt(float(kCopies) * L.wmin_per_m / rules.typical_leaf)};
    const bool copies_sh = copies_on && L.shadow_mid && near_box < L.mid_reach;
    L.copy_sh = {copies_sh ? near_box : flt_max, 1.f / (several.shadow_grow * near_box), copies_sh ? float(kCopies - 1) : 0.f,
        several.spread * L.s0 * std::sqrt(float(kCopies) * 3.f * L.mid_texel / (rules.typical_caster * std::max(L.mid_reach, 1.f)))};
    L.leaf_tris = !(ps_r__dbg_grass & 8192);
    // View bins: two near, three middle, four far (geometric), near to far. The far bins from the copies' start on draw
    // their records as several blades: all four where the copies begin with the far triangles, else the first far bin
    // ends where they begin.
    const bool split = copies && copy_from > L.d2;
    const float far0 = split ? copy_from : L.d2;
    const u32 far_bins = split ? 3u : 4u;
    const float q = std::pow(std::max(L.R / far0, 1.f), 1.f / float(far_bins));
    float bounds[kViewBins] = {L.d1 * 0.5f, L.d1, L.d1 + (L.d2 - L.d1) / 3.f, L.d1 + 2.f * (L.d2 - L.d1) / 3.f, L.d2};
    bounds[kBinLod2] = far0;
    for (u32 b = kViewBins - far_bins; b + 1 < kViewBins; ++b)
        bounds[b] = bounds[b - 1] * q;
    bounds[kViewBins - 1] = L.R + 1.f;
    for (u32 i = 0; i < 12; ++i)
        L.bin_far[i] = i < kViewBins ? bounds[i] : L.R + 1.f;
    const u32 copy_bin = copies ? kViewBins - far_bins : kViewBins;
    for (u32 b = 0; b < kBins; ++b)
        L.cls[b] = bin_class(b, copy_bin, copies_sh, L.leaf_tris);
    // The tables change only with the day, the height setting and the snow's grass visibility: unchanged, they are
    // neither filled nor uploaded again (64 species' keys are a few thousand curve reads a frame).
    if (day != g.tab_day || day_prev != g.tab_day_prev || L.height != g.tab_height || L.grass_visible != g.tab_visible)
    {
        fill_tables(day, day_prev, L.height, L.grass_visible);
        g.tab_day = day;
        g.tab_day_prev = day_prev;
        g.tab_height = L.height;
        g.tab_visible = L.grass_visible;
        g.tab_upload = true;
    }
    fill_tint(day, L.R, L.grass_visible, L.height);
    ConstantEpoch::frame_changed();
    if (g.rebalance)
    {
        layout_bins(g.need);
        g.rebalance = false;
    }
    std::copy(std::begin(g.base), std::end(g.base), std::begin(L.base));
    std::copy(std::begin(g.cap), std::end(g.cap), std::begin(L.cap));
}

void da_grass_calc(const Fvector&)
{
    if (!g.active || g.latch.frame != Device.dwFrame)
        return;
    build_tiles();
}

float da_grass_green() { return g.active ? g.green.load(std::memory_order_relaxed) : 0.f; }

bool da_grass_brushes(const Fvector& feet, float, float min_height, float below_feet, float above_feet)
{
    const GrassHeard& rules = *g_grass_heard;
    if (!g.active || g.latch.grass_visible <= rules.least_visible)
        return false;
    const int sx = iFloor(feet.x / DETAIL_SLOT_SIZE) + g.offs_x, sz = iFloor(feet.z / DETAIL_SLOT_SIZE) + g.offs_z;
    if (sx < 0 || sz < 0 || sx >= int(g.size_x) || sz >= int(g.size_z))
        return false;
    const DetailSlot& s = g.slots[size_t(sz) * g.size_x + size_t(sx)];
    const float fx = feet.x / DETAIL_SLOT_SIZE - std::floor(feet.x / DETAIL_SLOT_SIZE);
    const float fz = feet.z / DETAIL_SLOT_SIZE - std::floor(feet.z / DETAIL_SLOT_SIZE);
    const u32 ids[4] = {s.id0, s.id1, s.id2, s.id3};
    float height = 0.f;
    for (u32 k = 0; k < 4; ++k)
    {
        if (ids[k] == DetailSlot::ID_Empty || ids[k] >= dm_max_objects || !g.id_profile[ids[k]])
            continue;
        const DetailPalette& pal = s.palette[k];
        const float a = ((float(pal.a0) * (1.f - fx) + float(pal.a1) * fx) * (1.f - fz) +
            (float(pal.a2) * (1.f - fx) + float(pal.a3) * fx) * fz) / 15.f;
        if (a < rules.least_cover)
            continue;
        // This season's blades of the community: the new growth, or last year's thatch while it stands.
        const DaGrassCommunity& C = g_data.communities[g.id_profile[ids[k]] - 1u];
        float h_comm = 0.f;
        for (u32 i = 0; i < C.count; ++i)
        {
            const u32 p = C.species[i];
            const DaGrassProfile& P = g_data.profiles[p];
            const Fvector4& K0 = g.tables[kTabSeas + p * kSeasF4];
            const float rel = std::max(K0.x, K0.w > rules.thatch_from ? rules.thatch_height : 0.f);
            h_comm += C.share[i] * (P.form < 0.5f ? P.leaf_h[1] : g_grass_shade->stem_leaves * P.culm_h[1]) * rel;
        }
        height = std::max(height, h_comm * g.latch.height * rules.blade_height);
    }
    if (height < min_height)
        return false;
    const float base = s.r_ybase(), top = base + s.r_yheight();
    if (base > feet.y + above_feet)
        return false;
    const float root = std::clamp(feet.y, base, top);
    if (root + height < feet.y - below_feet)
        return false;
    if (g.latch.snow && da_snow_depth_at(feet.x, feet.z) >= height * rules.snowed_under)
        return false;
    return true;
}

void da_grass_frame_ensure_latch()
{
    if (!da_grass_active())
        return;
    CDetailManager* dm = RImplementation.Details;
    if (!dm || !dm->m_blades)
        return;
    if (g.latch.frame != Device.dwFrame)
    {
        dm->WaitForCalc();
        da_grass_frame_latch();
    }
    // Calculate has joined the occlusion raster by now: the groups are built beside the views' walks.
    if (g.active && !g_expand_task)
        g_expand_task = TaskScheduler->AddTask("grass: groups", After{dm->m_calc}, [] { expand_tiles(); });
}

void da_grass_frame_prepare(CBackend& cmd)
{
    // Before any way out: the task belongs to this frame.
    const TaskHandle expanding = std::exchange(g_expand_task, {});
    TaskScheduler->Wait(expanding);
    if (!da_grass_active())
        return;
    CDetailManager* dm = RImplementation.Details;
    if (!dm || !dm->m_blades)
        return;
    dm->WaitForCalc();
    if (g.latch.frame != Device.dwFrame)
    {
        // A frame without the detail manager's update (a paused menu over the level): this frame's
        // state, last frame's tiles.
        da_grass_frame_latch();
    }
    if (!g.active)
        return;
    if (!expanding)
        expand_tiles();
    gvk::Context* ctx = HW.get_context(cmd.context_id);
    if (g.tab_upload)
    {
        ctx->UpdateSubresource(g.tables_b.buf, 0, nullptr, g.tables, 0, 0);
        g.tab_upload = false;
    }
    if (g.clump_upload && g.clump_tex)
    {
        ctx->UpdateSubresource(g.clump_tex, 0, nullptr, g.clumps, sizeof(g.clumps[0]), 0);
        g.clump_upload = false;
    }
    update_tufts(cmd);
    if (g.group_count)
    {
        const gvk::Box box{0, 0, 0, u32(g.group_count * sizeof(TileGroup)), 1, 1};
        ctx->UpdateSubresource(g.groups_b.buf, 0, &box, g.groups.data(), 0, 0);
    }
    update_ground(cmd);
    update_push(cmd);
    g.prepared_frame = Device.dwFrame;
}

// The generation kernels' constants and the depth pyramid.
static void set_gen_constants(CBackend& cmd, bool occlusion)
{
    const Latch& L = g.latch;
    cmd.set_c("da_grass_cam", L.lod.x, L.lod.y, L.lod.z, L.R);
    cmd.set_c("da_grass_fwd", L.fwd.x, L.fwd.y, L.fwd.z, L.wmin_per_m);
    const float fade_start = g_grass_reach->fade_from * L.R;
    cmd.set_c("da_grass_lod", L.d1, L.d2, fade_start, 1.f / std::max(L.R - fade_start, g_grass_reach->fade_least));
    cmd.set_c("da_grass_taper", L.d2, L.taper_inv, L.stand_inv, 0.f);
    cmd.set_c("da_grass_lat", L.s0, L.dlat, L.density_scale, L.height);
    cmd.set_c("da_grass_time", L.time, L.time_prev, L.motion ? 1.f : 0.f, float(L.frame_mod));
    cmd.set_c("da_grass_sh", L.shadow_near ? da_sun_cascade_size(0) : 0.f, L.shadow_mid ? L.mid_reach : 0.f, L.near_texel, L.mid_texel);
    cmd.set_c("da_grass_slot", float(g.offs_x), float(g.offs_z), float(g.size_x), float(g.size_z));
    cmd.set_c("da_grass_gwin", float(g.gx), float(g.gz), float(g.ground.size), g.gtexel);
    cmd.set_c("da_grass_gy", g.gy_lo, g.gy_span, 0.f, 0.f);
    cmd.set_c("da_grass_pwin", push_window(g.pcur));
    cmd.set_c("da_grass_pwin_prev", push_window(g.pcur ^ 1u));
    cmd.set_c("da_grass_snow", L.snow ? 1.f : 0.f, float(g.pin), float(ps_r__dbg_grass),
        occlusion && (ps_r__grass_occlusion & 4) ? 1.f : 0.f);
    cmd.set_c("da_grass_water", s_reed_emerge_k, s_reed_emerge_max, tile_margin(g.level_hmax * L.height) + copy_reach_max(L),
        0.f);
    cmd.set_c("da_grass_copy", L.copy);
    cmd.set_c("da_grass_copy_sh", L.copy_sh);
    for (u32 i = 0; i < 6; ++i)
        cmd.set_ca("da_grass_planes", i, L.planes[i]);
    for (u32 i = 0; i < 3; ++i)
        cmd.set_ca("da_grass_bin_d", i, L.bin_far[i * 4], L.bin_far[i * 4 + 1], L.bin_far[i * 4 + 2], L.bin_far[i * 4 + 3]);
    set_bins(cmd, "da_grass_bin_base", L.base);
    set_bins(cmd, "da_grass_bin_cap", L.cap);
    for (u32 i = 0; i < 4; ++i)
    {
        cmd.set_ca("da_grass_wave", i, L.wave[i]);
        cmd.set_ca("da_grass_wave_prev", i, L.wave_prev[i]);
    }
    // The occlusion test's pyramid (da_hzb.h).
    da_hzb_bind(cmd, 6, occlusion);
    cmd.set_c("da_grass_split", float(kMaxList), 0.f, float(1u | (g.cascades << 1)), 0.f);
}

// Scene stage, once the opaque world, the LODs, the trees and the shrubs are in the depth (r2_R_render.cpp
// render_details): this frame's depth pyramid, then the blades against it.
void da_grass_generate(CBackend& cmd)
{
    if (!g.active || g.prepared_frame != Device.dwFrame || g.generated_frame == Device.dwFrame)
        return;
    g.generated_frame = Device.dwFrame;
    gvk::Context* ctx = HW.get_context(cmd.context_id);
    const bool occlusion = (ps_r__grass_occlusion & 2) && g.group_count && da_hzb_build_stage(cmd);
    const u32 zero[4]{};
    ctx->ClearUnorderedAccessViewUint(g.counts_b.uav, zero);
    const Latch& L = g.latch;
    g.cascades = (da_sun_cascade_renders(0) ? 1u : 0u) | (da_sun_cascade_renders(1) ? 2u : 0u);
    if (g.group_count)
    {
        // Every lane as far as the tests that need no growing, the list of those that may keep a record (with the records),
        // then the listed lanes grown, 64 to a group.
        dispatch(cmd, g.s_select, g.group_count, 1,
            {{0, g.slots_b.srv}, {1, g.tables_b.srv}, {2, g.groups_b.srv}, {3, g.ground.srv}},
            {g.blades_b.uav, g.counts_b.uav, g.heads_b.uav, g.list_b.uav}, [&] { set_gen_constants(cmd, occlusion); });
        dispatch(cmd, g.s_split_args, 1, 1, {}, {g.counts_b.uav, g.split_args_b.uav},
            [&] { cmd.set_c("da_grass_split", float(kMaxList), 0.f, 0.f, 0.f); });
        dispatch(cmd, g.s_eval, 0, 0,
            {{0, g.slots_b.srv}, {1, g.tables_b.srv}, {2, g.groups_b.srv}, {3, g.ground.srv}, {4, g.push[g.pcur].srv},
                {5, g.push[g.pcur ^ 1u].srv}, {7, g.list_b.srv}},
            {g.blades_b.uav, g.counts_b.uav, g.heads_b.uav}, [&] { set_gen_constants(cmd, occlusion); }, g.split_args_b.buf);
    }
    dispatch(cmd, g.s_args, 1, 1, {}, {g.counts_b.uav, g.args_b.uav}, [&] {
        set_bins(cmd, "da_grass_bin_cap", L.cap);
        u32 per_instance[kBins]{}, first_index[kBins]{};
        for (u32 b = 0; b < kBins; ++b)
            if (L.cap[b])
            {
                per_instance[b] = g_vclass[L.cls[b]].indices;
                first_index[b] = g_vclass[L.cls[b]].first;
            }
        set_bins(cmd, "da_grass_args_n", per_instance);
        set_bins(cmd, "da_grass_args_i", first_index);
    });
    read_back(ctx);
    // The compute passes leave the G-buffer's targets, viewport and stencil to the draws after them.
    RImplementation.Target->phase_scene_begin_parallel(cmd, cmd.xforms.m_motion_pass);
}

void da_grass_render_gbuffer(CBackend& cmd)
{
    if (!da_grass_active() || g.latch.frame != Device.dwFrame)
        return;
    cmd.set_xform_world(Fidentity);
    // Near to far for early-Z: the near leaves, their short leaves, then the middle and far bins.
    draw_bins(cmd, g.s_blade, kBinLod0, kBinLod1 - 1, 0.f);
    // The short bin's leaves have their lobes cut (the only blades drawn with a discard).
    draw_bins(cmd, g.s_blade_cut, kBinShort, kBinShort, 0.f);
    draw_bins(cmd, g.s_blade, kBinShort3, kBinShort3, 0.f);
    draw_bins(cmd, g.s_blade, kBinLod1, kViewBins - 1, 0.f);
    draw_bins(cmd, g.s_head, kBinHead0, kBinHead1 + 1, 0.f);
    cmd.set_CullMode(CULL_CCW);
}

bool da_grass_casts(u32 cascade)
{
    if (!da_grass_active() || g.latch.frame != Device.dwFrame)
        return false;
    return cascade == 0 ? g.latch.shadow_near : (cascade == 1 && g.latch.shadow_mid);
}

void da_grass_render_cascade(CBackend& cmd, u32 cascade)
{
    if (!da_grass_casts(cascade))
        return;
    cmd.set_xform_world(Fidentity);
    if (cascade == 0)
    {
        draw_bins(cmd, g.s_shadow, kBinShNear, kBinShNear, g.latch.near_texel);
        draw_bins(cmd, g.s_head_shadow, kBinHeadSh, kBinHeadSh, g.latch.near_texel);
    }
    else
    {
        draw_bins(cmd, g.s_shadow, kBinShMid, kBinShMid, g.latch.mid_texel);
        draw_bins(cmd, g.s_shadow, kBinShMidX, kBinShMidX, g.latch.mid_texel);
    }
    cmd.set_CullMode(CULL_CCW);
}

Fvector4 da_grass_tuft_window()
{
    if (!g.tint_on || !g.tvalid)
        return {0.f, 0.f, 0.f, 0.f};
    // The window spans at least half its size less its 32-texel step around the camera.
    const float side = float(g_grass_shade->side), texel = g_grass_shade->texel;
    return {1.f / (texel * side), 1.f, (0.5f * side - 32.f) * texel, 0.f};
}

bool da_grass_ground_tint(Fvector4& cover_xf, Fvector4& tint, Fvector4& tint2, Fvector4 (&canopy)[16], Fvector4 (&canopy_ref)[16])
{
    cover_xf = g.tint_xf;
    tint = g.tint_on ? g.tint : Fvector4{0.f, 0.f, 0.f, 0.f};
    tint2 = g.tint2;
    for (u32 c = 0; c < 16; ++c)
    {
        canopy[c] = g.canopy[c];
        canopy_ref[c] = g.canopy_ref[c];
    }
    return g.tint_on;
}

void da_grass_pin_species(pcstr name)
{
    const pcstr arg = name ? skip_space(name) : "";
    g.pin = 0;
    if (*arg && xr_stricmp(arg, "off") && xr_stricmp(arg, "0"))
        for (u32 p = 0; p < da_grass_species; ++p)
            if (g_data.profiles[p].used && g_data.species_names[p].size() && !xr_stricmp(g_data.species_names[p].c_str(), arg))
                g.pin = p + 1;
    if (*arg && xr_stricmp(arg, "off") && !g.pin)
        Msg("! [grass] species pin: no species '%s'", arg);
    else
        Msg("* [grass] species pin: %s", g.pin ? g_data.species_names[g.pin - 1].c_str() : "off (the communities decide)");
}

void da_grass_stats()
{
    if (!g.active)
    {
        Msg("* [grass] blades off%s", g.failed ? " (failed on this level)" : "");
        return;
    }
    const Latch& L = g.latch;
    Msg("* [grass] preset %u, distance %u, R %.0f m, d1/d2 %.0f/%.0f m, cover %.2f at %.0f m and %.2f at R, lattice %.3f m (%.0f /m2), %u groups, %u lanes, %u of %u tiles hidden",
        g.preset, g.distance, L.R, L.d1, L.d2, taper_cover(L.R / g_grass_reach->of_radius, L.d2, L.taper_inv), L.R / g_grass_reach->of_radius,
        taper_cover(L.R, L.d2, L.taper_inv), L.s0, L.dlat, g.group_count, g.lane_count, g.hidden, u32(g.tiles.size()));
    if (L.copy.z > 0.f)
        Msg("* [grass] far records stand for %u blades from %.0f m (all of them from %.0f m, within %.2f m of the record at R)",
            kCopies, L.copy.x, L.copy.x + 1.f / L.copy.y, copy_reach(L.copy, L.R));
    if (L.copy_sh.z > 0.f)
        Msg("* [grass] middle cascade casters stand for %u blades from %.0f m (all of them from %.0f m, within %.2f m at %.0f m)",
            kCopies, L.copy_sh.x, L.copy_sh.x + 1.f / L.copy_sh.y, copy_reach(L.copy_sh, L.mid_reach), L.mid_reach);
    static constexpr pcstr names[kBins] = {"lod0 a", "lod0 b", "lod1 a", "lod1 b", "lod1 c", "lod2 a", "lod2 b", "lod2 c",
        "lod2 d", "sun near", "sun mid", "head 0", "head 1 a", "head 1 b", "head sun", "short", "stem leaf", "sun mid x"};
    for (u32 b = 0; b < kBins; ++b)
        Msg("* [grass]   %-9s %7u / %7u records, %2u vertices", names[b], g.counts_seen[b], g.cap[b], g_vclass[L.cls[b]].verts);
    Msg("* [grass] overflowing frames %u, budget floor x%.2f, ground window %u texels of %.2f m, %u MB of records",
        g.overflow_frames, g.floor_k, g.ground.size, g.gtexel, (g.records * kRec + g.heads * kHeadRec) >> 20);
    Msg("* [grass] occlusion %d: tiles by HOM %s, by this frame's depth lanes %s and groups %s, %u of %u groups hidden",
        ps_r__grass_occlusion, (ps_r__grass_occlusion & 1) ? "on" : "off", (ps_r__grass_occlusion & 2) ? "on" : "off",
        (ps_r__grass_occlusion & 6) == 6 ? "on" : "off", g.groups_hidden, g.group_count);
}
} // namespace xray::render
