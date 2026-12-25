// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The ice under a weight and under fire (docs/dead-air/WEATHER.md, ice). See da_ice_game.h.

#include "StdAfx.h"
#include "level/da_ice_game.h"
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
    env::services().water.Ring(surface, radius * 1.6f);
}

// Bodies farther from the eye than this are heard by nobody, and their holes would crowd out the near ones.
constexpr float bearing_reach = 60.f;
// The strength of the ice is told by the weight of a man (da_ice.h), kilograms; it grows with the square of the thickness.
constexpr float man_mass = 80.f;

// A body on the ice: the weight on weak ice, the cracks it makes, the break; the channel one in the water breaks.
struct SBurden
{
    float load = 0.f;       // s of weight on weak ice
    float next_crack = 0.f; // s to the next crack while on it
    float creak = 8.f;      // s to the next creak of sound ice under a walk
    Fvector trail{};        // where the channel last broke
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
    const bool player = body.kind == Presence::Kind::Player;
    if (!body.treads || !da_climate_enabled() ||
        (!player && body.place.distance_to_sqr(Device.vCameraPosition) > _sqr(bearing_reach)))
    {
        da_ice_forget(body.object);
        return;
    }
    const env::WaterMap& water = *env::frame().water.map;
    const Fvector feet = body.place;
    const float dt = Device.fTimeDelta;

    float surface, bed;
    if (!water.At(feet, surface, bed) || feet.y > surface + 0.4f)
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
    if (water.IceAt(at) <= 0.5f)
    {
        burden.has_trail = false;
        return;
    }
    make_sounds();
    float strength = 0.f;
    EDaIce state = da_ice_at(at, &strength);
    const float weight = player ? 1.f : std::max(body.mass, 1.f) / man_mass;
    const float size = clampr(_sqrt(weight), 1.f, 3.f);

    // In the water under the ice's plane (one who went through, or wades where it never held): he breaks a
    // channel as he goes, thin ice crunching, thick ice in slabs.
    if (feet.y < surface - 0.15f)
    {
        if (!burden.has_trail || Fvector2().set(feet.x - burden.trail.x, feet.z - burden.trail.z).magnitude() > 0.45f * size)
        {
            da_ice_hole_add(at, cfg.trail_radius * size, 0);
            s_break.play(at, 0.35f + 0.4f * clampr(strength / cfg.safe, 0.f, 1.f));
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
        burden.load += dt * (1.f + 0.25f * speed);
        if (body.velocity.y < -4.f)
            burden.load = limit;
        burden.next_crack -= dt;
        if (burden.next_crack <= 0.f)
        {
            const float k = clampr(burden.load / limit, 0.f, 1.f);
            s_crack.play(at, 0.4f + 0.6f * k);
            burden.next_crack = (1.2f - 0.9f * k) * ::Random.randF(0.6f, 1.3f);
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
        if (strength < cfg.safe * 2.f && speed > 0.5f)
        {
            burden.creak -= dt;
            if (burden.creak <= 0.f)
            {
                s_crack.play(at, 0.25f);
                burden.creak = ::Random.randF(6.f, 18.f);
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
        da_ice_hole_add(p, cfg.bullet_radius * 2.5f, 1);
        return;
    }
    // Ice too thin to stop it: a small hole, a splash of the water under it, the crack of the skin.
    da_ice_hole_add(p, cfg.bullet_radius, 0);
    da_ice_hole_add(p, cfg.bullet_radius * 4.f, 1);
    s_bullet_thin.play(p, 0.8f);
    particles(cfg.ps_bullet_thin, p);
}

bool da_ice_blast(const Fvector& p, float blast_radius)
{
    if (!g_pGamePersistent || !da_climate_enabled() || env::frame().water.map->IceAt(p) <= 0.5f)
        return false;
    float strength = 0.f;
    if (da_ice_at(p, &strength) == da_ice_none)
        return false;
    // A grenade breaks a hole through ice a man stands on; thick winter ice only cracks round a small one.
    const float r = clampr(0.35f * blast_radius, 0.8f, 4.f) * clampr(0.12f / std::max(strength, 0.01f), 0.25f, 1.f);
    break_at(p, r, 1.f);
    da_ice_hole_add(p, r * 2.2f, 1);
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
