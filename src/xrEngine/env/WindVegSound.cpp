// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "WindVegSound.h"
#include "Environment.h"
#include "IGame_Persistent.h"
#include "IGame_Level.h"
#include "xrCore/Tuning.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "xrSound/MaterialSounds.h"

namespace
{
struct RustleLaw
{
    // Of the grass, a bush, a tree.
    std::array<float, 3> volume, pitch, nearest, farthest, size;
    shared_str grass, leaves, bush_walker;
    xr_vector<xr_string> bush_plants;
    float faintest, silent_at, full_over, curve, unknown_length, every, shaken;
    Fvector2 pitch_spread;
    u32 most_heard;
    void Read(const Tuning::Section& in)
    {
        in(volume, "volume");
        in(pitch, "pitch");
        in(nearest, "near");
        in(farthest, "far");
        in(size, "size");
        in(grass, "grass");
        in(leaves, "leaves");
        in(bush_walker, "bush_walker");
        in(bush_plants, "bush_plants");
        in(faintest, "faintest");
        in(most_heard, "most_heard");
        in(silent_at, "silent_at");
        in(full_over, "full_over", 0.001f);
        in(curve, "curve", 0.01f);
        in(pitch_spread, "pitch_spread", 0.01f, 100.f);
        in(unknown_length, "unknown_length");
        in(every, "every");
        in(shaken, "shaken");
    }
};
const Tuning::Table<RustleLaw> g_rustle{"engine_rustle"};

struct RustleTrees
{
    float within, look_every, chance, chance_by_wind, crown;
    Fvector2 rests;
    u32 most;
    void Read(const Tuning::Section& in)
    {
        in(within, "within");
        in(most, "most");
        in(look_every, "look_every");
        in(chance, "chance");
        in(chance_by_wind, "chance_by_wind");
        in(crown, "crown");
        in(rests, "rests", 0.f, 3600.f);
    }
};
const Tuning::Table<RustleTrees> g_rustle_trees{"engine_rustle_trees"};

struct RustleGround
{
    float least_green, aside, height, chance, chance_by_wind, bushes;
    Fvector2 distance, rests;
    void Read(const Tuning::Section& in)
    {
        in(least_green, "least_green");
        in(aside, "aside");
        in(distance, "distance", 0.f, 1000.f);
        in(height, "height");
        in(chance, "chance");
        in(chance_by_wind, "chance_by_wind");
        in(bushes, "bushes");
        in(rests, "rests", 0.f, 3600.f);
    }
};
const Tuning::Table<RustleGround> g_rustle_ground{"engine_rustle_ground"};

struct RustleSteps
{
    float slowest, full_over, within, height, volume, volume_by_speed, pitch, unknown_length, overlap;
    Fvector2 pitch_spread, range, every;
    void Read(const Tuning::Section& in)
    {
        in(slowest, "slowest");
        in(full_over, "full_over", 0.001f);
        in(within, "within");
        in(height, "height");
        in(volume, "volume");
        in(volume_by_speed, "volume_by_speed");
        in(pitch, "pitch");
        in(pitch_spread, "pitch_spread", 0.01f, 100.f);
        in(range, "range", 0.f, 10000.f);
        in(unknown_length, "unknown_length");
        in(overlap, "overlap");
        in(every, "every", 0.f, 3600.f);
    }
};
const Tuning::Table<RustleSteps> g_rustle_steps{"engine_rustle_steps"};
} // namespace

