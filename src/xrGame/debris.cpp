// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "debris.h"

#include "Level.h"
#include "surface_fx.h"
#include "surface_trace.h"
#include "walkers.h"
#include "Include/xrRender/Kinematics.h"
#include "xrCDB/ISpatial.h"
#include "xrEngine/IRenderable.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "xrPhysics/ph_ice.h"

#include <optional>

// Bodies that may exist at once; the quality preset sets it (xrRender_sync_preset_derived).
extern int ps_debris_max;

namespace debris
{
namespace
{
constexpr float heaviest_part = 80.f;
constexpr float fade_time = 1.f;
constexpr float shadow_distance = 40.f;
constexpr float longest_step = 1.f / 60.f;
// A man, as far as he pushes things out of his way.
constexpr float walker_radius = 0.3f;
constexpr float walker_height = 1.7f;
constexpr float walker_force = 300.f;
// What a man shows to a blast.
constexpr float man_area = 0.7f;
// A shorter piece has no ends to look at.
constexpr float least_with_ends = 0.15f;

// What a ray has met, by the number of the object: a remembered hit may outlive it.
struct Surface
{
    Fvector point;
    Fvector normal;
    u16 material;
    int triangle;
    u16 object{u16(-1)};
};

struct Fragment
{
    Body body;
    Fmatrix to_bone; // from the box to its bone
    u16 bone{};
    u16 material{};
    // An object it lies on, and where that stood: when it moves or goes, the fragment falls.
    u16 support{u16(-1)};
    Fvector support_place{};
    // What its two ends meet: one of them looks in a step, the other remembers.
    std::optional<Surface> at_end[2];
    bool end{};
};

// The box a bone's shape fits in, in the space of the bone.
bool box_of(const SBoneShape& shape, Fmatrix& box, Fvector& half)
{
    box.identity();
    switch (shape.type)
    {
    case SBoneShape::stBox:
        shape.box.xform_get(box);
        half = shape.box.m_halfsize;
        break;
    case SBoneShape::stSphere:
        box.c = shape.sphere.P;
        half.set(shape.sphere.R, shape.sphere.R, shape.sphere.R).mul(0.8f);
        break;
    case SBoneShape::stCylinder:
        box.k = shape.cylinder.m_direction;
        Fvector::generate_orthonormal_basis_normalized(box.k, box.j, box.i);
        box.c = shape.cylinder.m_center;
        half.set(0.9f * shape.cylinder.m_radius, 0.9f * shape.cylinder.m_radius, 0.5f * shape.cylinder.m_height);
        break;
    default: return false;
    }
    box.i.normalize();
    box.j.mad(box.i, -box.i.dotproduct(box.j)).normalize();
    box.k.crossproduct(box.i, box.j);
    constexpr float least = 0.005f;
    half.set(_max(half.x, least), _max(half.y, least), _max(half.z, least));
    return true;
}

bool model_there(const shared_str& name, pcstr path)
{
    string_path file, found;
    strconcat(sizeof(file), file, name.c_str(), strext(name.c_str()) ? "" : ".ogf");
    return !!FS.exist(found, path, file);
}

// A broken model: its bones follow the bodies, the rest of it stays in the pose it was made in.
class Pieces final : public SpatialBase, public RenderableBase
{
    xr_vector<Fmatrix> m_pose;
    bool m_of_level; // a model of the level goes with it, the game's own waits for the next one
    float m_shown{1.f};

    void show(float share)
    {
        m_shown = share;
        renderable.visual->getVisData().share = share;
        u8 part = 0;
        while (IRenderVisual* child = renderable.visual->getSubModel(part++))
            child->getVisData().share = share;
    }

public:
    xr_vector<Fragment> fragments;
    float born{Device.fTimeGlobal};
    float gone_at{flt_max};

