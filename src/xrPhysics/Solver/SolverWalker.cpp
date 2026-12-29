// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "SolverWalker.h"

#include "SolverInside.h"
#include "SolverShape.h"

#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/ShapeCast.h>

#include <optional>

namespace Solver
{
namespace
{
// The library keeps a character this far off everything; the forms are smaller by it, so that they stand where they are
// drawn.
constexpr float skin = 0.01f;
constexpr float steepest_step = 0.70710678f; // the cosine of what may lie on top of a step
constexpr float least_step_ahead = 0.02f; // over an edge, however slow the walk is
constexpr float least_share_ahead = 0.05f; // of the way over an edge: less is sliding along it
constexpr float step_look_ahead = 0.15f; // for a floor behind the edge
constexpr float least_rise = 1.0e-4f;
constexpr float least_into = 1.0e-3f; // what a way enters less than that does not stop it
constexpr float rise_by = 0.1f; // while it looks for a way over something

JPH::ShapeRefC skinned_shape(std::span<const Part> parts)
{
    xr_vector<Part> smaller(parts.begin(), parts.end());
    for (Part& part : smaller)
    {
        if (Fsphere* const ball = std::get_if<Fsphere>(&part.form))
            ball->R -= skin;
        else if (Fcylinder* const can = std::get_if<Fcylinder>(&part.form))
        {
            can->m_radius -= skin;
            can->m_height -= 2.f * skin;
        }
        else
            std::get<Fobb>(part.form).m_halfsize.sub(skin);
    }
    return shape_of(smaller, {});
}

// What the walker stands on has taken its own step already: it carries by the will of the owner, not by the contact.
class Standing final : public JPH::CharacterContactListener
{
public:
    void OnAdjustBodyVelocity(
        const JPH::CharacterVirtual*, const JPH::Body&, JPH::Vec3& velocity, JPH::Vec3& turning) override
    {
        velocity = turning = JPH::Vec3::sZero();
    }
};

JPH::CharacterVirtualSettings walker_settings(const JPH::Shape* shape)
{
    JPH::CharacterVirtualSettings settings;
    settings.mShape = shape;
    settings.mMaxSlopeAngle = 0.f; // no slope is too steep to slide on: the owner knows what it walks on
    settings.mCharacterPadding = skin;
    settings.mShapeOffset = JPH::Vec3(0.f, -skin, 0.f); // the library lifts the form by the margin
    settings.mBackFaceMode = JPH::EBackFaceMode::IgnoreBackFaces;
    settings.mEnhancedInternalEdgeRemoval = true;
    settings.mMaxStrength = 0.f;
    return settings;
}
} // namespace

struct Walker::Inside
{
    World::Inside& world;
    const JPH::Body& body;
    const Record& record;
    Standing standing;
    JPH::CharacterVirtualSettings settings;
    JPH::CharacterVirtual character;
    JPH::ShapeRefC sole; // the foot alone
    xr_vector<Touch> touches;

    Inside(World::Inside& in, BodyId id, std::span<const Part> parts);

    // Those that never give way, or all but the characters.
    auto bodies(bool free_too) const;
    JPH::ObjectLayer layer() const
    {
        const JPH::ObjectLayer own = body.GetObjectLayer();
        return layer_of(classes_of(own) & ~cbNCStatic, group_of(own));
    }
    // The filters every question of the library takes, in its order.
    template <typename Ask>
    auto ask(bool free_too, Ask&& question) const;

