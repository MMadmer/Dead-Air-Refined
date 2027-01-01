// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The ice under a weight and under fire (docs/dead-air/WEATHER.md, ice). See da_ice_game.h.

#include "StdAfx.h"
#include "level/da_ice_game.h"
#include "level/da_water_impact.h"
#include "player/Actor.h"
#include "object/Level.h"
#include "object/presence.h"
#include "object/ParticlesObject.h"
#include "object/CharacterPhysicsSupport.h"
#include "object/PHMovementControl.h"
#include "object/material_manager.h"
#include "xrEngine/da_ice.h"
#include "xrEngine/da_climate.h"
#include "xrEngine/da_particle_suppress.h"
#include "xrEngine/Environment.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "xrCommon/xr_hash_map.h"
#include "xrCore/AnyButLast.h"
#include "xrCore/Tuning.h"
#include "xrPhysics/PhysicsShell.h"
#include "xrEngine/XR_IOConsole.h"
#include "xrEngine/xr_ioc_cmd.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "object/PhysicsShellHolder.h"
#include "object/ShootingObject.h"
#include "xrCDB/xr_area.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/env/EnvironmentFrame.h"
#include "xrEngine/env/Water.h"
#include "xrEngine/IGame_Level.h"

namespace
{
// configs\engine\weak_ice.ltx
struct WeakIce
{
    float reach, man; // bodies beyond the reach are heard by nobody, and their holes would crowd out the near ones
    Fvector2 size;
    float over, in_water, channel_step, channel_volume, channel_louder;
    float load_by_speed, landing, crack_volume, crack_louder, crack_every, crack_sooner;
    Fvector2 crack_roll;
    float ring;
    float creak_under, creak_speed, creak_first;
    Fvector2 creak_every;
    float creak_volume;

    void Read(const Tuning::Section& in)
    {
        in(reach, "reach");
        in(man, "man", 1.f);
        in(size, "size", 0.01f, 100.f);
        in(over, "over");
        in(in_water, "in_water");
        in(channel_step, "channel_step");
        in(channel_volume, "channel_volume");
        in(channel_louder, "channel_louder");
        in(load_by_speed, "load_by_speed");
        in(landing, "landing");
        in(crack_volume, "crack_volume");
        in(crack_louder, "crack_louder");
        in(crack_every, "crack_every");
        in(crack_sooner, "crack_sooner");
        in(crack_roll, "crack_roll", 0.f, 1000.f);
        in(ring, "ring");
        in(creak_under, "creak_under");
        in(creak_speed, "creak_speed");
        in(creak_first, "creak_first");
        in(creak_every, "creak_every", 0.f, 1000.f);
        in(creak_volume, "creak_volume");
    }
};
const Tuning::Table<WeakIce> g_weak_ice{"engine_weak_ice"};

struct ShotIce
{
    float chipped, cracked, volume;
    float blast;
    Fvector2 blast_radius;
    float blast_through;
    Fvector2 blast_part;
    float blast_cracks;

    void Read(const Tuning::Section& in)
    {
        in(chipped, "chipped");
        in(cracked, "cracked");
        in(volume, "volume");
        in(blast, "blast");
        in(blast_radius, "blast_radius", 0.f, 1000.f);
        in(blast_through, "blast_through");
        in(blast_part, "blast_part", 0.f, 1.f);
        in(blast_cracks, "blast_cracks");
    }
};
const Tuning::Table<ShotIce> g_shot_ice{"engine_shot_ice"};

// A set of sounds named in a comma list of [ice] (dead_air_x64_water.ltx), created on first use.
struct SSoundSet
{
    xr_vector<ref_sound> sounds;
    AnyButLast takes;
    bool made = false;

    void make(const shared_str& list)
    {
        if (made)
            return;
        made = true;
        if (!list.size())
            return;
        const int n = _GetItemCount(list.c_str());
        string256 item;
        for (int i = 0; i < n; ++i)
        {
            _GetItem(list.c_str(), i, item);
            sounds.emplace_back().create(item, st_Effect, sg_SourceType);
        }
    }

