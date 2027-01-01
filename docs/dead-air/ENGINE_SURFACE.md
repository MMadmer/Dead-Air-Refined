# What is Grizzly's and what is still OpenXRay's

This file answers two questions with the same measurement.

1. **How much of this engine is actually its own work.** The rename in
   `c0141d334` gave the engine a name; this file says what is behind it. It
   does not replace `UPSTREAM.md`, which owns provenance and attribution -
   read that one first if the question is who wrote what.
2. **Where the engine has not been touched yet.** Code that is still
   byte-for-byte upstream is code nobody here has measured. That is the map
   for performance work: it says where there is room, and - just as usefully -
   where there is none, because the area is dead, unbuilt, or not ours to
   speed up.

Everything below is measured against the fork point recorded in
`UPSTREAM.md`, upstream commit `29030f81b`. The tables were taken before
1.7.0 left Vulkan as the only renderer: the renderer rows name the directories
of that time (`Layers/xrRender`, `Layers/xrRenderDX11`, `Layers/xrRender_R2`,
`Layers/xrRenderPC_R4`), whose code the game still uses now lives under
`Layers/Vulkan`. So do the rows of the game: `xrServerEntities` and the
folders of `xrGame` are now the modules that `ENGINE_ARCHITECTURE.md` lists,
and the module of particles counted below gave way to `xrEffects`
(`EFFECTS.md`), written anew.

## How to reproduce the numbers

```bash
BASE=29030f81b137f6ea5365b3d71f2b588490832f5b
git ls-tree -r --name-only $BASE -- src/ > upstream.txt
git ls-files -- src/ > ours.txt
git diff --numstat $BASE HEAD -- src/ > numstat.txt
git diff --name-only --diff-filter=A $BASE HEAD -- src/
```

"Untouched" means a file that existed at the fork point, still exists now, and
does not appear in `git diff $BASE HEAD`. Counted extensions are
`.c .cpp .h .hpp .inl`. Line counts are physical lines of the file as it
stands today. Build-system files, project files and resources are excluded.

## The headline

Whole tree since the fork: **1808 files changed, +233141 / -102442**.
`src/` alone: **1038 files, +83682 / -64851** - 112 files added, 130 deleted,
796 modified.

Of the 4557 upstream source files that are still here:

| | files | LOC |
|---|---|---|
| modified by this project | 783 (17%) | 310774 (38%) |
| still byte-for-byte upstream | 3774 (83%) | 499254 (62%) |

Plus 112 files added under `src/` that did not exist upstream at all - 104 of
them code - including four subsystems that are entirely this project's:
`xrContentSync` (the update and content-bundle client, 32 files),
`xrXms` (the mod-module system), `xrCore/Content` (content pinning) and
the render phases this project added to the renderer (water field,
ripples, clouds, cloud map, puddle reflections, HUD shadow, visor drops, TAA,
fire). 95 of the 104 carry this project's own copyright header; the other nine
are ports that keep their source's.

**So: a third of the engine's shipped code has been rewritten or replaced, and
four subsystems are new.** That is a fork with its own engineering in it, not a
patch set. It is also not a rewrite: the other two thirds is upstream, and
`UPSTREAM.md` says so out loud.

## Where the work went

Single-player runtime only - unbuilt trees, multiplayer, Lua glue, debug and
vendored code are excluded here and accounted for in the next section.

| area | stock LOC | changed LOC | still stock | stock files |
|---|---|---|---|---|
| `xrGame` (root) | 106097 | 105088 | 50% | 1081 |
| `xrGame/ai/monsters` | 39609 | 10110 | **80%** | 410 |
| `xrPhysics` | 20005 | 10098 | 66% | 136 |
| `xrGame/ui` | 19287 | 21085 | 48% | 183 |
| `Layers/xrRender` | 18536 | 35433 | 34% | 187 |
| `xrCore` | 15373 | 15928 | 49% | 118 |
| `xrUICore` | 11094 | 5696 | 66% | 99 |
| `xrEngine` | 10503 | 23918 | **31%** | 93 |
| `xrServerEntities` | 8539 | 9115 | 48% | 60 |
| `xrAICore` | 7590 | 2744 | **73%** | 79 |
| `Common` | 4793 | 349 | 93% | 25 |
| `Layers/xrRenderDX11` | 3463 | 10830 | 24% | 21 |
| `Layers/xrRender_R2` | 3297 | 8330 | 28% | 20 |
| `xrSound` | 3086 | 2033 | 60% | 28 |
| `xrCDB` | 2837 | 3674 | 44% | 12 |
| `xrGame/ai/stalker` | 1217 | 3842 | 24% | 7 |
| `xrScriptEngine` | 1156 | 318 | 78% | 12 |
| xrParticles | 752 | 3408 | 18% | 9 |
| `xrGame/ai/{trader,phantom,.}` | 1852 | 0 | **100%** | 12 |

