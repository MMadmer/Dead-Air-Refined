# SpeedTree models

The game's trees are modelled in the SpeedTree Modeler. The engine reads the Modeler's own game export,
`<model>.st9` (`tools/trees/FORMAT.md`, "SpeedTree model `.st9`"; `docs/dead-air/TREES.md`): there is no converter.
This folder holds what such a tree is made from.

| File | Holds |
|---|---|
| `recipes/<model>.json` | the tree: the whole SpeedTree project as text, in the form of the local SpeedTree tools' `spm.py` |
| `habits.py` | what a tree of each species is (`SPECIES`) and the trees it is modelled as (`SIZES`), and the fit that turns them into recipes |
| `shrub_habits.py` | the same for the bushes (below, "Shrubs"); `stools.json`: how the stems of a stool stand by the seed of the Modeler |
| `view_st9.py` | models drawn side by side in leaf and bare, over the species' photographs |
| `st9_mesh.py` | a `.st9` as arrays and its measures: height, crown, wood, leaves, how full the crown is |
| `levels.json` | every species' levels of detail: how the Modeler thins the wood from level to level, and the triangles a level may hold |
| `leaf_flat.obj` | the leaf mesh: one blade over the texture square, two triangles (the fold along the midrib is the species' `fold`, shaded by the game) |
| `models.json` | per species its models, `open` (they grew in the light) and `stand` (the trees of a closed stand); the species named here are the species the game has (`make_trees.py` reads it) |
| `build_st.py` | a recipe into a project and its `.st9`, with the levels' figures; ends with 1 on a model over its budget |
| `st9_info.py` | what the game draws of a `.st9`, level by level, and how full the crown is |
| `preview_textures.py` | the pictures a tree is shown with in the Modeler, made from the game's own layers |

## Building a model

    python -I preview_textures.py <assets>/work/trees/textures <assets>/work/trees/speedtree/tex
    python -I build_st.py recipes/que_rob_st1.json <assets>/work/trees/speedtree/que_rob --out <assets>/source/gamedata/meshes/da/trees
    python -I st9_info.py <assets>/source/gamedata/meshes/da/trees/que_rob_st1.st9 --cover <leaf layers' cover>
    python tools/trees/make_trees.py

The Modeler (10.2, a licence) and the local SpeedTree tools are needed (`tools/places.py`: `speedtree`,
`speedtree_spm`). The project is made anew from the Modeler's blank tree on every build, so the recipe is the whole tree;
the work folder keeps the project for a look in the Modeler. A recipe's texture paths are relative to the work folder, and
`{speedtree}` in one is the Modeler's folder.

Every tree but the oaks of the open is made by its habit: `habits.py` writes the recipes, builds and measures them and
keeps the ones that fit, going on from the recipe there is, twelve Modelers side by side on sixteen threads:

    python habits.py <work> --only mal_dom --jobs 12
    python view_st9.py <work>/out <work>/tex <sheet.jpg> mal_dom_st1 mal_dom_st2 --photos <assets>/work/trees/photos

## The levels of a model

- **The wood's levels are the Modeler's.** `levels.json` asks for five and thins the limbs from one to the next
  (`Dynamic LOD:Branches`, the length and radial segments); its `budget` is the triangles each may hold: 25 000 at the
  finest, then 10 000, 3 500, 1 200 and 500.
- **The foliage is exported at the finest level alone** (`Dynamic LOD:Leaves` falls to nothing after it), 100 000
  triangles at most. The game thins the foliage itself (`docs/dead-air/TREES.md`): the leaves in the order of a rank,
  the shaded ones inside the crown first to go; a tree wears every leaf while one is 11 px long on the screen, and
  past that the first of them, each grown about its middle so that the crown's cover stays - single leaves on their
  own places at every distance. `st9_info.py` thins the same way.
- The Modeler's own thinning of the leaves is not used: its growth of the kept leaves (`Grow scale`) grows one leaf
  in twenty to five times its size and leaves the rest as they were.

## Shrubs

    python -I preview_textures.py <assets>/work/trees/textures <assets>/work/shrubs/speedtree/tex
    python -I shrub_habits.py <assets>/work/shrubs/speedtree --only sal_cin --jobs 12 --out <assets>/source/gamedata/meshes/da/shrubs
    python view_st9.py <assets>/source/gamedata/meshes/da/shrubs <assets>/work/shrubs/speedtree/tex <sheet.jpg> sal_cin_s1 sal_cin_s2 --photos <assets>/work/shrubs/photos
    python tools/shrubs/make_shrubs.py

A bush is a stool: stems side by side on one root crown (the Modeler's `Several` trunks over a disc, its radius the
stool's), limbs on them, twigs on the limbs, the leaves single on the twigs; a shrub that grows into a small tree has an
order of boughs between the limbs and the twigs. `SPECIES` says how a species does it, `SIZES` the bushes it is modelled as
(height, breadth, where the foliage starts, the stems' thickness and number: a real bush's), and the fit corrects the
recipe until the model has its measures, as a tree's is.

- **One closed crown, not a bunch of plumes.** A limb forks off its stem low and runs on beside it to the crown's outline:
  the lower it starts the longer it is (`FORK`), and it is at least so long that it closes the gap to the next stem
  (`reach_of`). With limbs alike all along (`VASE`) every stem is a plume of its own: right for the few shrubs that grow so
  (the river willows' rods, the broom's switches).
- **The outline is the species'.** The stems end on it: a dome to the ground (`waist` 0.2 to 0.35) for a willow, an elder, a
  guelder rose, a dog rose; a round crown over bare feet (0.5) for a bird cherry or a goat willow; a column for a juniper.
- **The stems stand evenly.** Where the Modeler puts them goes by its seed alone, and most seeds leave a side of the stool
  empty. `stools.json` holds, for 160 seeds, the share of the disc each stem stands at; `even_stools` takes the most even
  for the model's lean and breadth.
- **The wood stays in the ground**: the stems' feet start under it, the stool's rim no higher than its middle.
- A young tree among the bushes (`leader`, `skin`) is one stem with whorls of limbs to the ground, in the bark and the needles
  of the grown tree.
- **No model goes into the game before it lay beside its photographs** (`view_st9.py --photos`), in leaf and bare.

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
- **A trunk is as thick as a real one.** In the open a trunk at breast height is a twentieth to a thirtieth of the
  height (measured on the photographs of solitary trees: an oak 1/14 to 1/20, a lime 1/15, an ash 1/16, an alder 1/18
  to 1/20, a birch 1/19 to 1/35), a fortieth while the tree is young; in a closed stand a sixtieth to an eightieth.
  From breast height to the crown it is a post that loses an eighth of its breadth. The roots' flare
  (`Displacement:Flares:Height`, a share of the trunk's length) dies out by a metre and a half: the template's own
  0.44 ran four metres up and made a cone of every trunk. A limb is 2.8 cm thick a metre of its length.
- **A stand's tree is a tree of its own** (`STAND`): one trunk to the top whatever the species does in the open, the
  lower limbs shed, the crown narrow and thinner, two thirds of the wood's triangles and of the leaves.
- **A spruce's limb is clothed from the trunk to the tip** (`shoots` in `habits.py`): its second-order shoots stand in
  two ranks along it, nearly level and the shorter the nearer the tip, and the needled shoots - the spruce's leaf is a
  shoot with its needles - lie along them and along the limb itself, half way between pointing out and lying along,
  flatter than on edge. Hung from drooping twigs alone they were tufts in the air under bare limbs. The limbs are many
  (the whorls' and the smaller ones between them, so that no tier stands apart from the next), thin, bent down from
  the trunk and up at the tip (straight, lit from below, they were poles through the needles), not welded to the
  trunk, five segments long and three-sided while the tree is young; the top is a pointed leader with needles of its
  own, its last shoots standing up from it.
- **No straight limbs and no elbows**: a limb turns over its whole length. Limbs and a spreading tree's boughs have
  five to ten segments, no jink and no optimization of their length (`flowing` in `habits.py`): with few segments, or
  with the Modeler taking out the nodes of a nearly straight stretch, the same noise makes two straight sticks and a
  corner. A weeping tree's hanging boughs turn by a right angle and take four for the same reason (a bare birch shows
  every knee from November to April). No dead stubs stand out of the trunk.
- Lengths are feet; the file says the unit and the engine converts.

## A species from nothing

0. **The photographs.** A pack of the species in every season (`<assets>/work/trees/photos/<species>`): how it parts,
   where its crown starts, how broad it is for its height, how its twigs hang. They go into `SPECIES` (the habit) and
   `SIZES` (the heights it is modelled at) of `habits.py`; the rest is what the script does with them.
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
   names them: a species is in the game once it is there.
4. **Measure.** `build_st.py` ends with 0; `st9_info.py` says how full the crown is - the share of its body the
   foliage hides and the share that is a hole, from the side and from the ground, at every level the game draws.
   The Modeler's own game oaks measure 76 % hidden with 17 % holes (the hero oak, 25 076 triangles of wood and
   59 502 of foliage) and 68 % with 25 % (the desktop oak, 12 675 and 14 667); a model of the game is as full as its
   species is (`full` in `habits.py`): nine tenths hidden of a horse chestnut, 80 % of a lime or an oak, two thirds of a
   birch or a pine, 60 % of a robinia. Look at it in the Modeler from two sides: the
   crown stands over its trunk, nothing hangs to the ground.
5. **Into the game.** The models into the assets' `source/gamedata/meshes/da/trees`, `python tools/trees/make_trees.py`
   for the species' `st_models`, then `tools\qa\Run-TreeModelQa.ps1 -Species <id>` on the QA rig: the cost against
   the accepted numbers and the pictures.

## What the numbers of a recipe do (measured)

- `Generation:Interval:Frequency` is nodes per ten feet of the parent's bearing stretch (`First` to `Last`), not a
  count: a shorter parent bears fewer children, so a change of one level's length changes every level below it.
  `Count` is the children of a node. A `profile` on it moves the children along the parent and costs about a seventh
  of them. Count the branches by the bones.
- `Generation:Interval:Spiral` turns each node from the one before: by half the gap between two children of a node (180
  degrees for one child, 45 for four) less 36 degrees a unit. `turn_of` in `habits.py` gives the golden share of that gap.
  Any share that comes round in a few nodes stands the branches over each other in columns, with air between them.
  `Spread` is how far a node's children lie apart along the parent.
- `Spine:Shape:Twist` of the parent adds to that turn, and the trunk template has one of its own (2.43): it is set to 0.
- `Spine:Shape:Gravity`: positive droops, negative lifts; 0.05 is already strong.
- `Spine:Orientation:Start angle`: 0.5 leaves the parent at a right angle, less is steeper.
- `Spine:Length:Absolute` of a branch template is not zero: set it to 0 where the length is a share of the parent's.
- `Random Seeds:Generation` of the tree generator is the seed of the whole tree: another value is another tree of the
  same recipe, all but the line of its trunk. That one goes by the trunk's `Spine:Noise:Seed`, whose template value bends
  every trunk the same way; the recipe gives each model its own.
