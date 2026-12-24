// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "surface_fx.h"

#include "GamePersistent.h"
#include "Level.h"
#include "ParticlesObject.h"
#include "PHSoundPlayer.h"
#include "PhysicsShellHolder.h"
#include "da_ai.h"
#include "da_water_actor.h"
#include "da_water_impact.h"
#include "Include/xrRender/FactoryPtr.h"
#include "Include/xrRender/WallMarkArray.h"
#include "xrEngine/da_ice.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "xrPhysics/PhysicsCommon.h"

#include <atomic>

extern float psHUDStepSoundVolume;

namespace surface_fx
{
namespace
{
using Kind = SurfaceContact::Kind;

struct Rules
{
    float reach; // farther from the eye there is neither sound nor dust, metres
    // The least power for each.
    float sound;
    float dust;
    float splash;
    float mark;
    // How many a frame may begin.
    u32 sounds;
    u32 dusts;
    u32 marks;
};

constexpr Rules rules[] = {
    {20.f, 0.f, 0.f, 0.f, flt_max, 24, 16, 0}, // steps
    {70.f, 20.f, 60.f, 60.f, 100.f, 12, 12, 4}, // bodies
    {70.f, 10.f, 15.f, 15.f / 4.f, 30.f, 24, 24, 16}, // things
};
static_assert(std::size(rules) == size_t(Kind::Count));

constexpr const Rules& rules_of(Kind kind) { return rules[size_t(kind)]; }

// Weaker contacts of a body ask for nothing: it lies there.
constexpr float least_power = 0.1f;

constexpr float mark_size = 0.09f;
// Splashes of one place are one splash.
constexpr float splash_apart = 0.2f;
constexpr float splash_time = 3.f;
constexpr float sound_above_step = 0.5f;
constexpr float dust_above_step = 0.05f;

SurfaceContact contacts[contacts_max];
Planned planned[contacts_max];
std::atomic<u32> submitted;

struct Splash
{
    Fvector point;
    float until;
};
Splash splashes[32];
u32 next_splash;

// The last sound of steps by the walker's id: the same one does not play twice running.
u8 last_step[256];

u32 flags_of(u16 material)
{
    const SGameMtl* mtl = GMLib.GetMaterialByIdx(material);
    return mtl ? mtl->Flags.get() : 0;
}

bool first_splash(const Fvector& point)
{
    const float now = Device.fTimeGlobal;
    for (const Splash& splash : splashes)
    {
        if (now < splash.until && _sqr(splash.point.x - point.x) + _sqr(splash.point.z - point.z) < _sqr(splash_apart))
            return false;
    }
    splashes[next_splash++ % std::size(splashes)] = {point, now + splash_time};
    return true;
}

void throw_dust(pcstr name, const Fvector& point, const Fvector& normal)
{
    CParticlesObject* dust = CParticlesObject::Create(name, TRUE);
    Fmatrix place;
    place.identity();
    place.k = normal;
    Fvector::generate_orthonormal_basis(place.k, place.j, place.i);
    place.c = point;
    dust->UpdateParent(place, Fvector{});
    GamePersistent().ps_schedule_play(dust);
}

void play_step(const SurfaceContact& contact, SGameMtlPair& pair)
{
    const u32 count = u32(pair.StepSounds.size());
    if (!count)
        return;
    u8& last = last_step[contact.object % std::size(last_step)];
    last = u8(count > 1 ? (last + 1 + ::Random.randI(int(count) - 1)) % count : 0);

    Fvector place = contact.point;
    place.y += sound_above_step;
    float volume = contact.power;
    if (contact.own)
    {
        place.set(0.f, 0.f, 0.f);
        volume *= psHUDStepSoundVolume;
    }
    pair.StepSounds[last].play_no_feedback(
        Level().Objects.net_Find(contact.object), contact.own ? sm_2D : 0, 0, &place, &volume);
}

void play_knock(const SurfaceContact& contact, SGameMtlPair& pair)
{
    if (pair.CollideSounds.empty())
        return;
    // The power of ten tons at the greatest speed is the loudest.
    constexpr float loudest = 200.f, heaviest = 10000.f;
    float volume = contact.power * loudest / (_sqrt(heaviest) * default_l_limit - rules_of(contact.kind).sound);
    Fvector place = contact.point;
    pair.CollideSounds[::Random.randI(int(pair.CollideSounds.size()))].play_no_feedback(nullptr, 0, 0, &place, &volume);
}

void play_own_voice(const SurfaceContact& contact, SGameMtlPair& pair)
{
    auto* holder = smart_cast<CPhysicsShellHolder*>(Level().Objects.net_Find(contact.object));
    if (!holder || holder->getDestroy() || (!holder->m_pPhysicsShell && !holder->character_physics_support()))
        return;
    if (CPHSoundPlayer* voice = holder->ph_sound_player(); voice && !pair.CollideSounds.empty())
        voice->Play(&pair, contact.point);
}

// A ring where something meets water, a puddle of the rain or the bottom under a surface, and the splash the pair of
// materials cannot know of.
void make_ring(const SurfaceContact& contact, float distance2)
{
    const SDaWaterImpactCfg& water = da_water_impact_cfg();
    if (!water.enabled || distance2 >= _sqr(water.ring_distance) || contact.surface == da_ice_material())
        return;
    if (contact.kind == Kind::Thing && contact.power <= water.ring_object_threshold)
        return;

    Fvector surface;
    const bool wet = da_water_surface(contact.point, int(contact.surface), contact.normal.y, surface);
    // wind_dbg: every body impact near the camera, so a missing ring can be read as "not water here" or "too soft".
    if (ps_e_wind_dbg && contact.kind == Kind::Thing && distance2 < 225.f)
        Msg("* [water] body contact vel=%.1f water=%d at (%.0f, %.0f, %.0f)", contact.power, wet ? 1 : 0,
            contact.point.x, contact.point.y, contact.point.z);
    if (!wet)
        return;

    env::Water& pools = g_pGamePersistent->Environment().water;
    const SDaWaterActorCfg& actor = da_water_actor_cfg();
    if (contact.kind == Kind::Step)
    {
        pools.Ring(surface, water.ring_radius_step);
        const bool liquid = flags_of(contact.surface) & SGameMtl::flLiquid;
        if (!liquid && distance2 < _sqr(rules_of(Kind::Step).reach) &&
            surface.y - contact.point.y > actor.step_splash_depth)
            da_water_splash(surface, actor.ps_step);
        return;
    }
    const float share = clampr(contact.power / water.ring_object_velocity, 0.f, 1.f);
    pools.Ring(surface,
        water.ring_radius_object_min + (water.ring_radius_object_max - water.ring_radius_object_min) * share);
    if (first_splash(surface))
        throw_dust((share > 0.5f ? actor.ps_entry_big : actor.ps_entry).c_str(), surface, Fvector{0.f, 1.f, 0.f});
}

void carry_out(const SurfaceContact& contact, const Answer& wanted, float distance2)
{
    SGameMtlPair* pair = GMLib.GetMaterialPairByIndices(contact.material, contact.surface);
    if (!pair)
        return;
    if (wanted.ring)
        make_ring(contact, distance2);
    if (wanted.mark && !pair->CollideMarks->empty())
    {
        CObjectSpace& space = Level().ObjectSpace;
        GEnv.Render->add_StaticWallmark(&*pair->CollideMarks, contact.point, mark_size,
            space.GetStaticTris() + contact.triangle, space.GetStaticVerts());
    }
    if (wanted.sound)
        contact.kind == Kind::Step ? play_step(contact, *pair) : play_knock(contact, *pair);
    if (wanted.own_voice)
        play_own_voice(contact, *pair);
    if (wanted.dust && !pair->CollideParticles.empty() && (!wanted.once || first_splash(contact.point)))
    {
        Fvector point = contact.point;
        if (contact.kind == Kind::Step)
            point.mad(contact.normal, dust_above_step);
        throw_dust(pair->CollideParticles[::Random.randI(int(pair->CollideParticles.size()))].c_str(), point, contact.normal);
    }
}
} // namespace

Answer answer(const SurfaceContact& contact, u32 flags, float distance2)
{
    const Rules& rule = rules_of(contact.kind);
    const bool within = distance2 < _sqr(rule.reach);
    const bool step = contact.kind == Kind::Step;
    Answer wanted;
    wanted.ring = contact.kind != Kind::Body;
    wanted.mark = contact.triangle >= 0 && contact.power > rule.mark;
    if (!within)
        return wanted;
    wanted.own_voice = !step && flags & SGameMtl::flPassable;
    wanted.sound = !wanted.own_voice && contact.power > rule.sound;
    // Every footfall splashes as it did; what falls into water does it once.
    wanted.once = !step && flags & SGameMtl::flLiquid;
    wanted.dust = step || contact.power > (wanted.once ? rule.splash : rule.dust);
    return wanted;
}

u32 plan(const SurfaceContact* list, u32 count, const Fvector& eye, u32 (*flags)(u16 material), Planned* out)
{
    u32 total = 0;
    for (u32 i = 0; i < count; ++i)
    {
        const float distance2 = eye.distance_to_sqr(list[i].point);
        const Answer wanted = answer(list[i], flags(list[i].surface), distance2);
        if (wanted.sound || wanted.own_voice || wanted.dust || wanted.mark || wanted.ring)
            out[total++] = {u16(i), wanted, distance2};
    }
    std::sort(out, out + total, [](const Planned& a, const Planned& b) {
        return a.distance2 != b.distance2 ? a.distance2 < b.distance2 : a.contact < b.contact;
    });

    u32 sounds[size_t(Kind::Count)]{}, dusts[size_t(Kind::Count)]{}, marks[size_t(Kind::Count)]{};
    for (u32 i = 0; i < total; ++i)
    {
        const size_t kind = size_t(list[out[i].contact].kind);
        Answer& wanted = out[i].answer;
        wanted.sound = wanted.sound && sounds[kind]++ < rules[kind].sounds;
        wanted.dust = wanted.dust && dusts[kind]++ < rules[kind].dusts;
        wanted.mark = wanted.mark && marks[kind]++ < rules[kind].marks;
    }
    return total;
}

void submit(const SurfaceContact& contact)
{
    if (contact.kind != Kind::Step && contact.power < least_power)
        return;
    const u32 place = submitted.fetch_add(1, std::memory_order_relaxed);
    if (place < contacts_max)
        contacts[place] = contact;
}

void play()
{
    const u32 count = _min(submitted.exchange(0, std::memory_order_relaxed), contacts_max);
    if (!count || !g_pGameLevel || !g_pGamePersistent)
        return;
    // The creatures hear a step at any distance from the eye.
    for (u32 i = 0; i < count; ++i)
    {
        const SurfaceContact& contact = contacts[i];
        if (contact.kind != Kind::Step)
            continue;
        if (IGameObject* walker = Level().Objects.net_Find(contact.object))
            da_ai_sense_on_step(*walker, contact.power, contact.surface);
    }
    const u32 total = plan(contacts, count, Device.vCameraPosition, &flags_of, planned);
    for (u32 i = 0; i < total; ++i)
        carry_out(contacts[planned[i].contact], planned[i].answer, planned[i].distance2);
}

void level_unload()
{
    submitted.store(0, std::memory_order_relaxed);
    for (Splash& splash : splashes)
        splash = {};
}
} // namespace surface_fx
