// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/drives/walk_drive.h"
#include "object/CharacterPhysicsSupport.h"
#include "creature/CustomMonster.h"
#include "object/PHMovementControl.h"
#include "creature/detail_path_manager.h"
#include "creature/ground_mover.h"
#include "creature/movement_manager.h"
#include "Common/world/BodyFrame.h"
#include "object/creature_drive.h"
#include "object/GameObject.h"
#include "object/PhysicsShellHolder.h"
#include "xrNav/Path.h"

CPHMovementControl& WalkDrive::control() const { return *body.character_physics_support()->movement(); }

void WalkDrive::enter()
{
    control().SetPosition(body.Position());
    control().CreateCharacter();
}

void WalkDrive::leave() { control().DestroyCharacter(); }

Fvector WalkDrive::follow(float dt)
{
    CMovementManager& way = body.movement();
    CDetailPathManager& line = way.detail();
    CPHMovementControl& control = this->control();
    CGroundMover mover(body, control, line.path(), line.passed_point(), m_near);
    const Fvector here = body.Position();

    if (way.crosses())
    {
        if (!control.CharacterExist() || dt < EPS)
            return here;
        const std::optional<CMovementManager::Crossed> led = way.cross(dt);
        return led ? mover.carry(led->place, led->velocity) : here;
    }

    if (!way.goes_along_path())
    {
        way.set_speed(0.f);
        return mover.stand();
    }

    if (!control.CharacterExist() || dt < EPS)
        return here;

    const float desirable_speed = way.old_desirable_speed();
    const float desirable_dist = desirable_speed * dt;

    const u32 previous_point = line.passed_point();
    u32 point = previous_point;
    const Nav::Step step = Nav::advance(line.path(), here, point, desirable_dist);
    if (previous_point != point)
        way.on_travel_point_change(previous_point);
    line.passed_point() = point;

    if (step.length < EPS_L)
    {
        if (point + 1 < line.path().size())
            ++line.passed_point();
        way.set_speed(0.f);
        return step.position;
    }

    const Fvector place = mover.move(step, Nav::target_of(step, line.path(), point, desirable_speed), dt);

    const float real_dist = step.motion().magnitude() + desirable_dist - step.rest;
    way.set_speed(0.5f * desirable_speed + 0.5f * (real_dist / dt));

    if (line.completed(place, true) && !control.PhysicsOnlyMode())
    {
        control.SetVelocity({0.f, 0.f, 0.f});
        way.set_speed(0.f);
    }
    return place;
}

BodyFrame WalkDrive::frame() const
{
    const CPHMovementControl& control = this->control();
    if (!control.CharacterExist())
        return GroundDrive::frame();
    BodyFrame frame = headed(control.Frame());
    if (frame.support == SupportKind::None && control.Environment() != CPHMovementControl::peInAir)
        frame.support = SupportKind::Ground;
    return frame;
}

std::optional<float> WalkDrive::speed() const
{
    constexpr float fastest = 15.f;
    CPHMovementControl& control = this->control();
    if (!control.IsCharacterEnabled())
        return {};
    return std::clamp(control.GetFlatActVelInGoingDir(), 0.f, fastest);
}

float WalkDrive::turned(const float dt) const { return control().SupportTurn() * dt; }
