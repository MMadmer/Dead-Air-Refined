# SpeedTree-model trees: the work plan

The pedunculate oak (`que_rob`) is the species the whole path is finished on: the model, the engine's drawing and
its cost, the tools and the checks. A later species is then a recipe and a config line, with no engine work.

This document is the brief of every participant. A package is done when its acceptance holds and the validator has
checked it; nothing is left for a later round.

## 1. Goal and acceptance

Measured on the QA rig (`D:\Games\Dead Air\_qa\lightdiag`, Vulkan, 1920x1080, Extreme, save `trees`, scenario
`tree_look`, `r__trees_species_pin que_rob`, July noon, sun on), the view 25 m forward of the save's eye:

| | frame, ms | trees, G-buffer | trees' sun shadows | trees, CPU |
|---|---|---|---|---|
| stock level trees (`r__trees 0`) | 11.9 | - | 0.5 | - |
| grown oaks (today's game) | 17.7 | 3.84 + 0.57 bend | 2.03 | 1.24 |
| the oak as a mesh, before this plan | 15.7 | 3.54 | 1.41 | 0.43 |
| **accepted** | **13.5 or less** | **1.0 or less** | **0.5 or less** | **0.5 or less** |

Where the mesh's time goes today: leaves 2.72 ms for 2.9 M triangles, wood 0.59 ms for 1.22 M; the cost is linear in
triangles (20 M triangles: 15.9 ms), so it is bound by vertices. 165 of 172 trees in the view stand at the last
level, because a mesh tree has no billboard.

The look that is accepted:
- The crown is full, as the Modeler's hero oak is or fuller: from the side and from the ground the foliage hides
  70 % of the crown's body or more and a quarter of it at most is a hole, at every level a view draws
  (`st9_info.py`: the body is the silhouette without its outer 0.3 m, the fringe one leaf deep; the oak the author
  called bald measures 58 % and 40 %, the hero oak 76 % and 17 %). The holes are the crown's fringe and the gaps
  between its limbs' masses; the inside is closed.
- Single leaves on their twigs wherever a leaf is 6 px or longer on the screen (a 17 m oak: to 62 m); farther, the
  species' branch card stands on the places of the leaves that are kept. Nothing hangs in the air; the limbs are
  crooked.
- No pop where a level, the billboard or a season changes; shadows follow the sway.
- The finest level of the largest model is 25 000 triangles of wood and 100 000 of foliage at most
  (`tools/trees/speedtree/levels.json`); the levels after it are the ladder of decision 2.

## 2. Decisions

1. **The engine reads the Modeler's own `.st9`** (`tools/trees/FORMAT.md`). No converter, no cache of a model on
   the disk.
2. **The wood's levels are the file's, the foliage's are the engine's.** A model is exported with five levels,
   the limbs thinned and coarsened by the Modeler (`tools/trees/speedtree/levels.json`, the same for every
   species; `build_st.py` lays it under a recipe and ends with 1 on a model over its budget). The foliage is read
   from the finest level alone. The engine orders the leaves by a rank - a hash of the anchor weighted by how
   shaded the leaf is, so the crown's inside goes first - and a level draws the first share of them at a scale
   that keeps the crown's cover. It is the ladder open-world games ship (Horizon Zero Dawn's trees: 10 000 /
   2 600 / 1 200 / 200 triangles and a billboard; each level a third to a tenth of the one before, cards of many
   leaves, the inside of the crown removed first, the kept foliage grown), with one difference this game asks
   for: the near levels are single leaves.

   The Modeler's own game oaks, exported and measured the same way (`samples/Games/Broadleaf`), are the yardstick
   of a finest level: the hero oak is 25 076 triangles of wood and 59 502 of foliage (cluster meshes, 1 840 m2),
   then 12 224 + 24 136 and 6 061 + 12 880; the desktop oak 12 675 + 14 667, 5 896 + 10 287, 2 923 + 7 195. Both
   keep the foliage's area from level to level. Their crowns measure 76 % hidden with 17 % holes (hero) and 68 %
   with 25 % (desktop). Both are a short bole (6.7 m of a 16 m tree) that parts into spreading limbs, each order of
   branches nearly as long as the one it grows on: the dome is the structure's, not the leaf count's.

   | level | on the screen (Extreme) | a 17 m oak, to | wood | foliage drawn | scale | a quad is |
   |---|---|---|---|---|---|---|
   | 0 | 520 px and taller | 28 m | 25 000 | every leaf, 100 000 triangles at most | 1 | a leaf |
   | 1 | 234 px | 62 m | 10 000 | 13.7 % | 2.4 | the species' branch card at the size of its picture |
   | 2 | 105 px | 138 m | 3 500 | 4.9 % | 4 | the branch card |
   | 3 | 47 px | the billboard | 1 200 | 1.9 % | 6.5 | the branch card |
   | 4 | - | - | 500 | 0.72 % | 10.5 | the branch card: the far cascade, the rain map |

   (The first ladder - leaves grown 1.67 on level 1, cards from level 2 at 4.8, 8.9, 15.5 - was measured and
   dropped: a card stretched to twice its picture and lit by its own facing made a crown at 30-60 m a mosaic of
   flat squares, while the same crown as life-sized cards is finer than the single leaves and costs fewer
   triangles.)

   A level's share is `c / scale^2`: `c` is 1 for leaves and the leaf layers' cover over the card's for cards, so
   the covered area is the same on every level. Between two levels the leaves the next one drops shrink and the
   kept ones grow (`s^2` runs from one level's to the next's by `(1 - m)^2`), each about its own middle; within
   the morph into the first card level a leaf turns into a card when the morph passes its own hash. A preset
   draws a share of every level's leaves (`st_leaves`: 0.5 on Minimum to 1 on Extreme) at a scale grown by
   `1 / sqrt(share)`. The Modeler's own thinning of the leaves was measured and is not used: it grows one kept
   leaf in twenty to five times its size and leaves the rest as they were, and its levels are four more copies
   of the foliage in the file.

