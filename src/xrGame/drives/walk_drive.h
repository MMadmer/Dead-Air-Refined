// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Walks: a character of the physics that keeps to the line (ground_mover.h).
#pragma once

#include "drives/ground_drive.h"
#include "xrEngine/Feel_Touch.h"

class CPHMovementControl;
struct BodyFrame;

class WalkDrive final : public GroundDrive
{
    xr_vector<IGameObject*> m_near;

    CPHMovementControl& control() const;

public:
    using GroundDrive::GroundDrive;

    void enter() override;
    void leave() override;
    Fvector follow(float dt) override;
    [[nodiscard]] bool held_up() const override { return true; }
    [[nodiscard]] BodyFrame frame() const override;
    [[nodiscard]] std::optional<float> speed() const override;
    [[nodiscard]] float turned(float dt) const override;
};
