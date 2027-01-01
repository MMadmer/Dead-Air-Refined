// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "object/surface_fx.h"

#include "object/Level.h"
#include "object/ParticlesObject.h"
#include "object/PHSoundPlayer.h"
#include "object/PhysicsShellHolder.h"
#include "object/da_snow_deformers.h"
#include "object/da_water_actor.h"
#include "level/da_water_impact.h"
#include "Include/xrRender/FactoryPtr.h"
#include "Include/xrRender/WallMarkArray.h"
#include "xrEngine/da_ice.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "xrSound/MaterialSounds.h"
#include "xrPhysics/PhysicsCommon.h"
#include "object/GameObject.h"
#include "xrCDB/xr_area.h"
#include "xrCore/Tuning.h"
#include "xrEngine/env/Water.h"
#include "xrEngine/env/Wind.h"
#include "xrEngine/Environment.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/xr_object_list.h"

extern float psHUDStepSoundVolume;

namespace surface_fx
{
namespace
{
using Kind = SurfaceContact::Kind;

// configs\engine\surface_contacts.ltx
struct Rules
{
    float reach; // farther from the eye there is neither sound nor dust, metres
    // The least power for each.
    float sound;
    float dust;
    float splash;
    float mark{flt_max}; // a kind that has none of its own leaves no marks
    // How many a frame may begin.
    u32 sounds;
    u32 dusts;
    u32 marks;

    void Read(const Tuning::Section& in)
    {
        in(reach, "reach");
        in(sound, "sound");
        in(dust, "dust");
        in(splash, "splash");
        in.maybe(mark, "mark");
        in(sounds, "sounds");
        in(dusts, "dusts");
        in(marks, "marks");
    }
};

struct Contacts
{
    float least_power, mark_size, splash_apart, splash_time, big_splash;
    float step_sound_over, step_dust_over;
    float loudest, heaviest, quietest_voice;
    Rules kinds[size_t(Kind::Count)];

