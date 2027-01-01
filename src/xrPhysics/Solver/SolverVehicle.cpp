// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "SolverVehicle.h"

#include "SolverInside.h"
#include "SolverShape.h"

#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/Shape/CylinderShape.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Vehicle/VehicleCollisionTester.h>
#include <Jolt/Physics/Vehicle/VehicleConstraint.h>

namespace Solver
{
namespace
{
// configs\engine\wheels.ltx
struct Wheels
{
    float shortest_spring, steepest, rounded, droops, rolls;

    void Read(const Tuning::Section& in)
    {
        in(shortest_spring, "shortest_spring", 0.001f);
        in(steepest, "steepest", 0.f, 1.f);
        in(rounded, "rounded", 0.f, 1.f);
        in(droops, "droops", 0.f);
        in(rolls, "rolls", 0.f);
    }
};
const Tuning::Table<Wheels> g_wheels{"engine_wheels"};

// How heavy two bodies are for a push between them along a way: kg.
float mass_between(const JPH::Body& one, JPH::Vec3Arg arm_one, const JPH::Body& other, JPH::Vec3Arg arm_other, JPH::Vec3Arg way)
{
    const auto given = [way](const JPH::Body& body, JPH::Vec3Arg arm) {
        if (!body.IsDynamic())
            return 0.f;
        const JPH::Vec3 turn = arm.Cross(way);
        return body.GetMotionProperties()->GetInverseMass() + turn.Dot(body.GetInverseInertia().Multiply3x3(turn));
    };
    const float inverse = given(one, arm_one) + given(other, arm_other);
    return inverse > 0.f ? 1.f / inverse : 0.f;
}

// A wheel and its hold on the ground: both along the way it rolls and across it a push, and the two together are no more
// than the friction gives.
class Tyre final : public JPH::Wheel
{
public:
    explicit Tyre(const JPH::WheelSettings& settings) : Wheel(settings) {}

    WheelWork work;
    float grip{};
    u16 material{};
    bool off{}; // it is no longer there

    // Of the ground in this step.
    u16 ground{};
    float held{}; // kg along the way
    float loose{}; // m/s along the way without what this wheel gives
    float most{}; // N s along the way
    float slipped{}; // m/s of the rim over the ground

    const JPH::Body* stands_on() const { return mContactBody; }
    float radius() const { return mSettings->mRadius; }
    float raised() const { return mContactBody ? mSettings->mSuspensionMaxLength - mSuspensionLength : 0.f; }

    void steer(float step)
    {
        const float turn = work.steer_rate * step;
        mSteerAngle += std::clamp(work.steer - mSteerAngle, -turn, turn);
    }

    // `sharing`: how many wheels that turn together stand on the ground.
    void meet(const JPH::Body& body, float sharing)
    {
        const JPH::uint64 data = mContactBody->GetShape()->GetSubShapeUserData(mContactSubShapeID);
        const Record* const record = record_of(*mContactBody);
        ground = part_material(data);
        if (!record)
        {
            const Fvector at = to_engine(mContactPosition);
            ground = ph_contact_material(ground, &at.x, 0.f);
        }
        const SGameMtl *const own = known_material(material), *const other = known_material(ground);
        m_friction = own && other ? own->fPHFriction * other->fPHFriction * grip * (record ? record->rules.grip : 1.f) : 0.f;

        m_arm = mContactPosition - body.GetCenterOfMassPosition();
        m_ground_arm = mContactPosition - mContactBody->GetCenterOfMassPosition();
        held = mass_between(body, m_arm, *mContactBody, m_ground_arm, mContactLongitudinal) / sharing;
        m_held_across = mass_between(body, m_arm, *mContactBody, m_ground_arm, mContactLateral);
    }

    JPH::Vec3 over_ground(const JPH::Body& body) const
    {
        return body.GetPointVelocityCOM(m_arm) - mContactBody->GetPointVelocityCOM(m_ground_arm);
    }
    void end_step(const JPH::Body& body)
    {
        SetRotationAngle(std::fmod(GetRotationAngle() + GetAngularVelocity() * fixed_step, PI_MUL_2));
        if (!mContactBody)
            return;
        const JPH::Vec3 over = over_ground(body);
        slipped = _sqrt(
            _sqr(GetAngularVelocity() * radius() - over.Dot(mContactLongitudinal)) + _sqr(over.Dot(mContactLateral)));
    }

