// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

namespace particles
{
// When an effect of a group plays, in seconds of the group's time. A step goes from `now` to `now + step`; the step a
// group begins with is an empty one.
struct Span
{
    float from, till;

    bool begins(float now, float step) const { return now <= from && now + step >= from; }
    // The moment a group begins is no end: an effect that ends at 0 plays for as long as its group does.
    bool ends(float now, float step) const { return now < till && now + step >= till; }
};
} // namespace particles
