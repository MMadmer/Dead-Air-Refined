# Optimization plan for the untouched engine

`ENGINE_SURFACE.md` says where the stock code is. This file says what to do with
it, in what order, and what each change is allowed to cost in behaviour.

The target is the 286k lines of untouched single-player runtime. Nothing here is
a rewrite for its own sake: every item below is a change that removes work,
never one that merely moves it.

## Rules of engagement

These bind every item. An item that cannot satisfy its tier does not ship.

**Tier A - bit-exact.** Anything whose result is serialized into a save, crosses
the net layer, feeds an RNG draw, or orders a container that is later traversed.
Only transformations that provably produce identical bits: removing redundant
work, changing memory layout, hoisting invariants, SIMD that keeps the same
operation order per lane. No reassociation, no reciprocal-for-divide, no fused
multiply-add where the original had two roundings.

**Tier B - semantically identical.** Pure math on continuous quantities
(distances, collision parameters, cover squares) whose consumers threshold far
from float epsilon. Reassociation permitted only with a stated error bound and
only when bit-exactness costs real performance. Preferred outcome is still
bit-exact; Tier B is an escape hatch, not a licence.

**Tier C - free.** Redundant lookups, dead branches, container misuse, cache
layout, allocation churn. No numerical change is possible at all. Most of this
plan is Tier C, deliberately.

**Compatibility boundaries that override everything:**

- Save format and content (`SAVE_COMPATIBILITY.md`). No struct that is written
  to a save changes layout, order or size.
- The modding contract (`MODDING.md`): exported Lua names are never withdrawn,
  console command names and their value ranges stay, XMS module behaviour stays.
- Anything
  touching `xrCDB` build/serialize, level graph format or `.ogf`/`.omf` parsing
  keeps its on-disk representation byte-identical.
- Original Dead Air data and mods built against it must load unchanged.
- The engine is one executable since 1.7.0 and exports nothing: a signature is free to change. What scripts call is
  not (`ENGINE_SURFACE.md`).

**Every item is verified, not asserted.** The bar is:

1. The engine builds clean and the change is described in terms of operations
   removed, not "should be faster".
2. For anything on a measurable path, a before/after from `dar_bench_*` on the
   QA rig, same rig, same level, same seed.
3. Mods QA 47/47 and a rig boot with a real save, log clean.
4. For Tier A items where the transformation is non-obvious, a self-check that
   the new path and the old one agree on generated input.

## Stage 0 - measurement first

Without numbers this is guesswork, and guesswork is how you spend a week making
something 2% faster. Before a single optimization lands:

- `dar_bench_cdb` - casts a fixed pseudo-random ray set against the loaded
  level's collision model in each of the four query modes, plus box and frustum
  queries, and reports total time, rays/s, and the hit count (the hit count is
  the equivalence check: it must not move). The lines `cdb.objects_nearest` and
  `cdb.objects_all` are rays among the things of the level: their hits are those
  of the moment they were asked at.
- `dar_bench_path` - runs a fixed set of level-graph searches between seeded
  vertex pairs and reports time, nodes expanded and path lengths (again, the
  expansion count and path length are the equivalence check). A second line,
  `far searches`, is what the first one cannot show because it cuts a search at
  4096 visited nodes: ways of 80 to 600 m under the game's own limit, with
  percentiles and how many were given up at the limit.
- `dar_path_log` - takes down every search for a creature's way over the ground
  (start, goal, the links it goes by, the nodes closed to it, a hash of the
  answer, and of all its slices together the visited nodes and the microseconds)
  until it is given again or the level ends, and saves them to
  `appdata\logs\path_queries_<level>.bin`, saying how many found a way and why
  the others did not: the goal is on other ground, out of reach, closed off, or
  the search was given up, and what all of them took, saw and how many goals they
  had. `GrizzlyTests --game <folder> --path-log <file>
  nav_bench.replay` asks them again on one thread and on all of them: the same
  answers, and what they cost. A long way of a creature that walked on while it
  was looked for is not asked again.
- `dar_bench_step` - puts the key of a step forward into the queue of the devices
  while the player stands still, and counts the frames until his body and the eye
  have moved. The frame that hears the key is 1. Both answers are one number, 1 or
  2 at 60 frames a second: what is shown stands up to one step of the physics
  (10 ms) behind.
- `dar_bench_cdb` and `dar_bench_path` are deterministic given the same level and
  seed. Every bench prints machine-readable lines marked `[optbench]` and exists
  only to be run from the QA rig.
- `tools/qa/optimization/Run-OptBench.ps1` boots the rig on a save, runs them,
  and writes the numbers next to the results of the previous run.

Baseline captured **before** any change, from the current binaries.

## Stage 1 - xrCDB, the collision database

2837 stock lines under every ray the game casts: AI vision, bullets, the rain
oracle, fire and wind probes, foot IK, the character controller.

1. **Ordered BVH descent for nearest queries - implemented, measured, and
   reverted.** The theory was sound: `isect_sse` already returns the slab entry
   distance, so visiting the near child first is free and should shrink `rRange`
   sooner. On l01_escape it bought nothing outside the noise band, and it moved
   `mat` and the last digits of `range_sum` on the non-culled nearest query,
   because coincident oppositely-wound triangles land within a ULP of each other
   and the tie then resolves the other way. A Tier B change that buys nothing is
   not worth its risk, so it is gone. Recorded here because the next person to
   read this file will have the same idea.
2. **The prefetch hint was the whole story.** `_stab` prefetched one child with
   `_MM_HINT_NTA` - non-temporal, "do not keep this line". The BVH of this level
   is 2.1M triangles, about 80 MB of 40-byte nodes, and the nodes near the root
   are re-read by every single ray the game casts. They are the most reusable
   data in the engine and the collider was explicitly telling the cache to throw
   them away. `_MM_HINT_T0` on both children instead. Tier A, and worth more than
   every arithmetic change in this stage put together.
3. **Cheaper node AABB load.** `_box_sse` builds the box from `mCenter`/
   `mExtents` with six `load_ss` plus four shuffles. The two `Point`s are
   adjacent in `CollisionAABB`, and lane 3 of the result is provably never read
   by `isect_sse`, so two unaligned 4-float loads replace all ten operations.
   Tier A - lanes 0..2 are bit-identical.
4. **Defer the result payload.** `_prim` copies three `Fvector`s and the
   material word into `RESULT` on every improving hit. For a nearest query only
   the last one survives. Track the winning primitive and materialize once.
   Tier A.