    struct Stop
    {
        float share; // of the way
        float level; // how much what stops it looks up
        bool free; // it may be moved
    };
    std::optional<Stop> stop_on(JPH::Vec3Arg at, JPH::Vec3Arg way, const JPH::Shape* form = nullptr) const;
    JPH::Vec3 slide(JPH::Vec3Arg from, JPH::Vec3Arg way);
    void look(bool free_too);
    std::optional<JPH::Vec3> over_edge(JPH::Vec3Arg foot, JPH::Vec3Arg rise, JPH::Vec3Arg ahead, float left);
    std::optional<JPH::Vec3> onto(JPH::Vec3Arg foot, JPH::Vec3Arg up, JPH::Vec3Arg ahead, float left);
    std::optional<JPH::Vec3> rise_of_sole(JPH::Vec3Arg foot, JPH::Vec3Arg up, JPH::Vec3Arg ahead) const;
    bool climb(const Way& way, JPH::Vec3Arg from);
    bool stands() const;
    void tell(JPH::Vec3Arg velocity);
    void tell_passed(JPH::Vec3Arg velocity);
    Touch touch_of(const JPH::Body& other, const JPH::SubShapeID& part, JPH::Vec3Arg point, JPH::Vec3Arg normal,
        float depth, JPH::Vec3Arg velocity) const;
};

Walker::Inside::Inside(World::Inside& in, BodyId id, std::span<const Part> parts)
    : world(in), body(in.body(id)), record(*record_of(body)), settings(walker_settings(skinned_shape(parts))),
      character(&settings, body.GetPosition(), body.GetRotation(), 0, &in.system), sole(skinned_shape(parts.first(1)))
{
    character.SetListener(&standing);
    character.SetUp(body.GetRotation().RotateAxisY());
    touches.reserve(32);
}

auto Walker::Inside::bodies(bool free_too) const
{
    return MeetsByRules(record.rules, &body, [free_too](const JPH::Body& other, const SPHContactRules& rules) {
        return !rules.ghost &&
            (!other.IsDynamic() || (free_too && !(classes_of(other.GetObjectLayer()) & cbClassCharacter)));
    });
}

template <typename Ask>
auto Walker::Inside::ask(bool free_too, Ask&& question) const
{
    const JPH::ObjectLayer own = layer();
    return question(world.system.GetDefaultBroadPhaseLayerFilter(own), world.system.GetDefaultLayerFilter(own),
        bodies(free_too), GroundFilter(record.rules, character.GetPosition(), true));
}

// What stops the walker first on a way from `at`; what it leaves or goes along does not. `form` is another it may take.
std::optional<Walker::Inside::Stop> Walker::Inside::stop_on(
    JPH::Vec3Arg at, JPH::Vec3Arg way, const JPH::Shape* form) const
{
    class First final : public JPH::CastShapeCollector
    {
    public:
        First(const World::Inside& in, JPH::Vec3Arg goes, JPH::Vec3Arg up) : m_world(in), m_goes(goes), m_up(up) {}
        void AddHit(const JPH::ShapeCastResult& hit) override
        {
            const JPH::Vec3 normal = -hit.mPenetrationAxis.NormalizedOr(JPH::Vec3::sZero());
            if (hit.mFraction >= GetEarlyOutFraction() || normal.Dot(m_goes) - hit.mPenetrationDepth > -least_into)
                return;
            UpdateEarlyOutFraction(hit.mFraction);
            const JPH::Body* const met = m_world.system.GetBodyLockInterfaceNoLock().TryGetBody(hit.mBodyID2);
            stop = Stop{hit.mFraction, normal.Dot(m_up), met && met->IsDynamic()};
        }
        std::optional<Stop> stop;

    private:
        const World::Inside& m_world;
        JPH::Vec3 m_goes, m_up;
    } first(world, way, character.GetUp());
    first.UpdateEarlyOutFraction(1.f + FLT_EPSILON);

    JPH::ShapeCastSettings cast_settings;
    cast_settings.mExtraConvexRadius = skin;
    cast_settings.mUseShrunkenShapeAndConvexRadius = true;
    JPH::RMat44 from = character.GetCenterOfMassTransform();
    const JPH::Vec3 middle = form ? form->GetCenterOfMass() - character.GetShape()->GetCenterOfMass() : JPH::Vec3::sZero();
    from.SetTranslation(from * middle + (at - character.GetPosition()));
    const JPH::RShapeCast cast(form ? form : character.GetShape(), JPH::Vec3::sOne(), from, way);
    ask(true, [&](const auto& tree, const auto& layers, const auto& others, const auto& ground) {
        world.system.GetNarrowPhaseQueryNoLock().CastShape(
            cast, cast_settings, from.GetTranslation(), first, tree, layers, others, ground);
    });
    return first.stop;
}

// Where it gets to from a place in a step, sliding along what stands in the way.
JPH::Vec3 Walker::Inside::slide(JPH::Vec3Arg from, JPH::Vec3Arg way)
{
    character.SetPosition(from);
    character.SetLinearVelocity(way / fixed_step);
    ask(true, [&](const auto& tree, const auto& layers, const auto& others, const auto& ground) {
        character.Update(fixed_step, JPH::Vec3::sZero(), tree, layers, others, ground, world.scratch);
    });
    return character.GetPosition();
}

void Walker::Inside::look(bool free_too)
{
    ask(free_too, [&](const auto& tree, const auto& layers, const auto& others, const auto& ground) {
        character.RefreshContacts(tree, layers, others, ground, world.scratch);
    });
}

// Over an edge that stood in the way: up, on by what is left of the way, and down onto what is there.
std::optional<JPH::Vec3> Walker::Inside::over_edge(JPH::Vec3Arg foot, JPH::Vec3Arg rise, JPH::Vec3Arg ahead, float left)
{
    const std::optional<Stop> ceiling = stop_on(foot, rise);
    const JPH::Vec3 up = ceiling ? ceiling->share * rise : rise;
    if (const std::optional<JPH::Vec3> stands = onto(foot, up, ahead, left))
        return stands;
    // Something may hang over the edge, as a lintel does over a threshold: it rises no higher than its foot has to.
    const std::optional<JPH::Vec3> low = rise_of_sole(foot, up, ahead);
    return low ? onto(foot, *low, ahead, left) : std::nullopt;
}

std::optional<JPH::Vec3> Walker::Inside::rise_of_sole(JPH::Vec3Arg foot, JPH::Vec3Arg up, JPH::Vec3Arg ahead) const
{
    const JPH::Vec3 above = foot + up, on = step_look_ahead * ahead;
    if (stop_on(above, on, sole))
        return std::nullopt;
    const std::optional<Stop> floor = stop_on(above + on, -up, sole);
    return floor ? std::optional((1.f - floor->share) * up) : std::nullopt;
}

std::optional<JPH::Vec3> Walker::Inside::onto(JPH::Vec3Arg foot, JPH::Vec3Arg up, JPH::Vec3Arg ahead, float left)
{
    const JPH::Vec3 above = foot + up;
    const float way = std::max(left, least_step_ahead);
    const JPH::Vec3 edge = slide(above, way * ahead);
    const float gone = (edge - above).Dot(ahead);
    if (gone < least_share_ahead * way)
        return std::nullopt;
    const std::optional<Stop> floor = stop_on(edge, -up);
    if (!floor)
        return std::nullopt;
    if (floor->level < steepest_step)
    {
        // The edge itself is as steep as the foot is round: what lies behind it counts.
        const JPH::Vec3 behind = slide(above, step_look_ahead * ahead);
        if ((behind - above).Dot(ahead) < gone + least_into)
            return std::nullopt;
        if (const std::optional<Stop> further = stop_on(behind, -up); !further || further->level < steepest_step)
            return std::nullopt;
    }
    const JPH::Vec3 stands = edge - floor->share * up;
    return (stands - foot).Dot(character.GetUp()) > least_rise ? std::optional(stands) : std::nullopt;
}

bool Walker::Inside::climb(const Way& way, JPH::Vec3Arg from)
{
    const JPH::Vec3 up = character.GetUp(), foot = character.GetPosition();
    const auto flat = [up](JPH::Vec3Arg v) { return v - v.Dot(up) * up; };
    const JPH::Vec3 whole = flat(to_jolt(way.wish)) * fixed_step;
    const float length = whole.Length();
    if (length < 1.0e-4f)
        return false;
    const JPH::Vec3 ahead = whole / length;
    const float left = length - (foot - from).Dot(ahead);
    if (left < 1.0e-4f)
        return false;
    const std::optional<Stop> obstacle = stop_on(foot, std::max(left, least_step_ahead) * ahead);
    if (!obstacle || obstacle->level >= steepest_step)
        return false;
    const std::optional<JPH::Vec3> over =
        over_edge(foot, (obstacle->free ? std::min(way.step, way.free_step) : way.step) * up, ahead, left);
    character.SetPosition(over.value_or(foot));
    look(false);
    return over.has_value();
}

// On something under it, not beside something alone.
bool Walker::Inside::stands() const
{
    return std::ranges::any_of(character.GetActiveContacts(), [this](const JPH::CharacterContact& contact) {
        return contact.mHadCollision && !contact.mWasDiscarded &&
            contact.mContactNormal.Dot(character.GetUp()) > steepest_step;
    });
}

Touch Walker::Inside::touch_of(const JPH::Body& other, const JPH::SubShapeID& part, JPH::Vec3Arg point,
    JPH::Vec3Arg normal, float depth, JPH::Vec3Arg velocity) const
{
    const auto side_of = [&](const JPH::Body& of, JPH::Vec3Arg goes, JPH::Vec3Arg out) {
        Touch::Side side;
        const float mass = mass_of(of), speed = goes.Dot(out);
        side.body = BodyId(of.GetID().GetIndexAndSequenceNumber());
        side.middle = to_engine(of.GetCenterOfMassPosition());
        side.energy = 0.5f * mass * _sqr(std::min(0.f, speed));
        side.comes = -speed;
        side.impact = _abs(speed) * _sqrt(mass);
        return side;
    };
    Touch touch;
    touch.first = side_of(body, velocity, normal);
    touch.point = to_engine(point);
    touch.normal = to_engine(normal);
    touch.depth = std::max(0.f, depth);
    touch.energy = touch.first.energy;
    const JPH::uint64 data = other.GetShape()->GetSubShapeUserData(part);
    if (record_of(other))
    {
        touch.second = side_of(other, other.GetPointVelocity(point), -normal);
        touch.second.bone = part_bone(data);
        touch.second.material = part_material(data);
    }
    else
    {
        touch.triangle = LevelShape::triangle_of(part);
        touch.second.material = ph_contact_material(part_material(data), &touch.point.x, touch.depth);
    }
    return touch;
}

void Walker::Inside::tell(JPH::Vec3Arg velocity)
{
    touches.clear();
    for (const JPH::CharacterContact& contact : character.GetActiveContacts())
    {
        if (!contact.mHadCollision || contact.mWasDiscarded)
            continue;
        const JPH::Body* const other = world.system.GetBodyLockInterfaceNoLock().TryGetBody(contact.mBodyB);
        if (!other)
            continue;
        touches.push_back(touch_of(*other, contact.mSubShapeIDB, contact.mPosition, contact.mContactNormal,
            -contact.mDistance, velocity));
        touches.back().held = true;
    }
    tell_passed(velocity);
}

// Water and bushes hold nobody and are met all the same.
void Walker::Inside::tell_passed(JPH::Vec3Arg velocity)
{
    class Told final : public JPH::CollideShapeCollector
    {
    public:
        Told(Inside& of, const JPH::Body& ground, JPH::Vec3Arg goes) : m_of(of), m_ground(ground), m_goes(goes) {}
        void AddHit(const JPH::CollideShapeResult& hit) override
        {
            m_of.touches.push_back(m_of.touch_of(m_ground, hit.mSubShapeID2, hit.mContactPointOn2,
                -hit.mPenetrationAxis.NormalizedOr(JPH::Vec3::sAxisY()), hit.mPenetrationDepth, m_goes));
            m_of.touches.back().held = false;
        }

    private:
        Inside& m_of;
        const JPH::Body& m_ground;
        JPH::Vec3 m_goes;
    } told(*this, *world.system.GetBodyLockInterfaceNoLock().TryGetBody(world.level_body), velocity);
    JPH::CollideShapeSettings from_both_sides;
    from_both_sides.mBackFaceMode = JPH::EBackFaceMode::CollideWithBackFaces; // a surface of water is seen from above
    world.system.GetNarrowPhaseQueryNoLock().CollideShape(character.GetShape(), JPH::Vec3::sOne(),
        character.GetCenterOfMassTransform(), from_both_sides, JPH::RVec3::sZero(), told,
        JPH::SpecifiedBroadPhaseLayerFilter(level_tree), JPH::SpecifiedObjectLayerFilter(level_layer), {},
        GroundFilter(record.rules, character.GetPosition(), false));
}

Walker::Walker(World& world, BodyId body, std::span<const Part> parts)
    : m_inside(std::make_unique<Inside>(*world.m_inside, body, parts))
{
}

Walker::~Walker() = default;

void Walker::reshape(std::span<const Part> parts)
{
    Inside& in = *m_inside;
    in.sole = skinned_shape(parts.first(1));
    in.ask(false, [&](const auto& tree, const auto& layers, const auto& others, const auto& ground) {
        return in.character.SetShape(skinned_shape(parts), FLT_MAX, tree, layers, others, ground, in.world.scratch);
    });
}

void Walker::stand(const Fvector& at, const Fvector& up)
{
    Inside& in = *m_inside;
    const JPH::Vec3 axis = to_jolt(up);
    in.character.SetUp(axis);
    in.character.SetRotation(JPH::Quat::sFromTo(JPH::Vec3::sAxisY(), axis));
    in.character.SetPosition(to_jolt(at));
}

Fvector Walker::place() const { return to_engine(m_inside->character.GetPosition()); }

bool Walker::walk(const Way& way)
{
    Inside& in = *m_inside;
    const JPH::Vec3 from = in.character.GetPosition();
    in.character.SetLinearVelocity(to_jolt(way.by) / fixed_step);
    in.ask(false, [&](const auto& tree, const auto& layers, const auto& others, const auto& ground) {
        in.character.Update(fixed_step, JPH::Vec3::sZero(), tree, layers, others, ground, in.world.scratch);
        if (way.reach > 0.f && !in.stands())
            in.character.StickToFloor(-way.reach * in.character.GetUp(), tree, layers, others, ground, in.world.scratch);
    });
    const bool climbed = way.step > 0.f && in.climb(way, from);
    in.tell(to_jolt(way.velocity));
    return climbed;
}

void Walker::look()
{
    Inside& in = *m_inside;
    in.character.SetLinearVelocity(JPH::Vec3::sZero());
    in.look(true);
    in.tell(JPH::Vec3::sZero());
}

std::span<const Touch> Walker::touches() const { return m_inside->touches; }

auto Walker::over(const Fvector& from, const Fvector& ahead, float least, float highest, float drop,
    std::span<const Part> parts) const -> std::optional<Over>
{
    const Inside& in = *m_inside;
    const JPH::ShapeRefC other = parts.empty() ? nullptr : skinned_shape(parts);
    const JPH::Vec3 foot = to_jolt(from), up = in.character.GetUp(), way = to_jolt(ahead);
    const float reach = way.Length();
    const std::optional<Inside::Stop> ceiling = in.stop_on(foot, highest * up, other);
    const float room = ceiling ? ceiling->share * highest : highest;
    for (float rise = 0.f; rise <= room; rise += rise_by)
    {
        const JPH::Vec3 above = foot + rise * up;
        const std::optional<Inside::Stop> wall = in.stop_on(above, way, other);
        const float share = wall ? wall->share : 1.f;
        if (share * reach < least)
            continue;
        const std::optional<Inside::Stop> floor = in.stop_on(above + share * way, -(rise + drop) * up, other);
        if (floor && floor->level >= steepest_step)
            return Over{rise, share * reach};
    }
    return std::nullopt;
}

bool Walker::feel(const Fvector& from, const Fvector& way, float radius, Touch& met) const
{
    const Inside& in = *m_inside;
    JPH::SphereShape ball(radius);
    ball.SetEmbedded();
    JPH::ShapeCastSettings settings;
    settings.mReturnDeepestPoint = true;
    const JPH::Vec3 at = to_jolt(from);
    const JPH::RShapeCast cast(&ball, JPH::Vec3::sOne(), JPH::RMat44::sTranslation(at), to_jolt(way));
    JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector> nearest;
    in.ask(false, [&](const auto& tree, const auto& layers, const auto& others, const auto& ground) {
        in.world.system.GetNarrowPhaseQueryNoLock().CastShape(cast, settings, at, nearest, tree, layers, others, ground);
    });
    if (!nearest.HadHit())
        return false;
    const JPH::ShapeCastResult& hit = nearest.mHit;
    const JPH::Body* const other = in.world.system.GetBodyLockInterfaceNoLock().TryGetBody(hit.mBodyID2);
    if (!other)
        return false;
    met = in.touch_of(*other, hit.mSubShapeID2, at + hit.mContactPointOn2,
        -hit.mPenetrationAxis.NormalizedOr(JPH::Vec3::sAxisY()), hit.mPenetrationDepth, to_jolt(way));
    met.held = true;
    return true;
}
} // namespace Solver