    explicit Pieces(const Broken& broken)
        : SpatialBase(g_pGamePersistent->SpatialSpace), m_of_level(model_there(broken.model, "$level$"))
    {
        renderable.visual = GEnv.Render->model_Create(broken.model.c_str());
        renderable.xform = broken.place;
        renderable.pROS_Allowed = true;
        spatial.type = STYPE_RENDERABLE;
        if (broken.lifetime > 0.f)
            gone_at = born + broken.lifetime + fade_time;

        IKinematics& bones = *PKinematics(renderable.visual);
        bones.LL_GetBindTransform(m_pose);
        for (u16 bone = 0; bone < bones.LL_BoneCount(); ++bone)
        {
            const CBoneData& data = bones.LL_GetData(bone);
            Fmatrix box, in_model, place;
            Fvector half;
            if (!bones.LL_GetBoneVisible(bone) || !box_of(data.shape, box, half))
                continue;
            in_model.mul_43(m_pose[bone], box);
            place.mul_43(renderable.xform, in_model);
            Fragment& fragment = fragments.emplace_back();
            fragment.body = Body(place, half, _max(data.mass * broken.mass_scale, 0.001f));
            fragment.to_bone.invert(box);
            fragment.bone = bone;
            fragment.material = data.game_mtl_idx;
        }
        for (u16 bone = 0; bone < bones.LL_BoneCount(); ++bone)
        {
            bones.LL_GetBoneInstance(bone).set_callback(bctCustom,
                [](CBoneInstance* instance) { instance->mTransform = *static_cast<const Fmatrix*>(instance->callback_param()); },
                &m_pose[bone], TRUE);
        }
    }

    ~Pieces() override
    {
        if (spatial_registered())
            spatial_unregister();
        IKinematics& bones = *PKinematics(renderable.visual);
        for (u16 bone = 0; bone < bones.LL_BoneCount(); ++bone)
            bones.LL_GetBoneInstance(bone).reset_callback();
        show(1.f);
        GEnv.Render->model_Delete(renderable.visual, m_of_level);
    }

    IRenderable* dcast_Renderable() override { return this; }
    bool renderable_ShadowGenerate() override
    {
        return m_shown > 0.5f && spatial.sphere.P.distance_to_sqr(Device.vCameraPosition) < _sqr(shadow_distance);
    }
    bool renderable_ShadowReceive() override { return true; }
    void renderable_Render(u32 context_id, IRenderable* root) override
    {
        if (root || renderable_ShadowGenerate())
            GEnv.Render->add_Visual(context_id, root, renderable.visual, renderable.xform);
    }

    bool fading() const { return Device.fTimeGlobal >= gone_at - fade_time; }
    bool gone() const { return Device.fTimeGlobal >= gone_at || fragments.empty(); }
    void fade() { gone_at = _min(gone_at, Device.fTimeGlobal + fade_time); }
    bool rests() const
    {
        return std::all_of(fragments.begin(), fragments.end(), [](const Fragment& f) { return f.body.resting; });
    }

    void place_bones()
    {
        Fmatrix to_model;
        to_model.invert(renderable.xform);
        Fvector centre{};
        for (const Fragment& fragment : fragments)
        {
            Fmatrix in_model;
            in_model.mul_43(to_model, fragment.body.place);
            m_pose[fragment.bone].mul_43(in_model, fragment.to_bone);
            centre.add(fragment.body.place.c);
        }
        IKinematics& bones = *PKinematics(renderable.visual);
        bones.CalculateBones_Invalidate();
        bones.CalculateBones(TRUE);

        centre.div(float(fragments.size()));
        float radius = 0.f;
        for (const Fragment& fragment : fragments)
            radius = _max(radius, centre.distance_to(fragment.body.place.c) + fragment.body.radius());
        spatial.sphere.set(centre, radius);
        if (spatial_registered())
            spatial_move();
        else
            spatial_register();
    }

    void fade_step()
    {
        const float share = clampr((gone_at - Device.fTimeGlobal) / fade_time, 0.f, 1.f);
        if (share != m_shown)
            show(share);
    }
};
xr_vector<xr_unique_ptr<Pieces>> pieces;
// What was asked of the models on this level.
xr_map<shared_str, bool> known;

// The planes of a step and the surfaces they are of. Two hits of one surface are one plane.
struct Around
{
    Plane planes[planes_max];
    Surface surfaces[planes_max];
    u32 count{};

