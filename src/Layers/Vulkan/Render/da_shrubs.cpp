// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The bushes' data (docs/dead-air/SHRUBS.md): the species, communities and stock kinds of dead_air_x64_shrubs.ltx; every
// stock bush of the level (an FLOD of tree parts whose content the data names a shrub class, from the vegetation's
// census) becomes one or more places, each with its size, its light and a species that grows in the level's real place,
// in the plants of the spot and at that size.

#include "stdafx.h"
#include "da_shrubs.h"
#include "da_grass_data.h"
#include "FTreeVisual.h"
#include "FHierrarhyVisual.h"
#include "xrRender_console.h"
#include "xrEngine/IGame_Level.h"
#include "xrCommon/xr_hash_map.h"

#include <unordered_map>

namespace xray::render
{
namespace da_veg
{
namespace
{
// The communities: the plants of a spot (the grass community's, a stock class's) and the plants of a level's real place.
constexpr u32 kCommunities = 64, kCommSpecies = 20;

// The stock classes the shrubs replace.
enum StockClass : u8
{
    clNone,
    clBush,      // one shrub
    clBushGroup, // two to five shrubs on one root
    clThicket,   // a 21 m mass of shrubs
    clConifer,   // a young spruce or juniper
    clCount
};
constexpr pcstr kClassNames[clCount] = {"NONE", "BUSH", "BUSH_GROUP", "THICKET", "CONIFER_BUSH"};

// configs\engine\bushes.ltx
struct SingleBush
{
    float height, width, ground_from, ground_reach;

    void Read(const Tuning::Section& in)
    {
        in(height, "height");
        in(width, "width");
        in(ground_from, "ground_from");
        in(ground_reach, "ground_reach");
    }
};
const Tuning::Table<SingleBush> g_single{"engine_bushes_single"};

struct BushClump
{
    u32 most;
    float spread, turn;
    Fvector2 height;
    float width, widest, ground_reach;