    // What slides is held back against its way, however the push is shared between along and across.
    void look(const JPH::Body& body, float rim)
    {
        const JPH::Vec3 over = over_ground(body);
        loose = over.Dot(mContactLongitudinal) - GetLongitudinalLambda() / held;
        const float along = held * (rim - loose);
        const float across = GetLateralLambda() - m_held_across * over.Dot(mContactLateral);
        const float whole = _sqrt(_sqr(along) + _sqr(across));
        m_whole = m_friction * GetSuspensionLambda();
        most = whole > m_whole ? m_whole * _abs(along) / whole : m_whole;
    }
    bool push(const JPH::VehicleConstraint& vehicle, float rim)
    {
        const float along = std::clamp(held * (rim - loose), -most, most);
        const float across = _sqrt(std::max(0.f, _sqr(m_whole) - _sqr(along)));
        const bool rolled = SolveLongitudinalConstraintPart(vehicle, along, along);
        return SolveLateralConstraintPart(vehicle, -across, across) || rolled;
    }

private:
    float m_friction{}, m_held_across{};
    float m_whole{}; // N s the friction gives
    JPH::Vec3 m_arm{JPH::Vec3::sZero()}, m_ground_arm{JPH::Vec3::sZero()}; // from the centers of mass to the ground
};

// What turns together: a wheel, or the wheels of a track with the belt over them. Everything is told of the rim: m/s,
// kg, N s of a step.
struct Rim
{
    xr_vector<Tyre*> tyres;
    float mass{}; // that turns
    float speed{};
    float before{}; // the speed the step began with
    float aim{}, pull{}; // of the engine
    float hold{}; // of the brakes

    void begin_step(float step)
    {
        before = speed;
        aim = pull = hold = 0.f;
        for (const Tyre* const tyre : tyres)
        {
            const float push = tyre->work.drive.most / tyre->radius() * step;
            aim += push * tyre->work.drive.speed * tyre->radius();
            pull += push;
            hold += tyre->work.brake / tyre->radius() * step;
        }
        if (pull > 0.f)
            aim /= pull;
    }

    // The speed at which the ground takes what is given to the rim, `push` of the engine and the brakes among it. What
    // the ground takes grows with the speed by straight pieces, so Newton's way ends; a piece it passes over is halved.
    float settled(float push) const
    {
        constexpr u32 most_turns = 16;
        float low = -std::numeric_limits<float>::max(), high = std::numeric_limits<float>::max(), found = speed;
        for (u32 turn = 0; turn < most_turns; ++turn)
        {
            float whole = mass, given = mass * before + push;
            for (const Tyre* const tyre : tyres)
            {
                if (!tyre->stands_on())
                    continue;
                const float wish = tyre->held * (found - tyre->loose);
                if (_abs(wish) <= tyre->most)
                {
                    whole += tyre->held;
                    given += tyre->held * tyre->loose;
                }
                else
                    given -= wish > 0.f ? tyre->most : -tyre->most;
            }
            const float next = given / whole;
            if (fsimilar(next, found, 1.0e-5f))
                return next;
            (next > found ? low : high) = found;
            found = next > low && next < high ? next : 0.5f * (low + high);
        }
        return found;
    }

    // The engine pushes the rim towards `aim` and the brakes towards nothing: either gives all it has on one side of its
    // aim and as much back on the other, and at the aim as much as keeps the rim there.
    void turn()
    {
        const float first = std::min(aim, 0.f), second = std::max(aim, 0.f);
        const float all = pull + hold;
        speed = settled(all);
        if (all <= 0.f || speed < first)
            return;
        speed = settled(aim > 0.f ? pull - hold : hold - pull);
        if (speed <= first)
            speed = first;
        else if (speed >= second)
            speed = std::max(second, settled(-all));
    }
};

// Everything between the engine and the ground, inside of a step.
class Drive final : public JPH::VehicleController
{
public:
    explicit Drive(JPH::VehicleConstraint& vehicle) : VehicleController(vehicle) {}

