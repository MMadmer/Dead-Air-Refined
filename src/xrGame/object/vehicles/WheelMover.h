// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "object/vehicles/ChassisDef.h"
#include "object/vehicles/ChassisMover.h"

#include <optional>
#include "object/vehicles/DriveTrain.h"

struct ControlIntent;

class CPhysicsShell;
namespace Nav
{
struct Vehicle;
}
namespace Solver
{
struct WheelWork;
}

// The wheels of a vehicle, or its tracks: they get what the engine gives, are braked and steered. Tracks are steered by the
// inner one that goes slower, and turn a vehicle that stands on the spot.
class WheelMover final : public ChassisMover
{
public:
    // The shell goes on wheels from here on; `object` stands on them. All of them outlive the mover. Without an engine it
    // rolls, and is braked and steered.
    WheelMover(const ChassisDef& def, DriveTrain* train, CPhysicsShell& shell, const Fmatrix& object);

    void operate(const ControlIntent& intent) override;
    void let_go() override;
    void step(float seconds) override;

    // The hand brake stays as it is left, and who presses a pedal lets go of it.
    void park(const bool holds)
    {
        m_parked = holds;
        m_settled = false;
    }

    // As it was in the last step.
    float speed() const { return m_speed; } // m/s along itself, ahead
    float turns() const { return m_turns; } // rad/s of the driven wheels, ahead
    float rolls() const; // m/s, the speed that would go with their turns
    float steer_angle() const; // rad to the right, of the first wheel that steers
    float steered() const; // the same as ControlIntent says it

    // For whoever drives it along a road (Nav/Vehicle.h): what it is, `form` being its box and `weighs` what pulls it down,
    // m/s2; none when it does not go by roads: it has no engine or steers by no front wheels and no tracks.
    std::optional<Nav::Vehicle> on_road(const Fbox& form, float weighs) const;
    // In the world: on the ground under the middle of its rear axle, or of its tracks, and where it looks.
    Fvector place() const;
    Fvector ahead() const;

private:
    void measure(const Fmatrix& object);
    Fmatrix stands_at() const;
    float mean_turns(s8 side = 0) const; // of the driven wheels, of one track or of all
    void turn_track(Solver::WheelWork& told, u32 wheel, bool on_the_spot, float outer) const;

    const ChassisDef& m_def;
    DriveTrain* const m_train;
    CPhysicsShell& m_shell;
    Fmatrix m_object; // in the frame of the first element
    xr_vector<float> m_sizes; // of the wheels, in shares of the radius the numbers are for
    float m_radius{};
    Fvector m_place{}; // as place(), of the axle it turns about, in the frame of the object
    float m_base{}; // from there to where it steers, or the length of the tracks
    float m_lock{}; // the most its first steering wheel turns to a side
    float m_turn{}; // the radius of its tightest arc; none: nobody can drive it along a road
    float m_half_gauge{}; // half of the way between the tracks; none: it has no tracks

    Pedals m_pedals;
    float m_throttle{}, m_brake{}, m_wheel{};
    bool m_hand_brake{}, m_parked{true};
    bool m_settled{}; // its wheels have been told all this

    float m_speed{}, m_turns{};
};