5. **Drop the dead FPU collider on x64.** `ray_query` branches on `CPU::HasSSE`
   at every call and instantiates sixteen template variants; eight of them can
   never run on an architecture where SSE2 is part of the ABI. Compile them only
   where they are reachable. Tier A, and it shrinks the instruction cache
   footprint of the hot eight.
6. **Same treatments for `xrCDB_box.cpp` and `xrCDB_frustum.cpp`**, which
   share the shape of the ray collider.
7. **`Intersect.hpp`.** `TestRayTri`, `TestRayTri2`, `TestSphereTri`
   are used from `ai/perception` (AI sight), `SkeletonX` (hit
   detection), `PHCharacter`/`PHSimpleCharacter` (per-frame character
   collision), `DetailManager`. Remove the repeated recomputation inside them
   and give the `Fvector**` and `Fvector*` overloads one shared body instead of
   two divergent copies. Tier A.
8. **`xrCDB_Collector`.** `RESULT` growth through `emplace_back(RESULT())`
   zero-fills 56 bytes and then copies them, every hit. Reserve and write in
   place. Tier A.

## Stage 2 - xrAICore, pathfinding and the GOAP solver

7590 stock lines, 73% untouched, on the tick of every stalker and monster.

1. **One lookup instead of two.** `CAStar::step` calls
   `data_storage.is_visited(index)` and then `data_storage.get_node(index)` for
   the same index, for every neighbour of every expanded node. Both managers pay
   for it twice - the fixed manager reads the same array twice, the hash manager
   walks the same chain twice. Add `find_vertex(index)` returning a pointer and
   use it. Tier A.
2. **Split the fixed vertex manager into parallel arrays.**
   `CVertexManagerFixed::IndexVertex` is `{u32 path_id; Vertex* vertex;}` packed
   to 12 bytes. `is_visited` is the most frequent operation in the whole search
   and only needs the `u32`. Splitting gives 16 path ids per cache line instead
   of 5.3, and drops the misaligned pointer. Same total memory. Tier A.
3. **`#pragma pack(1)` removal where it buys nothing.** Both vertex managers
   pack structures whose members are already naturally aligned at their packed
   offsets, which only tells the compiler to assume misalignment. Tier A.
4. **Bucket list and binary heap**: remove per-operation recomputation of the
   bucket id and the redundant re-scan in `remove_best_opened`. Tier A.
5. **`level_graph_vertex_inline.h`.** The cover functions
   (`vertex_high_cover`, `compute_square`, `square`) are called per candidate
   vertex by the cover evaluators and recompute `float(cover)/15.f` four times
   per call through a macro. Hoist. Tier A.
6. **`CLevelGraph::distance(position, point0, point1)`** takes a square root and
   then three divisions by the same scalar. Restructure to compare against
   `t*t` and `d*d` so the normalize disappears on the two early-exit paths,
   which are the common ones. Tier A on the early paths.

## Stage 3 - xrPhysics

20005 stock lines, stepped at a fixed frequency, so its cost is a floor.

1. **The Knoopc triangle colliders** (`dTriBox` 830, `dTriCylinder` 865,
   `dTriSphere`, `dTriList`, `__aabb_tri.h` 437). Separating-axis tests that
   recompute `dDOT14(axis, R+i)` for the same axis and rotation repeatedly,
   and `Point` operators that return by value into temporaries. Hoist the
   invariant dot products out of the axis loops. Tier A.
2. **`dxTriList` culling.** Every triangle handed to the collider gets a full
   SAT test; a cheap AABB overlap rejection in front of it removes most of them.
   Tier A - a rejected pair produces no contact either way, and the test is
   conservative.
3. **`PHShell`/`PHWorld` island and disable logic.** What goes to sleep decides
   how much of item 1 runs at all; this is worth more than the maths. Tier A -
   no threshold changes, only removing repeated traversals.
4. **`MathUtils.cpp`** - `dNormalize3`/`dNormalize4` style helpers on paths that
   already know the magnitude. Tier A.

## Stage 4 - the per-tick game managers

~16k stock lines across forty files in `xrGame`, on the NPC tick.

1. **`ef_primary.cpp`** - the evaluation-function leaves, called O(NPCs x goals)
   per tick. Remove repeated `Position()`/`Direction()` round trips and the
   recomputed distances inside a single evaluation. Tier A.
2. **`sight_manager.cpp`, `enemy_manager.cpp`, `agent_enemy_manager.cpp`,
   `cover_evaluators.cpp`, `smart_cover_evaluators.cpp`** - the same pattern:
   per-candidate loops that recompute an invariant per iteration. Tier A.
3. **`detail_path_builder.cpp`** - curve fitting for every moving NPC.
   Tier A.
4. **`sound_memory_manager.cpp`, `visual_memory_manager`** - the memory
   containers are linearly scanned on every update. Tier A.

## Stage 5 - monsters

39609 stock lines, 80% untouched, the largest block that runs.

1. **`CControl_Manager` dispatch** - per-tick virtual dispatch over every active
   control element, with the element list rebuilt more often than it changes.
2. **`control_manager_custom.cpp`, `control_jump.cpp`**.

## Stage 6 - foot IK

Done: the 4792 lines of `xrGame/ik` are replaced by a solver in closed form
(`xrCore/Animation/Limbs.h`). What is left of its cost is the rays under the
feet, three for a foot and three for its next step, asked anew only when the
foot has moved, by the jobs that make the poses; the `ph_ik_dist` gate skips
them at range, and a creature nobody poses casts none.

## Explicitly not targets

Restating `ENGINE_SURFACE.md` so nobody spends a day here: the 142k lines that
are never built, the 41k of multiplayer, the 12k of luabind registration that
runs once at startup, the 11k of vendored third-party, the 7k behind `DEBUG`.
Also not a target: anything that would change a save, a shipped file format, a
console command's name or range, or an exported Lua name.

## Status

| stage | state |
|---|---|
| 0 - benchmarks and baseline | done - `dar_bench_cdb`, `dar_bench_path`, `dar_bench_frame`, rig runner |
| 1 - xrCDB | done - 16-26% off ray queries, 41% off box queries, bit-identical |
| 2 - xrAICore | done - a few percent off path search, bit-identical |
| 3 - xrPhysics | done - work removed, no bench of its own (see below) |
| 4 - per-tick game managers | done - the duplicated-work sites a scan could find |
| 5 - monsters | partly - the duplicated-work sites; the rest needs a profiler |
| 6 - foot IK | not done - see "What is left" |

Measured results are recorded per stage in the sections above as they land.

### Measured