The shape of it: **the render path and the engine core have been worked over
hard** (renderer 24-34% stock, `xrEngine` 31%, xrParticles 18%,
`ai/stalker` 24%), because that is where the visible work of this project has
been - water, clouds, wind, shadows, particles, the HUD, the frame loop.
**Simulation has barely been touched.** Monsters, physics, pathfinding and
the trader are close to untouched, and that is the whole finding of this
document.

## What the 499254 untouched lines actually are

Not all of it is a target. Most of it is not.

| bucket | LOC | files | share | target? |
|---|---|---|---|---|
| single-player runtime | 286148 | 2661 | 57% | **yes** |
| not built | 141868 | 716 | 28% | no |
| multiplayer | 41089 | 145 | 8% | no |
| Lua export glue | 12328 | 193 | 2% | no |
| vendored third-party | 10821 | 21 | 2% | no |
| debug-only | 7000 | 38 | 1% | no |

- **not built** - `src/utils/` (its `CMakeLists.txt` adds exactly three
  subdirectories, `xrMiscMath` and this project's own `GrizzlyDelta` and `GrizzlyPack`; the rest,
  including the 120k-line `mp_gpprof_server`, is never linked), the editors
  (never referenced by any `add_subdirectory`), and the GL renderer, whose
  sources were then retained outside the build. All of it is deleted since 1.7.0, and so are the multiplayer sources of the next row
  (what the single player shares with them stays).
- **multiplayer** (deleted since 1.7.0) - `game_sv_*`, `game_cl_*`, GameSpy, the net server, demo
  record and play, spectator and CTA UI. Dead Air is single-player; none of
  this executes in a normal session.
- **Lua export glue** - `*_script.cpp` luabind registration. It runs once at
  script-engine init. The cost that matters there is LuaJIT's, and that has
  already been addressed (see `DEPENDENCIES.md`).
- **vendored** - LZO; NvTriStrip, NVMeshMender and MxQ (deleted since 1.7.0). Third
  party by definition; changing it makes it ours to maintain, and the licences
  say what they say.
- **debug-only** (deleted since 1.7.0) - compiled out or gated behind `DEBUG`.

**The honest target surface is 286k lines**, and within it the ranking below.

## The performance map

Ranked by (still stock) x (runs every frame or every NPC tick). Each entry says
what is there and what the shape of a win would be. None of this has been
profiled yet - that is the point of the list, not a claim about it.

### 1. Monster AI - `xrGame/ai/monsters`, 39609 LOC stock, 80% untouched

The largest untouched block that actually runs: the control manager and its
twenty-odd `control_*` behaviours. Every online monster steps this each schedule tick, and Dead Air's A-Life
keeps a lot of them online.

Where to look first: `control_manager_custom.cpp` (713), `control_jump.cpp`
(706) and `base_monster.h` (620). The upstream design dispatches per tick through
`CControl_Manager` for every active control element.

