// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// A sampling profiler for Release builds (docs/dead-air/OPTIMIZATION_PLAN.md).
//
// The optimization work needs to know which of the engine's functions actually burn time on a real
// save, in the build the player runs and on a rig nobody sits at. This walks the game thread from
// the outside instead - suspend, unwind, resume - and symbolizes once at the end, so a run costs
// a fraction of a percent and needs nothing but the PDBs that are already built.
void da_profiler_register();