3. **Past the billboard's distance a mesh tree is a billboard** of the trees' atlas, baked from the mesh; over the
   band the grown trees dissolve in, the mesh dissolves and the billboard rises.
4. **Shadows take coarser levels**: sun cascade `c` draws `min(view level + 1 + c, last)`, the farthest cascade
   the last level; local lights the view level + 1; the rain map the last level.
5. **A species names its SpeedTree models apart from its grown ones**: `st_models` (file names with `.st9`) and
   `st_replaces` (the grown models they stand for) beside `models`, which keeps every grown model. The DirectX
   renderers are frozen and read `models` as before; the Vulkan renderer leaves the replaced grown models out
   while every model of `st_models` reads, and keeps them when one is missing or refused.
6. **A leaf is the same leaf on every level**: its season orders, its texture layer, its mirror and its flutter
   phase come from its anchor, never from its index or its level.
7. **The oak is five models**: two old broad ones (two seeds of one recipe), a tall forest one, a small one and a
   young one. Every oak of a level is then a mesh, and the grown oaks stay only for the DirectX renderers.
8. **Ray tracing is not touched**: a tree in the ray tracing scene is its stock stand-in, whatever draws it.
   **A model carries wood and leaves**; an oak's acorns and catkins are not drawn.
9. **A model's file is 65 MB at most** (144 bytes a vertex is the format's); it packs to about 29 %.

## 3. Who does what

- **Validator** (the session that owns this plan): the architecture and the contracts, the oak's models, every
  run of the game and every measurement, the review of each package, the fixes a review or a run asks for, the
  commits and the deploys.
- **Agent A1** (Opus): package E1. **Agent A2** (Opus): package E2, after E1 is reviewed. **Agent A3** (Sonnet):
  package T1, beside E1 (no file in common).
- **Critic** (one pass, at the end): package C1.

Rules of every agent: no subagents, no git, no start of the game, no deploy; only the files its package names; the
DirectX renderers (`src/Layers/xrRender`) are never edited; code, comments and docs in formal English, comments
only where the reason is not obvious; new engine files carry the Grizzly MIT header; no dead code and nothing
temporary left behind; `tools/trees/make_trees.py` is not run (it rewrites the data sections of the docs); one
build at the end where the package compiles code; a short report: per task done or not, what changed where, the
one decision that is not obvious, what only the game can verify, the constants that are guesses.

## 4. Packages

### M1. The oak's models - validator