What a monster does is Grizzly's: one state class without templates (`state.h`),
the states of a species as a table in one block of memory (`state_tree.h`,
`brains.cpp`) and the choice between them as rows of words, the engine's own
(`configs\engine\minds.ltx`) and those of configs (`skills.h`; MODDING.md, "The brain of a
mutant"). A pack is a list of members by their ids (`ai_monster_squad.h`) that
shares out the ways to an enemy by roles, rows of the same kind (`pack.h`).
`src/tests/brain_tests.cpp` and `pack_tests.cpp` hold the rows of every species and
the roles to their rules.

What a monster is made of is rows too: its motions, leaps, senses, habits, mind and
parts (`creature_kind.h`, the species in `configs\engine\species.ltx`; MODDING.md, "What a
mutant is made of"; `src/tests/creature_kind_tests.cpp`). Every species is
a line of `species.h`: a name for scripts and for the factory of objects.

### 2. Physics - `xrPhysics`

Grizzly's, over Jolt (`Solver/`; ENGINE_ARCHITECTURE.md, section 5): bodies,
contacts, joints, breaking, capture, rest, characters, ladders and the placing
of things. Stock is what the game asks of it by: the interfaces of shells and
joints (`PhysicsShell.h`), the queue of calls (`PHCommander.cpp`), the states of
one who climbs (`ElevatorState.cpp`). It is stepped at a fixed frequency
regardless of frame rate, so its cost is a floor, not a slope.

### 3. `xrGame` root, per-NPC managers - ~16k LOC stock across 40 files

Untouched and on the NPC tick path: `sight_manager.cpp` (798),
`detail_path_builder.cpp` (882), `agent_enemy_manager.cpp` (705),
`ef_primary.cpp` (618 - the evaluation functions every selector calls),
`stalker_movement_manager_smart_cover*.cpp` (1279 together),
`sound_memory_manager.cpp` (538), `movement_manager.cpp` (451),
`enemy_manager.cpp` (418), `cover_evaluators.cpp` (374).

`ef_primary` and the evaluators are the hottest of these by call count - they
are the leaves of goal selection, called O(NPCs x goals) per tick.
`detail_path_builder` does the curve fitting for every moving NPC path.

### 4. Pathfinding - `xrAICore`, 7590 LOC stock, 73% untouched

`level_graph_vertex_inline.h` (702) and `level_graph_vertex.cpp` (561) are the
inner loop of every A* expansion; `a_star_inline.h` (200), `dijkstra_inline.h`
(173), `data_storage_bucket_list_inline.h` (254) and
`vertex_manager_hash_fixed_inline.h` (153) are the search itself. The
`problem_solver_inline.h` (442) / `operator_abstract_inline.h` (432) pair is
the GOAP solver behind every stalker decision.

Note what has been done here already: the exact indexed nearest-vertex lookup
and the sustained path-failure backoff (`UPSTREAM.md`). The search core proper
is untouched - bucket-list open set, hash vertex manager, no heuristics beyond
upstream's.

### 5. Collision queries - `xrCDB`, 2837 LOC stock

Small but scalding: `xrCDB_ray.cpp` (589), `xrCDB_box.cpp` (339),
`xrCDB_Collector.cpp` (409), `Intersect.hpp` (917). Every ray the game casts -
AI vision, bullets, the rain-cover oracle, the fire and wind probes this project
added - lands here. The CDB triangle test underneath is not SSE yet.

The moving things above it are found through `SpatialIndex` (`SpatialIndex.h`):
flat trees of eight-wide blocks without bounds to the world, asked by any number
of threads, answering in the order of registration. A thing is a sphere and its
`STYPE_` bits; `SpatialBase` registers and moves it. What it must answer is held
by the suite `spatial` of GrizzlyTests, whose golden is the octree of the
released engines.

`Intersect.hpp` is the highest value-per-line file in this document: 917 lines
of scalar ray/triangle and AABB tests called from everything.

### 6. Foot IK - no longer stock

`xrGame/ik` is gone. The solver is `xrCore/Animation/Limbs.h`: two bones and a
foot in closed form, without a game, held by the suite `limbs` of GrizzlyTests.
`limb_ground.cpp` asks what is under a foot, `IKLimbsController.cpp` puts the
two together; `ph_ik_dist` (see `UPSTREAM.md`) still skips the rays at range.

### 7. Skinning - no longer stock

One compute pass a frame for every view and the rays: `VULKAN_RENDERER.md`, section 17.

### 8. UI - `xrUICore` 11094 stock, `xrGame/ui` 19287 stock

`UIListWnd.cpp` (662), `UIMap.cpp` (704), the window and frame primitives. This
only costs anything while a menu, the PDA or the inventory is open - but that is
exactly when this project's own 3D PDA and backpack scenes are also running, so
it is the frame budget of the screens this project cares most about.

## What must not be "optimised"

The rules that already govern this repository apply to all of the above, and
they will kill a naive optimisation faster than a profiler will justify one.

- **Parity is the acceptance test, not frame time.** Simulation code determines
  save content and A-Life outcomes. A faster path that changes a decision, a
  seed order or a serialised field is a regression however fast it is. Anything
  touching the areas above needs a save-compatibility argument
  (`SAVE_COMPATIBILITY.md`) before it needs a benchmark.
- **`pairs()` order, ID order and float determinism are load-bearing.** The
  LuaJIT string-id work (`DEPENDENCIES.md`) exists because of exactly this.
- **Measure on the rig, not on a hunch.** The probes under `tools/qa/` exist; a
  change here without a before/after from one of them is not finished.
- **Third-party stays third-party.** The vendored bucket is off the table by
  policy, not by difficulty.