Both sides measured the same way on the same rig: l01_escape, 2166276 triangles, 200000 rays
per mode, 1000 path searches, two runs each, with every other QA scenario parked so nothing
else ticks during the run. "Stock" is this tree with the optimization commits shelved and
rebuilt, not a number remembered from earlier - an earlier baseline taken with another QA
scenario running was inflated by about 10%, and comparing against it would have claimed credit
the code did not earn.

| query | stock (ms) | optimized (ms) | |
|---|---|---|---|
| ray, nearest + cull | 140.7 / 148.8 | 114.3 / 114.7 | -19% |
| ray, nearest | 141.1 / 146.1 | 114.9 / 114.1 | -19% |
| ray, first + cull | 110.4 / 115.5 | 87.1 / 86.7 | -21% |
| ray, all hits | 184.2 / 177.6 | 137.4 / 134.5 | -26% |
| ray, nearest, 10 m | 56.3 / 53.2 | 44.7 / 44.7 | -16% |
| box | 5.86 / 5.59 | 3.35 / 3.46 | -41% |
| level path search | 160.6 / 168.5 | 159.5 / 157.7 | -3% |

Every workload invariant is unchanged to the last digit on both sides - hit counts, summed
ranges, summed material words, paths found, nodes expanded, total path length. That is what
Tier A is for: the queries got a fifth to two fifths cheaper and not one answer moved.

The path search result is the honest one and it is small. `find_vertex` and the parallel-array
split remove real work and the optimized runs are markedly more consistent (157.7-159.5 against
160.6-168.5), but the gain is a few percent, not the 8% an earlier contaminated comparison
suggested. It is kept because it is strictly less work, not because it is a headline.

### Stage 1 detail

Of everything in this stage, the prefetch hint is worth more than all the
arithmetic put together. The lesson generalises: before rewriting maths in this
engine, look at what the cache is being told about the data it walks.

## Tried, measured, rejected

Kept here so the next person does not spend the same day on them.

- **Ordered BVH descent for nearest ray queries.** Visit the near child first, keyed on the
  slab entry distance `isect_sse` already returns. Textbook-correct and free to compute. On real
  level data it landed inside the noise band, and it moved `mat` and the last digits of
  `range_sum` on the non-culled nearest query: coincident oppositely-wound triangles compute `t`
  within a ULP of each other and the tie then falls the other way. A Tier B change that buys
  nothing is not worth its risk.
- **Prefetching a node's neighbours in `CAStar::step`.** A second pass over the neighbours
  issuing `_mm_prefetch` on both index arrays, by analogy with the BVH win. Measured **+13%** on
  the path bench: a search's working set is already resident, so the extra `get_value` pass cost
  more than the misses it hid. Reverted along with the `prefetch_vertex` hook it needed.
- **Freeing the plain searches of the range of their buckets.** A search spreads its buckets to
  twice its first estimate, so a goal farther than about 1000 m no longer puts every node into the
  last bucket: 26-28% less time for ways of 1000-2000 m on Zaton, the same answers and visited
  nodes. The price is one test per opened node. Shorter ways take 0-3% more than before the change,
  within what the layout of the code moves; the test placed in the branch that only the first node
  takes, and the search called from one place instead of two, measured no better.

- **A Release program with the cold modules compiled apart.** By the profile the game, the scripts' bindings and the
  interface are half of the program's code and a fiftieth of its work. Without link-time code generation for them the link
  took 91 s instead of 251, the program was as small (`/Os`), and it was wrong: the linker took
  `XMLDocument::correct_file_name` for a function nobody overrides, because the override, `CUIXml`, lay in a module it could
  not look into, and called it directly. Every layout of the interface came without its wide version, with no error and no
  line in the log. Any virtual function of the engine that the game overrides can go the same way. The switches of the
  compiler over this are undocumented, and a program must not depend on them.
- **`/LTCG:INCREMENTAL` with the profile.** The first link, which writes what the later ones reuse, had not ended after 13
  minutes.

## What is left

Honestly stated, because the alternative is pretending 286k lines were all reviewed.

- **Stage 5, monsters.** The duplicated-work sites a mechanical scan can find are fixed. The
  remaining 39k stock lines are 410 files of per-species state machines, and optimizing them
  without a profiler that can attribute time inside them would be exactly the guesswork this
  plan opens by warning against. `CControl_Manager`'s dispatch was read and is not the problem:
  `m_active_elems` holds at most a couple of dozen pointers and the cost is inside the virtual
  `update_frame`/`update_schedule` bodies.
- **The GOAP solver.** Read. It enumerates every operator for every expanded vertex by design,
  and the world state is a sorted vector walked by merge. No redundancy to remove without
  changing the algorithm.
- **The bucket list's division.** `compute_bucket_id` divides per insert. Caching the reciprocal
  would be a reassociation that changes bucket assignment at boundaries, which changes A*
  expansion order, which changes chosen paths. Tier A forbids it and it stays.
- **A frame-time gate.** `dar_bench_frame` exists and works, but the QA probe runs the engine on
  a hidden desktop without `-always_active` and an unfocused engine throttles its frame loop, so
  it is opt-in (`-Frames N`). `Run-Profile.ps1` passes `-always_active` for exactly this reason.

## Stage 7 - the sampling profiler, and what it found

The limit above ("no way to attribute time inside these files") is gone. `dar_profile_start` /
`dar_profile_stop` sample the game thread from a second thread - suspend, unwind with
`RtlVirtualUnwind`, resume - and symbolize once at the end from the PDBs. `dar_profile_callers
<symbol>` answers "who called that?" from the same samples, three frames deep.
`tools/qa/optimization/Run-Profile.ps1` drives it on the rig.

Rules the sampler obeys, because getting them wrong hangs the game: it never allocates while the
target is suspended (a container that grows there can take a lock only the frozen thread can
release), the unwind is wrapped in SEH because a stack caught mid-prologue leads anywhere, and the
run uses `-always_active` so it does not measure the unfocused-window throttle.

First profile, l01_escape, 1753 objects online, 23734 samples at 1 kHz:

| | self | what it really is |
|---|---|---|
| `CDetailManager::hw_Render_dump` | 11.2% | grass instancing |
| `CDetailManager::IsPartVisible` | 9.3% | one frustum test per part |
| `VCRUNTIME140!_NLG_Return2` | 3.6% | **not** exceptions - see below |
| `CInifile::Load` | 3.9% incl | **scripts re-parsing .ltx per frame** |
| LuaJIT GC | ~5.9% | `gc_sweep`, `gc_traverse_tab`, `atomic` |
| `str_container::dock` | 1.5% | string interning, 87% of it from `CInifile::Load` |