    void play(const Fvector& at, float volume)
    {
        if (sounds.empty())
            return;
        Fvector p = at;
        float v = volume;
        sounds[takes.next(u32(sounds.size()))].play_no_feedback(nullptr, 0, 0.f, &p, &v);
    }
};

SSoundSet s_crack, s_break, s_bullet_thin;

void make_sounds()
{
    const SDaIceCfg& cfg = da_ice_cfg();
    s_crack.make(cfg.snd_crack);
    s_break.make(cfg.snd_break);
    s_bullet_thin.make(cfg.snd_bullet_thin);
}

void particles(const shared_str& name, const Fvector& at)
{
    if (!name.size() || da_particle_suppressed(name.c_str()))
        return;
    CParticlesObject* ps = CParticlesObject::Create(name.c_str(), TRUE);
    Fmatrix xf;
    xf.identity();
    xf.c.set(at);
    ps->UpdateParent(xf, zero_vel);
    ps->Play(false);
}

// The ice gives way at a point of the surface: a hole of open water, the crash, the shards and the splash, the ring.
void break_at(const Fvector& surface, float radius, float volume)
{
    make_sounds();
    const SDaIceCfg& cfg = da_ice_cfg();
    da_ice_hole_add(surface, radius, 0);
    s_break.play(surface, volume);
    particles(cfg.ps_break, surface);
    particles(cfg.ps_splash, surface);
    env::services().water.Ring(surface, radius * g_weak_ice->ring);
}

// A body on the ice: the weight on weak ice, the cracks it makes, the break; the channel one in the water breaks.
struct SBurden
{
    float load = 0.f;                      // s of weight on weak ice
    float next_crack = 0.f;                // s to the next crack while on it
    float creak = g_weak_ice->creak_first; // s to the next creak of sound ice under a walk
    Fvector trail{};                       // where the channel last broke
    bool has_trail = false;
};
xr_flat_hash_map<u16, SBurden> s_burdens;

// A hole opened under a body that stands still: its physics sleeps on the ice it stood on until something wakes it.
void wake_physics(CPhysicsShellHolder& object)
{
    if (CCharacterPhysicsSupport* const support = object.character_physics_support(); support && support->movement())
        support->movement()->EnableCharacter();
    else if (CPhysicsShell* const shell = object.PPhysicsShell(); shell && shell->isActive())
        shell->Enable();
}
} // namespace

void da_ice_forget(u16 object) { s_burdens.erase(object); }

void da_ice_bear(const Presence& body, CPhysicsShellHolder& object)
{
    const SDaIceCfg& cfg = da_ice_cfg();
    const WeakIce& weak = *g_weak_ice;
    const bool player = body.kind == Presence::Kind::Player;
    if (!body.treads || !da_climate_enabled() ||
        (!player && body.place.distance_to_sqr(Device.vCameraPosition) > _sqr(weak.reach)))
    {
        da_ice_forget(body.object);
        return;
    }
    const env::WaterMap& water = *env::frame().water.map;
    const Fvector feet = body.place;
    const float dt = Device.fTimeDelta;

    float surface, bed;
    if (!water.At(feet, surface, bed) || feet.y > surface + weak.over)
    {
        // What it has cracked is not whole again at once: a step back onto the ice goes on where it was.
        if (const auto known = s_burdens.find(body.object); known != s_burdens.end())
        {
            known->second.load = std::max(known->second.load - dt, 0.f);
            known->second.has_trail = false;
        }
        return;
    }
    SBurden& burden = s_burdens[body.object];
    Fvector at = feet;
    at.y = surface;
    if (da_water_open_at(at))
    {
        burden.has_trail = false;
        return;
    }
    make_sounds();
    float strength = 0.f;
    EDaIce state = da_ice_at(at, &strength);
    // The strength of the ice is told by the weight of a man (da_ice.h); it grows with the square of the thickness.
    const float weight = player ? 1.f : std::max(body.mass, 1.f) / weak.man;
    const float size = clampr(_sqrt(weight), weak.size.x, weak.size.y);

    // In the water under the ice's plane (one who went through, or wades where it never held): he breaks a
    // channel as he goes, thin ice crunching, thick ice in slabs.
    if (feet.y < surface - weak.in_water)
    {
        if (!burden.has_trail ||
            Fvector2().set(feet.x - burden.trail.x, feet.z - burden.trail.z).magnitude() > weak.channel_step * size)
        {
            da_ice_hole_add(at, cfg.trail_radius * size, 0);
            s_break.play(at, weak.channel_volume + weak.channel_louder * clampr(strength / cfg.safe, 0.f, 1.f));
            particles(cfg.ps_break, at);
            burden.trail = feet;
            burden.has_trail = true;
        }
        burden.load = 0.f;
        return;
    }
    burden.has_trail = false;

    if (!player && (state == da_ice_weak || state == da_ice_solid))
    {
        strength /= _sqrt(weight);
        state = strength >= cfg.safe ? da_ice_solid : strength >= cfg.hold ? da_ice_weak : da_ice_thin;
    }
    const float speed = body.speed();

    switch (state)
    {
    case da_ice_thin:
        // Nothing to stand on: the physics lets him through; the ice breaks where he went in.
        break_at(at, cfg.hole_radius * size, 1.f);
        wake_physics(object);
        burden.load = 0.f;
        break;
    case da_ice_weak:
    {
        // A landing hits it at once; a walk loads it, a run more, and it cracks louder as it goes.
        const float limit = cfg.crack_min + (cfg.crack_max - cfg.crack_min) *
            clampr((strength - cfg.hold) / std::max(cfg.safe - cfg.hold, 1e-3f), 0.f, 1.f);
        burden.load += dt * (1.f + weak.load_by_speed * speed);
        if (body.velocity.y < -weak.landing)
            burden.load = limit;
        burden.next_crack -= dt;
        if (burden.next_crack <= 0.f)
        {
            const float k = clampr(burden.load / limit, 0.f, 1.f);
            s_crack.play(at, weak.crack_volume + weak.crack_louder * k);
            burden.next_crack =
                (weak.crack_every - weak.crack_sooner * k) * ::Random.randF(weak.crack_roll.x, weak.crack_roll.y);
        }
        if (burden.load >= limit)
        {
            break_at(at, cfg.hole_radius * size, 1.f);
            wake_physics(object);
            burden.load = 0.f;
        }
        break;
    }
    case da_ice_solid:
        // Sound ice that is not much past what carries him still talks under a walk: a creak now and then.
        burden.load = 0.f;
        if (strength < cfg.safe * weak.creak_under && speed > weak.creak_speed)
        {
            burden.creak -= dt;
            if (burden.creak <= 0.f)
            {
                s_crack.play(at, weak.creak_volume);
                burden.creak = ::Random.randF(weak.creak_every.x, weak.creak_every.y);
            }
        }
        break;
    default: burden.load = 0.f; break;
    }
}

