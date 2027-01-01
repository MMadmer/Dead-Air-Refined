// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "object/vehicles/DriveTrain.h"
#include "xrCore/Animation/Bone.hpp"

#include <optional>

class CInifile;
class IKinematics;

// What a vehicle stands on and is driven by, as its section says it (docs/dead-air/MODDING.md, "Vehicles").
struct ChassisDef
{
    struct Wheel
    {
        u16 bone{BI_NONE};
        bool drives{}, steers{}, brakes{};
        s8 side{}; // the track it belongs to: -1 the left one, 1 the right one, 0 none
        float grip{1.f}; // by the friction of the wheel and of the ground
        float brake{}, hand_brake{}; // N m, of a wheel of the common radius
    };

    xr_vector<Wheel> wheels;
    std::optional<DriveTrainDef> train; // none: it is pushed and towed
    // The numbers above are those of a wheel so large, m; one that is larger turns as much slower and is held as much
    // harder. None: of the size of the first one.
    float radius{};
    float friction{}; // N m, against a wheel nothing drives
    float steers_by{}; // rad/s
    float brakes_after{g_vehicle_engine->brakes_after}; // s until the brakes hold with all their force
    float track_torque{}; // N m the tracks turn the vehicle with; none: the most the engine gives a wheel
    u16 steering_wheel{BI_NONE}; // the bone that turns with the wheels that steer

    [[nodiscard]] static ChassisDef read(const CInifile& config, pcstr section, IKinematics& model);
};