Files: `tools/trees/speedtree/` (`recipes/`, `levels.json`, `build_st.py`, `st9_info.py`, `models.json`,
`README.md`), the models in `D:\Games\Dead-Air-Refined_Assets\source\gamedata\meshes\da\trees\`.

1. `st9_info.py`: the crown's cover is rasterised with as many samples as a leaf has cells (a large leaf of a far
   level is not three points); it prints the hidden share and the holes per level and view.
2. `levels.json`: the limbs' thinning per level and the budgets; `build_st.py` exports the foliage of the finest
   level alone.
3. `que_rob_st1`: 0.27 m leaves on the crown's shell (the boughs and branchlets end at the crown's surface, the
   leaves stand along the outer branchlets; a shaded leaf inside the crown is a leaf every level pays for and
   nobody sees), the top as full as the sides, wood 25 000 at most, foliage 100 000 at most; cover as section 1
   asks.
4. `que_rob_st2` (another seed), `que_rob_st3` (tall, 22 m, a narrow crown from 7 m up), `que_rob_st4` (small,
   9 m), `que_rob_st5` (young, 4.5 m): recipes of their own, built and measured the same way; `models.json`
   names the grown models each stands for.
5. `README.md`: a species from nothing - the recipe's parts, the shared levels, the budgets and the cover, the
   build, the config line, the check on the rig.

Acceptance: `build_st.py` ends with 0 for the five models; `st9_info.py` (it draws the engine's levels) shows the
cover of section 1 on levels 0-3; the engine's load line names the same triangles and leaves.

### E1. The far field and the cost - agent A1 (running)

Files: `src/Layers/Vulkan/Render/da_trees.cpp`, `da_trees.h`, `da_trees_bake.cpp`, `da_veg.cpp`,
`da_veg_internal.h`, `xrRender_console.{cpp,h}`, the `da_tree_mesh*` shaders and what they share of `da_shrub_*`,
`docs/dead-air/TREES.md` ("SpeedTree models"), one sentence of `tools/trees/FORMAT.md`.

1. Billboards for mesh templates through the bake (living and dead looks, season jumps, the progressive bake).
2. The band: leaves leave by their hash, the wood by the far dither, the billboard's alpha rises; the fade is
   the instance's.
3. Shadow levels as decision 4; a tree that is a billboard in the view still casts.
4. A leaf's size on the screen (`px_w`) is the leaf's length, stored with its record, not each vertex's offset.
5. A far variant of the leaf vertex shader from level `r__trees_st_far` (default 2): no flutter, the motion
   vector from the sway alone.
6. Occlusion of mesh instances through the existing GPU cut, if its pieces allow it; otherwise a report of what
   is missing.
7. `r__trees_stats`: triangles per cascade and of the lights' lists, mesh trees standing as billboards; the load
   line with the milliseconds of the read and of the build.

Acceptance: both shader checks pass, the build ends with 0; on the rig the numbers of section 1 and the checks of
V1.

### T1. Tools - agent A3 (beside E1)

Files: `tools/trees/make_trees.py`, `tools/qa/Run-TreeModelQa.ps1` (new), `tools/qa/trees/tree_model_report.py`
(new). Nothing else.

1. `make_trees.py`, `models_of` and where a species' line is written: `models` holds every grown model again;
   a species named in `tools/trees/speedtree/models.json` also gets `st_models = <name>.st9, ...` and
   `st_replaces = <grown>, ...` (the union of its models' `replaces`). `models.json` becomes
   `{"<species>": {"<model>": {"replaces": [...]}, ...}}`; the oak's five entries are written by the validator.
   The script is edited and not run.
2. `tree_model_report.py <run folder> [<run folder> ...] [--budget]`: reads `log.txt` of `tree_look` runs. Per
   shot (`[qa] tree shot <n> <step>`) it takes the last `[gpu]` line before it and prints one table row: run,
   step, `frame`, `sun`, `trees`, `trees_bend`, `trees_bb`, `trees_cpu`, `lights`, and from the `SpeedTree
   models:` line of the same shot the trees and triangles per level. With two steps that differ only by
   `r__dbg_trees 512` it adds the trees' shadow cost (the difference of `sun`). `--budget` ends with 1 when a
   row without `r__dbg_trees` breaks section 1's accepted numbers. `--sheet <png>` lays the runs' shots of the
   same number side by side, each captioned with its run and step (Pillow). Logs to test it on:
   `D:\Games\Dead Air\_work\trees-st9\st9-cost1\log.txt` and `...\grown-base1\log.txt` (expected first rows:
   frame 15.703 / trees 3.537 and frame 17.707 / trees 3.841).
3. `Run-TreeModelQa.ps1 -Species <id> [-Out <dir>] [-Baseline <overlay folder>] [-Preset <name>]`: the species'
   check in one command. It writes `test` into `<rig>\modules\disabled.ltx` and removes it in `finally`, runs
   `Run-WaterQa.ps1` (`-Scenario tree_look -Save trees -ExtraArgs '-r6' -KeepShaderCache`, the species pinned by
   `-PreCommands`) once with the working tree's overlay and, when `-Baseline` is given, once with it, each with
   the plan `25;25|r__dbg_trees 512;25|r__dbg_trees 0|r__trees 0;0|r__trees 1;60;150` and a second run of the
   working tree with `qa_season_pin 285` on the steps `0;25;60`; then the report with `--budget` and the sheets.
   The rig is `D:\Games\Dead Air\_qa\lightdiag` and nothing else: a `-Rig` that is the live game is refused. The
   script is not started by the agent; its parser pass over the two logs above is the agent's test.

Acceptance: the report prints the two known rows; `pwsh -NoProfile -Command "[scriptblock]::Create((Get-Content
-Raw tools/qa/Run-TreeModelQa.ps1))"` parses; `python -m py_compile` passes on both Python files.