**What the caller view was worth.** `_NLG_Return2` reads like C++ exception machinery and would
have sent this round hunting for something that throws every frame. It is 69% called from
`hw_Render_dump` and 11% from `CSkeletonX::_Render`: unsymbolized VCRUNTIME reached from render
loops, i.e. memcpy with no public symbol next to it. Nothing throws.

### Landed

1. **Script ini parse cache.** `CInifile::Load` was 3.9% of the thread and 99.6% of it came through
   luabind constructing a `CScriptIniFile` - Lua calling `ini_file("...")` from update handlers,
   re-tokenizing a whole file and re-interning every key and value each time. The parse is cached
   per resolved path and copied out, so each object keeps writable sections of its own (Lua can
   call `set_readonly(false)` and `w_string()` on one, and must not reach another script's copy).
   Afterwards the profiler finds no sample in `CInifile::Load` at all, and `dock` leaves the top of
   the list with it.
   The trap worth remembering: lookups go through `m_sectionIndex`, not through `sections()`, so
   replacing DATA wholesale makes every section silently stop existing. The rig said so with a
   fatal on the first save load. `CInifile::rebuild_section_index()` exists for this.
2. **Per-slot visibility cache in `CDetailManager`.** A slot reaches the render lists once per
   object id per wave group, and each of those parts repeated the identical frustum test against
   the identical bounds. Cached on the slot, stamped once per render entry where the frustum
   changes: **9.3% -> 7.0%**.

### Tried and rejected here too

- **Bounds by value inside `VisiblePart`** instead of by pointer, to kill the pointer chase:
  **worse, 11.1%**, because it tripled the size of the array the visibility loop walks.
- **Explicit SSE stores for the constant-buffer write**, on the theory that the memcpy under
  `hw_Render_dump` was those four `Fvector4` assignments: no change outside the noise band, so it
  did not ship.

### Stage 7, second pass

Two more things the profiler settled, and one it closed off.

3. **`smart_cast` was falling back to `dynamic_cast` wherever the source was `IGameObject*`.**
   `_RTDynamicCast` is 2.6% of the game thread. smart_cast has a fast path - a virtual `cast_*()`
   per type pair, declared in `smart_cast.h` - but every declared pair names `CGameObject` as the
   source. A handler that takes an `IGameObject*` matches none of them, so each test is a real
   RTTI walk. `CCustomZone::feel_touch_contact` and `CPda::feel_touch_contact` are the two largest
   single contributors and run per touched object per frame; both now convert to `CGameObject*`
   once, through the one pair that is specialised, and everything after that is back on the fast
   path. Honest accounting: those two sites are about a tenth of the 2.6%, so roughly 0.25% of the
   thread - below what this rig can measure. They ship because they are strictly less work with
   identical results, not because a number moved. The other two thirds of the RTTI cost is a long
   tail of sites at 0.1-0.3% each, each a type pair that has no `DECLARE_SPECIALIZATION` and so
   reaches the `dynamic_cast` fallback at the bottom of `smart_cast_impl1.h`.
   (An earlier note here guessed that `smart_cast<const T*>` misses a specialisation declared for
   `T`. That guess was wrong and is corrected rather than quietly deleted: `smart_cast` strips
   const with `std::remove_const_t` and forwards to the non-const path, so a const cast is as fast
   as its non-const twin. Checking beat assuming.)
4. **A dense side table for the detail visibility answers** - stamp plus result in one `u32` per
   slot of `cache_pool`, replacing the stamp that lived inside the `Slot` - **bought nothing**
   (7.30% against the 7.01-7.55% band the slot version already measured). The remaining cost is
   the number of parts walked per pass, not the layout of what is read per part. Reverted.

**Where the grass actually stands.** `hw_Render_dump` 11.5% + `IsPartVisible` 7.4% + the memcpy
under them (69% of `_NLG_Return2`, ~2.7%) is about 21% of the game thread, and the structural
redundancy in it is now gone. What is left is the cost of walking tens of thousands of instances
across the main pass and the shadow passes. Taking that further is a redesign - GPU-side culling,
or fewer passes - not an optimization, and it would have to answer to the rule that a swaying
plant's shadow sways with it in every shadow map.

**Lua is the other fifth and is not the engine's to spend.** `luabind::detail::pcall` is 19.6%
of the thread: 56% of it is `CScriptBinderObjectWrapper::shedule_Update` - the mod's per-object
update - and 34% is `CScriptPropertyEvaluatorWrapper::evaluate` called by the GOAP planner. LuaJIT's
own GC is another ~5.5%. The engine drives none of that per-frame itself (the `lua_gc` step in
`script_process.cpp` is DEBUG-only), and tuning LuaJIT's GC pause trades exactly the low-2GB
headroom that the arena work in `DEPENDENCIES.md` exists to protect. Left alone deliberately.

### Stage 7, third pass - the renderer

5. **The cheap test was behind the expensive one in the grass loop.** `hw_Render_dump` ran the
   frustum test first and the shadow-distance test second, so in a shadow pass every part beyond
   the grass shadow radius paid for a six-plane frustum walk before three subtractions rejected
   it. Swapped. `IsPartVisible` fell from **7.35% to 1.05%** of the thread, and `CDetailManager::
   Render` inclusive from **24.06% to 21.94%** - the work moved into the distance test rather than
   vanishing, but a large part of it stopped being done at all. The thread now idles 3% where it
   idled 0.4%, which is the frame getting cheaper against the cap. Two independent `continue`s,
   so the order between them carries no meaning: Tier A.
6. **`set_Constants` resolved `"s_base"` by name on every constant-table switch.** A string search
   through the pass's constant table, on the hottest state change the backend has, for an answer
   that depends only on the table. Resolved once and cached on `R_constant_table`, dropped by the
   only three things that can change it (`clear`, `parse`, `merge`). `R_constant_table::get` fell
   from **1.55% to 0.34%**. The other by-name lookups in the renderer are all in one-time setup.

**Checked and found not worth touching in this pass:** `ZoneScoped` is a no-op here (Tracy is not
compiled into this configuration, so the macro costs nothing in the recursive dsgraph walk);
`CKey BK[4][16]` in `LL_BuldBoneMatrixDequatize` is a POD array, so the ~1.8 KB of stack per call
costs a stack-pointer adjustment and nothing else - the 1.4% there is the dequantisation itself.

**Where the game thread stands now**, by area, on the same save: grass ~19%, the rest of the
renderer ~15%, Lua and LuaJIT ~11% self (19.6% inclusive through `pcall`), driver ~6%, RTTI ~3%,
collision and spatial ~2.7%. The remaining renderer cost is spread across `R_dsgraph_structure`'s
recursive static walk (~2%) and the backend's state changes (~4%), with no single redundancy left
of the kind the last three passes removed.

### Stage 7, fourth pass - the grass upload, and a frame rate to argue with

Every number above is a share of the game thread. A share can fall because the work got cheaper
or because something else got dearer, so this pass added the one measurement that cannot be read
two ways: `qa_profile.lua` now counts frames across the sampling window and prints the average
frame rate, and takes a screenshot at the end so "the renderer got cheaper" can be checked against
what it drew. Same save, same 30 seconds, same rig, uncapped (`rs_fps_limit 0`, `rs_v_sync off`).

7. **The dump chased a pointer per blade to copy 64 bytes out of the middle of a struct.**
   `hw_Render_dump` walked `SlotItemVec` - a vector of `SlotItem*` - and copied each instance's
   four cached constant rows into the mapped buffer. The pointers are in draw order; the
   `SlotItem`s they point at are scattered across the slot pool, so every instance was a cache
   miss, tens of thousands of them per pass, three passes plus the shadow cascades. The rows are
   now built where their inputs change (`UpdateVisibleM`, once per slot per 15-30 frames) into a
   packed `InstanceRows` array beside `r_items`, and the draw loop is a `memcpy` of batch-sized
   runs. `cached_out`/`cache_valid` leave `SlotItem` entirely, which also removes a branch per
   instance per pass. **66.83 -> 69.40 FPS (+3.8%)**; `hw_Render_dump` self 15.16% -> 7.85% with
   the copy moving into `memcpy`, `CDetailManager::Render` inclusive 21.34% -> 18.72%.
8. **The instance array shared a constant buffer with everything else the pass sets.**
   `dx11ConstantBuffer::Flush` re-uploads the WHOLE buffer on every flush - `D3D_MAP_WRITE_DISCARD`
   leaves anything not written undefined, so a partial upload is not an option. With `array` in
   `$Globals`, every batch of 61 instances re-uploaded the seven per-pass constants and the header
   with it. `array` now lives in its own `cbuffer DetailInstances`, so the per-batch flush carries
   instance data and nothing else, and `$Globals` flushes only when one of its constants actually
   changes. **69.40 -> 70.40 FPS.**
9. **`AccessDirect` hands out raw bytes, so `Flush` cannot know whether they changed.** It used to
   find out with a `memcmp` of the dirty range against the committed copy on every flush - for the
   detail dump, comparing one batch of instances against the previous, unrelated one. The buffer
   now marks itself known-different where the pointer is handed out. This is the only caller of
   `AccessDirect` in the engine.
10. **A detail shader whose instance array is smaller than the batch used to write through a null
    pointer.** `AccessDirect` returns null when the request runs past the array; release built
    `VERIFY` out and wrote anyway. It now skips the pass. A mod shipping its own detail shader is
    a real case, and this is what it would have hit.

**Tried, measured, rejected (again).** The 61-instance batch comes from the DX9 vertex register
file - 256 registers, four per instance, minus a ten-register header - and has nothing to do with
DX11, where the only bound is the shader's own array. A larger array was the obvious next step:
fewer draw calls, fewer flushes. It is slower, monotonically. **61 -> 70.40, 256 -> 68.55,
512 -> 67.14 FPS.** The reason is the full-buffer upload in point 8: a batch of 512 pays for 512
instances' worth of bytes whether or not the slot group has 512 blades in it, and the groups are
nearer 90. The draw calls the bigger batch saves are cheaper than the bytes it wastes. The engine
keeps `hw_BatchSize`, the probe ladder that went with the experiment is gone, and this paragraph
is here so the next person does not spend the afternoon finding it out again.

**Where the frame stands after this pass:** 66.83 -> ~70 FPS on `l01_escape`, **+4.6%**, from four
changes in two files and two shaders. The screenshot next to each profile
(`<label>.jpg` beside the profile's text) is how the claim is checked, not how it is made.

### Stage 7, fifth pass - the constant-table switch

`CBackend::set_Constants` runs on every pass change the renderer makes, which is thousands of
times a frame, and it did two things from scratch each time that depend only on the table it was
handed.

11. **It walked the whole constant table looking for setup handlers.** One refcounted handle per
    entry, dereferenced to read a field that is almost always null, for a set of constants that
    changes only when the table does. The table now keeps the list and `set_Constants` iterates
    it directly.
12. **It walked fourteen constant-buffer slots per shader stage, six stages, to rebind two.**
    Fourteen is what the API allows; a shader binds one or two. The binding layout now carries
    its own extent, the backend remembers the extent the previous table left behind, and the loop
    covers the union of the two - which is exactly what can have changed.

**70.40 -> 70.91 FPS**, `set_Constants` self 2.54% -> 1.75%, and `UpdateConstantBuffers` off the
board entirely (it was 1.40%).

**The bug this round taught something.** The handler list was written as a lazy cache first,
filled on first use, the same shape as the `s_base` cache from the third pass. It crashed on the
rig inside `set_Constants` - **on a task worker**, under `render_sun::render`. The sun cascades
render on several threads against one shared `R_constant_table`, so two of them filled the same
`xr_vector` at once. Both caches are now built where the table changes - `clear()`, `parse()`,
`merge()` and `CBlender_Compile::r_Constant`, all of which run while shaders load, single
threaded - and the getters are plain reads. The `s_base` cache had the same latent race; a single
aligned pointer write hid it. Lazy caching is not safe on anything a render task can reach.

### Stage 7, sixth pass - three copies of the same bytes

`dar_profile_callers` on the unsymbolised `VCRUNTIME140!_NLG_Return2` - which is `memcpy` -
answered the question the fourth pass left open: **9.05% of the thread, 85.6% of it under
`hw_Render_dump`.** Per batch of 61 instances the same 3904 bytes were copied three times: by the
dump into the constant buffer's CPU shadow, by `Flush` out of the shadow into the mapped GPU
buffer, and by `Flush` again into the committed copy kept for a change comparison.

13. **A constant buffer with exactly one member is now written straight into its map.** One
    member is what makes `D3D_MAP_WRITE_DISCARD` safe: there is nothing else in the buffer for
    the discard to throw away, so the caller's bytes are the buffer. The gate is
    `m_singleMember && (already mapped || nothing has written the shadow since the last flush)`,
    which a shared `$Globals` - what a mod's own detail shader would give us - fails, falling back
    to the shadow path unchanged. `Flush` is the unmap, and it runs before every draw; the detail
    dump also flushes explicitly at the end, because a pass whose parts were all culled maps a
    buffer and then draws nothing. **memcpy 9.40% -> 6.77% of the thread.**

**About the frame rate.** Two runs of the *same binary* measured 69.11 and 70.91 FPS, so a single
30-second run on this rig carries about +-1.3%. Everything claimed above that band (the packed
rows at +3.8%, the batch-size ladder at -2.7% and -4.6%) is real; a half-frame difference is not
evidence of anything. Where a change is smaller than the band it is reported as what the profile
measured - a share of the thread - and shipped because it is strictly less work, not because the
frame rate moved. This one removes two of three copies of every byte of grass the GPU is shown.

### Stage 7, seventh pass - the accelerator the engine ships switched off

`_RTDynamicCast` had been sitting at ~3% of the game thread since the first profile, spread over
dozens of call sites, and every attempt to attribute it to a missing `DECLARE_SPECIALIZATION`
came back wrong. So the fallback itself was instrumented: a deprecated function template called
from `CSmartMatcher::smart_cast<Loki::NullType>` makes the compiler name both types of every cast
that misses the table. A full rebuild of xrGame printed **nothing**.

The reason is one line in `src/xrGame/CMakeLists.txt`:

```cmake
target_compile_definitions(xrGame PUBLIC DECLARE_SPECIALIZATION PURE_DYNAMIC_CAST ...)
```

`PURE_DYNAMIC_CAST` is `#define smart_cast dynamic_cast`. **Every smart_cast in xrGame, xrEngine,
xrUICore and xrPhysics is a plain RTTI walk**, and has been since the OpenXRay import - the
accelerator the original X-Ray shipped with has never run in this engine. `DECLARE_SPECIALIZATION`
next to it is why: defined for the whole target it makes every translation unit *define* the
specialisations instead of declaring them, and the link fails - so `PURE_DYNAMIC_CAST` had to be
there to switch the whole thing off. Neither define is needed. `smart_cast.cpp` includes the
header twice on purpose, and the first include leaves `DECLARE_SPECIALIZATION` defined as the
macro that switches the second one to the defining form.

**But the table had decayed while it was out of the build**, which is exactly what one would
expect of a type table nothing compiles. A script of the day read the class
hierarchy and every definition of every cast method, and asked the only question that matters: does
every class that derives from a declared target resolve that method to an unconditional `this`?
Three pairs of 65 do not, and all three would have been silent wrong answers rather than slow ones:

| pair | what disagrees |
| --- | --- |
| `CInventoryOwner` from `CGameObject` | `CBaseMonster::cast_inventory_owner` returns null in Call of Pripyat mode - which Dead Air is - while `dynamic_cast` succeeds. 18 monster classes. |
| `CAttachmentOwner` from `CGameObject` | monsters are one through `CInventoryOwner` and never override it, so `CGameObject`'s null wins. 18 classes. |
| `CFoodItem` from `CInventoryItem` | nothing in the tree returns `this` from `cast_food_item`; `CEatableItemObject` returns 0. `CBottleItem` is a `CFoodItem` and would stop being one. (Both are kinds of `CEatableItemObject` since - `item_kinds.h` - and nobody casts to either: the method is gone.) |

Those three are out of the table with the reason written next to them, and take the RTTI walk -
which is what the game does today, so their behaviour is unchanged. The other 62 are on.

**Checked three ways before shipping.** The static check above; a Release build that ran *both*
paths for every cast in the game and logged any disagreement, over 45 seconds of `l01_escape`
(1753 objects online) - **none**; and the same build spawning a new game, 22958 spawn points and
27415 A-Life objects through the whole `CSE_*` serialisation path - **none**. The audit is not in
the shipping build; the checker is, as a tool, because a table like this decays quietly.

14. **smart_cast resolves 62 type pairs through a virtual call instead of an RTTI walk.**
    (1.7.0: the table of pairs is gone. `src/xrCore/smart_cast.h` remembers for each
    pair of types which vtable gave which offset, so every pair of the engine has the short way, the
    walk runs once a dynamic class, and `PURE_DYNAMIC_CAST` and the lists of specialisations no longer exist.)
15. **The static-geometry cull took a square root per visual per context per frame.** Both sides of
    the comparison are non-negative, so it squares instead. `add_leafs_static` 1.65% -> 1.45%.
16. **The animation key lookup did an integer divide per bone per blend per frame.** `frame % count`
    where the blend has already wrapped `timeCurrent`, so the frame is inside the clip on every
    tick but the one that wraps. A branch the predictor gets right instead.

**70.91 -> 72.78 FPS.** `_RTDynamicCast` and `_CxxUnregisterExceptionObject` - which was the RTTI
machinery, not exception handling - are both off the profile. The thread idles 2.86% where it
idled 1.63%.

17. **The detail dump resolved seven constants by name per object per pass.** They belong to the
    element's constant table and move only when the element does, and detail objects share
    shaders, so one remembered table answers for most of them. `hw_Render_dump` 8.03% -> 7.45%,
    `R_constant_table::get` off the board. **73.38 FPS.**

**Left alone on purpose.** `R_constants::queue_for_flush` (0.51%) searches the dirty list instead
of trusting the buffer's own flag, and the comment above it says why: the flag desynced from the
list once and every draw after that read stale GPU constants - the lamp blackout. The list is
sixteen pointers. A generation stamp would make it O(1) and could put the bug back; the half a
percent is not worth it. (1.7.0: there is no list any more. `ConstantCache` has a bit per buffer of
the table in use, and all of them are set when a table comes into use, when a frame ends and after
another hand had the context - a flag has nothing to fall out of step with.)

## Stage 8 - the threads (November 2026)

Measured on `l01_escape` (R5, 1440p, DLSS balanced), every thread of the process and then the game thread by line:
**2 cores of 16 busy, the GPU at 100 %**. The game thread holds a 20 ms frame like this: 4 ms waiting for the GPU at
the sync point, 4.5 ms of simulation (2.5 ms of it Lua), the rest the render in many small pieces. What shadows draw
was on the workers already. Nothing below changes the frame rate while the GPU is the limit, and that is expected:
old and new builds alternated on one save measure the same (50.17 against 50.19 FPS, GPU frame 19.8 ms both).

- **AI vision** (`Perception::Sight`, `NPC_AI.md` "Sight") runs beside the picture, many eyes at once: a body that is
  looked at is posed once a frame for all of them, before their rays. `mt_ai_vision 0` keeps it on one thread. On the
  game thread it was two to three percent.
- **The grass's compute groups** and **the ray tracing's moving objects** are built on workers from `Calculate`.
- **The main view's moving objects** record on deferred contexts from 64 draws up, split by object (a model's parts
  share its previous pose). Under that the lists cost more than they save: 30 draws took the game thread 0.4 ms instead
  of 0.2 ms. Particles stay on the immediate context: their few draws are sorted.
  `r__mt_dynamic 0` is the switch. The context pool grew to twelve for it.
- **The task manager** wakes a worker only when one sleeps (`SetEvent` was a system call per task) and pauses in its
  spin.
- **The vegetation's frame walk** (`frame_pick`) runs on the workers, each run into a sink of its own. The records are
  given out afterwards in the walk's order, so the frame comes out byte for byte the single-threaded one (a hash of both
  matched on DirectX 11, DirectX 12 and Vulkan when it was made). The game thread's wait for it went from 0.74 ms to 0.10 ms. `r__veg_mt 0` is the switch.
