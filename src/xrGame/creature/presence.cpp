// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "object/presence.h"

#include "object/CharacterPhysicsSupport.h"
#include "object/Level.h"
#include "object/PHMovementControl.h"
#include "object/PhysicsShellHolder.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/parts/phantom.h"
#include "level/da_ice_game.h"
#include "object/da_snow_deformers.h"
#include "object/da_water_actor.h"
#include "object/soft_ground.h"
#include "level/da_water_impact.h"
#include "Include/xrRender/Kinematics.h"
#include "xrCommon/xr_hash_map.h"
#include "xrCore/Tuning.h"
#include "xrEngine/da_snow_field.h"
#include "Common/world/BodyFrame.h"
#include "object/creature_drive.h"
#include "creature/CustomMonster.h"
#include "object/GameObject.h"
#include "xrEngine/env/EnvironmentFrame.h"
#include "xrEngine/env/Visor.h"
#include "xrEngine/env/Water.h"
#include "xrEngine/env/Wind.h"
#include "xrEngine/env/WindSources.h"
#include "xrEngine/Environment.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"

namespace presence
{
namespace
{
struct BodyAnswers
{
    float feet_reach, grass_reach, fastest_on_foot, fastest_vehicle, silence, oblivion, smoothing;
    float strong_wind, chest, drag_of_man;
    float sole_under_bone, deep_enough, shallowest, least_wake, under_sheet, big_splash;

    void Read(const Tuning::Section& in)
    {
        in(feet_reach, "feet_reach");
        in(grass_reach, "grass_reach");
        in(fastest_on_foot, "fastest_on_foot");
        in(fastest_vehicle, "fastest_vehicle");
        in(silence, "silence");
        in(oblivion, "oblivion");
        in(smoothing, "smoothing");
        in(strong_wind, "strong_wind");
        in(chest, "chest");
        in(drag_of_man, "drag_of_man");
        in(sole_under_bone, "sole_under_bone");
        in(deep_enough, "deep_enough", EPS_L);
        in(shallowest, "shallowest");
        in(least_wake, "least_wake");
        in(under_sheet, "under_sheet");
        in(big_splash, "big_splash");
    }
};
const Tuning::Table<BodyAnswers> g_body_answers{"engine_presence"};

struct Known
{
    const IKinematics* model{};
    CLASS_ID kind{};
    u16 bones{};
    bool illusion{};
    u32 feet_count{};
    u16 feet[Presence::feet_max]{};
    float soles[Presence::feet_max]{};