### E2. The species' contract and the foliage's levels - agent A2 (beside the rig runs of E1)

Files: as E1, plus `tools/trees/FORMAT.md` and `docs/dead-air/TREES.md`.

1. The species' reader (`da_trees.cpp`): `st_models` and `st_replaces` as decision 5; a `.st9` name inside
   `models` is no longer a SpeedTree model. A missing or refused model keeps the species on its grown models and
   says so once in the log.
2. `build_meshes`: the foliage of the file's level 0 alone; per leaf `exposure` (the mean of its vertices'
   ambient occlusion), `h` (FNV-1a over the anchor's 12 bytes) and `rank = h / 2^32 * (1.5 - exposure)`; vertices,
   records and indices written in the rank's order, so a level is a prefix of the foliage's run.
3. The ladder of decision 2 (`kStLeafScale`, `r__trees_st_card`, the preset column `st_leaves`), the morph between
   two levels, the card on a card level (the third entry of `leaf_tex`, the quad in the card's proportions and of
   the level's area) - in every pass: view, far, shadow, rain, bake. The leaf's size on the screen takes the scale.
4. A leaf's identity (season orders, layer, mirror, flutter phase) from a second hash of its anchor, the same on
   every level and in every pass.
5. What the ladder replaces is removed: the per-level foliage runs, the next level's length in the leaf's record,
   the foliage's next-level offsets.
6. The defects of E1 the validator's rig runs find, sent to the agent as they are found.

Acceptance: the checks of E1; on the rig a level change in autumn changes no leaf's state (V1.6); the statistics
line counts the triangles drawn.

### V1. Validation on the rig - validator

Every run through `Run-WaterQa.ps1` on the rig only, the weather read back from the log (`sun=` of the `[gpu]`
line near 3 ms; a run under another weather is repeated).

1. Cost: the table of section 1 again, at Extreme, Default and Minimum; triangles per level and cascade.
2. Look near, 25 m, 60 m, 150 m and past the billboard's distance, in July, on day 285 and in January, against
   the grown oaks' shots of the same camera and the reference of the original game's crowns.
3. The band and the levels: shots 2 m apart across each switch; no leaf or limb jumps, no brightness step
   between the last level and the billboard.
4. Mirrored placements (culling, bark direction), dead trees, young trees, the five models all present
   (`r__trees_stats`, `r__trees_probe`).
5. Shadows: each cascade and a local light; the shadow moves with the crown in wind.
6. Seasons: leaf-out, colour and fall go level by level alike; a billboard baked for the day.
7. Wind: sway of the trunk, the limbs and the leaves at three wind forces; the limb sway constants tuned.
8. Collision: `r__trees_probe` rays hit the trunk where the bark is; no stock crown left in the way.
9. Load: the trees' build time and the models' memory in the log, not above the grown oaks'.
10. Vulkan validation: a run with the validation layers, no message from the new passes.

A failed line is fixed at once: by the validator when it is a constant or a few lines, by A2 when it is structure.

### C1. The critic - one pass after V1

One agent of the highest rank reads the diff of the whole work with this plan and checks, in one pass: the
reader against corrupt files; thread safety of the lists; the grown trees and the DirectX renderers unchanged;
the atlas's room with many mesh templates; the shadow levels' edge cases (one and two levels); the fade's
packing; a leaf's identity; the config's fallback; the docs against the code; no dead code, no leftover key.
The validator fixes what it finds and verifies with a targeted run.

### D1. Delivery - validator

1. `tools/trees/make_trees.py` run once; `docs/dead-air/TREES.md`, `tools/trees/FORMAT.md` and
   `tools/trees/speedtree/README.md` state what the code does.
2. Commit of the stage in this repository (no push).
3. The build, the compatibility archive and the content bundle with the five models deployed to the rig, then to
   the live game (`deploy_live.py`, SHA check).
4. The report to the author: the shots of V1.2 and the table of V1.1.
