// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The effects and the crowds as scripts play them (docs/dead-air/EFFECTS.md, "Scripts").
#pragma once

namespace EffectsScript
{
// Every frame, before the effects go on: those that are on an object come along with it, and the scripts hear what the
// effects have told since.
void Update();
// The scripts begin anew: nobody listens any more.
void Reset();
} // namespace EffectsScript