    bool feet_seen{}; // in the last frame
    Fvector places[Presence::feet_max]{};
    Fvector2 ways[Presence::feet_max]{};
    Fvector place{};
    Fvector2 way{};
    float falling{};
    float water{};
    env::WaterProbe probe; // of what has no character to ask with
    float time{-1.f};
};

xr_node_hash_map<u16, Known> bodies;
xr_vector<Presence> told;
float next_oblivion;

float eye_wet;

// The bones the step manager steps with ([foot_bones] of the model's user data, else of the section), and how high each
// is over its sole in the bind pose.
void find_feet(const CPhysicsShellHolder& object, IKinematics& model, Known& known)
{
    const CInifile::Sect* bones = nullptr;
    if (CInifile* const data = model.LL_UserData(); data && data->section_exist("foot_bones"))
        bones = &data->r_section("foot_bones");
    else if (const pcstr section = object.cNameSect().c_str(); pSettings->line_exist(section, "foot_bones"))
    {
        if (const pcstr name = pSettings->r_string(section, "foot_bones"); pSettings->section_exist(name))
            bones = &pSettings->r_section(name);
    }
    if (!bones)
        return;

    xr_vector<Fmatrix> bind;
    model.LL_GetBindTransform(bind);
    for (const auto& line : bones->Data)
    {
        const u16 bone = model.LL_BoneID(line.second);
        if (known.feet_count == Presence::feet_max)
            break;
        if (bone >= bind.size())
            continue;
        known.feet[known.feet_count] = bone;
        known.soles[known.feet_count++] = bind[bone].c.y;
    }
}

CPHMovementControl* character_of(CPhysicsShellHolder& object)
{
    CCharacterPhysicsSupport* const support = object.character_physics_support();
    return support ? support->movement() : nullptr;
}

bool off_ground(CPhysicsShellHolder& object)
{
    const CBaseMonster* const creature = object.cast_base_monster();
    if (!creature)
        return false;
    const SupportKind support = creature->drive().frame().support;
    return support == SupportKind::Air || support == SupportKind::Surface;
}

void smooth(Fvector2& way, const Fvector& velocity, const float share)
{
    way.x += (velocity.x - way.x) * share;
    way.y += (velocity.z - way.y) * share;
}

void find_out(Presence& body, CPhysicsShellHolder& object)
{
    Known& known = bodies[body.object];
    IKinematics* const model = smart_cast<IKinematics*>(object.Visual());
    const u16 bones = model ? model->LL_BoneCount() : 0;
    if (known.time < 0.f || known.model != model || known.kind != object.CLS_ID || known.bones != bones)
    {
        known = {.model = model, .kind = object.CLS_ID, .bones = bones};
        if (model && body.kind != Presence::Kind::Vehicle)
            find_feet(object, *model, known);
        const CBaseMonster* const creature = object.cast_base_monster();
        known.illusion = creature && creature->part<Phantom>();
    }

    const float now = Device.fTimeGlobal;
    const float since = known.time < 0.f ? 0.f : now - known.time;
    body.elapsed = since > g_body_answers->silence ? 0.f : std::max(since, 0.f);
    body.treads = !known.illusion && !off_ground(object);
    body.was = body.fresh() ? body.place : known.place;
    const float fastest =
        body.kind == Presence::Kind::Vehicle ? g_body_answers->fastest_vehicle : g_body_answers->fastest_on_foot;
    body.velocity = velocity_of(body.was, body.place, body.elapsed, fastest);
    const float share = body.fresh() ? 1.f : 1.f - std::exp(-body.elapsed * g_body_answers->smoothing);
    smooth(known.way, body.velocity, share);
    body.way = known.way;

    // What has a character has asked about this water already, to wade in it.
    CPHMovementControl* const character = character_of(object);
    const float distance2 = body.place.distance_to_sqr(Device.vCameraPosition);
    body.water = distance2 < _sqr(da_water_impact_cfg().ring_distance) ?
        da_water_over(body.place, body.surface, character ? character->WaterProbe() : known.probe) :
        0.f;
    // The bed may have stopped it in this very frame: the speed it came with is that of the frame before.
    if (!body.fresh() && body.water > 0.f && known.water <= 0.f)
        body.splash = std::max({known.falling, -body.velocity.y, 0.f});

    if (known.feet_count && distance2 < _sqr(g_body_answers->feet_reach))
    {
        body.feet_count = known.feet_count;
        const bool followed = known.feet_seen && !body.fresh();
        for (u32 i = 0; i < known.feet_count; ++i)
        {
            Presence::Foot& foot = body.feet[i];
            Fmatrix bone;
            bone.mul_43(object.XFORM(), model->LL_GetBoneInstance(known.feet[i]).mTransform);
            foot.place = bone.c;
            foot.was = followed ? known.places[i] : foot.place;
            foot.sole = known.soles[i];
            const Fvector velocity = velocity_of(foot.was, foot.place, body.elapsed, g_body_answers->fastest_on_foot);
            foot.speed = _sqrt(velocity.x * velocity.x + velocity.z * velocity.z);
            smooth(known.ways[i], velocity, followed ? share : 1.f);
            foot.way = known.ways[i];
            known.places[i] = foot.place;
        }
        // The body of whose eyes the player looks through is in no picture that would have it posed.
        if ((da_snow_field() || body.water > 0.f) && Level().CurrentViewEntity() == &object)
            model->AskPose();
    }
    known.feet_seen = body.feet_count > 0;

    known.place = body.place;
    known.falling = -body.velocity.y;
    known.water = body.water;
    known.time = now;
}

// The strength lays a tuft flat (r3\da_wind_motors.h turns it into an arc). The radius is no reach: the shader builds a
// gaussian of sigma 0.55 of it, so tufts bend out to one and a half sigma, inside the footprint of the body itself.
void press_grass(const Presence& body, CPhysicsShellHolder& object)
{
    if (off_ground(object))
        return;
    const bool player = body.kind == Presence::Kind::Player;
    if (player || body.place.distance_to_sqr(Device.vCameraPosition) < _sqr(g_body_answers->grass_reach))
        env::services().wind.Press(body.place, body.breadth, body.press, player);
}

// The friction of the ground eats the most of it: running against a gale is a touch heavier, and a jump drifts.
void push_by_wind(const Presence& body, CPhysicsShellHolder& object)
{
    const env::EnvironmentFrame& air = env::frame();
    if (body.kind == Presence::Kind::Vehicle || !may_push(air.wind, body.place))
        return;
    CPHMovementControl* const character = character_of(object);
    if (!character)
        return;
    if (const Fvector force = drag(air.WindAt(body.place, g_body_answers->chest)); force.square_magnitude() > 0.f)
        character->ApplySteadyForce(force);
}

void stir_water(const Presence& body, CPhysicsShellHolder& /*object*/)
{
    if (!body.treads)
        return;
    const SDaWaterActorCfg& cfg = da_water_actor_cfg();
    env::Water& pools = env::services().water;

    // What a vehicle splashes is told by the contacts of its body (surface_fx.h).
    if (body.kind != Presence::Kind::Vehicle && body.splash > cfg.entry_speed_min)
    {
        const float share = std::min(
            (body.splash - cfg.entry_speed_min) / std::max(cfg.entry_speed_max - cfg.entry_speed_min, EPS_S), 1.f);
        const Fvector at{body.place.x, body.surface, body.place.z};
        pools.Ring(at, cfg.entry_radius_min + (cfg.entry_radius_max - cfg.entry_radius_min) * share);
        da_water_splash(at, share > g_body_answers->big_splash ? cfg.ps_entry_big : cfg.ps_entry);
    }

    const SDaWaterImpactCfg& rings = da_water_impact_cfg();
    const env::WaterMap& water = *env::frame().water.map;
    if (!rings.enabled || !water.Valid() ||
        body.place.distance_to_sqr(Device.vCameraPosition) >= _sqr(rings.ring_distance))
        return;
    // Every foot by itself: the one that stands pushes nothing, the one that swings through the water makes the wake.
    for (u32 i = 0; i < body.feet_count; ++i)
    {
        const Presence::Foot& foot = body.feet[i];
        float surface, bed;
        if (foot.way.square_magnitude() < _sqr(g_body_answers->least_wake) || !water.At(foot.place, surface, bed))
            continue;
        // Asked of the column under the sheet itself, for the map knows the highest one alone: he may walk in a cellar
        // under a pond. Not at the sole: a ray that is born on the bed finds the bed.
        Fvector under = foot.place;
        under.y = std::min(under.y, surface - g_body_answers->under_sheet);
        if (!water.ColumnAt(under, surface, bed) || !da_water_open_at(under))
            continue;
        const float depth = surface - (foot.place.y - g_body_answers->sole_under_bone);
        if (depth <= g_body_answers->shallowest)
            continue;
        pools.Wake({foot.place.x, surface, foot.place.z}, cfg.wake_radius,
            cfg.wake_strength * std::min(depth / g_body_answers->deep_enough, 1.f), foot.way, (u32(body.object) << 2) | i);
    }
}

struct Service
{
    void (*answer)(const Presence& body, CPhysicsShellHolder& object);
    void (*forget)(u16 object);
};
constexpr Service services[]{
    {&press_grass, nullptr},
    {&push_by_wind, nullptr},
    {&stir_water, nullptr},
    {&da_ice_bear, &da_ice_forget},
    {&da_snow_deform_body, nullptr},
    {&soft_ground::walk, &soft_ground::forget},
};

void forget_the_gone()
{
    const float now = Device.fTimeGlobal, oblivion = g_body_answers->oblivion;
    if (now < next_oblivion)
        return;
    next_oblivion = now + oblivion * 0.5f;
    for (auto body = bodies.begin(); body != bodies.end();)
    {
        if (now - body->second.time <= oblivion)
        {
            ++body;
            continue;
        }
        for (const Service& service : services)
            if (service.forget)
                service.forget(body->first);
        body = bodies.erase(body);
    }
}

// The visor gets wet while the eye is under water, by the same answer the picture is drawn under water by, and drips for a
// while once it is out. The rain wets it by a number of its own (r2_lenswater_val).
void wet_visor()
{
    const SDaWaterActorCfg& cfg = da_water_actor_cfg();
    const bool under = env::frame().water.eye_depth > 0.f;
    eye_wet = clampr(eye_wet + (under ? cfg.drops_rise : -cfg.drops_fall) * Device.fTimeDelta, 0.f, 1.f);
    env::services().visor.dunk = eye_wet;
}
} // namespace

Fvector velocity_of(const Fvector& from, const Fvector& to, const float seconds, const float fastest)
{
    Fvector velocity{};
    if (seconds <= 0.f)
        return velocity;
    velocity.sub(to, from).div(seconds);
    if (_sqr(velocity.x) + _sqr(velocity.z) > _sqr(fastest) || _abs(velocity.y) > g_body_answers->fastest_vehicle)
        velocity.set(0.f, 0.f, 0.f);
    return velocity;
}

Fvector drag(const Fvector& wind)
{
    const float speed = wind.magnitude();
    return speed > g_body_answers->strong_wind ? Fvector().mul(wind, g_body_answers->drag_of_man * speed) : Fvector{};
}

bool may_push(const env::WindFrame& wind, const Fvector& place)
{
    return wind.StrongestBreeze(g_body_answers->chest) > g_body_answers->strong_wind || wind.sources.Reaches(place);
}

void tell(const Presence& body) { told.push_back(body); }

void answer()
{
    if (!g_pGameLevel || Device.Paused() || Device.fTimeDelta <= EPS_S || !Level().CurrentEntity())
    {
        told.clear();
        return;
    }
    for (Presence& body : told)
    {
        auto* const object = smart_cast<CPhysicsShellHolder*>(Level().Objects.net_Find(body.object));
        if (!object || object->getDestroy())
            continue;
        find_out(body, *object);
        for (const Service& service : services)
            service.answer(body, *object);
    }
    told.clear();
    forget_the_gone();

    da_snow_deform_frame();
    soft_ground::frame();
    wet_visor();
}

void forget()
{
    told.clear();
    for (const auto& body : bodies)
        for (const Service& service : services)
            if (service.forget)
                service.forget(body.first);
    bodies.clear();
    next_oblivion = 0.f;
    eye_wet = 0.f;
}
} // namespace presence
