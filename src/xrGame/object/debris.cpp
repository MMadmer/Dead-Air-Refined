// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "object/debris.h"

#include "object/Level.h"
#include "object/loose_things.h"
#include "object/surface_fx.h"
#include "object/surface_trace.h"
#include "object/walkers.h"
#include "Include/xrRender/Kinematics.h"
#include "xrAssets/Lane.h"
#include "xrCDB/ISpatial.h"
#include "xrEngine/IRenderable.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "xrPhysics/ph_ice.h"

#include <optional>
#include "object/debris_body.h"
#include "xrCDB/xr_area.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/ObjectRef.h"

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
// Of a longer frame the rest is lost: things fall slower, not through the floor.
constexpr float longest_frame = 0.05f;
// So many bodies may look about in one frame, two or three rays each. When more of them move the pieces take turns, and
// one that has waited makes up for the time.
constexpr u32 looks_a_frame = 192;
// A man, as far as he pushes things out of his way.
constexpr float walker_radius = 0.3f;
constexpr float walker_height = 1.7f;
constexpr float walker_force = 300.f;
// What a man shows to a blast.
constexpr float man_area = 0.7f;
// A shorter piece has no ends to look at.
constexpr float least_with_ends = 0.15f;

struct Surface
{
    Fvector point;
    Fvector normal;
    u16 material;
    int triangle;
    ObjectRef<IGameObject> object; // none for the level
};

struct Fragment
{
    Body body;
    Fmatrix to_bone; // from the box to its bone
    u16 bone{};
    u16 material{};
    loose::Support support;
    // What its two ends meet: one of them looks in a frame, the other remembers.
    std::optional<Surface> at_end[2];
    bool end{};
};

// The planes of a frame and the surfaces they are of. Two hits of one surface are one plane.
struct Around
{
    Plane planes[planes_max];
    Surface surfaces[planes_max];
    float ends[planes_max]{}; // which end of the body alone meets it: 1, -1, or 0 for the whole body
    u32 count{};

    void add(const std::optional<Surface>& met, float end = 0.f)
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
        ends[count] = end;
        planes[count++] = {met->point, met->normal, 0.6f * clampr(material ? material->fPHFriction : 1.f, 0.2f, 1.5f)};
    }
};

// What the body may meet within the time.
Around look_about(Fragment& fragment, float time)
{
    const Body& body = fragment.body;
    Around around;
    const auto look = [&body](const Fvector& dir, float range) -> std::optional<Surface> {
        SurfaceHit hit;
        if (!trace_surface(SurfaceTrace::Thing, body.place.c, dir, range, nullptr, hit))
            return {};
        return Surface{hit.point, hit.normal, hit.material, hit.triangle, hit.object};
    };
    // Half as far again as the box reaches: a corner meets a slope before the ray does.
    const float reach = 1.5f * body.radius();
    const float fall = (_max(-body.velocity.y, 0.f) + 0.5f * 9.81f * time) * time;
    around.add(look(Fvector{0.f, -1.f, 0.f}, reach + fall));
    if (const float speed = body.velocity.magnitude(); speed > EPS_L)
        around.add(look(Fvector().div(body.velocity, speed), reach + speed * time));
    if (body.radius() > least_with_ends)
    {
        Fvector to = body.longest();
        const float length = to.magnitude();
        fragment.end = !fragment.end;
        const float end = fragment.end ? -1.f : 1.f;
        fragment.at_end[fragment.end] = look(to.mul(end / length), length * 1.05f + 0.02f);
        around.add(fragment.at_end[fragment.end], end);
        around.add(fragment.at_end[!fragment.end], -end);
    }
    return around;
}

// The plane a walker is for a body he walks into.
bool walks_into(const Walker& walker, const Body& body, float dt, Plane& plane)
{
    Fvector away;
    away.sub(body.place.c, walker.position);
    if (_sqr(away.x) + _sqr(away.z) > _sqr(walker_radius + body.radius()))
        return false;
    const float up = body.reach(Fvector{0.f, 1.f, 0.f});
    if (away.y + up < 0.f || away.y - up > walker_height)
        return false;
    away.y = 0.f;
    const float distance = away.magnitude();
    if (distance < EPS_L)
        return false;
    away.div(distance);
    if (distance > walker_radius + body.reach(away) || walker.velocity.dotproduct(away) <= 0.f)
        return false;
    plane.point.mad(walker.position, away, walker_radius);
    plane.point.y = body.place.c.y;
    plane.normal = away;
    plane.friction = 0.2f;
    plane.end = {};
    plane.velocity = walker.velocity;
    plane.strength = walker_force * dt;
    return true;
}

bool walked_into(const Body& body, std::span<const Walker> walkers)
{
    Plane plane;
    return std::any_of(walkers.begin(), walkers.end(),
        [&](const Walker& walker) { return walks_into(walker, body, longest_step, plane); });
}

