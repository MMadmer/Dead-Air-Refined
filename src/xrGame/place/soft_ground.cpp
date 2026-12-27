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
#include "xrCommon/xr_hash_map.h"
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

// A foot slower over the ground than this share of its body, and this much more, stands (da_snow_deformers.cpp).
constexpr float standing_share = 0.35f;
constexpr float standing_sway = 0.25f; // m/s
// What is less than this over the ground stands on it, metres: the poses are not exact.
constexpr float touch = 0.06f;
// A foot that has slid this far while it stood prints again, and a thing that moves lays its way in pieces this long, m.
constexpr float slip = 0.06f;
constexpr float stretch = 0.08f;

// A man's boot of size 1 round the ankle's bone, metres, and the turn of its toes outwards.
constexpr float mans_foot = 0.12f; // his foot in the profiles of the snow
constexpr float boot_half = 0.052f;
constexpr float boot_heel = -0.02f, boot_toes = 0.17f;
constexpr float toes_out = 0.12f;
// The snow's profiles tell a paw with the snow it carries along.
constexpr float bare_paw = 0.55f;
constexpr float least_paw = 0.03f;

// The physics in motion: looked for this often and this far from the camera, seconds and metres.
constexpr float scan_period = 0.2f;
constexpr float scan_reach = 40.f;
constexpr u32 movers_max = 8;
constexpr u32 parts_max = 16;
// A body is soft and heavy: it presses its way whatever its weight a square metre says.
constexpr float least_drag = 0.35f;
constexpr float widest = 0.4f;

// A blast throws out dry ground as well, metres.
constexpr float blast_dry = 0.03f, blast_soaked = 0.08f;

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
    if (da_snow_frame().active && da_snow_depth_at(place.x, place.z) > 0.01f)
        return false;
    float surface, bed;
    return !env::frame().water.map->At(place, surface, bed) || surface < place.y + 0.02f;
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
    const float size = foot / mans_foot;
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
        const float turn = side > 0.f ? toes_out : -toes_out;
        const Fvector2 toes{way.x + right.x * turn, way.y + right.y * turn};
        print.radius = boot_half * size;
        print.from.mad(toes, boot_heel * size);
        print.to.mad(toes, boot_toes * size);
        print.form = Form::Boot;
        area = 2.f * print.radius * (boot_toes - boot_heel) * size + PI * _sqr(print.radius);
    }
    else
    {
        print.radius = std::max(bare_paw * foot, least_paw);
        print.form = Form::Flat;
        area = PI * _sqr(print.radius);
    }
    const float mass = body.mass > 0.f ? body.mass : 80.f * size * size;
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
    // (what rolls and what is dragged touches the ground with about a quarter of its length)
    const float area = std::max(width * 0.25f * (high - low), 0.005f);
    Print print;
    print.from.set(from.x, from.z);
    print.to.set(to.x, to.z);
    print.radius = clampr(0.5f * width, least_paw, widest);
    print.form = Form::Flat;
    lay(print, softness, std::max(env::ground::press_of(load, area), least_drag));
}

void look_for_movers()
{
    static xr_vector<ISpatial*> found;
    found.clear();
    g_pGamePersistent->SpatialSpace.q_box(
        found, STYPE_COLLIDEABLE, Device.vCameraPosition, Fvector{scan_reach, 30.f, scan_reach});
    for (auto& [id, mover] : movers)
        mover.seen = false;
    for (ISpatial* spatial : found)
    {
        const CPhysicsShellHolder* const object = da_snow_in_motion(spatial->dcast_GameObject());
        if (object && (movers.size() < movers_max || movers.contains(object->ID())))
            movers[object->ID()].seen = true;
    }
    for (auto mover = movers.begin(); mover != movers.end();)
        mover = mover->second.seen ? std::next(mover) : movers.erase(mover);
}

void press_with(CPhysicsShellHolder& object, Mover& mover)
{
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
    const auto carrying = std::count_if(bottom, bottom + parts, [&](float height) { return height < lowest + 0.15f; });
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
        if (!met || gone2 > 2.25f)
        {
            laid = to;
            continue;
        }
        if (gone2 < _sqr(stretch))
            continue;
        const Fvector from = laid;
        laid = to;
        float height;
        Softness softness;
        if (ground_under(Fvector{to.x, to.y + 0.25f, to.z}, 0.25f + touch, &object, height, softness) && softness.gives() &&
            bare(to))
            drag(part, from, to, load, softness);
    }
}
} // namespace

void walk(const Presence& body, CPhysicsShellHolder& object)
{
    if (!body.treads || body.kind == Presence::Kind::Vehicle || !body.feet_count || body.water > 0.02f)
        return;
    const SnowProfile& profile = da_snow_profile_of(object);
    if (profile.skip || profile.foot_r <= 0.f)
        return;

    Walker& walker = walkers[body.object];
    const float slow = standing_share * body.speed() + standing_sway;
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
        if (step.printed && _sqr(sole.x - step.place.x) + _sqr(sole.z - step.place.z) < _sqr(slip))
            continue;
        if (step.known && sole.y > step.ground + touch)
            continue; // still on its way down

        Softness softness;
        step.known = ground_under(Fvector{sole.x, sole.y + 0.25f, sole.z}, 0.75f, &object, step.ground, softness);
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
        if (!ground_under(Fvector{centre.x, bottom + 0.25f, centre.z}, 0.25f + touch, &object, height, softness) ||
            !softness.gives() || !bare(Fvector{centre.x, bottom, centre.z}))
            continue;
        Print print;
        print.radius = clampr(0.5f * width, least_paw, widest);
        const float half = std::max(0.5f * span[longest] - print.radius, 0.f);
        Fvector2 along{axes[longest].x, axes[longest].z};
        along.mul(half / std::max(along.magnitude(), EPS_L));
        print.from.set(centre.x - along.x, centre.z - along.y);
        print.to.set(centre.x + along.x, centre.z + along.y);
        print.form = Form::Bowl;
        const float area = std::max(span[longest] * width, 0.005f);
        lay(print, softness, std::max(env::ground::press_of(part.getMass(), area), least_drag));
    }
}

void blast(const Fvector& place, float radius)
{
    const float reach = clampr(0.3f * radius, 0.6f, 3.f);
    float height;
    Softness softness;
    // (a blast in the air throws nothing off the ground)
    if (!ground_under(Fvector{place.x, place.y + 0.2f, place.z}, 0.2f + 0.4f * reach, nullptr, height, softness) ||
        !softness.gives() || !bare(Fvector{place.x, height, place.z}))
        return;
    softness.dry = std::max(softness.dry, blast_dry);
    softness.soaked = std::max(softness.soaked, blast_soaked);

    const auto hole = [&](float x, float z, float size) {
        Print print;
        print.from.set(x, z);
        print.to = print.from;
        print.radius = size;
        print.form = Form::Bowl;
        lay(print, softness, 1.f);
    };
    hole(place.x, place.z, 0.75f * reach);
    constexpr int lobes = 6;
    for (int i = 0; i < lobes; ++i)
    {
        const float angle = float(i) * (PI_MUL_2 / float(lobes)) + ::Random.randF(-0.35f, 0.35f);
        const float out = reach * ::Random.randF(0.35f, 0.6f);
        hole(place.x + _sin(angle) * out, place.z + _cos(angle) * out, reach * ::Random.randF(0.25f, 0.45f));
    }
}

void frame()
{
    if (!g_pGamePersistent)
        return;
    if (const float now = Device.fTimeGlobal; now >= next_scan)
    {
        next_scan = now + scan_period;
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
