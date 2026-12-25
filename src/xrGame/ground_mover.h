// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Moves what walks. Alone it is put where its path has it; with others near its body pushes its own way by the physics.
#pragma once

#include "xrNav/Mover.h"
#include "xrEngine/Feel_Touch.h"

struct MotionTarget;
namespace Nav { struct PathPoint; }
namespace Nav { struct Step; }

class CCustomMonster;
class CPHMovementControl;
class IGameObject;

class CGroundMover final : public Nav::Mover
{
    CCustomMonster& m_object;
    CPHMovementControl& m_control;
    const xr_vector<Nav::PathPoint>& m_path; // the physics looks for its way on the path by itself
    u32& m_point;
    xr_vector<IGameObject*>& m_near;

    bool alone(const Fvector& place);
    void push(float speed);
    void take_collision_hit();

public:
    // `point` is the one of the path the body has passed last; `near_objects` lends its storage.
    CGroundMover(CCustomMonster& object, CPHMovementControl& control, const xr_vector<Nav::PathPoint>& path, u32& point,
        xr_vector<IGameObject*>& near_objects);

    // Where nothing bears it: put at the place it has to be at.
    Fvector carry(const Fvector& place, const Fvector& velocity);
    Fvector move(const Nav::Step& step, const MotionTarget& target, float dt) override;
    Fvector stand() override;
};