- **The submit thread.** Closing the immediate list, the queue submissions, the frame fence's signals and the present
  leave the game thread through one FIFO (`Vulkan/Core/submit_fifo.h`), in call order. The game thread reserves the
  fence value and goes on. `Present` and `Submit` took 0.8 ms of it and take 0.1 ms now. Frame generation keeps
  everything on the render thread: it owns the queue order and presents from its own thread (`SwapChain::PresentNow`).
  `r__submit_thread 0` is the switch.
- **The main view's statics** without trees record on four deferred contexts, whole passes in their sort order, so the
  G-buffer gets the same draws in the same order. The moving objects record in the same section and their lists wait
  for their old place after the statics, the trees and the cluster second pass. A worker closes each list. The game
  thread still records its share, which leaves 0.2 ms of gain. `r__mt_static 0` is the switch.

Together the game thread's idle share at the sync point went from 11.7 % to 18 %, about 1.3 ms of a 20 ms frame. With the
GPU as the limit that shows as waiting, not as frames: 48.7 FPS without these threads, 49.0 with them, in one session.

**Left alone on purpose.**
- *Lua.* One VM, and every mod assumes it. The collector ran on a worker once and its finalizers crashed the game
  (`Level.cpp`, the comment over `script_gc`). No worker runs the offline life either: `CALifeUpdateManager` has its turn of
  the scheduler on the primary thread, scripts and all. What reaches the scripts from beside the picture is `net_Update`, for
  a server class made in Lua reads the state of its object. (1.7.0: so the steps of the collector stand in the End phase,
  when nothing else runs; `LUA_RUNTIME.md`, "A frame budget".)