    xr_vector<Rim> rims;

    bool turns() const
    {
        const float still = g_wheels->rolls;
        return std::ranges::any_of(
            rims, [still](const Rim& rim) { return _abs(rim.speed) > still || (rim.pull > 0.f && rim.aim != 0.f); });
    }

    JPH::Ref<JPH::VehicleControllerSettings> GetSettings() const override { return nullptr; }

private:
    const JPH::Body& body() const { return *mConstraint.GetVehicleBody(); }

    JPH::Wheel* ConstructWheel(const JPH::WheelSettings& settings) const override { return new Tyre(settings); }
    bool AllowSleep() const override { return true; } // the world asks `turns`

    void PreCollide(float step, JPH::PhysicsSystem&) override
    {
        const bool goes = body().IsDynamic();
        mConstraint.SetEnabled(goes);
        if (!body().IsActive())
            return;
        for (Rim& rim : rims)
            for (Tyre* const tyre : rim.tyres)
            {
                tyre->steer(step);
                if (goes)
                    continue;
                rim.speed = 0.f;
                tyre->SetAngularVelocity(0.f);
            }
    }

    void PostCollide(float step, JPH::PhysicsSystem&) override
    {
        if (!mConstraint.IsActive())
            return;
        for (Rim& rim : rims)
        {
            const auto stand = std::ranges::count_if(rim.tyres, [](const Tyre* tyre) { return tyre->HasContact(); });
            for (Tyre* const tyre : rim.tyres)
                if (tyre->HasContact())
                    tyre->meet(body(), float(stand));
            rim.begin_step(step);
        }
    }

    bool SolveLongitudinalAndLateralConstraints(float) override
    {
        bool pushed = false;
        for (Rim& rim : rims)
        {
            for (Tyre* const tyre : rim.tyres)
                if (tyre->HasContact())
                    tyre->look(body(), rim.speed);
            rim.turn();
            for (Tyre* const tyre : rim.tyres)
            {
                tyre->SetAngularVelocity(rim.speed / tyre->radius());
                if (tyre->HasContact() && tyre->push(mConstraint, rim.speed))
                    pushed = true;
            }
        }
        return pushed;
    }

    // Nothing writes the world of the solver down.
    void SaveState(JPH::StateRecorder&) const override {}
    void RestoreState(JPH::StateRecorder&) override {}
#ifdef JPH_DEBUG_RENDERER
    void Draw(JPH::DebugRenderer*) const override {}
#endif
};

class DriveSettings final : public JPH::VehicleControllerSettings
{
public:
    void SaveBinaryState(JPH::StreamOut&) const override {}
    void RestoreBinaryState(JPH::StreamIn&) override {}
    JPH::VehicleController* ConstructController(JPH::VehicleConstraint& vehicle) const override { return new Drive(vehicle); }
};

// The first thing on the way down that is no wall.
class Underfoot final : public JPH::CastShapeCollector
{
public:
    explicit Underfoot(JPH::Vec3Arg down) : m_down(down) {}

    void AddHit(const JPH::ShapeCastResult& hit) override
    {
        const JPH::Vec3 out = -hit.mPenetrationAxis.NormalizedOr(JPH::Vec3::sZero());
        if (out.Dot(m_down) > -g_wheels->steepest || hit.GetEarlyOutFraction() >= GetEarlyOutFraction())
            return;
        found = hit;
        normal = out;
        UpdateEarlyOutFraction(hit.GetEarlyOutFraction());
    }

    JPH::ShapeCastResult found;
    JPH::Vec3 normal{JPH::Vec3::sZero()};

private:
    JPH::Vec3 m_down;
};

// The triangle of frozen water a form reaches deepest under.
class UnderIce final : public JPH::CollideShapeCollector
{
public:
    explicit UnderIce(const JPH::Body& level) : m_level(level) {}

    void AddHit(const JPH::CollideShapeResult& hit) override
    {
        const SGameMtl* const material = known_material(u32(m_level.GetShape()->GetSubShapeUserData(hit.mSubShapeID2)));
        if (material && material->Flags.test(SGameMtl::flLiquid) && hit.mPenetrationDepth > found.mPenetrationDepth)
            found = hit;
    }