    void add(const std::optional<Surface>& met, const Fvector& end = {})
    {
        if (!met)
            return;
        for (u32 i = 0; i < count; ++i)
        {
            if (planes[i].normal.dotproduct(met->normal) >= 0.99f &&
                _abs(Fvector().sub(planes[i].point, met->point).dotproduct(met->normal)) <= 0.01f)
                return;
        }
        const SGameMtl* material = GMLib.GetMaterialByIdx(met->material);
        surfaces[count] = *met;
        planes[count++] = {met->point, met->normal, 0.6f * clampr(material ? material->fPHFriction : 1.f, 0.2f, 1.5f), end};
    }
};

// The plane a walker is for a body he walks into.
bool walks_into(const Walker& walker, const Body& body, float dt, Plane& plane)
{
    Fvector away;
    away.sub(body.place.c, walker.position);
    const float up = body.reach(Fvector{0.f, 1.f, 0.f});
    if (away.y + up < 0.f || away.y - up > walker_height)
        return false;
    away.y = 0.f;
    const float distance = away.magnitude();
    if (distance < EPS_L || distance > walker_radius + body.radius())
        return false;
    away.div(distance);
    if (distance > walker_radius + body.reach(away) || walker.velocity.dotproduct(away) <= 0.f)
        return false;
    plane.point.mad(walker.position, away, walker_radius);
    plane.point.y = body.place.c.y;
    plane.normal = away;
    plane.friction = 0.2f;
    plane.velocity = walker.velocity;
    plane.strength = walker_force * dt;
    return true;
}

void step(Fragment& fragment, std::span<const Walker> walkers, float dt)
{
    Body& body = fragment.body;
    Around around;
    const auto look = [&body](const Fvector& dir, float range) -> std::optional<Surface> {
        SurfaceHit hit;
        if (!trace_surface(SurfaceTrace::Thing, body.place.c, dir, range, nullptr, hit))
            return {};
        return Surface{hit.point, hit.normal, hit.material, hit.triangle, hit.object ? hit.object->ID() : u16(-1)};
    };
    // Half as far again as the box reaches: a corner meets a slope before the ray does.
    const float reach = 1.5f * body.radius();
    around.add(look(Fvector{0.f, -1.f, 0.f}, reach + _max(-body.velocity.y, 0.f) * dt));
    if (const float speed = body.velocity.magnitude(); speed > EPS_L)
        around.add(look(Fvector().div(body.velocity, speed), reach + speed * dt));
    if (body.radius() > least_with_ends)
    {
        Fvector to = body.longest();
        fragment.end = !fragment.end;
        if (fragment.end)
            to.invert();
        const float length = to.magnitude();
        fragment.at_end[fragment.end] = look(Fvector().div(to, length), length * 1.05f + 0.02f);
        around.add(fragment.at_end[fragment.end], to);
        around.add(fragment.at_end[!fragment.end], Fvector().invert(to));
    }
    const u32 surfaces = around.count;
    for (const Walker& walker : walkers)
    {
        if (around.count == planes_max)
            break;
        around.count += walks_into(walker, body, dt, around.planes[around.count]);
    }

    const Knock knock = body.step(dt, around.planes, around.count);
    fragment.support = u16(-1);
    for (u32 i = 0; i < surfaces; ++i)
    {
        const IGameObject* object = Level().Objects.net_Find(around.surfaces[i].object);
        if (!object)
            continue;
        fragment.support = object->ID();
        fragment.support_place = object->Position();
    }
    if (knock.speed <= 0.f || knock.plane >= surfaces)
        return;
    const Surface& met = around.surfaces[knock.plane];
    SurfaceContact contact;
    contact.kind = SurfaceContact::Kind::Thing;
    contact.material = fragment.material;
    contact.surface = met.triangle < 0 ? met.material : ph_contact_material(met.material, &knock.point.x, 0.f);
    contact.triangle = met.triangle;
    contact.point = knock.point;
    contact.normal = met.normal;
    contact.power = knock.speed * _sqrt(body.mass());
    surface_fx::submit(contact);
}

// What rests is left alone until somebody walks into it or what it lies on goes.
void disturb(Fragment& fragment, std::span<const Walker> walkers)
{
    Body& body = fragment.body;
    if (fragment.support != u16(-1))
    {
        const IGameObject* under = Level().Objects.net_Find(fragment.support);
        if (!under || under->Position().distance_to_sqr(fragment.support_place) > _sqr(0.02f))
            body.wake();
    }
    Plane plane;
    for (const Walker& walker : walkers)
    {
        if (walks_into(walker, body, longest_step, plane))
            body.wake();
    }
}

void make_room()
{
    u32 bodies = 0;
    for (const auto& piece : pieces)
        bodies += piece->fading() ? 0 : u32(piece->fragments.size());
    while (bodies > u32(_max(ps_debris_max, 0)))
    {
        Pieces* victim = nullptr;
        bool victim_rests = false;
        float victim_worth = 0.f;
        for (const auto& piece : pieces)
        {
            if (piece->fading())
                continue;
            const bool rests = piece->rests();
            const float worth = rests ? -piece->spatial.sphere.P.distance_to_sqr(Device.vCameraPosition) : piece->born;
            if (!victim || rests > victim_rests || (rests == victim_rests && worth < victim_worth))
            {
                victim = piece.get();
                victim_rests = rests;
                victim_worth = worth;
            }
        }
        bodies -= u32(victim->fragments.size());
        victim->fade();
    }
}
} // namespace

bool takes_part(const shared_str& model)
{
    const auto [it, fresh] = known.try_emplace(model);
    if (!fresh || !model_there(model, "$game_meshes$"))
        return it->second;
    IRenderVisual* visual = GEnv.Render->model_Create(model.c_str());
    if (IKinematics* bones = PKinematics(visual); bones && bones->LL_BoneCount() == 1 && !bones->LL_UserData())
    {
        const CBoneData& bone = bones->LL_GetData(0);
        it->second = bone.shape.type != SBoneShape::stNone && bone.mass > 0.f && bone.mass <= heaviest_part;
    }
    // It waits in the renderer's pool for the first who takes it.
    GEnv.Render->model_Delete(visual);
    return it->second;
}

void fall_apart(const Broken& broken, const Motion& motion)
{
    if (ps_debris_max <= 0)
        return;
    Pieces& made = *pieces.emplace_back(xr_make_unique<Pieces>(broken));
    for (Fragment& fragment : made.fragments)
        motion(fragment.body, fragment.bone, u32(made.fragments.size()));
    if (!made.fragments.empty())
        made.place_bones();
}

void blast(const Fvector& centre, float radius, float impulse)
{
    for (const auto& piece : pieces)
    {
        for (Fragment& fragment : piece->fragments)
        {
            Body& body = fragment.body;
            Fvector away;
            away.sub(body.place.c, centre);
            const float distance = away.magnitude();
            if (distance >= radius || distance < EPS_L)
                continue;
            away.div(distance);
            // A wall between them takes it; what lies on the ground is looked at from above it.
            SurfaceHit wall;
            const Fvector eye{centre.x, centre.y + 0.3f, centre.z};
            const Fvector above{body.place.c.x, body.place.c.y + 0.1f, body.place.c.z};
            Fvector to;
            to.sub(above, eye);
            const float range = to.magnitude();
            if (range > EPS_L && trace_surface(SurfaceTrace::Thing, eye, to.div(range), range, nullptr, wall))
                continue;
            const float share = (1.f - distance / radius) * body.area(away) / man_area;
            body.push(body.place.c, away.mul(impulse * share));
        }
    }
}

void ground_changed(const Fbox& box)
{
    for (const auto& piece : pieces)
    {
        for (Fragment& fragment : piece->fragments)
        {
            Fbox near_it = box;
            near_it.grow(fragment.body.radius() + 0.1f);
            if (fragment.body.resting && near_it.contains(fragment.body.place.c))
                fragment.body.wake();
        }
    }
}

void update()
{
    if (pieces.empty() || !g_pGameLevel)
        return;
    make_room();

    const float dt = _min(Device.fTimeDelta, 0.05f);
    const std::span<const Walker> walkers = walkers_near();
    const u32 steps = u32(iCeil(dt / longest_step));
    const float lowest = Level().ObjectSpace.GetBoundingVolume().vMin.y - 5.f;
    for (const auto& piece : pieces)
    {
        bool moved = false;
        for (Fragment& fragment : piece->fragments)
        {
            Body& body = fragment.body;
            if (body.resting)
                disturb(fragment, walkers);
            for (u32 i = 0; i < steps && !body.resting; ++i)
            {
                step(fragment, walkers, dt / float(steps));
                moved = true;
            }
            // Nothing is under it at all.
            if (body.place.c.y < lowest)
                body.resting = true;
        }
        if (moved)
            piece->place_bones();
        piece->fade_step();
    }
    std::erase_if(pieces, [](const auto& piece) { return piece->gone(); });
}

void level_unload()
{
    pieces.clear();
    known.clear();
}
} // namespace debris