void CEffect_WindVeg::lazy_init()
{
    if (m_inited)
        return;
    m_inited = true;

    // Bush rustle (and the fallback for everything) comes from the actor-through-vegetation
    // collide pair in the material library - the exact sound the player already hears walking
    // through a bush. Search by substring so any data setup of the mod resolves without
    // hardcoded ids.
    xr_vector<shared_str> mtl_files;
    int idx_actor = -1, idx_veg = -1;
    const auto& plants = g_rustle->bush_plants;
    const auto& mtls = GMLib.Materials();
    for (u32 i = 0; i < mtls.size(); ++i)
    {
        if (!mtls[i])
            continue;
        cpcstr name = mtls[i]->m_Name.c_str();
        if (idx_actor < 0 && strstr(name, g_rustle->bush_walker.c_str()))
            idx_actor = int(i);
        if (idx_veg < 0 && std::ranges::any_of(plants, [&](const xr_string& word) { return strstr(name, word.c_str()); }))
            idx_veg = int(i);
    }

    if (idx_actor >= 0 && idx_veg >= 0)
    {
        if (SGameMtlPair* pair = GMLib.GetMaterialPairByIndices(u16(idx_actor), u16(idx_veg)))
        {
            for (const ref_sound& s : material_sounds.of(*pair).collisions)
            {
                if (s._handle())
                    mtl_files.push_back(s._handle()->file_name());
            }
        }
    }

    // Dedicated per-type sounds: grass hiss and canopy leaves. A quick existence probe keeps
    // a missing/renamed asset from silencing the layer - it just falls back to the bush set.
    const auto probe = [](pcstr name) -> bool {
        ref_sound test;
        test.create(name, st_Effect, sg_SourceType);
        const bool ok = !!test._handle();
        test.destroy();
        return ok;
    };

    if (probe(g_rustle->grass.c_str()))
        m_files[type_grass].emplace_back(g_rustle->grass);
    if (probe(g_rustle->leaves.c_str()))
        m_files[type_tree].emplace_back(g_rustle->leaves);
    m_files[type_bush] = mtl_files;
    // Fallbacks: dedicated files missing -> bush set; no bush set either -> that type is mute.
    if (m_files[type_grass].empty())
        m_files[type_grass] = mtl_files;
    if (m_files[type_tree].empty())
        m_files[type_tree] = mtl_files;

    bool any = false;
    for (int t = 0; t < type_count; ++t)
    {
        if (m_files[t].empty())
            continue;
        any = true;
        for (auto& v : m_voices[t])
        {
            const shared_str& f = m_files[t][size_t(&v - m_voices[t]) % m_files[t].size()];
            v.snd.create(f.c_str(), st_Effect, sg_SourceType);
        }
    }

    // Trampling voices share the grass source but carry their own direct volume (the wind
    // curve does not apply - feet rustle in a dead calm too).
    if (!m_files[type_grass].empty())
        for (auto& v : m_press_voices)
            v.snd.create(m_files[type_grass][0].c_str(), st_Effect, sg_SourceType);

    if (!any)
    {
        Msg("! [wind-veg] no rustle sources at all (assets and material pair both missing) - disabled");
        return;
    }
    m_sound_ok = true;
    Msg("* [wind-veg] rustle pools ready: grass=%u bush=%u tree=%u file(s)", u32(m_files[type_grass].size()),
        u32(m_files[type_bush].size()), u32(m_files[type_tree].size()));
}

bool CEffect_WindVeg::play_one(int type, const Fvector& pos, float strength)
{
    const RustleLaw& law = *g_rustle;
    // Global cap first: trees may steal the last voice from grass, never the other way round.
    u32 active = 0;
    for (int t = 0; t < type_count; ++t)
        for (auto& v : m_voices[t])
            if (Device.fTimeGlobal < v.busy_until)
                ++active;
    if (active >= law.most_heard)
        return false;

    for (auto& v : m_voices[type])
    {
        if (Device.fTimeGlobal >= v.busy_until)
        {
            v.snd.play_at_pos(nullptr, pos, 0);
            // Volume follows the wind, not a fixed floor: the old clamp(…, 0.12, 1) made the
            // quietest possible rustle clearly audible in near-calm. The curve starts at
            // near-zero just above the trigger floor and eases up to full in a gale.
            const float vol =
                law.volume[type] * powf(clampr((strength - law.silent_at) / law.full_over, 0.f, 1.f), law.curve);
            v.snd.set_volume(vol);
            v.snd.set_frequency(law.pitch[type] * ::Random.randF(law.pitch_spread.x, law.pitch_spread.y));
            // The source file is the walk-through-bush collide sound, whose baked audible
            // range is a couple of metres - played from a canopy 30 m away it was silently
            // culled ("no rustle from anything"). Per-type realistic ranges above.
            v.snd.set_range(law.nearest[type], law.farthest[type]);
            v.snd.set_size(law.size[type]);
            const float len = v.snd._handle() ? v.snd._handle()->length_sec() : law.unknown_length;
            v.busy_until = Device.fTimeGlobal + len;
            return true;
        }
    }
    return false;
}

