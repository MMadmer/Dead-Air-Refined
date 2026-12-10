# Grown tree file `.dtgr`, version 2

A `.dtgr` file is a whole tree grown in a tree modeller: every piece of its wood as a polyline with radii, every leaf
as it was grown. `tools/trees/grove/grove_convert.py` writes it from The Grove's raw export
(`tools/trees/grove/export_grove.py`), `tools/trees/grove/build_grown.py` converts every species' variants into the
asset source's `gamedata/meshes/da/trees/<variant>.dtgr`. The engine reads it (`da_shrub::read_grown`), fits it to a
stock tree it stands in for (`fit_grown`) and grows nothing of its own wood on it (`generate_grown`: the crown field
from its leaves, its flowers, fruits, catkins and cones on its leafy shoots by the species' keys).

Little-endian, model space: metres, y up, the root at the origin. In this order:

| Part | Size | Content |
|---|---|---|
| Header | 32 B | `<4s7I`: magic `DTGR`, version 2, axes, points, leaves, flags (0), reserved (0), reserved (0) |
| Axes | 24 B each | `<iIfIII`: parent, level, attach, first point, points, flags |
| Points | 16 B each | `<4f`: position, radius |
| Leaves | 52 B each | `<3f3f3fffIf`: base, direction, side, length, width, axis, s |

- A file is exactly the sum of its parts: `32 + 24 axes + 16 points + 52 leaves` bytes.
- **Axes**: axis 0 is the trunk, a root: parent -1, level 0. Every other axis has a parent with a lower number than
  its own and a level of 1..3 (1 the limbs, 2 the branches, 3 the twigs and the current shoots); another root (a
  second stem) is allowed. `attach` is the arclength on the parent where the axis starts; it has two points or more.
  Flag 1 is dead wood: drawn, no leaves.
- **Points** run from the axis' base to its tip; a radius is in (0, 2) m and does not grow along the axis (the
  reader takes the smaller of two neighbours for a segment's end). A living tip of 3.5 mm or more ends in a rounded
  cap of three points (no open cut).
- **Leaves**: `base` is where the petiole starts, `direction` the unit midrib towards the tip, `side` a unit vector
  across the blade with `cross(direction, side)` its upper side; `length` and `width` in (0, 1) m are the blade's
  extent along those; `axis` the wood it grows on, `s` its arclength there. The layer the leaf wears is its species'.
- The reader refuses a file whose part is out of its range: a position 100 m or more off the origin, an axis or a
  leaf on no axis, more than a million axes or four million points or leaves.

## The converter

`grove_convert.py <raw.json> <out.dtgr> [--dead-r 0.006] [--tufts 0.1] [--leaf-len 0.08] [--leaf-aspect 2]
[--leaf-scale 1] [--leaf-keep 1] [--stats <file>]`:

- The branches kept are the living ones and the dead ones from `--dead-r` (m) at the base, each under a kept parent.
- Each polyline is simplified (Ramer-Douglas-Peucker, a tolerance of a tenth of the local radius, 3 mm at the least);
  the radii are kept as grown (0.8 mm at the least).
- An axis' level: 1 for a base of 4 cm and more, 2 from 1.2 cm, 3 below; never below its parent's, the trunk 0.
- The twigs' leaves: each twig instance is put on the nearest point of the living wood (sampled every 2 cm), as an
  axis of its own from that point (a level below its host, 3 at most), as thick as the twig mesh's stem within
  1.5 cm of its origin (6 mm at the most) and seven tenths of that at its tip; its leaves are cut from the twig mesh's
  pieces (a blade's base, midrib and breadth from its vertices), a conifer's needles gathered into tufts along their
  shoots (`--tufts`, m).
- The leaves' size: `--leaf-len` scales every leaf about its petiole to that median length (m), `--leaf-aspect` makes
  each that many times longer than wide (a tuft keeps its area), `--leaf-scale` grows them all by that factor and
  `--leaf-keep` keeps that share of them, alike along every twig.
- `--stats` writes the variant's height, wood axes by level, leaves and their sizes, the twigs off the wood.