void step(Fragment& fragment, Around& around, std::span<const Walker> walkers, float dt)
{
    Body& body = fragment.body;
    const Fvector longest = body.longest();
    for (u32 i = 0; i < around.count; ++i)
        around.planes[i].end.mul(longest, around.ends[i]);
    u32 count = around.count;
    for (const Walker& walker : walkers)
    {
        if (count == planes_max)
            break;
        count += walks_into(walker, body, dt, around.planes[count]);
    }

    const Knock knock = body.step(dt, around.planes, count);
    if (knock.speed <= 0.f || knock.plane >= around.count)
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
    xr_vector<poses::LayerId> m_places; // of every bone
    bool m_of_level; // a model of the level goes with it, the game's own waits for the next one
    float m_shown{1.f};
    float m_owed{}; // the time it has yet to move for
    bool m_on_objects{};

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
    bool rests{}; // all of it
    bool counted{true}; // among those there is a limit for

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
        xr_vector<Fmatrix> pose;
        bones.LL_GetBindTransform(pose);
        m_places.reserve(pose.size());
        for (u16 bone = 0; bone < bones.LL_BoneCount(); ++bone)
        {
            m_places.push_back(bones.AddLayer({.bone = bone, .kind = poses::LayerKind::ModelPlace, .value = pose[bone]}));
            const CBoneData& data = bones.LL_GetData(bone);
            Fmatrix box, in_model, place;
            Fvector half;
            if (!bones.LL_GetBoneVisible(bone) || !box_of(data.shape, box, half))
                continue;
            in_model.mul_43(pose[bone], box);
            place.mul_43(renderable.xform, in_model);
            Fragment& fragment = fragments.emplace_back();
            fragment.body = Body(place, half, _max(data.mass * broken.mass_scale, 0.001f));
            fragment.to_bone.invert(box);
            fragment.bone = bone;
            fragment.material = data.game_mtl_idx;
        }
    }

    ~Pieces() override
    {
        if (spatial_registered())
            spatial_unregister();
        show(1.f);
        GEnv.Render->model_Delete(renderable.visual, m_of_level);
    }

    IRenderable* dcast_Renderable() override { return this; }
    bool renderable_ShadowGenerate() override
    {
        return m_shown > 0.5f && spatial.sphere.P.distance_to_sqr(Device.vCameraPosition) < _sqr(shadow_distance);
    }
    bool renderable_ShadowReceive() override { return true; }
    void renderable_Parts(SceneParts& parts) override
    {
        parts.add(*this, renderable.visual, renderable.xform, renderable_ShadowGenerate() ? 0 : ScenePart::Unshadowed);
    }

    bool fading() const { return Device.fTimeGlobal >= gone_at - fade_time; }
    bool gone() const { return Device.fTimeGlobal >= gone_at; }
    void fade() { gone_at = _min(gone_at, Device.fTimeGlobal + fade_time); }
    void place_bones()
    {
        Fmatrix to_model;
        to_model.invert(renderable.xform);
        IKinematics& bones = *PKinematics(renderable.visual);
        Fvector centre{};
        for (const Fragment& fragment : fragments)
        {
            Fmatrix in_model, place;
            in_model.mul_43(to_model, fragment.body.place);
            place.mul_43(in_model, fragment.to_bone);
            bones.SetLayer(m_places[fragment.bone], place);
            centre.add(fragment.body.place.c);
        }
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

    void wake(Fragment& fragment)
    {
        fragment.body.wake();
        rests = false;
    }

    // What rests is left alone until somebody walks into it or what it lies on goes.
    void disturb(std::span<const Walker> walkers)
    {
        constexpr float half_height = 0.5f * walker_height;
        const Fsphere& sphere = spatial.sphere;
        const bool visited = std::any_of(walkers.begin(), walkers.end(), [&sphere](const Walker& walker) {
            const Fvector middle{walker.position.x, walker.position.y + half_height, walker.position.z};
            return middle.distance_to_sqr(sphere.P) < _sqr(sphere.R + half_height + walker_radius);
        });
        if (!visited && !m_on_objects)
            return;
        for (Fragment& fragment : fragments)
        {
            if (fragment.support.gone() || (visited && walked_into(fragment.body, walkers)))
                wake(fragment);
        }
    }

    void owe(float time) { m_owed = _min(m_owed + time, longest_frame); }

    // Moves for the time it is owed; how many bodies have looked about.
    u32 move(std::span<const Walker> walkers, float lowest)
    {
        const u32 steps = u32(iCeil(m_owed / longest_step));
        if (!steps)
            return 0;
        u32 looked = 0;
        rests = true;
        m_on_objects = false;
        for (Fragment& fragment : fragments)
        {
            Body& body = fragment.body;
            if (body.resting && (fragment.support.gone() || walked_into(body, walkers)))
                body.wake();
            if (!body.resting)
            {
                Around around = look_about(fragment, m_owed);
                ++looked;
                for (u32 i = 0; i < steps && !body.resting; ++i)
                    step(fragment, around, walkers, m_owed / float(steps));
                fragment.support = {};
                for (u32 i = 0; i < around.count; ++i)
                {
                    if (IGameObject* object = around.surfaces[i].object)
                    {
                        fragment.support = {object, around.surfaces[i].point};
                        break;
                    }
                }
                // Nothing is under it at all.
                if (body.place.c.y < lowest)
                    body.resting = true;
            }
            rests &= body.resting;
            m_on_objects |= bool(fragment.support);
        }
        m_owed = 0.f;
        place_bones();
        return looked;
    }
};
xr_vector<xr_unique_ptr<Pieces>> pieces;
u32 bodies; // of those that are counted
u32 first_to_move;