- *The vegetation's lamp shadows* (`da_veg_lights_prepare`, 0.15 ms). Measured through the same sinks as the frame walk
  they took the game thread 0.3 ms: a few lamps do not pay for the sinks and the merge.
- *The bones' global lock* and *`Feel::Touch`.* The lock also serializes the physics callbacks; the touch callbacks go
  into game logic and scripts.
- *A render thread overlapping the next simulation.* It would draw objects scripts are free to delete.

**Traps of the measurement.** The snow cover differs from load to load of the same save: 1 ms of GPU, -2 FPS, so read
`snow_prep` in the `[gpu]` line before believing a difference. A long session throttles the laptop: compare builds
alternating, on the same minute, not against an hour-old number.

## Stage 9 - the whole engine at once (December 2026)

Everything before this was a change inside the architecture of 2007. This stage changed the architecture: one program
instead of eighteen libraries, one platform, today's language, containers and threading, and no code nobody runs. The
measure is the processor's time of a frame and the process's memory, not the frame rate: at the player's settings the
card is the limit, and a frame that costs the processor less leaves the card's driver, the scripts and a weaker
processor more room.

| | before | after |
|---|---|---|
| processor, a frame of the game thread (`l01_escape`, 1440p, Extreme, RTX Ultra) | 9.6-10.4 ms | 6.7-6.9 ms |
| the engine's own heap in play | 1094 MiB | 698 MiB |
| the heap's peak while a level loads | 5278 MiB | 1983 MiB |
| committed at most by the process | 9775 MiB | 7318 MiB |
| the program | 18 libraries and an executable, 34.7 MB | one executable, 24.9 MB |