    JPH::CollideShapeResult found{};

private:
    const JPH::Body& m_level;
};

// Where the wheels stand. A vehicle that sleeps keeps what they stood on.
class WheelCast final : public JPH::VehicleCollisionTesterCastCylinder
{
public:
    WheelCast(const JPH::Body& body, const JPH::BodyID& level)
        : VehicleCollisionTesterCastCylinder(body.GetObjectLayer(), g_wheels->rounded), m_body(body), m_level(level)
    {
    }

    bool Collide(JPH::PhysicsSystem& system, const JPH::VehicleConstraint& vehicle, JPH::uint number,
        JPH::RVec3Arg origin, JPH::Vec3Arg down, const JPH::BodyID&, JPH::Body*& ground, JPH::SubShapeID& part,
        JPH::RVec3& at, JPH::Vec3& normal, float& length) const override
    {
        if (static_cast<const Tyre*>(vehicle.GetWheel(number))->off)
            return false;
        const JPH::WheelSettings& wheel = *vehicle.GetWheel(number)->GetSettings();
        const float half_width = 0.5f * wheel.mWidth;
        JPH::CylinderShape form(half_width, wheel.mRadius, g_wheels->rounded * std::min(half_width, wheel.mRadius));
        form.SetEmbedded();
        JPH::RMat44 highest = vehicle.GetWheelWorldTransform(number, JPH::Vec3::sAxisY(), JPH::Vec3::sAxisX());
        highest.SetTranslation(origin);

        const JPH::ObjectLayer layer = m_body.GetObjectLayer();
        const MeetsByRules standing(m_body, [](const JPH::Body& other, const SPHContactRules& rules) {
            return !rules.ghost && !(classes_of(other.GetObjectLayer()) & cbClassCharacter);
        });
        JPH::ShapeCastSettings settings;
        settings.mUseShrunkenShapeAndConvexRadius = true;
        settings.mReturnDeepestPoint = true;
        Underfoot met(down);
        system.GetNarrowPhaseQueryNoLock().CastShape({&form, JPH::Vec3::sOne(), highest, wheel.mSuspensionMaxLength * down},
            settings, origin, met, system.GetDefaultBroadPhaseLayerFilter(layer), system.GetDefaultLayerFilter(layer), standing);
        const JPH::BodyLockInterface& bodies = system.GetBodyLockInterfaceNoLock();
        ground = met.normal.IsNearZero() ? nullptr : bodies.TryGetBody(met.found.mBodyID2);
        if (ground)
        {
            part = met.found.mSubShapeID2;
            at = origin + met.found.mContactPointOn2;
            normal = met.normal;
            length = wheel.mSuspensionMaxLength * met.found.mFraction;
        }
        if (!ph_water_bears())
            return ground;

        // Water lets a cast through whatever lies on it.
        JPH::Body& level = *bodies.TryGetBody(m_level);
        UnderIce ice(level);
        const JPH::Vec3 hangs = wheel.mSuspensionMaxLength * down;
        system.GetNarrowPhaseQueryNoLock().CollideShape(&form, JPH::Vec3::sOne(), highest.PostTranslated(hangs), {}, origin,
            ice, JPH::SpecifiedBroadPhaseLayerFilter(level_tree), system.GetDefaultLayerFilter(layer), {},
            GroundFilter(record_of(m_body)->rules, origin + wheel.mRadius * down, true));
        const JPH::Vec3 surface = -ice.found.mPenetrationAxis.NormalizedOr(JPH::Vec3::sZero());
        if (ice.found.mPenetrationDepth <= 0.f || surface.Dot(down) > -g_wheels->steepest)
            return ground;
        const JPH::Vec3 lowest = lowest_of(highest.GetAxisY(), wheel, surface);
        const float gap = (ice.found.mContactPointOn2 - lowest).Dot(surface) / down.Dot(surface);
        const float to_ice = std::clamp(gap, 0.f, wheel.mSuspensionMaxLength);
        if (ground && to_ice >= length)
            return true;
        ground = &level;
        part = ice.found.mSubShapeID2;
        at = origin + lowest + to_ice * down;
        normal = surface;
        length = to_ice;
        return true;
    }

private:
    // The point of a wheel that is the first to meet a surface, from the wheel's middle.
    static JPH::Vec3 lowest_of(JPH::Vec3Arg axle, const JPH::WheelSettings& wheel, JPH::Vec3Arg surface)
    {
        const float lean = -surface.Dot(axle);
        const JPH::Vec3 rim = (-surface - lean * axle).NormalizedOr(JPH::Vec3::sZero());
        return wheel.mRadius * rim + JPH::Sign(lean) * 0.5f * wheel.mWidth * axle;
    }

