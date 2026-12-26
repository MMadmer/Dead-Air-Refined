// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the crowds (xrCrowd) know of the level that is up: its graph is their ground, its patrol paths are lanes known by
// their names, and they make room for all who live there.
#pragma once

namespace CrowdLevel
{
// The graph and the paths of the level are there, and are about to go.
void Enter();
void Leave();
// Every frame, before the effects go on.
void TellBodies();
} // namespace CrowdLevel
