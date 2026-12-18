# SpeedTree models

A species may wear trees modelled in the SpeedTree Modeler beside its grown ones. The engine reads the Modeler's own
game export, `<model>.st9` (`tools/trees/FORMAT.md`, "SpeedTree model `.st9`"; `docs/dead-air/TREES.md`, "SpeedTree
models"): there is no converter. This folder holds what such a tree is made from.

| File | Holds |
|---|---|
| `recipes/<model>.json` | the tree: the whole SpeedTree project as text, in the form of the local SpeedTree tools' `spm.py` |
| `levels.json` | every species' levels of detail: how the Modeler thins the wood from level to level, and the triangles a level may hold |
| `leaf_flat.obj` | the leaf mesh: one blade over the texture square, two triangles (the fold along the midrib is the species' `fold`, shaded by the game) |
| `models.json` | per species the SpeedTree models it wears and the grown models they replace (`make_trees.py` reads it) |
| `build_st.py` | a recipe into a project and its `.st9`, with the levels' figures; ends with 1 on a model over its budget |
| `st9_info.py` | what the game draws of a `.st9`, level by level, and how full the crown is |
| `preview_textures.py` | the pictures a tree is shown with in the Modeler, made from the game's own layers |

## Building a model

    python -I preview_textures.py <assets>/work/trees/textures <assets>/work/trees/speedtree/tex
    python -I build_st.py recipes/que_rob_st1.json <assets>/work/trees/speedtree/que_rob --out <assets>/source/gamedata/meshes/da/trees
    python -I st9_info.py <assets>/source/gamedata/meshes/da/trees/que_rob_st1.st9 --cover <leaf layers' cover> <card's cover>
    python tools/trees/make_trees.py

The Modeler (10.2, a licence) and the local SpeedTree tools are needed (`SPEEDTREE_MODELER`, `SPEEDTREE_SPM` name them
elsewhere). The project is made anew from the Modeler's blank tree on every build, so the recipe is the whole tree; the
work folder keeps the project for a look in the Modeler. A recipe's texture paths are relative to the work folder.

## The levels of a model

- **The wood's levels are the Modeler's.** `levels.json` asks for five and thins the limbs from one to the next
  (`Dynamic LOD:Branches`, the length and radial segments); its `budget` is the triangles each may hold: 25 000 at the
  finest, then 10 000, 3 500, 1 200 and 500.
- **The foliage is exported at the finest level alone** (`Dynamic LOD:Leaves` falls to nothing after it), 100 000
  triangles at most. The game makes the foliage's levels itself (`docs/dead-air/TREES.md`): the leaves in the order of
  a rank, the shaded ones inside the crown first to go, each level the first share of them at a larger scale - single
  leaves near, the species' branch card on the kept leaves far away. `st9_info.py` draws the same levels.
- The Modeler's own thinning of the leaves is not used: its growth of the kept leaves (`Grow scale`) grows one leaf
  in twenty to five times its size and leaves the rest as they were.

## Rules of a model

- **The look is the species'.** The game draws the wood in the species' bark layers and every leaf in its leaf layers,
  with the species' year. The model's own materials only show it in the Modeler, and the textures the export writes
  are thrown away.
- **Leaves are single**, each on its twig: no cards with painted sprays. A leaf is the cut-out mesh of its material -
  `leaf_flat.obj` - so its texture coordinates are the layer's square: the material is two-sided, not atlased
  (`"Atlas": 2`) and has no colour variations (`"VariationAmount": 0`).
- **The leaf count is the cost, the leaf's size is what it buys.** A crown's cover follows the leaves' number times
  their area over the crown's own: half the leaves at 1.4 times the length hide as much. The largest model of a
  species holds 50 000 leaves at most; a smaller model fewer, by its crown's area.
- **Bones stay on** for every branch level (`Physics:Bones`): the engine works the sway of a limb out from them.
- **No straight limbs**: every branch level has noise and a jink, and no dead stubs stand out of the trunk.
- Lengths are feet; the file says the unit and the engine converts.

## A species from nothing

1. **The habit first.** A broadleaf that parts into limbs (oak, lime, maple, ash, willow): a short bole - 0.4 of the
   tree's height at most - then limbs in whorls of three round the trunk (`Generation:Interval:Count` 3 with a
   `Spiral`), and every order of branches nearly as long as the one it grows on (limbs 0.8 of the trunk, boughs 0.75
   of the limb, branchlets 0.6 of the bough). The dome is this structure's; a trunk that runs to the top as a leader
   gives a cone with a bare top, because the children of a thin whip are few. A tree with a leader (birch, alder,
   poplar, pine) keeps it and shortens the limbs upwards instead.
2. **The foliage on the outside.** Twigs of about a metre are the units that carry the leaves, twenty a twig, on the
   outer two thirds of the branchlets (`Generation:First` 0.35 and a `Frequency` profile that rises to the end); a few
   leaves stand on the outer part of the branchlets themselves. A leaf inside the crown is paid for at every level and
   seen by nobody.
3. **The models of a species cover its heights.** The engine gives a level's tree the model nearest in height and
   crown form and scales it by 0.6 to 1.4, so a species needs a model per size it grows to (the oak: 4.5, 9, 15 and
   21 m, and a second seed of the commonest), each a recipe of its own with a leaf sized to its crown. `models.json`
   names them and the grown models each takes the place of.
4. **Measure.** `build_st.py` ends with 0; `st9_info.py` says how full the crown is - the share of its body the
   foliage hides and the share that is a hole, from the side and from the ground, at every level the game draws.
   The Modeler's own game oaks measure 76 % hidden with 17 % holes (the hero oak, 25 076 triangles of wood and
   59 502 of foliage) and 68 % with 25 % (the desktop oak, 12 675 and 14 667); a model of the game is as full as the
   first or fuller: 70 % hidden or more, a quarter in holes at most. Look at it in the Modeler from two sides: the
   crown stands over its trunk, nothing hangs to the ground.
5. **Into the game.** The models into the assets' `source/gamedata/meshes/da/trees`, `python tools/trees/make_trees.py`
   for the species' `st_models` and `st_replaces`, then `tools\qa\Run-TreeModelQa.ps1 -Species <id>` on the QA rig:
   the cost against the accepted numbers and the pictures against the grown trees.

## What the numbers of a recipe do (measured)

- `Generation:Interval:Frequency` is nodes per ten feet of the parent's bearing stretch (`First` to `Last`), not a
  count: a shorter parent bears fewer children, so a change of one level's length changes every level below it.
  `Count` is the children of a node. A `profile` on it moves the children along the parent and costs about a seventh
  of them. Count the branches by the bones.
- `Generation:Interval:Spiral` turns each node from the one before; at 0 every child leaves its parent on one side
  and the crown stands beside its trunk. `Spread` is how far a node's children lie apart along the parent.
- `Spine:Shape:Gravity`: positive droops, negative lifts; 0.05 is already strong.
- `Spine:Orientation:Start angle`: 0.5 leaves the parent at a right angle, less is steeper.
- `Spine:Length:Absolute` of a branch template is not zero: set it to 0 where the length is a share of the parent's.
- `Random Seeds:Generation` of the tree generator is the seed of the whole tree: another value is another tree of the
  same recipe.