    const JPH::Body& m_body;
    JPH::BodyID m_level;
};

// A wheel rolls across its axle.
void set_axle_of(JPH::WheelSettings& wheel, JPH::Vec3Arg axle, JPH::Vec3Arg ahead)
{
    wheel.mWheelForward = axle.Cross(wheel.mSteeringAxis).NormalizedOr(ahead);
    wheel.mWheelUp = wheel.mWheelForward.Cross(axle).Normalized();
}

JPH::Ref<JPH::WheelSettings> settings_of(const WheelDesc& wheel, const VehicleDesc& desc)
{
    const JPH::Vec3 up = to_jolt(desc.up).Normalized();
    const float shortest = g_wheels->shortest_spring;
    const float rise = std::max(wheel.rise, 2.f * shortest);
    const JPH::Ref<JPH::WheelSettings> settings = new JPH::WheelSettings;
    settings->mPosition = to_jolt(wheel.hub) + rise * up;
    settings->mSuspensionDirection = -up;
    settings->mSteeringAxis = up;
    set_axle_of(*settings, to_jolt(wheel.axle).Normalized(), to_jolt(desc.ahead).Normalized());
    settings->mSuspensionMinLength = shortest;
    settings->mSuspensionMaxLength = rise;
    settings->mSuspensionSpring = JPH::SpringSettings(
        JPH::ESpringMode::StiffnessAndDamping, wheel.spring.stiffness, wheel.spring.damping);
    settings->mRadius = wheel.radius;
    settings->mWidth = wheel.width;
    return settings;
}
} // namespace

struct Vehicle::Inside
{
    // What is shown of a wheel.
    struct Shown
    {
        JPH::Ref<JPH::WheelSettings> settings;
        Tyre* tyre;
        u32 rim;
        BodyId body;
        JPH::Vec3 hub, axle, up, at_rest;
        JPH::Quat turn_at_rest;
        float raised{};
    };

    World::Inside& world;
    JPH::Body& body;
    Record& record;
    JPH::Ref<JPH::VehicleConstraint> vehicle;
    Drive* drive;
    xr_vector<Shown> wheels;
    bool began{}; // had its first step
    bool went{}; // was awake in the last one

    Inside(World::Inside& in, BodyId id, const VehicleDesc& desc);
    ~Inside();