u16 da_ice_bullet_material(u16 material, const Fvector& p)
{
    const SGameMtl* m = GMLib.GetMaterialByIdx(material);
    if (!m || !m->Flags.test(SGameMtl::flLiquid))
        return material;
    const u16 ice = da_ice_material();
    return ice != u16(GAMEMTL_NONE_IDX) && da_ice_holds(p) ? ice : material;
}

void da_ice_bullet_hit(const Fvector& p, bool solid)
{
    const SDaIceCfg& cfg = da_ice_cfg();
    make_sounds();
    if (solid)
    {
        // The ice holds: a crater of crushed ice where it struck, its chips thrown 15 cm or so (the pair plays the
        // chips and the crack).
        da_ice_hole_add(p, cfg.bullet_radius * g_shot_ice->chipped, 1);
        return;
    }
    // Ice too thin to stop it: a small hole, a splash of the water under it, the crack of the skin.
    da_ice_hole_add(p, cfg.bullet_radius, 0);
    da_ice_hole_add(p, cfg.bullet_radius * g_shot_ice->cracked, 1);
    s_bullet_thin.play(p, g_shot_ice->volume);
    particles(cfg.ps_bullet_thin, p);
}

bool da_ice_blast(const Fvector& p, float blast_radius)
{
    if (!g_pGamePersistent || !da_climate_enabled() || da_water_open_at(p))
        return false;
    float strength = 0.f;
    if (da_ice_at(p, &strength) == da_ice_none)
        return false;
    // A grenade breaks a hole through ice a man stands on; thick winter ice only cracks round a small one.
    const ShotIce& shot = *g_shot_ice;
    const float r = clampr(shot.blast * blast_radius, shot.blast_radius.x, shot.blast_radius.y) *
        clampr(shot.blast_through / std::max(strength, 0.01f), shot.blast_part.x, shot.blast_part.y);
    break_at(p, r, 1.f);
    da_ice_hole_add(p, r * shot.blast_cracks, 1);
    return true;
}

// ---- QA ------------------------------------------------------------------------------------------------------

