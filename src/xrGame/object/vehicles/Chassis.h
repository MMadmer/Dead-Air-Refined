// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "object/parts/object_parts.h"
#include "alife/save_components.h"
#include "object/vehicles/ChassisDef.h"
#include "object/vehicles/VehicleText.h"
#include "xrNav/Vehicle.h"
#include "xrCore/Animation/PoseLayers.h"
#include "xrPhysics/PHUpdateObject.h"

#include <optional>
#include "object/vehicles/DriveTrain.h"

class CGameObject;
namespace SaveBytes { class Reader; }
namespace SaveBytes { class Writer; }

class ChassisMover;
class EngineSound;
class WheelMover;
struct ControlIntent;
namespace Nav
{
struct Vehicle;
}

namespace Parts
{
// What makes a vehicle of an object: an engine with its gearbox and its fuel, and the movers it drives. It reads a
// ControlIntent and does not ask whose: the player's from his seat, an NPC's from the same one (seats/Seat.h), a
// script's. Its section, `chassis` in the one of the object or `car_definition` in the model, says what it is made of
// (docs/dead-air/MODDING.md, "Vehicles").
class Chassis final : public ObjectPart, public SaveComponents::State, private CPHUpdateObject
{
    VehicleText m_text;
    std::optional<ChassisDef> m_def;
    xr_unique_ptr<DriveTrain> m_train; // none: it is pushed and towed
    xr_unique_ptr<EngineSound> m_sound;
    CPhysicsShell* m_body{};
    xr_vector<xr_unique_ptr<ChassisMover>> m_movers;
    WheelMover* m_wheels{}; // one of them
    poses::LayerId m_wheel_turn{}; // of the steering wheel's bone
    float m_wheel_angle{};
    bool m_works{}; // the object is asked every frame for the sake of the engine

    void read();
    bool stands() const; // on the movers: its body is still the one they were made for
    void turn_steering_wheel(float seconds);
    // Whoever minds a body in the world - the grass, the snow, the water - hears of it while it moves.
    void tell_presence() const;

    void PhTune(float step) override;
    void PhDataUpdate(float) override {}

public:
    static constexpr pcstr part_name = "chassis";

    explicit Chassis(CGameObject& object);
    ~Chassis() override;

    // As the section and the model say it, from the moment the object has its model.
    [[nodiscard]] const ChassisDef& def();
    // What else is written of the vehicle, for the class of the object.
    [[nodiscard]] const VehicleText& text();
    // There is an engine a driver can move it with.
    [[nodiscard]] bool drives();
    // Its engine and gearbox, or null when it has none.
    [[nodiscard]] DriveTrain* train();
    // Null while it stands on none.
    [[nodiscard]] const WheelMover* wheels() const { return stands() ? m_wheels : nullptr; }

    // What its driver wants, the engine switched on and off among it. It holds until he is asked again.
    void operate(const ControlIntent& intent);
    // Somebody takes the controls, or leaves them: the pedals are up then and the hand brake holds it.
    void take();
    void let_go();
    void hand_brake(bool holds);

    // False: it runs, has no fuel or there is none.
    bool start_engine();
    void stop_engine();
    [[nodiscard]] bool runs() const { return m_train && m_train->runs(); }

    // For whoever drives it along a road (SeatHost::drive_of). None: it does not go by roads, or not now: it stands on no
    // wheels, lies on its side or has no fuel.
    [[nodiscard]] std::optional<Nav::Vehicle> on_road() const;

    void body_made(CPhysicsShell& body) override;
    void leaving() override;
    void frame() override;

    void save_state(SaveComponents::Writer& record) const override;
    void load_state(SaveComponents::Reader& record, u16 version) override;
};
} // namespace Parts
