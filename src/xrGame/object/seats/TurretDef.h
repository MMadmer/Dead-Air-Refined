// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "object/BoneMount.h"
#include "xrCommon/xr_vector.h"
#include "xrCore/xrCore.h"
#include "xrCore/xrstring.h"

#include <optional>
#include <span>
#include "base/combat/Turret.h"

class CInifile;
class IKinematics;

// What a turret of a model and the gun on it are, as a section says it (docs/dead-air/MODDING.md, "Weapons on an object").
struct TurretDef
{
    shared_str gun; // the section of the gun
    CTurretMount::Bones bones{};
    combat::Slew slew;

    // None: something of it is not there, which the log names.
    [[nodiscard]] static std::optional<TurretDef> read(const CInifile& config, pcstr section, IKinematics& model);
};

// Which of an object's weapons every gunner has, `no_turret` for who is left without: the one he names, else the first
// that nobody names or has.
constexpr u16 no_turret = u16(-1);
[[nodiscard]] xr_vector<u16> share_turrets(std::span<const shared_str> named, std::span<const shared_str> turrets);
