// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "object/soft_ground.h"

#include "level/da_snow_profile.h"
#include "object/Level.h"
#include "object/PhysicsShellHolder.h"
#include "object/da_snow_deformers.h"
#include "object/entity_alive.h"
#include "object/presence.h"
#include "object/surface_trace.h"
#include "place/standing_foot.h"
#include "xrCommon/xr_hash_map.h"
#include "xrCore/Tuning.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/da_snow_field.h"
#include "xrEngine/env/EnvironmentFrame.h"
#include "xrEngine/env/GroundPrints.h"
#include "xrEngine/env/Water.h"
#include "xrEngine/xr_object_list.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "xrPhysics/PhysicsShell.h"

namespace soft_ground
{
namespace
{
using env::ground::Form;
using env::ground::Print;
using env::ground::Softness;

// configs\engine\soft_ground.ltx
struct Pressing
{
    float touch, bare_snow, bare_water, least_width, widest, least_area, least_press;

    void Read(const Tuning::Section& in)
    {
        in(touch, "touch");
        in(bare_snow, "bare_snow");
        in(bare_water, "bare_water");
        in(least_width, "least_width");
        in(widest, "widest");
        in(least_area, "least_area", EPS);
        in(least_press, "least_press");
    }
};
const Tuning::Table<Pressing> g_pressing{"engine_soft_ground"};

struct Feet
{
    float slip, looks_over, looks_down;
    float mans_foot, mans_mass, boot_half, boot_heel, boot_toes, toes_out, paw;

    void Read(const Tuning::Section& in)
    {
        in(slip, "slip");
        in(looks_over, "looks_over");
        in(looks_down, "looks_down");
        in(mans_foot, "mans_foot", EPS);
        in(mans_mass, "mans_mass");
        in(boot_half, "boot_half");
        in(boot_heel, "boot_heel");
        in(boot_toes, "boot_toes");
        in(toes_out, "toes_out");
        in(paw, "paw");
    }
};
const Tuning::Table<Feet> g_feet{"engine_soft_ground_feet"};

struct Things
{
    float look_every, look_reach, look_height;
    u32 most;
    float stretch, put_there, carry_within, looks_over, rolls_on;

    void Read(const Tuning::Section& in)
    {
        in(look_every, "look_every");
        in(look_reach, "look_reach");
        in(look_height, "look_height");
        in(most, "most");
        in(stretch, "stretch");
        in(put_there, "put_there");
        in(carry_within, "carry_within");
        in(looks_over, "looks_over");
        in(rolls_on, "rolls_on");
    }
};
const Tuning::Table<Things> g_things{"engine_soft_ground_things"};

struct Blasts
{
    float of_radius;
    Fvector2 reach;
    float looks_over, looks_down, dry, soaked, middle;
    int lobes;
    float lobe_turn;
    Fvector2 lobe_out, lobe_size;