// What a part of a broken thing is, by its model.
struct Part
{
    Assets::Ticket coming;
    bool known{};
    bool is_debris{};
};
xr_map<shared_str, Part> parts;

void leave_count(Pieces& piece)
{
    if (std::exchange(piece.counted, false))
        bodies -= u32(piece.fragments.size());
}

void make_room()
{
    while (bodies > u32(_max(ps_debris_max, 0)))
    {
        const u32 chosen = loose::to_give_up(u32(pieces.size()), [](u32 i) -> std::optional<loose::Lying> {
            const Pieces& piece = *pieces[i];
            if (!piece.counted)
                return {};
            return loose::Lying{piece.rests, piece.spatial.sphere.P.distance_to_sqr(Device.vCameraPosition), piece.born};
        });
        pieces[chosen]->fade();
        leave_count(*pieces[chosen]);
    }
}
} // namespace

void announce_part(const shared_str& model)
{
    const auto [it, fresh] = parts.try_emplace(model);
    if (!fresh)
        return;
    if (model_there(model, "$game_meshes$"))
        it->second.coming =
            GEnv.Render->model_Announce(model.c_str(), {.priority = Assets::Priority::Prefetch, .of_level = true});
    else
        it->second.known = true;
}

bool takes_part(const shared_str& model)
{
    const auto it = parts.find(model);
    if (it == parts.end() || Assets::lane().pending(it->second.coming))
        return false;
    Part& part = it->second;
    if (!std::exchange(part.known, true))
    {
        IRenderVisual* visual = GEnv.Render->model_Create(model.c_str());
        if (IKinematics* bones = PKinematics(visual); bones && bones->LL_BoneCount() == 1 && !bones->LL_UserData())
        {
            const CBoneData& bone = bones->LL_GetData(0);
            part.is_debris = bone.shape.type != SBoneShape::stNone && bone.mass > 0.f && bone.mass <= heaviest_part;
        }
        // It waits in the renderer's pool for the first who takes it.
        GEnv.Render->model_Delete(visual);
    }
    return part.is_debris;
}

void fall_apart(const Broken& broken, const Motion& motion)
{
    if (ps_debris_max <= 0)
        return;
    Pieces& made = *pieces.emplace_back(xr_make_unique<Pieces>(broken));
    if (made.fragments.empty())
    {
        pieces.pop_back();
        return;
    }
    for (Fragment& fragment : made.fragments)
        motion(fragment.body, fragment.bone, u32(made.fragments.size()));
    bodies += u32(made.fragments.size());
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
            piece->wake(fragment);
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
                piece->wake(fragment);
        }
    }
}

void update()
{
    if (pieces.empty() || !g_pGameLevel)
        return;
    const std::span<const Walker> walkers = walkers_near();
    const float lowest = Level().ObjectSpace.GetBoundingVolume().vMin.y - 5.f;
    const u32 count = u32(pieces.size());
    const u32 first = first_to_move < count ? first_to_move : 0;
    u32 looks = 0;
    for (u32 i = 0; i < count; ++i)
    {
        const u32 place = (first + i) % count;
        Pieces& piece = *pieces[place];
        if (piece.rests)
            piece.disturb(walkers);
        if (!piece.rests)
        {
            piece.owe(Device.fTimeDelta);
            if (looks < looks_a_frame)
            {
                looks += piece.move(walkers, lowest);
                first_to_move = place + 1;
            }
        }
        piece.fade_step();
        if (piece.fading())
            leave_count(piece);
    }
    make_room();
    std::erase_if(pieces, [](const auto& piece) { return piece->gone(); });
}

void forget()
{
    pieces.clear();
    bodies = first_to_move = 0;
}

void level_unload()
{
    forget();
    parts.clear();
}
} // namespace debris