    void Read(const Tuning::Section& in)
    {
        in(least_power, "least_power");
        in(mark_size, "mark_size");
        in(splash_apart, "splash_apart");
        in(splash_time, "splash_time");
        in(big_splash, "big_splash");
        in(step_sound_over, "step_sound_over");
        in(step_dust_over, "step_dust_over");
        in(loudest, "loudest");
        in(heaviest, "heaviest");
        in(quietest_voice, "quietest_voice", 0.f, 1.f);
        constexpr pcstr sections[]{"engine_contacts_steps", "engine_contacts_bodies", "engine_contacts_things"};
        static_assert(std::size(sections) == size_t(Kind::Count));
        for (size_t kind = 0; kind < std::size(sections); ++kind)
            kinds[kind].Read(in.beside(sections[kind]));
    }
};
const Tuning::Table<Contacts> g_contacts{"engine_contacts"};

const Rules& rules_of(Kind kind) { return g_contacts->kinds[size_t(kind)]; }

Gathering gathering;
SurfaceContact contacts[Gathering::contacts_max];
Planned planned[Gathering::contacts_max];
u32 most_left_out;
// Read between the frames' physics, used within it.
Rings rings;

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
    // Splashes of one place are one splash.
    const float now = Device.fTimeGlobal, apart = g_contacts->splash_apart;
    for (const Splash& splash : splashes)
    {
        if (now < splash.until && _sqr(splash.point.x - point.x) + _sqr(splash.point.z - point.z) < _sqr(apart))
            return false;
    }
    splashes[next_splash++ % std::size(splashes)] = {point, now + g_contacts->splash_time};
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
    g_pGamePersistent->ps_schedule_play(dust);
}

void play_step(const SurfaceContact& contact, SGameMtlPair& pair)
{
    xr_vector<ref_sound>& steps = material_sounds.of(pair).steps;
    const u32 count = u32(steps.size());
    if (!count)
        return;
    u8& last = last_step[contact.object % std::size(last_step)];
    last = u8(count > 1 ? (last + 1 + ::Random.randI(int(count) - 1)) % count : 0);

    Fvector place = contact.point;
    place.y += g_contacts->step_sound_over;
    float volume = contact.power;
    if (contact.own)
    {
        place.set(0.f, 0.f, 0.f);
        volume *= psHUDStepSoundVolume;
    }
    steps[last].play_no_feedback(
        Level().Objects.net_Find(contact.object), contact.own ? sm_2D : 0, 0, &place, &volume);
}

// A foot in the snow is heard by the snow, whatever lies under it; in open water by the water.
SGameMtlPair& underfoot(const SurfaceContact& contact, SGameMtlPair& ground)
{
    static const u16 snow =
        GMLib.GetMaterial(GMLib.SnowMaterialName()) ? GMLib.GetMaterialIdx(GMLib.SnowMaterialName()) : u16(GAMEMTL_NONE_IDX);
    if (snow == GAMEMTL_NONE_IDX || flags_of(contact.surface) & SGameMtl::flLiquid ||
        da_snow_depth_over(contact.point) <= 0.f)
    {
        return ground;
    }
    SGameMtlPair* pair = GMLib.GetMaterialPairByIndices(contact.material, snow);
    return pair && pair->src_step.size() ? *pair : ground;
}

void play_knock(const SurfaceContact& contact, SGameMtlPair& pair)
{
    PairSounds& sounds = material_sounds.of(pair);
    if (sounds.collisions.empty())
        return;
    float volume = contact.power * g_contacts->loudest /
        (_sqrt(g_contacts->heaviest) * g_free_bodies->fastest - rules_of(contact.kind).sound);
    Fvector place = contact.point;
    sounds.next_collision().play_no_feedback(nullptr, 0, 0, &place, &volume);
}

void play_own_voice(const SurfaceContact& contact, SGameMtlPair& pair)
{
    auto* holder = smart_cast<CPhysicsShellHolder*>(Level().Objects.net_Find(contact.object));
    if (!holder || holder->getDestroy() || (!holder->m_pPhysicsShell && !holder->character_physics_support()))
        return;
    if (CPHSoundPlayer* voice = holder->ph_sound_player(); voice && !material_sounds.of(pair).collisions.empty())
        voice->Play(pair, contact.point,
            clampr(_sqrt(contact.power / rules_of(contact.kind).dust), g_contacts->quietest_voice, 1.f));
}

// A ring where something meets water, a puddle of the rain or the bottom under a surface, and the splash the pair of
// materials cannot know of.
void make_ring(const SurfaceContact& contact, float distance2)
{
    if (contact.surface == da_ice_material())
        return;

    const SDaWaterImpactCfg& water = da_water_impact_cfg();
    Fvector surface;
    const bool wet = da_water_surface(contact.point, int(contact.surface), contact.normal.y, surface);
    // wind_dbg: every body impact near the camera, so a missing ring can be read as "not water here" or "too soft".
    if (ps_e_wind_dbg && contact.kind == Kind::Thing && distance2 < 225.f)
        Msg("* [water] body contact vel=%.1f water=%d at (%.0f, %.0f, %.0f)", contact.power, wet ? 1 : 0,
            contact.point.x, contact.point.y, contact.point.z);
    if (!wet)
        return;

    env::Water& pools = env::services().water;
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
    {
        const shared_str& splash = share > g_contacts->big_splash ? actor.ps_entry_big : actor.ps_entry;
        throw_dust(splash.c_str(), surface, Fvector{0.f, 1.f, 0.f});
    }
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
        GEnv.Render->add_StaticWallmark(&*pair->CollideMarks, contact.point, g_contacts->mark_size,
            space.GetStaticTris() + contact.triangle, space.GetStaticVerts());
    }
    if (wanted.sound)
        contact.kind == Kind::Step ? play_step(contact, underfoot(contact, *pair)) : play_knock(contact, *pair);
    if (wanted.own_voice)
        play_own_voice(contact, *pair);
    if (wanted.dust && !pair->CollideParticles.empty() && (!wanted.once || first_splash(contact.point)))
    {
        Fvector point = contact.point;
        if (contact.kind == Kind::Step)
            point.mad(contact.normal, g_contacts->step_dust_over);
        throw_dust(::Random.pick(pair->CollideParticles).c_str(), point, contact.normal);
    }
}
} // namespace

