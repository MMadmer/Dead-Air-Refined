// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Goes over walls and ceilings as others do over the ground. Of the ways of the ground it takes the end alone and finds its
// own over the surfaces of the level (surface_route.h); what bears it is level ground to it. It lets go of a ceiling and
// leaps from one surface to another. Its section may say how:
//
//   climb_radius                = <metres>: of the ball it goes over the level as; half of its height without the line
//   climb_wall, climb_ceiling   = <what a metre there is worth to it against one on the ground>
//   climb_edge                  = <metres>: what a right angle is worth
//   climb_drop                  = <metres>: the deepest it lets itself fall on its way
//   climb_leap                  = <metres>: so far it leaps to cut its way short; it does not without the line
//   climb_by_choice             = true: also where the ground leads to where it goes
#pragma once

#include "drives/ground_drive.h"
#include "surface_route.h"

#include "xrNav/ClimbBody.h"

#include <atomic>

class CPHMovementControl;

class ClimbDrive final : public GroundDrive
{
    CSurfaceRoute m_route;
    Nav::SurfaceTaste m_taste;
    Nav::ClimbBody m_body;
    float m_turned{}; // its level in the last frame, by the surface it goes over and by what carries it
    bool m_borne_by_physics{}; // on what the physics has found to bear it, another body perhaps
    float m_radius{};
    float m_leap{};

    // The node nothing leads to, and until when it is not looked for again.
    std::atomic<u32> m_nowhere{u32(-1)};
    u32 m_nowhere_until{};
    u32 m_had_way{};
    u32 m_leaps_after{};
    u32 m_asks_physics_until{};

    // What the physics is told of its way: from where it is to somewhat ahead.
    xr_vector<Nav::PathPoint> m_ahead;
    u32 m_passed{};
    xr_vector<IGameObject*> m_near;

    [[nodiscard]] CPHMovementControl& control() const;
    // On what is nearest to where it is.
    void settle();
    void ask_physics();
    // Straight down onto what is under it.
    void let_go();
    // Its "up" is that of the ground, more or less.
    [[nodiscard]] bool stands() const;
    [[nodiscard]] Locomotion locomotion() const;
    // Nothing bears it, and it is on no leap of its own: the physics has it.
    [[nodiscard]] bool falls() const;
    void crawl(const std::optional<MotionTarget>& target, float dt);
    void fly(float dt);
    void find_way();
    // Over to a part of its way far along it, when there is one it can leap to.
    void cut_short();

public:
    explicit ClimbDrive(CCustomMonster& body);

    void load(pcstr section) override;
    void reinit() override;
    void spawned() override;
    void enter() override;
    void leave() override;
    void placed() override;
    void gone() override;
    void update() override;
    Fvector follow(float dt) override;
    [[nodiscard]] bool held_up() const override { return false; }

    [[nodiscard]] Fmatrix looking(float yaw, float pitch) const override;
    [[nodiscard]] Fvector to_level(const Fvector& direction) const override;
    [[nodiscard]] Fvector from_level(const Fvector& direction) const override;
    void stand(const Fvector& place, float yaw, float pitch) override;
    [[nodiscard]] BodyFrame frame() const override;
    [[nodiscard]] float turned(float) const override { return m_turned; }

    [[nodiscard]] bool finds_own_way() const override { return true; }
    [[nodiscard]] bool leads_nowhere(u32 node) const override;
    [[nodiscard]] bool goes_to(Fvector& direction) const override;

    [[nodiscard]] std::optional<Nav::Leap> leap_to(const Fvector& target, float times) const override;
    void leap(const Nav::Leap& leap) override;
};
