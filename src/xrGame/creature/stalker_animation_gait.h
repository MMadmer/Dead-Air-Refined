// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the legs of a person decide by the numbers of their clips alone: which of the four ways of walking he goes by, with
// which foot he starts, how a foot comes down as he stops, how he turns on the spot. Nothing here knows a creature.
// Angles are those of CObject: they grow to the right.
#pragma once

#include "base/ai_monster_space.h"
#include "xrCore/Animation/Gait.h"

#include <optional>

namespace footwork
{
using Direction = MonsterSpace::EMovementDirection;

// How far to the right of his way the body looks when he goes so.
float body_turn(Direction direction);
// The way leads `offset` radians to the right of where he looks. The direction he has is kept until another one fits it
// better by a margin, so that nothing flickers between two of them.
Direction direction_by(float offset, Direction now);
// Whether the direction he has is so far off that the chest would be turned across the pelvis.
bool is_across(float offset, Direction now);

// The foot that came down last before this moment of the clip: none in a clip without steps.
std::optional<u32> last_foot(const gait::Gait& clip, float seconds);

struct Span
{
    float from{}, to{}; // seconds of the clip
};
// Where a gait may begin from a stand on this foot: it has just come down there, and the other one is about to go. Of a loop
// it may lie over the seam.
std::optional<Span> first_step(const gait::Gait& clip, u32 stands_on);

// Seconds until a body that goes with this speed stands `left` metres on, when it slows down by `falls` metres a second in
// a second and no sooner than it has to.
float seconds_to_stop(float left, float speed, float falls);
// The rate at which a foot comes down in so many seconds: of all the steps ahead the one nearest to the rate of now.
float rate_to_land(const gait::Gait& clip, float seconds, float arrives, float rate);

enum class Side : s8
{
    Left = -1,
    None = 0,
    Right = 1,
};
// Which clip of a turn plays when `left` radians are to be turned to the right. A small angle is made by the feet alone.
Side side_of_turn(float left, Side now);
// The same angle the long way round, if that is how the turn has begun.
float keep_side(float left, Side now);
// How far the clip turns the body in a second of it at this moment, either way: zero when it is not known to.
float turn_of_clip(const gait::Gait& clip, float seconds);

struct TurnPace
{
    float most{}; // radians a second
    float pull{}; // and a second in a second
};
// The speed of a turn in the next `seconds`: it rises, and falls in time to end where it has to.
float turn_speed(float speed, float left, const TurnPace& pace, float seconds);
} // namespace footwork
