# Grown tree file `.dtgr`, version 3

A `.dtgr` file is a whole tree grown in a tree modeller: every piece of its wood as a polyline with radii, every leaf
as it was grown. The converter (`tools/trees/grove/convert`, Go) writes it from The Grove's raw export
(`tools/trees/grove/grow.py`), `tools/trees/grove/build_grown.py` converts every species' variants into the
asset source's `gamedata/meshes/da/trees/<variant>.dtgr`. The engine reads it (`da_shrub::read_grown`), fits it to a
stock tree it stands in for (`fit_grown`) and grows nothing of its own wood on it (`generate_grown`: the crown field
from its leaves, its flowers, fruits, catkins and cones on its leafy shoots by the species' keys).

Little-endian, model space: metres, y up, the trunk's foot at the ground at the origin (the trunk goes on a little
below it). In this order:

| Part | Size | Content |
|---|---|---|
| Header | 32 B | `<4s7I`: magic `DTGR`, version 3, axes, points, leaves, flags (0), reserved (0), reserved (0) |
| Axes | 24 B each | `<iIfIII`: parent, level, attach, first point, points, flags |
| Points | 16 B each | `<4f`: position, radius |
| Leaves | 52 B each | `<3f3f3fffIf`: base, direction, side, length, width, axis, s |

- A file is exactly the sum of its parts: `32 + 24 axes + 16 points + 52 leaves` bytes.
- **Axes**: axis 0 is the trunk, a root: parent -1, level 0. Every other axis has a parent with a lower number than
  its own and a level of 1..3 (1 the limbs, 2 the branches, 3 the twigs and the current shoots); another root (a
  second stem) is allowed. `attach` is the arclength on the parent where the axis starts; it has two points or more.
  Flag 1 is dead wood: drawn, no leaves. Flag 2 is a root: drawn bare in the trunk's bark, still in the wind, no
  collision.
- **Points** run from the axis' base to its tip; a radius is in (0, 2) m and does not grow along the axis (the
  reader takes the smaller of two neighbours for a segment's end). A living tip of 3.5 mm or more ends in a rounded
  cap of three points (no open cut).
- **Leaves**: `base` is where the petiole starts, `direction` the unit midrib towards the tip, `side` a unit vector
  across the blade with `cross(direction, side)` its upper side; `length` and `width` in (0, 1) m are the blade's
  extent along those; `axis` the wood it grows on, `s` its arclength there. The layer the leaf wears is its species'.
  A species whose trees' leaves are branch cards (its `leaf_cards` key, the share of a card's element its leaves
  cover) draws every leaf of the file as its card layer: `base` the card's foot, `length` and `width` its element.
- The reader refuses a file whose part is out of its range: a position 100 m or more off the origin, an axis or a
  leaf on no axis, more than a million axes or four million points or leaves.
- Version 3 made the leaves branch cards where the species says so and flag 2 a root. A file of another version is
  refused and the stock trees stand: the DirectX renderers read version 2 alone, the Vulkan renderer version 3 alone.

## The converter

`build/trees/grove_convert.exe` (`go build -trimpath` in `tools/trees/grove/convert`; `build_accel.ps1` and
`build_grown.py` build it) makes a game-ready tree of a raw export:
`grove_convert -card-len 0.4 -card-wid 0.35 -card-area 0.08 [-wood-tris 25000] [-card-max 7500] [-dead-r 0.006]
[-tufts 0.1] [-leaf-len 0.08] [-leaf-aspect 2] [-leaf-scale 1] [-leaf-keep 1] [-leaves-per-m 0] [-leaf-grow-cap 1.6]
[-root-flare 0.6] [-roots 6] [-root-reach 4.5] [-dbh-ratio 0] [-stats <file>] <raw.json> <out.dtgr>`, or every tree of a list at
once on every core: `grove_convert -jobs <jobs.json> [-threads N]`, the list a JSON array of jobs with the same keys
(`raw`, `out`, `stats`, `card_len`, ... with underscores), one line of JSON a job printed as it ends (`raw`,
`seconds`, `error`); a tree's file and stats do not depend on what runs beside it:

- **Budget.** The wood is at most `-wood-tris` triangles (25000) as the engine draws it for a viewer at the trunk
  (2 m off, 1.7 m up; each segment by the sides its radius on the screen takes there - 32 from 26 px, 16 from 6.57,
  8 from 1.5, else five; a branch's 16 at the most from 2.62 px, a twig's eight - at 771 px a metre a metre away);
  the foliage is at most `-card-max` cards (7500, two triangles each).
- The branches that may be kept are the living ones and the dead ones from `-dead-r` (m) at the base, each under a
  kept parent. The trunk and its roots are kept; then, while they fit, the branch that shows the most for its
  triangles among those on kept wood: the foliage of the twigs whose feet are nearest it, its own silhouette (length
  by diameter) and its descendants'.
- The thickness (a recipe's `dbh_ratio`, `-dbh-ratio`: the species' breast-height diameter a metre of height; 0
  keeps the wood as grown): The Grove's trunk is as thick as the tips above it make it, and a tree grown alone carries
  many more tips than one grown in a stand, so where the trunk's diameter at breast height passes that ratio times the
  tree's height every radius of the tree is scaled alike, down to it - the stats' `thin`, 1 where nothing changed.
- Each polyline is simplified (Ramer-Douglas-Peucker: a branch within its local radius, 1 cm and a fiftieth of its
  length at the least; the trunk within half its radius, 8 mm at the least); the radii are kept as grown (0.8 mm at
  the least).
- An axis' level: 1 for a base of 4 cm and more, 2 from 1.2 cm, 3 below; never below its parent's, the trunk 0.
- The foliage: each twig's leaves at the size of the layers the engine drew them with before (`-leaf-len` the
  median length, m; `-leaf-aspect` length over width; a conifer's needles gathered into tufts of `-tufts` m, which
  keep their area; `-leaf-scale` beyond that), `-leaf-keep` of them, at most `-leaves-per-m` a metre of the
  tree's height (the area of the rest kept by up to `-leaf-grow-cap` squared), each covering 0.67 of its element:
  that area over the area one card's leaves cover (`-card-area`) is the cards, `-card-max` at most - larger then,
  to keep the area, up to 0.9 m (a larger tree keeps less: its stats' `card_area` against `leaf_area`). A card's element is `-card-len` by `-card-wid` m (build_grown.py: the species' card in
  `tools/shrubs/textures/out/tree_layers.json`).
- The cards' places: the twigs in a space-filling (Morton) order of their feet, a card at the twig where the running
  foliage area passes each card's share; it stands on the twig's foot - drawn to within half its length of the kept
  wood, along the way from it -, along the twig toward its leaves' middle, turned to their mean upper side, on the
  living wood nearest it.
- The roots (a recipe's `roots`: `flare`, `count`, `reach`): the trunk flares toward its foot - 1 + `-root-flare` times
  thicker at the ground than above the flare, which rises two and a half radii at breast height (25 cm at the least)
  - and goes on 30 cm into the ground; a trunk of 2.5 cm radius or more at breast height has `-roots` surface roots (one
  more or less), each `-root-reach` breast radii long (two fifths either way), a third to a half as thick as the
  trunk at breast height and tapering to a quarter of that, leaving the flare round the trunk at about even angles,
  running out along the ground with its top over it near the flare and going into it, flag 2.
- `-stats` writes the variant's height, wood axes by level, its wood triangles, the branches kept, the foliage area,
  the cards and their size, and how far the twigs' feet are from the wood kept (median, 90th percentile).