    void Read(const Tuning::Section& in)
    {
        in(of_radius, "of_radius");
        in(reach, "reach");
        in(looks_over, "looks_over");
        in(looks_down, "looks_down");
        in(dry, "dry");
        in(soaked, "soaked");
        in(middle, "middle");
        in(lobes, "lobes", 0);
        in(lobe_turn, "lobe_turn");
        in(lobe_out, "lobe_out");
        in(lobe_size, "lobe_size");
    }
};
const Tuning::Table<Blasts> g_blasts{"engine_soft_ground_blast"};

constexpr u32 parts_max = 16;

struct Step
{
    bool printed{};
    bool known{}; // the ground's height
    float ground{};
    Fvector place{};
};
struct Walker
{
    Step steps[Presence::feet_max];
};
xr_flat_hash_map<u16, Walker> walkers;

struct Mover
{
    u32 parts{};
    Fvector laid[parts_max]{}; // where each part's way was laid last
    bool seen{};
};
xr_flat_hash_map<u16, Mover> movers;
float next_scan{};

xr_flat_hash_map<u16, Softness> softness_by_material;
std::optional<env::ground::Softnesses> table;

Softness softness_of(u16 material)
{
    if (const auto known = softness_by_material.find(material); known != softness_by_material.end())
        return known->second;
    if (!table)
    {
        table.emplace();
        string_path path;
        FS.update_path(path, "$game_config$", "dead_air_x64_seasons.ltx");
        if (FS.exist(path))
            table->read(CInifile(path, TRUE));
    }
    const SGameMtl* const known = GMLib.GetMaterialByIdx(material);
    return softness_by_material[material] = known ? table->of(known->m_Name.c_str()) : Softness{};
}

// The ground from a point down. A thing that lies there is no ground.
bool ground_under(const Fvector& from, float range, const IGameObject* ignore, float& height, Softness& softness)
{
    SurfaceHit hit;
    if (!trace_surface(SurfaceTrace::Thing, from, Fvector{0.f, -1.f, 0.f}, range, ignore, hit))
        return false;
    height = hit.point.y;
    softness = hit.object ? Softness{} : softness_of(hit.material);
    return true;
}

// Neither snow nor water between the ground and what presses it.
bool bare(const Fvector& place)
{
    if (da_snow_frame().active && da_snow_depth_at(place.x, place.z) > g_pressing->bare_snow)
        return false;
    float surface, bed;
    return !env::frame().water.map->At(place, surface, bed) || surface < place.y + g_pressing->bare_water;
}

void lay(Print& print, const Softness& softness, float press)
{
    print.dry = softness.dry * press;
    print.soaked = softness.soaked * press;
    print.slump = softness.slump;
    env::ground::add(print);
}

void tread(const Presence& body, const CPhysicsShellHolder& object, const Fvector& sole, float foot, const Softness& softness)
{
    const Feet& feet = *g_feet;
    const float size = foot / feet.mans_foot;
    Print print;
    print.from.set(sole.x, sole.z);
    print.to = print.from;
    float area;
    if (body.feet_count == 2)
    {
        const Fvector& look = object.XFORM().k;
        const float length = _sqrt(_sqr(look.x) + _sqr(look.z));
        const Fvector2 way = length > EPS_L ? Fvector2{look.x / length, look.z / length} : Fvector2{0.f, 1.f};
        const Fvector2 right{way.y, -way.x};
        const float side = (sole.x - body.place.x) * right.x + (sole.z - body.place.z) * right.y;
        const float turn = side > 0.f ? feet.toes_out : -feet.toes_out;
        const Fvector2 toes{way.x + right.x * turn, way.y + right.y * turn};
        print.radius = feet.boot_half * size;
        print.from.mad(toes, feet.boot_heel * size);
        print.to.mad(toes, feet.boot_toes * size);
        print.form = Form::Boot;
        area = 2.f * print.radius * (feet.boot_toes - feet.boot_heel) * size + PI * _sqr(print.radius);
    }
    else
    {
        print.radius = std::max(feet.paw * foot, g_pressing->least_width);
        print.form = Form::Flat;
        area = PI * _sqr(print.radius);
    }
    const float mass = body.mass > 0.f ? body.mass : feet.mans_mass * size * size;
    // (One leg of two carries it all in a stride, two of four a half each.)
    lay(print, softness, env::ground::press_of(mass / float(std::max(body.feet_count / 2, 1u)), area));
}

// A part of a thing in motion by its extents: across its way and along it.
void drag(CPhysicsElement& part, const Fvector& from, const Fvector& to, float load, const Softness& softness)
{
    Fvector way{to.x - from.x, 0.f, to.z - from.z};
    way.normalize_safe();
    float low, high;
    part.get_Extensions(Fvector{way.z, 0.f, -way.x}, 0.f, low, high);
    const float width = high - low;
    part.get_Extensions(way, 0.f, low, high);
    const Pressing& pressing = *g_pressing;
    const float area = std::max(width * g_things->rolls_on * (high - low), pressing.least_area);
    Print print;
    print.from.set(from.x, from.z);
    print.to.set(to.x, to.z);
    print.radius = clampr(0.5f * width, pressing.least_width, pressing.widest);
    print.form = Form::Flat;
    lay(print, softness, std::max(env::ground::press_of(load, area), pressing.least_press));
}

void look_for_movers()
{
    static xr_vector<ISpatial*> found;
    found.clear();
    const Things& things = *g_things;
    g_pGamePersistent->SpatialSpace.q_box(found, STYPE_COLLIDEABLE, Device.vCameraPosition,
        Fvector{things.look_reach, things.look_height, things.look_reach});
    for (auto& [id, mover] : movers)
        mover.seen = false;
    for (ISpatial* spatial : found)
    {
        const CPhysicsShellHolder* const object = da_snow_in_motion(spatial->dcast_GameObject());
        if (object && (movers.size() < things.most || movers.contains(object->ID())))
            movers[object->ID()].seen = true;
    }
    for (auto mover = movers.begin(); mover != movers.end();)
        mover = mover->second.seen ? std::next(mover) : movers.erase(mover);
}

void press_with(CPhysicsShellHolder& object, Mover& mover)
{
    const Things& things = *g_things;
    CPhysicsShell& shell = *object.PPhysicsShell();
    const u32 parts = std::min<u32>(shell.get_ElementsNumber(), parts_max);
    const bool met = mover.parts == parts;
    mover.parts = parts;

    // The lowest of its parts carry it.
    float bottom[parts_max];
    float lowest = flt_max;
    for (u32 i = 0; i < parts; ++i)
    {
        float high;
        shell.get_ElementByStoreOrder(u16(i))->get_Extensions(Fvector{0.f, 1.f, 0.f}, 0.f, bottom[i], high);
        lowest = std::min(lowest, bottom[i]);
    }
    const auto carrying =
        std::count_if(bottom, bottom + parts, [&](float height) { return height < lowest + things.carry_within; });
    const float load = shell.getMass() / float(std::max<ptrdiff_t>(carrying, 1));

    for (u32 i = 0; i < parts; ++i)
    {
        CPhysicsElement& part = *shell.get_ElementByStoreOrder(u16(i));
        Fvector size, centre;
        part.get_Box(size, centre);
        const Fvector to{centre.x, bottom[i], centre.z};
        Fvector& laid = mover.laid[i];
        const float gone2 = _sqr(to.x - laid.x) + _sqr(to.z - laid.z);
        // (farther in a frame than anything goes: it was put there)
        if (!met || gone2 > _sqr(things.put_there))
        {
            laid = to;
            continue;
        }
        if (gone2 < _sqr(things.stretch))
            continue;
        const Fvector from = laid;
        laid = to;
        float height;
        Softness softness;
        if (ground_under(Fvector{to.x, to.y + things.looks_over, to.z}, things.looks_over + g_pressing->touch, &object,
                height, softness) &&
            softness.gives() && bare(to))
            drag(part, from, to, load, softness);
    }
}
} // namespace

void walk(const Presence& body, CPhysicsShellHolder& object)
{
    if (!body.treads || body.kind == Presence::Kind::Vehicle || !body.feet_count || body.water > g_pressing->bare_water)
        return;
    const SnowProfile& profile = da_snow_profile_of(object);
    if (profile.skip || profile.foot_r <= 0.f)
        return;

    Walker& walker = walkers[body.object];
    const Feet& feet = *g_feet;
    const float touch = g_pressing->touch;
    const float slow = g_standing_foot->share * body.speed() + g_standing_foot->sway;
    for (u32 i = 0; i < body.feet_count; ++i)
    {
        const Presence::Foot& foot = body.feet[i];
        Step& step = walker.steps[i];
        if (foot.speed > slow)
        {
            step = {};
            continue;
        }
        const Fvector sole{foot.place.x, foot.place.y - foot.sole, foot.place.z};
        if (step.printed && _sqr(sole.x - step.place.x) + _sqr(sole.z - step.place.z) < _sqr(feet.slip))
            continue;
        if (step.known && sole.y > step.ground + touch)
            continue; // still on its way down

        Softness softness;
        step.known = ground_under(
            Fvector{sole.x, sole.y + feet.looks_over, sole.z}, feet.looks_down, &object, step.ground, softness);
        if (!step.known || sole.y > step.ground + touch)
            continue;
        step.printed = true;
        step.place = sole;
        if (softness.gives() && bare(sole))
            tread(body, object, sole, profile.foot_r, softness);
    }
}

void forget(u16 object) { walkers.erase(object); }

void lie(CPhysicsShellHolder& object)
{
    const CEntityAlive* const dead = smart_cast<CEntityAlive*>(&object);
    CPhysicsShell* const shell = object.PPhysicsShell();
    if (!dead || dead->g_Alive() || !shell || !shell->isActive() || object.H_Parent())
        return;
    const Pressing& pressing = *g_pressing;
    const float over = g_things->looks_over;
    const u16 parts = std::min<u16>(shell->get_ElementsNumber(), u16(parts_max));
    for (u16 i = 0; i < parts; ++i)
    {
        CPhysicsElement& part = *shell->get_ElementByStoreOrder(i);
        Fvector size, centre;
        part.get_Box(size, centre);
        const Fmatrix& form = part.XFORM();
        const Fvector axes[3]{form.i, form.j, form.k};
        float bottom, top;
        part.get_Extensions(Fvector{0.f, 1.f, 0.f}, 0.f, bottom, top);

        // The longest of its sides over the ground is the axis, the next the width.
        float span[3];
        for (int k = 0; k < 3; ++k)
            span[k] = _sqrt(_sqr(axes[k].x) + _sqr(axes[k].z)) * size[k];
        const int longest = int(std::max_element(span, span + 3) - span);
        const float width = std::max(span[(longest + 1) % 3], span[(longest + 2) % 3]);

        float height;
        Softness softness;
        if (!ground_under(
                Fvector{centre.x, bottom + over, centre.z}, over + pressing.touch, &object, height, softness) ||
            !softness.gives() || !bare(Fvector{centre.x, bottom, centre.z}))
            continue;
        Print print;
        print.radius = clampr(0.5f * width, pressing.least_width, pressing.widest);
        const float half = std::max(0.5f * span[longest] - print.radius, 0.f);
        Fvector2 along{axes[longest].x, axes[longest].z};
        along.mul(half / std::max(along.magnitude(), EPS_L));
        print.from.set(centre.x - along.x, centre.z - along.y);
        print.to.set(centre.x + along.x, centre.z + along.y);
        print.form = Form::Bowl;
        const float area = std::max(span[longest] * width, pressing.least_area);
        lay(print, softness, std::max(env::ground::press_of(part.getMass(), area), pressing.least_press));
    }
}

void blast(const Fvector& place, float radius)
{
    const Blasts& blasts = *g_blasts;
    const float reach = clampr(blasts.of_radius * radius, blasts.reach.x, blasts.reach.y);
    float height;
    Softness softness;
    // (a blast in the air throws nothing off the ground)
    if (!ground_under(Fvector{place.x, place.y + blasts.looks_over, place.z},
            blasts.looks_over + blasts.looks_down * reach, nullptr, height, softness) ||
        !softness.gives() || !bare(Fvector{place.x, height, place.z}))
        return;
    softness.dry = std::max(softness.dry, blasts.dry);
    softness.soaked = std::max(softness.soaked, blasts.soaked);

    const auto hole = [&](float x, float z, float size) {
        Print print;
        print.from.set(x, z);
        print.to = print.from;
        print.radius = size;
        print.form = Form::Bowl;
        lay(print, softness, 1.f);
    };
    hole(place.x, place.z, blasts.middle * reach);
    for (int i = 0; i < blasts.lobes; ++i)
    {
        const float angle =
            float(i) * (PI_MUL_2 / float(blasts.lobes)) + ::Random.randF(-blasts.lobe_turn, blasts.lobe_turn);
        const float out = reach * ::Random.randF(blasts.lobe_out.x, blasts.lobe_out.y);
        hole(place.x + _sin(angle) * out, place.z + _cos(angle) * out,
            reach * ::Random.randF(blasts.lobe_size.x, blasts.lobe_size.y));
    }
}

void frame()
{
    if (!g_pGamePersistent)
        return;
    if (const float now = Device.fTimeGlobal; now >= next_scan)
    {
        next_scan = now + g_things->look_every;
        look_for_movers();
    }
    for (auto& [id, mover] : movers)
    {
        if (CPhysicsShellHolder* const object = da_snow_in_motion(Level().Objects.net_Find(id)))
            press_with(*object, mover);
    }
}

void reset()
{
    walkers.clear();
    movers.clear();
    next_scan = 0.f;
    softness_by_material.clear();
    table.reset();
    env::ground::forget();
}
} // namespace soft_ground
