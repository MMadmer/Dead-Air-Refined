// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How a body goes over a link of a level, where nothing bears it and no line is drawn: its place by the time since it has
// begun. A leap and a drop are thrown, a ladder and a ledge are climbed along the wall, a door is walked through.
#pragma once

#include "xrCore/xrCore.h"

namespace XMS
{
enum class ELevelLink : u8;
}

namespace Nav
{
class Crossing
{
    XMS::ELevelLink m_kind;
    Fvector m_from;
    Fvector m_to;
    float m_gravity;
    float m_climb{}; // the share of the time a climb takes of itself, the rest is the step to or from the wall
    float m_duration{};

public:
    // `speed` is the body's on the ground; `gravity` that of the world it is thrown in.
    Crossing(XMS::ELevelLink kind, const Fvector& from, const Fvector& to, float speed, float gravity);

    float duration() const { return m_duration; }
    Fvector at(float time) const;
    // It goes on the ground: the body may wait on its way for a door that is not open yet.
    bool may_wait() const;
};
} // namespace Nav