void CEffect_WindVeg::OnFrame()
{
    if (!g_pWorld || !g_pGamePersistent)
        return;
    if (Device.fTimeGlobal < m_next_think)
        return;
    const RustleLaw& law = *g_rustle;
    m_next_think = Device.fTimeGlobal + law.every;

    lazy_init();
    if (!m_sound_ok)
        return;

    const env::WindFrame& air = env::frame().wind;
    const float green = env::feedback().green.load(std::memory_order_relaxed);
    const Fvector cam = Device.vCameraPosition;

    // ---- Trees: the loudest and the most located layer. -----------------------------------
    // Nearest-trees subset refreshes on a slow timer; per-tree cooldowns keep one oak from
    // machine-gunning its rustle while a long tongue sits on it.
    const auto& trees = env::services().level_trees;
    if (!trees.empty())
    {
        const RustleTrees& crowns = *g_rustle_trees;
        if (Device.fTimeGlobal >= m_next_tree_sort || m_near_trees.empty())
        {
            m_next_tree_sort = Device.fTimeGlobal + crowns.look_every;
            m_near_trees.clear();
            for (u32 i = 0; i < trees.size(); ++i)
                if (trees[i].distance_to_sqr(cam) < _sqr(crowns.within))
                    m_near_trees.push_back(i);
            if (m_near_trees.size() > crowns.most)
            {
                std::sort(m_near_trees.begin(), m_near_trees.end(), [&](u32 a, u32 b) {
                    return trees[a].distance_to_sqr(cam) < trees[b].distance_to_sqr(cam);
                });
                m_near_trees.resize(crowns.most);
            }
            m_tree_cool.resize(trees.size(), 0.f);
        }

        for (const u32 ti : m_near_trees)
        {
            const Fvector& tp = trees[ti];
            // Wind field + local sources: a blast's front passing through this crown makes it
            // rustle even on a windless day - the sound rides the visible bend, and a strong
            // enough blast punches through the retrigger cooldown.
            const float motors = air.ShakeAt(tp);
            if (Device.fTimeGlobal < m_tree_cool[ti] && motors < law.shaken)
                continue;
            const float local = air.norm * air.FieldAt(tp.x, tp.z) + motors;
            if (local < law.faintest)
                continue;
            // A stochastic gate on top of the field keeps simultaneous fronts from firing
            // every crown at once - but it opens with the wind: in a gale the canopy MUST
            // be heard, silence there reads as a bug, not as restraint.
            if (::Random.randF() > crowns.chance + crowns.chance_by_wind * clampr(local, 0.f, 1.f))
                continue;
            Fvector crown = tp;
            crown.y += crowns.crown; // the rustle lives in the canopy, not at the root
            if (play_one(type_tree, crown, local))
                m_tree_cool[ti] = Device.fTimeGlobal + ::Random.randF(crowns.rests.x, crowns.rests.y);
        }
    }

    // ---- Trampling: entities pressing through actual grass. -------------------------------
    // The wind service knows who walks and where, the renderer which of them stand in grass. A soft, footstep-paced
    // rustle at the feet - silent when standing still, a light swish walking, a touch more running. Direct volume:
    // unlike the wind layer this must sound in a dead calm.
    const RustleSteps& steps = *g_rustle_steps;
    static const bool dbg = !!strstr(Core.Params, "-wvdbg");
    for (u32 mi = 0; mi < env::WindFrame::max_motors; ++mi)
    {
        const env::WindFrame::Press& m = air.presses[mi];
        if (!m.walks)
            continue;
        const float vegetation = env::feedback().press_grass[mi].load(std::memory_order_relaxed);
        if (dbg && m.speed > 0.1f)
            Msg("* [wind-veg] press[%u]: veg=%.0f speed=%.2f dist=%.1f", mi, vegetation, m.speed,
                m.pos.distance_to(cam));
        if (vegetation <= 0.f || m.speed < steps.slowest)
            continue;
        if (Device.fTimeGlobal < m_press_cool[mi])
            continue;
        if (m.pos.distance_to_sqr(cam) > _sqr(steps.within))
            continue;
        for (auto& v : m_press_voices)
        {
            if (Device.fTimeGlobal < v.busy_until)
                continue;
            Fvector feet = m.pos;
            feet.y += steps.height;
            v.snd.play_at_pos(nullptr, feet, 0);
            // A walk is a hiss at the feet, a sprint a little more.
            const float k = clampr((m.speed - steps.slowest) / steps.full_over, 0.f, 1.f);
            const float vol = steps.volume + steps.volume_by_speed * k;
            v.snd.set_volume(vol);
            v.snd.set_frequency(steps.pitch * ::Random.randF(steps.pitch_spread.x, steps.pitch_spread.y));
            v.snd.set_range(steps.range.x, steps.range.y);
            const float len = v.snd._handle() ? v.snd._handle()->length_sec() : steps.unknown_length;
            v.busy_until = Device.fTimeGlobal + len * steps.overlap; // continuous while moving
            m_press_cool[mi] = Device.fTimeGlobal + ::Random.randF(steps.every.x, steps.every.y);
            if (dbg)
                Msg("* [wind-veg] press PLAY vol=%.2f", vol);
            break;
        }
    }

    // ---- Grass and bushes: eight azimuth sectors around the listener. ---------------------
    // Gate on the published green density so bare concrete yards stay silent; the field
    // decides which sector speaks. Bush voice at ground level, grass slightly quieter still.
    const RustleGround& ground = *g_rustle_ground;
    if (green > ground.least_green)
    {
        for (u32 s = 0; s < 8; ++s)
        {
            const float ang = float(s) * (PI_MUL_2 / 8.f) + ::Random.randF(-ground.aside, ground.aside);
            const float dist = ::Random.randF(ground.distance.x, ground.distance.y);
            Fvector p;
            p.set(cam.x + _sin(ang) * dist, cam.y + ground.height, cam.z + _cos(ang) * dist);
            // Motors count here too: a grenade going off in the grass makes the grass answer,
            // cooldown or not.
            const float motors = air.ShakeAt(p);
            if (Device.fTimeGlobal < m_sector_cool[s] && motors < law.shaken)
                continue;
            const float local = (air.norm * air.FieldAt(p.x, p.z) + motors) * green;
            if (local < law.faintest)
                continue;
            // Same wind-opened gate as the trees: strong wind guarantees ground rustle.
            if (::Random.randF() > ground.chance + ground.chance_by_wind * clampr(local, 0.f, 1.f))
                continue;
            const int type = (::Random.randF() < ground.bushes) ? type_bush : type_grass;
            if (play_one(type, p, local))
                m_sector_cool[s] = Device.fTimeGlobal + ::Random.randF(ground.rests.x, ground.rests.y);
        }
    }
}

void CEffect_WindVeg::OnLevelUnload()
{
    m_near_trees.clear();
    m_tree_cool.clear();
    m_next_tree_sort = 0.f;
    for (auto& c : m_sector_cool)
        c = 0.f;
    for (auto& c : m_press_cool)
        c = 0.f;
    for (int t = 0; t < type_count; ++t)
        for (auto& v : m_voices[t])
            if (v.snd._feedback())
                v.snd.stop();
    for (auto& v : m_press_voices)
        if (v.snd._feedback())
            v.snd.stop();
}

CEffect_WindVeg::~CEffect_WindVeg()
{
    for (int t = 0; t < type_count; ++t)
        for (auto& v : m_voices[t])
            v.snd.destroy();
    for (auto& v : m_press_voices)
        v.snd.destroy();
}