Answer answer(const SurfaceContact& contact, u32 flags, float distance2, const Rings& water)
{
    const Rules& rule = rules_of(contact.kind);
    const bool within = distance2 < _sqr(rule.reach);
    const bool step = contact.kind == Kind::Step;
    Answer wanted;
    wanted.ring = distance2 < _sqr(water.reach) && (step || (contact.kind == Kind::Thing && contact.power > water.thing));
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

u32 plan(const SurfaceContact* list, u32 count, const Fvector& eye, u32 (*flags)(u16 material), Planned* out,
    const Rings& water)
{
    u32 total = 0;
    for (u32 i = 0; i < count; ++i)
    {
        const float distance2 = eye.distance_to_sqr(list[i].point);
        const Answer wanted = answer(list[i], flags(list[i].surface), distance2, water);
        if (wanted.any())
            out[total++] = {u16(i), wanted, distance2};
    }
    std::sort(out, out + total, [](const Planned& a, const Planned& b) {
        return a.distance2 != b.distance2 ? a.distance2 < b.distance2 : a.contact < b.contact;
    });

    const auto& rules = g_contacts->kinds;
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

template <u32 Room>
void Gathering::Nearest<Room>::add(const Entry& entry)
{
    const auto nearer = [](const Entry& a, const Entry& b) { return a.distance2 < b.distance2; };
    if (count == Room)
    {
        ++left_out;
        if (!nearer(entry, entries[0]))
            return;
        std::pop_heap(entries, entries + count, nearer);
        --count;
    }
    entries[count++] = entry;
    std::push_heap(entries, entries + count, nearer);
}

template <u32 Room>
u32 Gathering::Nearest<Room>::take(SurfaceContact* to)
{
    left_out = 0;
    for (u32 i = 0; i < count; ++i)
        to[i] = entries[i].contact;
    return std::exchange(count, 0);
}

void Gathering::add(const SurfaceContact& contact, float distance2)
{
    const std::scoped_lock lock(m_lock);
    if (contact.kind == Kind::Step)
        m_steps.add({contact, distance2});
    else
        m_knocks.add({contact, distance2});
}

Gathering::Taken Gathering::take(SurfaceContact* to)
{
    const std::scoped_lock lock(m_lock);
    Taken taken;
    taken.left_out = m_steps.left_out + m_knocks.left_out;
    taken.contacts = m_steps.take(to);
    taken.contacts += m_knocks.take(to + taken.contacts);
    return taken;
}

void submit(const SurfaceContact& contact)
{
    const float distance2 = Device.vCameraPosition.distance_to_sqr(contact.point);
    if ((contact.kind != Kind::Step && contact.power < g_contacts->least_power) ||
        !answer(contact, flags_of(contact.surface), distance2, rings).any())
    {
        return;
    }
    gathering.add(contact, distance2);
}

void play()
{
    if (!g_pGameLevel || !g_pGamePersistent)
        return;
    const SDaWaterImpactCfg& water = da_water_impact_cfg();
    rings = {water.enabled ? water.ring_distance : 0.f, water.ring_object_threshold};

    const Gathering::Taken taken = gathering.take(contacts);
    if (taken.left_out > most_left_out)
    {
        most_left_out = taken.left_out;
        Msg("! [surface_fx] %u contacts of one frame had no room", taken.left_out);
    }
    const u32 total = plan(contacts, taken.contacts, Device.vCameraPosition, &flags_of, planned, rings);
    for (u32 i = 0; i < total; ++i)
        carry_out(contacts[planned[i].contact], planned[i].answer, planned[i].distance2);
}

void forget()
{
    gathering.take(contacts);
    most_left_out = 0;
    for (Splash& splash : splashes)
        splash = {};
}
} // namespace surface_fx
