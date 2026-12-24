// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Which cycle the hands hold the PDA by. A set of motions says as much as its author wanted: the first cycle there is, from
// the one that says most of what the player does to the plain idle.
#pragma once

#include "xrCore/xr_types.h"

#include <cstdio>

namespace pda
{
struct Pose
{
    bool raised{}; // to the face
    bool sprints{};
    bool moves{};
    bool crouches{};
    pcstr stick{""}; // where the thumb pushes the stick, "_up"; empty when it rests
};

// `has` answers whether the hands have a cycle of the name. The name of the plain idle when they have none.
template <typename Has>
pcstr idle_of(const Pose& pose, string64& name, Has&& has)
{
    const pcstr gait = pose.moves ? (pose.crouches ? "_moving_crouch" : "_moving") : pose.crouches ? "_crouch" : "";
    const auto there_is = [&](pcstr stage, pcstr stick, pcstr move) {
        std::snprintf(name, sizeof(name), "anm_idle%s%s%s", stage, stick, move);
        return has(pcstr(name));
    };
    if (pose.raised)
    {
        if (there_is("_aim", pose.stick, gait) || there_is("_aim", pose.stick, "") || there_is("_aim", "", gait) ||
            there_is("_aim", "", ""))
            return name;
    }
    else if (pose.sprints && there_is("_sprint", "", ""))
        return name;
    if (!there_is("", "", gait))
        there_is("", "", "");
    return name;
}
} // namespace pda