    void read(Shown& wheel);
    void slow_down(const Shown& wheel);
    void show(Shown& wheel, bool goes);
};

Vehicle::Inside::Inside(World::Inside& in, BodyId id, const VehicleDesc& desc)
    : world(in), body(in.body(id)), record(*record_of(body))
{
    JPH::VehicleConstraintSettings settings;
    settings.mUp = to_jolt(desc.up).Normalized();
    settings.mForward = to_jolt(desc.ahead).Normalized();
    settings.mController = new DriveSettings;
    for (const WheelDesc& wheel : desc.wheels)
        settings.mWheels.push_back(settings_of(wheel, desc));
    vehicle = new JPH::VehicleConstraint(body, settings);
    vehicle->SetVehicleCollisionTester(new WheelCast(body, in.level_body));
    vehicle->SetNumStepsBetweenCollisionTestInactive(0);

    drive = static_cast<Drive*>(vehicle->GetController());
    xr_vector<u16> tracks; // of the rims
    for (u32 i = 0; i < desc.wheels.size(); ++i)
    {
        const WheelDesc& wheel = desc.wheels[i];
        Tyre* const tyre = static_cast<Tyre*>(vehicle->GetWheel(i));
        tyre->grip = wheel.grip;
        tyre->material = wheel.material;
        auto rim = wheel.track ? std::ranges::find(tracks, wheel.track) : tracks.end();
        if (rim == tracks.end())
        {
            rim = tracks.insert(rim, wheel.track);
            drive->rims.emplace_back();
        }
        const u32 number = u32(rim - tracks.begin());
        drive->rims[number].tyres.push_back(tyre);
        drive->rims[number].mass += wheel.inertia / _sqr(wheel.radius);
        const Fmatrix& rest = wheel.rest;
        wheels.push_back({settings.mWheels[i], tyre, number, wheel.body, to_jolt(wheel.hub), to_jolt(wheel.axle).Normalized(),
            settings.mUp, to_jolt(rest.c), turn_of(rest.i, rest.j, rest.k)});
        if (wheel.body != BodyId::none)
            in.body(wheel.body).SetCollideKinematicVsNonDynamic(true);
    }

    in.system.AddConstraint(vehicle);
    in.system.AddStepListener(vehicle);
    ++record.joints;
    in.stir(body);
}

Vehicle::Inside::~Inside()
{
    world.system.RemoveStepListener(vehicle);
    world.system.RemoveConstraint(vehicle);
    --record.joints;
    record.driven = false;
    for (const Shown& wheel : wheels)
        if (wheel.body != BodyId::none)
            world.body(wheel.body).SetCollideKinematicVsNonDynamic(false);
    world.stir(body);
}

// How the wheel is turned, from where its body stands.
void Vehicle::Inside::read(Shown& wheel)
{
    const JPH::Vec3 ahead = wheel.axle.Cross(wheel.up);
    Rim& rim = drive->rims[wheel.rim];
    const JPH::Vec3 rolls = body.GetRotation() * ahead;
    rim.speed = body.GetPointVelocity(body.GetPosition() + body.GetRotation() * wheel.hub).Dot(rolls);
    if (wheel.body == BodyId::none)
        return;
    const JPH::Body& shown = world.body(wheel.body);
    const JPH::Quat turned = body.GetRotation().Conjugated() * shown.GetRotation() * wheel.turn_at_rest.Conjugated();
    const JPH::Vec3 axle = turned * wheel.axle;
    const float steered = std::atan2(wheel.axle.Cross(axle).Dot(wheel.up), axle.Dot(wheel.axle));
    const JPH::Vec3 top = JPH::Quat::sRotation(wheel.up, -steered) * (turned * wheel.up);
    wheel.tyre->SetSteerAngle(steered);
    wheel.tyre->SetRotationAngle(std::atan2(top.Dot(ahead), top.Dot(wheel.up)));
}

// The ground that slows a wheel down slows the body: it has met no more than the wheel's own body.
void Vehicle::Inside::slow_down(const Shown& wheel)
{
    Record::Ground& met = record_of(world.body(wheel.body))->ground;
    if (met.hold <= 0.f)
        return;
    if (record.ground.hold <= 0.f)
    {
        record.ground.normal = met.normal;
        record.ground.passable = met.passable;
    }
    record.ground.hold = _sqrt(_sqr(record.ground.hold) + _sqr(met.hold)); // the forces of the wheels add up
    met = {};
}

void Vehicle::Inside::show(Shown& wheel, bool goes)
{
    Tyre& tyre = *wheel.tyre;
    if (goes)
        tyre.end_step(body);
    wheel.raised = std::max(tyre.raised(), wheel.raised - g_wheels->droops * fixed_step);
    if (wheel.body == BodyId::none)
        return;

    const JPH::Quat steered = body.GetRotation() * JPH::Quat::sRotation(wheel.up, tyre.GetSteerAngle());
    const JPH::Quat turned = steered * JPH::Quat::sRotation(wheel.axle, tyre.GetRotationAngle());
    const JPH::Vec3 hub = body.GetPosition() + body.GetRotation() * (wheel.hub + wheel.raised * wheel.up);
    JPH::Body& shown = world.body(wheel.body);
    world.bodies().SetPositionAndRotation(shown.GetID(), hub + turned * (wheel.at_rest - wheel.hub),
        (turned * wheel.turn_at_rest).Normalized(), goes ? JPH::EActivation::Activate : JPH::EActivation::DontActivate);
    if (!goes)
        return;
    // It goes on as the body does until it is led again, and bears what it takes to make it follow.
    const JPH::Vec3 before = shown.GetLinearVelocity();
    const JPH::Vec3 turning = tyre.GetAngularVelocity() * (steered * wheel.axle);
    const JPH::Vec3 middle = shown.GetCenterOfMassPosition();
    shown.SetLinearVelocityClamped(body.GetPointVelocity(middle) + turning.Cross(middle - hub));
    shown.SetAngularVelocityClamped(body.GetAngularVelocity() + turning);
    Record& own = *record_of(shown);
    const JPH::Vec3 pushed = (shown.GetLinearVelocity() - before) / fixed_step - world.system.GetGravity();
    own.load = {.force = to_engine(mass_of(shown) * pushed)};
    own.told = true;
}

Vehicle::Vehicle(World& world, BodyId body, const VehicleDesc& desc)
    : m_inside(std::make_unique<Inside>(*world.m_inside, body, desc))
{
    m_inside->world.vehicles.push_back(this);
}
Vehicle::~Vehicle() { std::erase(m_inside->world.vehicles, this); }

void Vehicle::begin_step()
{
    Inside& in = *m_inside;
    if (std::exchange(in.began, true))
        return;
    for (Inside::Shown& wheel : in.wheels)
        in.read(wheel);
}

void Vehicle::end_step()
{
    Inside& in = *m_inside;
    const bool goes = in.body.IsActive();
    in.record.driven = goes && in.drive->turns();
    if (!std::exchange(in.went, goes) && !goes)
        return;
    for (Inside::Shown& wheel : in.wheels)
    {
        if (goes && wheel.body != BodyId::none)
            in.slow_down(wheel);
        in.show(wheel, goes);
    }
}

void Vehicle::work(u32 wheel, const WheelWork& work)
{
    WheelWork& told = m_inside->wheels[wheel].tyre->work;
    if (told == work)
        return;
    told = work;
    m_inside->world.stir(m_inside->body);
}

void Vehicle::set_spring(u32 wheel, const JointSpring& spring)
{
    JPH::SpringSettings& own = m_inside->wheels[wheel].settings->mSuspensionSpring;
    own.mStiffness = spring.stiffness;
    own.mDamping = spring.damping;
    m_inside->world.stir(m_inside->body);
}

void Vehicle::set_axle(u32 wheel, const Fvector& axle)
{
    Inside::Shown& shown = m_inside->wheels[wheel];
    const JPH::Vec3 straight = JPH::Quat::sRotation(shown.up, -shown.tyre->GetSteerAngle()) * to_jolt(axle).Normalized();
    shown.axle = straight.Dot(shown.axle) < 0.f ? -straight : straight;
    set_axle_of(*shown.settings, shown.axle, shown.settings->mWheelForward);
    m_inside->world.stir(m_inside->body);
}

void Vehicle::let_go(u32 wheel)
{
    Inside::Shown& shown = m_inside->wheels[wheel];
    shown.tyre->off = true;
    shown.tyre->work = {};
    if (shown.body != BodyId::none)
        m_inside->world.body(shown.body).SetCollideKinematicVsNonDynamic(false);
    shown.body = BodyId::none;
    m_inside->world.stir(m_inside->body);
}

WheelState Vehicle::state(u32 wheel) const
{
    const Inside::Shown& shown = m_inside->wheels[wheel];
    const Tyre& tyre = *shown.tyre;
    WheelState state;
    state.rate = tyre.GetAngularVelocity();
    state.steered = tyre.GetSteerAngle();
    state.raised = shown.raised;
    state.stands = tyre.HasContact();
    if (!state.stands)
        return state;
    state.material = tyre.ground;
    state.load = tyre.GetSuspensionLambda() / fixed_step;
    state.slip = tyre.slipped;
    state.at = to_engine(tyre.GetContactPosition());
    state.normal = to_engine(tyre.GetContactNormal());
    return state;
}
} // namespace Solver