    void Read(const Tuning::Section& in)
    {
        in(most, "most", 1, 1000);
        in(spread, "spread");
        in(turn, "turn");
        in(height, "height");
        in(width, "width");
        in(widest, "widest");
        in(ground_reach, "ground_reach");
    }
};
const Tuning::Table<BushClump> g_clump{"engine_bushes_clump"};

StockClass class_by_name(pcstr s)
{
    s = skip_space(s);
    for (u32 c = clCount - 1; c > clNone; --c)
    {
        const size_t n = xr_strlen(kClassNames[c]);
        if (!xr_strnicmp(s, kClassNames[c], n) && !isalnum(u8(s[n])) && s[n] != '_')
            return StockClass(c);
    }
    return clNone;
}

u32 class_bits(pcstr v)
{
    u32 bits = 0;
    string64 item;
    for (u32 i = 0, n = _GetItemCount(v); i < n; ++i)
        if (const StockClass c = class_by_name(_GetItem(v, i, item)); c != clNone)
            bits |= 1u << c;
    return bits;
}

// A stock model the data names: its class, its look (dry cards, the Red Forest's red ones) and, for a group or a
// thicket, its clumps (model-space x, z, radius, top).
struct Kind
{
    StockClass cls{clNone};
    bool dry{}, red{};
    u32 clumps{};
    Fvector4 clump[8]{};
};

struct Data
{
    Species* species{};
    Community communities[kCommunities];
    // grass community (0..14) -> shrub community, stock class -> shrub community where no grass grows, the Red Forest's
    // community for the red stock.
    s8 grass_comm[16]{};
    s8 class_comm[clCount]{};
    s8 red_comm{-1};
    // [shrub_levels]: the bushes of each level's real place.
    xr_vector<std::pair<shared_str, s8>> level_comm;
    xr_node_hash_map<u64, Kind> kinds;
    std::unordered_multimap<u64, FamilyRow> families;
    // The size policy and the stand of a group's or a thicket's clump.
    float max_top[clCount]{};
    float min_scale{}, spacing{};
    float dry_dead{}; // the share of the dry stock that stands dead
};
Data g_data;

s32 species_by_name(pcstr name) { return row_by_name(g_data.species, 0, kShrubSpecies, name); }
s32 community_by_name(pcstr name) { return row_by_name(g_data.communities, 0, kCommunities, name); }

} // namespace

bool shrubs_read(Species* species, xr_vector<shared_str>* models)
{
    shrubs_drop();
    g_data.species = species;
    std::copy(g_bushes->max_top.begin(), g_bushes->max_top.end(), g_data.max_top + 1);
    g_data.min_scale = g_bushes->min_scale;
    g_data.spacing = g_bushes->spacing;
    g_data.dry_dead = g_bushes->dry_dead;
    std::fill(std::begin(g_data.grass_comm), std::end(g_data.grass_comm), s8(-1));
    std::fill(std::begin(g_data.class_comm), std::end(g_data.class_comm), s8(-1));
    if (!FS.exist("$game_config$", "dead_air_x64_shrubs.ltx"))
        return false;
    string_path fn;
    FS.update_path(fn, "$game_config$", "dead_air_x64_shrubs.ltx");
    CInifile ini(fn, TRUE);
    for (u32 i = 0; i < kShrubSpecies; ++i)
    {
        string64 name;
        xr_sprintf(name, "shrub_species_%u", i + 1);
        if (!ini.section_exist(name))
            continue;
        const CInifile::Sect& s = ini.r_section(name);
        parse_species(s, species[i], &class_bits);
        pcstr id = da_ini_value(s, "name");
        species[i].name = id ? skip_space(id) : name;
        read_models(s, "st_models", "shrubs", species[i].name.c_str(), models[i]);
        if (models[i].empty())
        {
            Msg("! [shrubs] data: species %s has no SpeedTree model (st_models) in meshes\\da\\shrubs: it is no species", species[i].name.c_str());
            species[i] = Species{};
        }
    }
    for (u32 i = 0; i < kCommunities; ++i)
    {
        string64 name;
        xr_sprintf(name, "shrub_community_%u", i + 1);
        if (!ini.section_exist(name))
            continue;
        const CInifile::Sect& s = ini.r_section(name);
        Community& c = g_data.communities[i];
        pcstr id = da_ini_value(s, "name");
        c.name = id ? skip_space(id) : name;
        parse_community(s, c, kCommSpecies, &species_by_name);
    }
    // The grass communities (by their names in dead_air_x64_seasons.ltx) and the stock classes.
    if (ini.section_exist("shrub_grass_community"))
    {
        const DaSeasonData& grass = da_season_data();
        for (const CInifile::Item& item : ini.r_section("shrub_grass_community").Data)
        {
            if (!item.first.c_str() || !item.second.c_str())
                continue;
            const s32 sc = community_by_name(skip_space(item.second.c_str()));
            for (u32 gc = 0; gc < da_grass_communities && sc >= 0; ++gc)
                if (grass.communities[gc].used && !xr_stricmp(da_grass_community_name(gc), item.first.c_str()))
                    g_data.grass_comm[gc] = s8(sc);
        }
    }
    if (ini.section_exist("shrub_class_community"))
        for (const CInifile::Item& item : ini.r_section("shrub_class_community").Data)
        {
            if (!item.first.c_str() || !item.second.c_str())
                continue;
            const StockClass cls = class_by_name(item.first.c_str());
            const s32 sc = community_by_name(skip_space(item.second.c_str()));
            if (cls != clNone && sc >= 0)
                g_data.class_comm[cls] = s8(sc);
        }
    if (ini.section_exist("shrub_levels"))
        for (const CInifile::Item& item : ini.r_section("shrub_levels").Data)
            if (item.first.c_str() && item.second.c_str())
                if (const s32 sc = community_by_name(skip_space(item.second.c_str())); sc >= 0)
                    g_data.level_comm.emplace_back(item.first, s8(sc));
    if (ini.section_exist("shrub_policy"))
    {
        const CInifile::Sect& s = ini.r_section("shrub_policy");
        if (pcstr v = da_ini_value(s, "max_top"))
        {
            string64 item;
            for (u32 i = 0, n = _GetItemCount(v); i < n; ++i)
            {
                _GetItem(v, i, item);
                pstr colon = strchr(item, ':');
                if (!colon)
                    continue;
                *colon = 0;
                if (const StockClass c = class_by_name(item); c != clNone)
                    g_data.max_top[c] = float(atof(colon + 1));
            }
        }
        read_float(s, "min_scale", g_data.min_scale);
        read_float(s, "spacing", g_data.spacing);
        read_float(s, "dry_dead", g_data.dry_dead);
        if (pcstr v = da_ini_value(s, "red_community"))
            g_data.red_comm = s8(community_by_name(skip_space(v)));
    }
    // The stock models: "<kind key> = CLASS[, dry][, red][, x:z:radius:top ...]".
    if (ini.section_exist("shrub_kinds"))
        for (const CInifile::Item& item : ini.r_section("shrub_kinds").Data)
        {
            if (!item.first.c_str() || !item.second.c_str())
                continue;
            Kind k;
            string256 field;
            pcstr v = item.second.c_str();
            const u32 n = _GetItemCount(v);
            k.cls = class_by_name(_GetItem(v, 0, field));
            if (k.cls == clNone)
                continue;
            for (u32 i = 1; i < n; ++i)
            {
                _GetItem(v, i, field);
                pcstr f = skip_space(field);
                if (!xr_stricmp(f, "dry"))
                    k.dry = true;
                else if (!xr_stricmp(f, "red"))
                    k.red = true;
                else if (k.clumps < 8)
                {
                    Fvector4& c = k.clump[k.clumps];
                    if (scan(f, c.x, ':', c.y, ':', c.z, ':', c.w) == 4)
                        ++k.clumps;
                }
            }
            g_data.kinds[u64(strtoull(item.first.c_str(), nullptr, 16))] = k;
        }
    // Other compiles of the known models: "<signature> = <kind key>:x0:y0:z0:x1:y1:z1:area, ..." (box in mm).
    if (ini.section_exist("shrub_families"))
        parse_families(ini.r_section("shrub_families"), g_data.families);
    u32 used = 0, files = 0, communities = 0;
    for (u32 i = 0; i < kShrubSpecies; ++i)
    {
        used += species[i].used ? 1 : 0;
        files += u32(models[i].size());
    }
    for (const Community& c : g_data.communities)
        communities += c.used ? 1 : 0;
    Msg("* [shrubs] data: %u species of %u models in %u communities, %u levels, %u stock models (%u other compiles)", used, files,
        communities, u32(g_data.level_comm.size()), u32(g_data.kinds.size()), u32(g_data.families.size()));
    return true;
}

void shrubs_drop()
{
    g_data.~Data();
    new (&g_data) Data();
}

StockLight stock_light(const FTreeVisual& part)
{
    const float sbc = ps_r__Tree_SBC * g_level_trees->light, lit = g_bushes->vertex_light;
    const FTreeVisualColors col = part.colors();
    return {std::clamp(sbc * (col.scale.w * lit + col.bias.w) * g_bushes->stock_hemi, 0.f, 1.f),
        std::clamp(sbc * (col.sun_scale * lit + col.sun_bias), 0.f, 1.f)};
}

namespace
{
// Every stock bush of the level: the census's FLODs whose content the data names; the size policy keeps the ones
// scaled into tree crowns stock. A bush of one clump is one place on its root, as tall as the stock top and as
// wide as its box (the passable hull the AI graph and the cover points were compiled around is about 0.7 of both); a
// group's and a thicket's clumps are filled with bushes about `spacing` apart, each on the ground under it.
void collect(xr_vector<BushSite>& out)
{
    Census& C = census();
    u32 known = 0, oversize = 0, lying = 0;
    const SingleBush& single = *g_single;
    const BushClump& law = *g_clump;
    for (u32 ci = 0; ci < C.candidates.size(); ++ci)
    {
        const Candidate& c = C.candidates[ci];
        const u64 key = kind_of(C, c, g_data.kinds, g_data.families);
        if (!key)
            continue;
        const Kind* kind = &g_data.kinds.find(key)->second;
        ++known;
        const FTreeVisual* first = C.parts[c.parts[0]].visual;
        const Fmatrix& xf = first->world();
        const float scale_y = xf.j.magnitude(), scale_x = xf.i.magnitude();
        Fbox box;
        box.invalidate();
        for (u32 p : c.parts)
            box.merge(C.parts[p].visual->vis.box);
        const float top = box.vMax.y - xf.c.y;
        if (scale_y < g_data.min_scale || top > g_data.max_top[kind->cls])
        {
            oversize += top > g_data.max_top[kind->cls] ? 1u : 0u;
            continue;
        }
        // A model lying on the ground stays the stock dead wood: a grown bush would stand up on its root and sway.
        if (first->lying())
        {
            ++lying;
            continue;
        }
        const StockLight baked = stock_light(*first);
        BushSite base;
        base.cls = kind->cls;
        base.dry = kind->dry;
        base.red = kind->red;
        base.flod = c.flod;
        base.parent = c.parent;
        base.hemi = baked.hemi;
        base.sun = baked.sun;
        base.candidate = ci;
        if (kind->clumps == 0 || (kind->clumps == 1 && kind->cls != clThicket))
        {
            BushSite P = base;
            // (Its stock root may hang over the ground or lie under it.)
            P.root.set(xf.c.x, ground_at(xf.c.x, xf.c.z, xf.c.y + single.ground_from, single.ground_reach, xf.c.y, true), xf.c.z);
            P.height = top * single.height;
            P.width = std::max(box.vMax.x - box.vMin.x, box.vMax.z - box.vMin.z) * single.width;
            out.push_back(P);
            continue;
        }
        for (u32 k = 0; k < kind->clumps; ++k)
        {
            // A clump: its centre and radius in the model, its top; a wide one holds several bushes on a jittered
            // sunflower spiral, their heights varying under its top, each on the ground under it.
            const Fvector4& cl = kind->clump[k];
            Fvector centre;
            xf.transform_tiny(centre, Fvector{cl.x, 0.f, cl.y});
            const float r = cl.z * scale_x, h = cl.w * scale_y;
            const u32 n = std::clamp(u32(std::lround(r * r / (g_data.spacing * g_data.spacing))), 1u, law.most);
            const u32 hsh = pos_hash(centre);
            for (u32 i = 0; i < n; ++i)
            {
                BushSite P = base;
                const float rr = n > 1 ? r * law.spread * std::sqrt((float(i) + 0.5f) / float(n)) : 0.f;
                const float az = float(i) * 2.39996323f + hash01(hsh + i) * law.turn;
                const float x = centre.x + std::cos(az) * rr, z = centre.z + std::sin(az) * rr;
                P.root.set(x, ground_at(x, z, xf.c.y + h, h + law.ground_reach, centre.y, true), z);
                P.height = h * (n > 1 ? law.height.x + law.height.y * hash01(hsh * 7u + i) : single.height);
                P.width = n > 1 ? std::min(2.f * r / std::sqrt(float(n)) * law.width, P.height * law.widest) : 2.f * r * single.width;
                out.push_back(P);
            }
        }
    }
    Msg("* [shrubs] %u FLODs of tree parts, %u stock bushes of the data (%u places), %u kept stock (oversize), %u "
        "kept stock (lying)",
        u32(C.candidates.size()), known - oversize - lying, u32(out.size()), oversize, lying);
}

// The community of the level's real place ([shrub_levels]; -1 none).
s32 level_community()
{
    if (!g_pWorld)
        return -1;
    for (const auto& [name, comm] : g_data.level_comm)
        if (!xr_stricmp(name.c_str(), g_pWorld->name().c_str()))
            return comm;
    return -1;
}

// A place's species: of the plants of the spot (the Red Forest's for the red stock, the grass's under it) those that
// grow in the level's real place, by both shares; else any of the level's; else its stock class's. Each time the ones
// that stand in for the class and reach its height - a quarter beyond their own - first, then of any height. (A conifer is
// the level's alone: the spots' communities say the undergrowth, not what pines seed themselves there.)
s32 pick_species(const BushSite& P, u32 h, s32 level)
{
    const auto used = [](s32 c) -> const Community* { return c >= 0 && g_data.communities[c].used ? &g_data.communities[c] : nullptr; };
    s32 spot = P.red ? g_data.red_comm : -1;
    if (spot < 0)
    {
        const s32 gc = da_grass_community_at(P.root.x, P.root.z);
        spot = gc >= 0 && gc < 16 ? g_data.grass_comm[gc] : -1;
    }
    const Community* place = used(level);
    const Community* here = P.cls == clConifer ? nullptr : used(spot);
    const std::pair<const Community*, const Community*> tries[3] = {{here, place}, {place, nullptr}, {used(g_data.class_comm[P.cls]), nullptr}};
    for (const auto& [C, within] : tries)
        for (u32 any = 0; C && any < 2; ++any)
        {
            float total = 0.f, w[kCommSpecies]{};
            for (u32 i = 0; i < C->count; ++i)
            {
                const Species& S = g_data.species[C->species[i]];
                if (!(S.classes & (1u << P.cls)) || (!any && (P.height < S.height[0] * g_bushes->grows.x || P.height > S.height[1] * g_bushes->grows.y)))
                    continue;
                float share = C->share[i];
                if (within)
                {
                    const u8* at = std::find(within->species, within->species + within->count, C->species[i]);
                    share *= at != within->species + within->count ? within->share[at - within->species] : 0.f;
                }
                total += w[i] = share;
            }
            float x = hash01(h) * total;
            for (u32 i = 0; i < C->count && total > 0.f; ++i)
                if (w[i] > 0.f && (x -= w[i]) <= 0.f)
                    return s32(C->species[i]);
        }
    return -1;
}
} // namespace

void shrubs_sites(xr_vector<BushSite>& out, pcstr pinned)
{
    out.clear();
    if (g_data.kinds.empty())
        return;
    collect(out);
    // (Pinned to `all`, the bushes of the level take the species in turn: one load shows every one of them.)
    const bool in_turn = pinned && !xr_strcmp(pinned, "all");
    u32 turn = 0;
    const auto next = [&turn]
    {
        for (u32 k = 0; k < kShrubSpecies; ++k)
            if (g_data.species[turn = (turn + 1) % kShrubSpecies].used)
                return s32(turn);
        return -1;
    };
    const s32 pin = pinned && *pinned && !in_turn ? species_by_name(pinned) : -1;
    if (pinned && *pinned && !in_turn && pin < 0)
        Msg("! [shrubs] species pin: no species '%s'", pinned);
    const s32 level = level_community();
    for (BushSite& P : out)
    {
        const u32 h = pos_hash(P.root);
        P.species = in_turn ? next() : pin >= 0 ? pin : pick_species(P, h, level);
        if (P.species >= 0)
            P.dead = hash01(h ^ 0x5bd1e995u) < g_data.species[P.species].dead + (P.dry ? g_data.dry_dead : 0.f);
    }
}
} // namespace da_veg
} // namespace xray::render