namespace
{
// qa_ice_goto [depth=0.5]: the actor onto the water's surface (on its ice) where the water is at least that deep, facing
// the most water; qa_ice_probe: the ice under the actor; qa_ice_bullet <0|1>: the view's hit on the water as a bullet
// that the ice stopped (1) or that went through it (0).
class CCC_QaIceGoto final : public IConsole_Command
{
public:
    CCC_QaIceGoto(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }
    void Execute(pcstr args) override
    {
        CActor* actor = g_pGameLevel ? smart_cast<CActor*>(Level().CurrentEntity()) : nullptr;
        if (!actor)
            return;
        float depth = 0.5f;
        if (args && xr_strlen(args))
            scan(args, depth);
        const env::WaterMap& map = *env::frame().water.map;
        if (!map.Valid())
        {
            Msg("! [qa] qa_ice_goto: this level has no water field");
            return;
        }
        // The texel of the field farthest from any bank (the middle of the largest water) at least that deep.
        constexpr int dim = env::WaterMap::dim;
        int best = -1;
        float best_shore = -1.f;
        for (int i = 0; i < dim * dim; ++i)
        {
            const env::WaterMap::Texel& t = map.texels[i];
            if (!t.mask || t.surface - t.bed < depth || t.shore <= best_shore)
                continue;
            if (map.flow[i] == env::WaterMap::class_indoor)
                continue;
            best_shore = t.shore;
            best = i;
        }
        if (best < 0)
        {
            Msg("! [qa] qa_ice_goto: no water %.2f m deep on the level", depth);
            return;
        }
        const Fvector ext = Fvector().sub(map.bounds.vMax, map.bounds.vMin);
        Fvector at;
        at.set(map.bounds.vMin.x + (float(best % dim) + 0.5f) * ext.x / float(dim),
            map.texels[best].surface + 0.05f,
            map.bounds.vMin.z + (float(best / dim) + 0.5f) * ext.z / float(dim));
        Msg("* [qa] ice_goto: the water's middle, %.1f m from its banks, %.2f m deep", best_shore,
            map.texels[best].surface - map.texels[best].bed);
        actor->MoveActor(at, Fvector{-0.5f, 0.f, 0.f});
        float strength = 0.f;
        const EDaIce st = da_ice_at(at, &strength);
        Msg("* [qa] ice_goto (%.1f, %.2f, %.1f): ice %.2f state %u strength %.3f m", at.x, at.y, at.z, map.IceAt(at),
            u32(st), strength);
    }
};

class CCC_QaIceProbe final : public IConsole_Command
{
public:
    CCC_QaIceProbe(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }
    void Execute(pcstr) override
    {
        CActor* actor = g_pGameLevel ? smart_cast<CActor*>(Level().CurrentEntity()) : nullptr;
        if (!actor)
            return;
        const env::WaterMap& map = *env::frame().water.map;
        const Fvector feet = actor->Position();
        float surface = 0.f, bed = 0.f;
        const bool water = map.At(feet, surface, bed);
        Fvector at = feet;
        at.y = surface;
        float strength = 0.f;
        const EDaIce st = water ? da_ice_at(at, &strength) : da_ice_none;
        // What the feet report (the steps' material) and the water the movement counts the actor in.
        const u16 step_mtl = actor->material().last_material_idx();
        const SGameMtl* sm = step_mtl < GMLib.CountMaterial() ? GMLib.GetMaterialByIdx(step_mtl) : nullptr;
        const CPHMovementControl* mc = actor->character_physics_support() ? actor->character_physics_support()->movement() : nullptr;
        const SGameMtlPair* pair = sm ? GMLib.GetMaterialPairByIndices(actor->material().self_material_idx(), step_mtl) : nullptr;
        Msg("* [qa] ice_probe feet (%.2f, %.3f, %.2f) water %d%s surface %.3f bed %.3f shore %.1f ice %.2f state %u "
            "strength %.3f holes %u material %u | steps on %s (%s), in water %.3f m",
            feet.x, feet.y, feet.z, water ? 1 : 0, map.FlowingAt(at) ? " running" : "", surface, bed,
            map.ShoreDistance(at), water ? map.IceAt(at) : 0.f, u32(st), strength, u32(da_ice_holes().size()),
            u32(da_ice_material()), sm ? sm->m_Name.c_str() : "?", pair ? pair->src_step.c_str() : "?",
            mc ? mc->WaterDepth() : -1.f);
    }
};

class CCC_QaIceBullet final : public IConsole_Command
{
public:
    CCC_QaIceBullet(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }
    void Execute(pcstr args) override
    {
        if (!g_pGameLevel)
            return;
        int solid = 1;
        if (args && xr_strlen(args))
            scan(args, solid);
        const Fvector& eye = Device.vCameraPosition;
        const Fvector& dir = Device.vCameraDirection;
        collide::rq_result R;
        if (!Level().ObjectSpace.RayPick(eye, dir, 100.f, collide::rqtStatic, R, nullptr))
        {
            Msg("! [qa] ice_bullet: nothing in view");
            return;
        }
        Fvector p;
        p.mad(eye, dir, R.range);
        da_ice_bullet_hit(p, solid != 0);
        Msg("* [qa] ice_bullet %s at (%.2f, %.2f, %.2f), holes %u", solid ? "stopped" : "through", p.x, p.y, p.z,
            u32(da_ice_holes().size()));
    }
};
} // namespace

void da_ice_register_console()
{
    CMD1(CCC_QaIceGoto, "qa_ice_goto");
    CMD1(CCC_QaIceProbe, "qa_ice_probe");
    CMD1(CCC_QaIceBullet, "qa_ice_bullet");
}
