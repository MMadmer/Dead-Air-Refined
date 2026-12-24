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

namespace Solver
{
namespace
{
// The library keeps a character this far off everything; the forms are smaller by it, so that they stand where they are
// drawn.
constexpr float skin = 0.01f;
constexpr float steepest_step = 0.70710678f; // the cosine of what may lie on top of a step
constexpr float least_step_ahead = 0.02f; // over an edge, however slow the walk is
constexpr float step_look_ahead = 0.15f; // for a floor behind the edge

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
    xr_vector<Touch> touches;

    Inside(World::Inside& in, BodyId id, const JPH::Shape* shape);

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

    bool climb(const Way& way, JPH::Vec3Arg from);
    bool stands() const;
    void tell(JPH::Vec3Arg velocity);
    void tell_passed(JPH::Vec3Arg velocity);
    Touch touch_of(const JPH::Body& other, const JPH::SubShapeID& part, JPH::Vec3Arg point, JPH::Vec3Arg normal,
        float depth, JPH::Vec3Arg velocity) const;
};

Walker::Inside::Inside(World::Inside& in, BodyId id, const JPH::Shape* shape)
    : world(in), body(in.body(id)), record(*record_of(body)), settings(walker_settings(shape)),
      character(&settings, body.GetPosition(), body.GetRotation(), 0, &in.system)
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

// Over an edge that stood in the way: up, on by what is left of the way, and down onto what is there.
bool Walker::Inside::climb(const Way& way, JPH::Vec3Arg from)
{
    const JPH::Vec3 up = character.GetUp();
    const auto flat = [up](JPH::Vec3Arg v) { return v - v.Dot(up) * up; };
    const JPH::Vec3 whole = flat(to_jolt(way.wish)) * fixed_step;
    const float length = whole.Length();
    if (length < 1.0e-4f)
        return false;
    const JPH::Vec3 ahead = whole / length;
    const float left = length - (character.GetPosition() - from).Dot(ahead);
    if (left < 1.0e-4f)
        return false;
    character.SetMaxSlopeAngle(JPH::ACos(steepest_step));
    const bool climbed = ask(true, [&](const auto& tree, const auto& layers, const auto& others, const auto& ground) {
        character.RefreshContacts(tree, layers, others, ground, world.scratch);
        return character.WalkStairs(fixed_step, way.step * up, std::max(left, least_step_ahead) * ahead,
            step_look_ahead * ahead, JPH::Vec3::sZero(), tree, layers, others, ground, world.scratch);
    });
    character.SetMaxSlopeAngle(0.f);
    return climbed;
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
    JPH::CollideShapeSettings settings;
    settings.mBackFaceMode = JPH::EBackFaceMode::CollideWithBackFaces; // a surface of water is seen from above
    world.system.GetNarrowPhaseQueryNoLock().CollideShape(character.GetShape(), JPH::Vec3::sOne(),
        character.GetCenterOfMassTransform(), settings, JPH::RVec3::sZero(), told,
        JPH::SpecifiedBroadPhaseLayerFilter(level_tree), JPH::SpecifiedObjectLayerFilter(level_layer), {},
        GroundFilter(record.rules, character.GetPosition(), false));
}

Walker::Walker(World& world, BodyId body, std::span<const Part> parts)
    : m_inside(std::make_unique<Inside>(*world.m_inside, body, skinned_shape(parts)))
{
}

Walker::~Walker() = default;

void Walker::reshape(std::span<const Part> parts)
{
    Inside& in = *m_inside;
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
    in.ask(true, [&](const auto& tree, const auto& layers, const auto& others, const auto& ground) {
        in.character.RefreshContacts(tree, layers, others, ground, in.world.scratch);
    });
    in.tell(JPH::Vec3::sZero());
}

std::span<const Touch> Walker::touches() const { return m_inside->touches; }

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