**The program.** All modules are linked into `xrEngine.exe`. A call between them was a call through an import table that
no optimiser crossed; link-time code generation sees them all now, and the exports - eleven thousand decorated names -
are gone. What scripts call is registered in Lua and did not change. The Release program is laid out by a profile
(`tools/build/train_profile.ps1`): two runs of a scenario over two saves say which branches are taken and which
functions stand together. The counters are the fast ones (`/FASTGENPROFILE`): with the exact ones sixteen threads fight
over the same lines of the cache and a level loads for seven minutes instead of forty seconds. `pgomgr /summary` over
the profile lists every function by the instructions it ran, a better map of what to look at than any sampler; it found
three of the points below. The linker writes into the profile it reads, so it works on a copy: otherwise every build
would link again.

**Removed:** other platforms and compilers, multiplayer, the level editors' hooks, Direct3D (its own stage), Loki, the
fallback paths of old instruction sets that no x64 processor lacks, three XML layers over one parser.

**Threads.** One task manager with a queue a worker, waits on addresses instead of kernel objects, and the engine's
locks over `SRWLOCK`. A parallel loop costs no allocation.

**Containers.** Hash maps are open-addressed (`xr_flat_hash_map`), small ordered maps are sorted vectors, delegates are
two pointers without a heap, interned strings lie in blocks. A map whose order a script or a save can see kept its order.
The containers' allocator had a `construct` and a `destroy` of its own, so every copy and every end of a vector went
element by element, a billion times in four minutes; without them the library copies plain memory.

The allocator (mimalloc) keeps no statistics and takes no samples: nothing reads them.

**The file system's index** is one sorted table with the names in one block; it was a tree of heap nodes, a string each.

**Memory.** What an object owned for its rarest case is made by its first use: the path searches' tables, the module
composer's cross tables, the ini of an object without custom data (520 bytes of path in every one). What only the load
needs goes after it: the level graph's builders, the ground's and the snow's working grids, the upload pages, the
interface's off-screen targets, the loading screen's pictures, XeSS when it is not the upscaler.

- *The visited nodes of a path search* are a hash table of 128 thousand slots, invalidated by the search's number. It was
  an array over every node of the level, twelve megabytes for each of the ten engines, and a search touches a few
  thousand of them all over it.
- *The SpeedTree models* are made into their meshes by the task that reads them and streamed into the shared buffers. All
  105 were read, then all packed, then joined, then copied for the upload: five gigabytes at the peak of a load for the
  720 MB that reach the card.

**Collision.** The tree over a level's triangles was a library of 2001 (OPCODE): two branches a node, forty bytes each,
two pointers among them. It is the engine's own now (`xrCDB_tree.h`): four branches a node, their boxes on an 8-bit grid
in one line of the cache, tested four at a time, the closest first for the nearest hit. A ray over 1.5 million triangles
takes 3.1 us instead of 7.5, the tree 43 MB instead of 57. The answers were held to the old tree's (every hit of
120,000 rays is the same triangle, but for faces that lie in each other) and to every triangle tested one by one (boxes,
frustums). It is built in parallel in under a tenth of a second, so the cache of built trees on the disk - 230 MB a
level, read and summed at every load - is gone, and the engine takes the player's old one away.

**Command recording.** A list keeps one record for a texture it only reads, instead of one for every mip and layer, and
hands one requirement to the main list. A path search looks up its worker's access mask once, not at every neighbour.

**The game's Lua binding.** A bound function's record went from a tree of heap objects to one block, and a call that
throws nothing sets up nothing.

**Long ways.** A way farther than a slice of a search sees (`Nav::Search::Slice`, 8192 nodes) used to be one piece of work of
its frame: up to 65,500 nodes, then the plan, then every leg. By the measured 0.24 us a node that is 16 ms before the plan
begins, and the frame waited for it. It is a slice a frame now, the plan one of them, and what a restrictor's border makes
of the clusters it crosses is cut once for every way that minds it instead of once a plan. `nav_bench.lookups_paths_and_covers`
prints what a way costs in all, its longest slice, its slices, and its length against the way found node by node. These
figures are not taken yet.

**Ways under an alarm.** A shot among sixty people or a blowout has many ask for a way in the same second. By the code this
costs the game thread little: a question is a push into a queue and an answer a swap of arrays, and how many are asked in a
frame is held down by the budget of the thinking (`CSheduler`), since a way is asked for after a turn has set its goal. The
searches run beside the picture, a slice each a frame, and nothing bounds their sum: sixty whole slices are 120 ms of all
workers together. No search is shared between people, for three reasons:

- they hardly ever go to one place. A job of a smart terrain belongs to one person and has a path of its own, so have a
  cover and a place in a squad; only the leaders of squads on the way to one smart terrain have one goal;
- a field from the goal (`crowd::Ways`) has no direction to go by. Over open ground it sees every node of a disc, some
  64,000 within 100 m at cells of 0.7 m, where a search towards a goal sees some hundreds;
- each search has its own closed nodes: the restrictors of its creature and the obstacles that creature has met.

What can still show in a frame is searched on the game thread: who runs into an obstacle has his way anew in that very call
(`stalker_movement_manager_obstacles::rebuild_path`), up to 2048 nodes and a search of up to 4096 round the obstacle.
`tools/qa/water/mass_alarm.lua` measures all of it: the longest frame, the thinking and the searches in ten seconds of calm,
after a shot and as a blowout begins. The figures above are reckoned from 0.24 us a node; the scenario has not been run yet.

**What the processor can do at once.** The hot functions of the profile were gone through one by one: a better order of the
data first, then SSE2, and AVX2 and AVX-512 where they were measured to gain (`src/xrCore/Simd/Kernels.h`,
ENGINE_ARCHITECTURE.md, "Instructions a processor may lack"). Measured on an i7-11800H in loops of their own, old code beside
new over data like the game's; one figure where one code serves every processor:

| What | Before | SSE2 | AVX2 | AVX-512 |
|---|---|---|---|---|
| sixteen boxes against a view, ns | 114 | 35 | 23 | 15 |
| sixteen shared casters of a lamp against its view, ns a caster | 2.7 to 17 | 0.8 | 0.4 | 0.4 |
| a group of 64 leaves against a view, ns | 40 | 36 | 24 | 22 |
| the same by distance, ns | 40 | 41 | 23 | 15.5 |
| the nearest triangle of a ray (2.2 million), ns | 2072 to 2322 | 1585 | 1417 | |
| every triangle of a ray, ns | 3839 to 4371 | 2630 | 2243 | |
| the air above a level, ns a triangle | 263 to 337 | 77 | 59 | |
| transparency of an interface picture, ns a pixel | 3.05 | 0.88 | 0.58 | 0.41 |
| archives (LZO), MB/s: textures, texts | 1425, 796 | 2623, 1853 | | |
| loudness of a sound, ns a sample | 11.5 to 17.3 | 4.4 to 5.6 | | |
| bindings and descriptor sets of a draw, ns | 548 to 571 | 285 to 313 | | |
| constants of a draw, ns | 30 | 16.5 | | |
| the sector of a thing, ns | 525 | 65 | | |
| the frame of a skinned vertex, ns | 60 | 10.7 | | |
| order of the contacts of a step, 702 points, us | 32.1 | 6.4 | | |
| the seam of a looped motion, us a clip | 612 to 624 | 364 to 371 | | |

In the game, at 1440p Extreme, Release with a profile, medians of 100 frames of `dar_trace`, the engine of before and of
after by turns, two pairs on the meadow and one on the square:

| milliseconds of a frame | meadow, before | after | square, before | after |
| --- | --- | --- | --- | --- |
| the main thread, without its wait for the graphics | 7.9 to 8.6 | 6.5 to 7.2 | 6.5 | 5.9 |
| of it the picture | 4.0 to 4.2 | 2.8 to 3.1 | 2.8 | 2.6 |
| the grass's cells, on the tasks | 2.3 to 2.5 | 0.6 to 0.7 | 1.9 | 0.6 |
| the sun's shadows, on the tasks | 2.1 to 2.2 | 1.1 to 1.2 | 1.9 | 1.6 |

The frame rate stays what the video card gives, 61 to 63 and 74 to 75 a second. The recording of the commands (2.0 to 2.1)
is where it was. The grass asked the view about its slots one by one
and copied its groups by `vector::insert`; now sixteen slots, and sixteen groups of slots, are one question, and a group is
written where it stays.

Tried and dropped, as nothing was gained: AVX for the peaks of a sound, AVX-512 for the tree of triangles and the air above
a level (their kernels stop at AVX2, whatever the processor has), an early refusal of what the occlusion buffer clips.
Jolt stays at SSE2: it would have to be built, with all that includes it, once for each level, and a step of the physics would
no longer be the same on two processors.

**Not done, on purpose.**
- *Compressing the game's textures.* 6.35 GB of the content are ours and lie uncompressed in the archives; zstd would
  take about 1.9 GB off the disk, cost every load the unpacking and every player the download again.
- *The driver's mirror of video memory.* The process's commit counts every device-local allocation of an NVIDIA card a
  second time. It is not memory in use (a bare Vulkan program shows the same), and no device setting changes it.
