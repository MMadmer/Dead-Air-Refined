# Tree data (generated)

Written by `tools/trees/make_trees.py` into `configs/dead_air_x64_trees.ltx` (docs/dead-air/TREES.md); the census of the stock trees by `tools/trees/census_trees.py` into `tools/trees/data/tree_kinds.json`. Edit the scripts, never the ltx.

## Census

- Kinds: STOCK 24 (30 keys, 515 placements), TREE 313 (335 keys, 19189 placements), YOUNG 48 (54 keys, 773 placements); 419 keys in `[tree_kinds]`, 375 signatures in `[tree_families]`.
- TREE: every standing tree (alive, dead, broken snags, the anomaly-sculpted and the burnt ones), a SpeedTree model of its species fitted to its height; YOUNG: the oversize stock bushes the shrubs keep stock (tops over `[shrub_policy] max_top`), young trees; STOCK: the lying and dead-wood models - windfalls, logs, stumps, debris - leafy or not (the season looks of their cards stay: see the last table).
- Anomalies (the sculpted byaka and anomaly trunks): their species or community as any other model's (the cards' species, else the habitat's community); dead when their main cards are bare or dead or they have none, alive with leafy cards.
- Burnt trees: with foliage (leafy cards) alive and resprouting, `community=<habitat>_brn` of the variants `<id>_brn` - the species with a charred base: `bark_tex` the char layer, `bark_tex_upper` the species' main bark (its upper layer where its own zone ends by 3.5 m), `bark_zone` the scorch line (0.12 of the tree's height, 1-3 m) blended over 0.6 m; bare ones dead and charred all the way up, `species=<id>_char` (the commonest species of their habitat, `bark_tex_upper = -1`). The char: the photographed `char` layer.
- Dead trees (every `dead` kind but the burnt snags: the dead and broken snags, the bare anomalies, the Red Forest's pines): the variants `<id>_dead` of the species their pick can give them (`species=<id>_dead`, `community=<community>_dead` - conifers for a conifer kind, broadleaves for the others, at the community's shares) wear the dead barks: `deadwood_bark` (a dead pine's bleached plates, a third of them fallen) up the trunk, `deadwood_bare` (weathered silver-grey wood) above the species' own zone, 3-6 m at the least. 30 variants, 5 dead communities.
- Keys: da_shrubs.cpp read_part_keys / kind_of, reproduced by tools/trees/census_trees.py: part key = FNV-1a 64 of the lower-case shader string, its zero, the u32 triangle count of the full-detail window and the wrapping sum of the triangles' hashes (vertices as mm positions and uv mod 2048, sorted per triangle); kind key = FNV-1a 64 over the sorted part keys (u64 LE).
- Parity (the census code on the raw levels): 96 of 96 [shrub_kinds] keys computed; 96 of 96 [shrub_families] rows reproduced exactly; 419 of 419 tree-set keys of the inventory computed; 385 of 385 exported copies: the sidecar part keys equal this code's; the engine's own shrub census in a game log: l01_escape: equal (FLODs, bushes, oversize 2444/1267/28).
- Height (`h=`): the stock model's height (model space); its tree is its species' SpeedTree model nearest in height and crown, scaled to it; the stock trunk's centre line (`[tree_trunks]`, tools/trees/data/tree_trunks.json) finds the stock trunk's collision.
- Species: only those with SpeedTree models (the keys of `tools/trees/speedtree/models.json`) and the variants the kinds reach (`_dead`, `_brn`, `_char`); a kind whose own species has none takes its habitat's community as a generic kind does; a community lists only such species (the others dropped, the rest keeping their shares; one left with none takes every modelled species at equal shares).
- Species of a kind: its main cards (`species=`; a model in two species' cards takes the larger card area): pine `pin_syl`, spruce `pic_abi`, birch `bet_pen` (`bet_pub` where 60 % of its placements stand in the swamp levels), oak `que_rob`, alder `aln_glu`, cherry `t_pru_cer`, walnut `jug_reg`, willow `sal_alb` (tall, 18 m and more) or `sal_fra`, poplar `pop_nig` (a column: span under 0.4 of the height), `pop_tre` (models under 12 m: the aspen groves), `pop_alb` (tall, on wet ground) or `pop_can` (tall rows). The generic broadleaf cards and the bare dead trees take `community=` of the levels most of their placements stand in (LEVEL_COMMUNITY); the engine draws each placement's species from it (a `conifer` kind draws conifers four times as often).
- A kind flagged `habitat` (a generic broadleaf card, a spruce card, a poplar card that is no column, a living card without the species of its own or with a species without models) takes, on a level `[tree_levels]` names, that level's own community instead (LEVELS: the species of the real Exclusion Zone place behind the level, by share): every tree draws its own, near two in five their spot's of thirty metres, so a species stands in groups; on wet ground (`[tree_policy]` `wet_ground`: the grass communities) the species of `wet_species` take `wet_pull` times their share. A dead kind without a species of its own is flagged too and wears the drawn species' `_dead` look. A living kind with a species of its own keeps it on two trees of three where the level grows it, else it takes the level's. Elsewhere a kind keeps `species=` or `community=`. The Red Forest's red kinds are never `habitat`. `cb=` and `w=` are the kind's crown base and crown width (m, the stock model's card extent): the SpeedTree model nearest that form is chosen.
- Flags: `dead` - no live foliage, the twigs bare and grey, the dead barks (a dead pine grey, without needles); `red` - the Red Forest's stock: its tall red-carded pines (12 m and more) stand `dead, red`, the pines killed in 1986, and keep their dead needles in the species' `c_dead` (rust-red: the ginger forest) where a plain dead pine has none; the young red pines and spruces are the replanted generation, alive; the generic red cards take the `red_forest` community (the birch, aspen and alder regrowth); `conifer` - from a community the kind takes conifers only, the others broadleaves only.
- Textures: every species on its own layers, tree layers (tools/shrubs/textures/out/tree_layers.json).

## Keys beyond the shrubs' (for the engine)

| key | where | meaning |
|---|---|---|
| `bark_tex_upper`, `bark_zone`, `bark_zone_mode` | species | the upper bark layer and the heights (m above the root) over which it takes over from `bark_tex` (`height`; `bark_tex_upper = -1`: one bark all the way up) |
| `autumn_order` | species | the autumn's order leaf by leaf: the weight of the height (the top first) and of the shade (+ the inner leaves first: birch, aspen, poplars, willows, a conifer's old needles; - the outer ones: maples, oaks, lime) |
| `marcescent` | species | the share of its leaves a young tree keeps withered through the winter, its last to fall (pedunculate oak 0.6, red oak 0.5, hornbeam 0.4); the engine scales it by the tree's youth y, `lerp(0.08, 1, y)` |
| `young_h0`, `young_h1`, `young_lead` | `[tree_policy]` | a tree's youth y by its height (1 up to `young_h0` = 4 m, 0 from `young_h1` = 10 m; 1 for a YOUNG kind and a `sapling` kind): its spring up to `young_lead` = 8 days ahead of the old trees', its marcescence, 1 - y of its flowers, fruit and cones |
| `sapling` | `[tree_kinds]` flag | the stock's sapling models (the inventory's flag): young trees whatever their height |

The leaf elements are the texture botany's (`tools/shrubs/textures/tree_leaf_botany.py`: the sizes the layers are drawn at, their squares fitted to them); the barks are photographed tiles graded to their species' photographs (no `bark_tint` or `bark_contrast`: the engine's 1), `bark_scale` the tile scale of the layer on the most wood.

`[tree_kinds]` carries no flags but `dead`, `red`, `conifer`, `sapling` and `habitat`, and no keys but `species`, `community`, `h`, `cb` and `w`.

## Inputs a re-run picks up

- `tools/shrubs/textures/out/tree_layers.json` (the tree layers in the shrubs' arrays): `species` - per species id the layers `leaf_a`, `leaf_b`, `card`, `leaflet`, `needles`, `bark`, `bark_upper` with `leaf_fit`, `card_fit`, `leaf_hull`, a photographed species' `card_cover` (its card's coverage of its square, the species' `card_cover` key) (computed from the layers' `box_mm` as the shrubs' are where an entry has none); `bark_types` - the `char` layer of the burnt variants and every bark layer's tile scale (the species' `bark_scale`: its lower bark's, a burnt variant's main bark's, a snag's char's); the far tiers' bark from `texture_stats.json`. `bark_types` gives the dead barks too (`deadwood_bark`, `deadwood_bare`: the dead variants).
- `tools/shrubs/textures/tree_leaf_botany.py`: the leaf elements (sizes, sprays, compound leaves, tufts) the species take.
- `tools/trees/speedtree/models.json` (the SpeedTree models): `gamedata/meshes/da/trees/*.st9` in the asset source.
- `tools/trees/data/*.json`: re-run `census_trees.py` only when the levels or the inventory change.

## Species, communities, kinds

| # | id | species | height (m) | leaves | flowers | fruit | catkins / cones | leaf out / full | flowers | ripe | autumn peak | bare | autumn order | bark zone (m) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 1 | pin_syl | *Pinus sylvestris L.* | 15-30 | needles narrow | cone | cone | cones 4.5 cm | evergreen / - | 133-150 | 285 | 272 | 300 | inner needles (top 0.1, shade +0.7) | 3.5-8 |
| 2 | pic_abi | *Picea abies (L.) H.Karst.* | 18-30 | needles narrow | cone | cone | cones 13 cm | evergreen / - | 128-146 | 285 | 280 | 305 | inner needles (top 0.1, shade +0.6) | 2-8 |
| 3 | bet_pen | *Betula pendula Roth* | 16-25 | spray (5) ovate | none | cone | hanging | 110 / 135 | 104-118 | 235 | 279 | 305 | top 0.45, shade +0.4 | 0.5-3.5 |
| 4 | bet_pub | *Betula pubescens Ehrh.* | 12-20 | spray (5) ovate | none | cone | hanging | 118 / 140 | 113-127 | 240 | 288 | 310 | top 0.45, shade +0.4 | 0.3-1.2 |
| 5 | pop_tre | *Populus tremula L.* | 18-25 | spray (4) round | none | cotton | hanging | 120 / 142 | 85-105 | 140 | 281 | 303 | top 0.45, shade +0.4 | 0.4-1.8 |
| 6 | que_rob | *Quercus robur L.* | 20-28 | spray (6) lobed | none | nut | hanging | 127 / 150 | 126-140 | 262 | 300 | 320 | top 0.45, shade -0.3, marcescent 0.6 | 4-10 |
| 7 | car_bet | *Carpinus betulus L.* | 15-20 | spray (6) elliptic | none | pod | hanging | 118 / 140 | 110-124 | 275 | 297 | 318 | top 0.45, shade -0.2, marcescent 0.4 | - |
| 8 | ace_pla | *Acer platanoides L.* | 15-25 | spray (4) lobed | corymb | pod | none | 115 / 138 | 103-118 | 260 | 290 | 310 | top 0.45, shade -0.35 | 2-6 |
| 9 | til_cor | *Tilia cordata Mill.* | 15-25 | spray (6) round | corymb | nut | none | 120 / 142 | 168-185 | 240 | 285 | 303 | top 0.45, shade -0.2 | 2-6 |
| 10 | fra_exc | *Fraxinus excelsior L.* | 15-25 | compound (11) lanceolate | panicle | pod | none | 135 / 158 | 105-120 | 265 | 295 | 310 | top 0.4, shade +0 | 2-6 |
| 11 | ulm_lae | *Ulmus laevis Pall.* | 15-25 | spray (6) elliptic | umbel | pod | none | 117 / 140 | 82-100 | 135 | 289 | 310 | top 0.45, shade +0 | - |
| 12 | ulm_min | *Ulmus minor Mill.* | 5-15 | spray (7) elliptic | umbel | pod | none | 120 / 142 | 88-105 | 128 | 298 | 318 | top 0.45, shade +0 | - |
| 13 | sor_auc | *Sorbus aucuparia L.* | 5-12 | compound (13) lanceolate | corymb | berry | none | 112 / 135 | 135-150 | 225 | 272 | 298 | top 0.4, shade +0.2 | 0.5-1.5 |
| 14 | aln_glu | *Alnus glutinosa (L.) Gaertn.* | 18-25 | spray (5) round | none | cone | hanging | 115 / 140 | 65-85 | 270 | 292 | 310 | top 0.3, shade +0.2 | 3-8 |
| 15 | sal_alb | *Salix alba L.* | 15-25 | spray (8) lanceolate | none | cotton | upright | 112 / 135 | 108-122 | 145 | 305 | 325 | top 0.45, shade +0.4 | 4-10 |
| 16 | sal_fra | *Salix x fragilis L.* | 15-22 | spray (7) lanceolate | none | cotton | upright | 110 / 133 | 105-118 | 150 | 303 | 322 | top 0.45, shade +0.4 | 4-10 |
| 17 | pop_nig | *Populus nigra L. (incl. var. italica)* | 20-30 | spray (4) ovate | none | cotton | hanging | 120 / 142 | 88-105 | 148 | 298 | 318 | top 0.45, shade +0.4 | 3-9 |
| 18 | pop_alb | *Populus alba L.* | 20-30 | spray (4) lobed | none | cotton | hanging | 120 / 142 | 85-102 | 140 | 300 | 320 | top 0.45, shade +0.4 | 1-4 |
| 19 | pop_can | *Populus x canadensis Moench* | 25-35 | spray (4) ovate | none | none | hanging | 128 / 150 | 95-110 | - | 302 | 322 | top 0.45, shade +0.35 | 3-9 |
| 20 | rob_pse | *Robinia pseudoacacia L.* | 10-20 | compound (15) elliptic | raceme | pod | none | 137 / 160 | 146-163 | 240 | 300 | 315 | top 0.4, shade +0.2 | - |
| 21 | ace_neg | *Acer negundo L.* | 9-17 | compound (5) ovate | raceme | pod | none | 110 / 135 | 98-112 | 258 | 290 | 308 | top 0.4, shade +0.1 | 1-3 |
| 22 | ace_pse | *Acer pseudoplatanus L.* | 20-30 | spray (4) lobed | raceme | pod | none | 118 / 140 | 128-145 | 270 | 293 | 312 | top 0.45, shade -0.35 | 2-5 |
| 23 | aes_hip | *Aesculus hippocastanum L.* | 20-25 | compound (7) ovate | panicle | capsule | none | 108 / 130 | 125-142 | 255 | 290 | 305 | top 0.45, shade -0.2 | 2-5 |
| 24 | que_rub | *Quercus rubra L.* | 20-25 | spray (5) lobed | none | nut | hanging | 132 / 155 | 120-135 | 275 | 298 | 322 | top 0.45, shade -0.3, marcescent 0.5 | 3-8 |
| 25 | fra_pen | *Fraxinus pennsylvanica Marshall* | 15-20 | compound (7) lanceolate | panicle | pod | none | 122 / 145 | 100-115 | 255 | 283 | 303 | top 0.4, shade +0.1 | - |
| 26 | mal_dom | *Malus domestica Borkh.* | 5-10 | spray (5) ovate | corymb | pome | none | 115 / 138 | 118-133 | 238 | 298 | 318 | top 0.4, shade -0.1 | - |
| 27 | pyr_com | *Pyrus communis L. (incl. P. pyraster)* | 10-20 | spray (5) round | corymb | pome | none | 112 / 135 | 108-122 | 250 | 290 | 312 | top 0.4, shade -0.1 | - |
| 28 | t_pru_cer | *Prunus cerasus L.* | 3-20 | spray (3) elliptic | umbel | drupe | none | 110 / 132 | 110-125 | 182 | 295 | 310 | top 0.4, shade -0.2 | - |
| 29 | pru_dom | *Prunus domestica L.* | 4-12 | spray (5) elliptic | umbel | drupe | none | 110 / 133 | 108-122 | 235 | 295 | 313 | top 0.4, shade -0.1 | 1-3 |
| 30 | jug_reg | *Juglans regia L.* | 15-25 | compound (7) elliptic | none | nut | hanging | 130 / 152 | 128-142 | 260 | 288 | 305 | top 0.4, shade +0 | 2-6 |
| 31 | aln_glu_brn | *Alnus glutinosa (L.) Gaertn. - burnt: a charred base* | 18-25 | spray (5) round | none | cone | hanging | 115 / 140 | 65-85 | 270 | 292 | 310 | top 0.3, shade +0.2 | 0.82-1.42 |
| 32 | bet_pen_brn | *Betula pendula Roth - burnt: a charred base* | 16-25 | spray (5) ovate | none | cone | hanging | 110 / 135 | 104-118 | 235 | 279 | 305 | top 0.45, shade +0.4 | 0.7-1.3 |
| 33 | bet_pen_char | *Betula pendula Roth - burnt: charred all the way up* | 16-25 | spray (5) ovate | none | cone | hanging | 110 / 135 | 104-118 | 235 | 279 | 305 | top 0.45, shade +0.4 | - |
| 34 | bet_pub_brn | *Betula pubescens Ehrh. - burnt: a charred base* | 12-20 | spray (5) ovate | none | cone | hanging | 118 / 140 | 113-127 | 240 | 288 | 310 | top 0.45, shade +0.4 | 0.7-1.3 |
| 35 | fra_pen_brn | *Fraxinus pennsylvanica Marshall - burnt: a charred base* | 15-20 | compound (7) lanceolate | panicle | pod | none | 122 / 145 | 100-115 | 255 | 283 | 303 | top 0.4, shade +0.1 | 0.82-1.42 |
| 36 | pop_alb_brn | *Populus alba L. - burnt: a charred base* | 20-30 | spray (4) lobed | none | cotton | hanging | 120 / 142 | 85-102 | 140 | 300 | 320 | top 0.45, shade +0.4 | 0.82-1.42 |
| 37 | pop_nig_brn | *Populus nigra L. (incl. var. italica) - burnt: a charred base* | 20-30 | spray (4) ovate | none | cotton | hanging | 120 / 142 | 88-105 | 148 | 298 | 318 | top 0.45, shade +0.4 | 0.82-1.42 |
| 38 | pop_tre_brn | *Populus tremula L. - burnt: a charred base* | 18-25 | spray (4) round | none | cotton | hanging | 120 / 142 | 85-105 | 140 | 281 | 303 | top 0.45, shade +0.4 | 0.7-1.3 |
| 39 | que_rob_brn | *Quercus robur L. - burnt: a charred base* | 20-28 | spray (6) lobed | none | nut | hanging | 127 / 150 | 126-140 | 262 | 300 | 320 | top 0.45, shade -0.3, marcescent 0.6 | 0.82-1.42 |
| 40 | sal_alb_brn | *Salix alba L. - burnt: a charred base* | 15-25 | spray (8) lanceolate | none | cotton | upright | 112 / 135 | 108-122 | 145 | 305 | 325 | top 0.45, shade +0.4 | 0.82-1.42 |
| 41 | sal_fra_brn | *Salix x fragilis L. - burnt: a charred base* | 15-22 | spray (7) lanceolate | none | cotton | upright | 110 / 133 | 105-118 | 150 | 303 | 322 | top 0.45, shade +0.4 | 0.7-1.3 |
| 42 | sor_auc_brn | *Sorbus aucuparia L. - burnt: a charred base* | 5-12 | compound (13) lanceolate | corymb | berry | none | 112 / 135 | 135-150 | 225 | 272 | 298 | top 0.4, shade +0.2 | 0.7-1.3 |
| 43 | ace_neg_dead | *Acer negundo L. - dead: the dead barks* | 9-17 | compound (5) ovate | raceme | pod | none | 110 / 135 | 98-112 | 258 | 290 | 308 | top 0.4, shade +0.1 | 3-6 |
| 44 | ace_pla_dead | *Acer platanoides L. - dead: the dead barks* | 15-25 | spray (4) lobed | corymb | pod | none | 115 / 138 | 103-118 | 260 | 290 | 310 | top 0.45, shade -0.35 | 3-6 |
| 45 | ace_pse_dead | *Acer pseudoplatanus L. - dead: the dead barks* | 20-30 | spray (4) lobed | raceme | pod | none | 118 / 140 | 128-145 | 270 | 293 | 312 | top 0.45, shade -0.35 | 3-6 |
| 46 | aes_hip_dead | *Aesculus hippocastanum L. - dead: the dead barks* | 20-25 | compound (7) ovate | panicle | capsule | none | 108 / 130 | 125-142 | 255 | 290 | 305 | top 0.45, shade -0.2 | 3-6 |
| 47 | aln_glu_dead | *Alnus glutinosa (L.) Gaertn. - dead: the dead barks* | 18-25 | spray (5) round | none | cone | hanging | 115 / 140 | 65-85 | 270 | 292 | 310 | top 0.3, shade +0.2 | 3-8 |
| 48 | bet_pen_dead | *Betula pendula Roth - dead: the dead barks* | 16-25 | spray (5) ovate | none | cone | hanging | 110 / 135 | 104-118 | 235 | 279 | 305 | top 0.45, shade +0.4 | 3-6 |
| 49 | bet_pub_dead | *Betula pubescens Ehrh. - dead: the dead barks* | 12-20 | spray (5) ovate | none | cone | hanging | 118 / 140 | 113-127 | 240 | 288 | 310 | top 0.45, shade +0.4 | 3-6 |
| 50 | car_bet_dead | *Carpinus betulus L. - dead: the dead barks* | 15-20 | spray (6) elliptic | none | pod | hanging | 118 / 140 | 110-124 | 275 | 297 | 318 | top 0.45, shade -0.2, marcescent 0.4 | 3-6 |
| 51 | fra_exc_dead | *Fraxinus excelsior L. - dead: the dead barks* | 15-25 | compound (11) lanceolate | panicle | pod | none | 135 / 158 | 105-120 | 265 | 295 | 310 | top 0.4, shade +0 | 3-6 |
| 52 | fra_pen_dead | *Fraxinus pennsylvanica Marshall - dead: the dead barks* | 15-20 | compound (7) lanceolate | panicle | pod | none | 122 / 145 | 100-115 | 255 | 283 | 303 | top 0.4, shade +0.1 | 3-6 |
| 53 | jug_reg_dead | *Juglans regia L. - dead: the dead barks* | 15-25 | compound (7) elliptic | none | nut | hanging | 130 / 152 | 128-142 | 260 | 288 | 305 | top 0.4, shade +0 | 3-6 |
| 54 | mal_dom_dead | *Malus domestica Borkh. - dead: the dead barks* | 5-10 | spray (5) ovate | corymb | pome | none | 115 / 138 | 118-133 | 238 | 298 | 318 | top 0.4, shade -0.1 | 3-6 |
| 55 | pic_abi_dead | *Picea abies (L.) H.Karst. - dead: the dead barks* | 18-30 | needles narrow | cone | cone | cones 13 cm | evergreen / - | 128-146 | 285 | 280 | 305 | inner needles (top 0.1, shade +0.6) | 3-8 |
| 56 | pin_syl_dead | *Pinus sylvestris L. - dead: the dead barks* | 15-30 | needles narrow | cone | cone | cones 4.5 cm | evergreen / - | 133-150 | 285 | 272 | 300 | inner needles (top 0.1, shade +0.7) | 3.5-8 |
| 57 | pop_alb_dead | *Populus alba L. - dead: the dead barks* | 20-30 | spray (4) lobed | none | cotton | hanging | 120 / 142 | 85-102 | 140 | 300 | 320 | top 0.45, shade +0.4 | 3-6 |
| 58 | pop_can_dead | *Populus x canadensis Moench - dead: the dead barks* | 25-35 | spray (4) ovate | none | none | hanging | 128 / 150 | 95-110 | - | 302 | 322 | top 0.45, shade +0.35 | 3-9 |
| 59 | pop_nig_dead | *Populus nigra L. (incl. var. italica) - dead: the dead barks* | 20-30 | spray (4) ovate | none | cotton | hanging | 120 / 142 | 88-105 | 148 | 298 | 318 | top 0.45, shade +0.4 | 3-9 |
| 60 | pop_tre_dead | *Populus tremula L. - dead: the dead barks* | 18-25 | spray (4) round | none | cotton | hanging | 120 / 142 | 85-105 | 140 | 281 | 303 | top 0.45, shade +0.4 | 3-6 |
| 61 | pru_dom_dead | *Prunus domestica L. - dead: the dead barks* | 4-12 | spray (5) elliptic | umbel | drupe | none | 110 / 133 | 108-122 | 235 | 295 | 313 | top 0.4, shade -0.1 | 3-6 |
| 62 | pyr_com_dead | *Pyrus communis L. (incl. P. pyraster) - dead: the dead barks* | 10-20 | spray (5) round | corymb | pome | none | 112 / 135 | 108-122 | 250 | 290 | 312 | top 0.4, shade -0.1 | 3-6 |
| 63 | que_rob_dead | *Quercus robur L. - dead: the dead barks* | 20-28 | spray (6) lobed | none | nut | hanging | 127 / 150 | 126-140 | 262 | 300 | 320 | top 0.45, shade -0.3, marcescent 0.6 | 4-10 |
| 64 | que_rub_dead | *Quercus rubra L. - dead: the dead barks* | 20-25 | spray (5) lobed | none | nut | hanging | 132 / 155 | 120-135 | 275 | 298 | 322 | top 0.45, shade -0.3, marcescent 0.5 | 3-8 |
| 65 | rob_pse_dead | *Robinia pseudoacacia L. - dead: the dead barks* | 10-20 | compound (15) elliptic | raceme | pod | none | 137 / 160 | 146-163 | 240 | 300 | 315 | top 0.4, shade +0.2 | 3-6 |
| 66 | sal_alb_dead | *Salix alba L. - dead: the dead barks* | 15-25 | spray (8) lanceolate | none | cotton | upright | 112 / 135 | 108-122 | 145 | 305 | 325 | top 0.45, shade +0.4 | 4-10 |
| 67 | sal_fra_dead | *Salix x fragilis L. - dead: the dead barks* | 15-22 | spray (7) lanceolate | none | cotton | upright | 110 / 133 | 105-118 | 150 | 303 | 322 | top 0.45, shade +0.4 | 4-10 |
| 68 | sor_auc_dead | *Sorbus aucuparia L. - dead: the dead barks* | 5-12 | compound (13) lanceolate | corymb | berry | none | 112 / 135 | 135-150 | 225 | 272 | 298 | top 0.4, shade +0.2 | 3-6 |
| 69 | t_pru_cer_dead | *Prunus cerasus L. - dead: the dead barks* | 3-20 | spray (3) elliptic | umbel | drupe | none | 110 / 132 | 110-125 | 182 | 295 | 310 | top 0.4, shade -0.2 | 3-6 |
| 70 | til_cor_dead | *Tilia cordata Mill. - dead: the dead barks* | 15-25 | spray (6) round | corymb | nut | none | 120 / 142 | 168-185 | 240 | 285 | 303 | top 0.45, shade -0.2 | 3-6 |
| 71 | ulm_lae_dead | *Ulmus laevis Pall. - dead: the dead barks* | 15-25 | spray (6) elliptic | umbel | pod | none | 117 / 140 | 82-100 | 135 | 289 | 310 | top 0.45, shade +0 | 3-6 |
| 72 | ulm_min_dead | *Ulmus minor Mill. - dead: the dead barks* | 5-15 | spray (7) elliptic | umbel | pod | none | 120 / 142 | 88-105 | 128 | 298 | 318 | top 0.45, shade +0 | 3-6 |

### Communities

| community | species (share %) | the trees that take it |
|---|---|---|
| pine_forest | pin_syl 86, bet_pen 9, que_rob 2, pop_tre 2, sor_auc 1 | the generic trees of k02_trucks_cemetery, l10_radar |
| pine_birch | pin_syl 68, bet_pen 18, que_rob 6, pop_tre 4, sor_auc 2, pic_abi 2 | the generic trees of k01_darkscape, l04_darkvalley, l13_generators, new_military |
| birch_aspen | bet_pen 66, pop_tre 16, pin_syl 8, bet_pub 6, sor_auc 2, sal_fra 2 | the generic trees of l02_garbage, l06_rostok |
| alder_swamp | aln_glu 80, bet_pub 14, sal_fra 3, fra_exc 3 | the generic trees of k00_marsh, l08_yantar, l08u_brainlab |
| floodplain | sal_alb 24, sal_fra 18, pop_nig 14, pop_alb 12, pop_tre 10, que_rob 10, fra_pen 6, aln_glu 6 | the generic trees of zaton |
| oak_mixed | que_rob 38, car_bet 18, pin_syl 12, til_cor 10, ace_pla 8, fra_exc 6, ulm_lae 4, pop_tre 4 | the generic trees of l03_agroprom, l03u_agr_underground |
| red_forest | pin_syl 42, bet_pen 28, pop_tre 10, bet_pub 5, aln_glu 4, sal_fra 4, sor_auc 4, que_rob 3 | the trees of l10_red_forest |
| town | ace_pla 24, bet_pen 14, til_cor 12, pop_tre 10, aes_hip 8, pop_nig 8, ace_neg 8, pop_alb 5, rob_pse 5, ace_pse 3, fra_exc 3 | the generic trees of jupiter_underground, l05_bar, l09_deadcity, l10_limansk, l11_hospital, l11_pripyat, pripyat |
| floodplain_brn | sal_alb_brn 24, sal_fra_brn 18, pop_nig_brn 14, pop_alb_brn 12, pop_tre_brn 10, que_rob_brn 10, fra_pen_brn 6, aln_glu_brn 6 | the burnt trees with foliage whose habitat is floodplain |
| birch_aspen_brn | bet_pen_brn 66, pop_tre_brn 16, bet_pub_brn 6, sor_auc_brn 2, sal_fra_brn 2 | the burnt trees with foliage whose habitat is birch_aspen |
| birch_aspen_dead | bet_pen_dead 66, pop_tre_dead 16, bet_pub_dead 6, sor_auc_dead 2, sal_fra_dead 2 | the dead trees of birch_aspen |
| pine_forest_dead | bet_pen_dead 9, que_rob_dead 2, pop_tre_dead 2, sor_auc_dead 1 | the dead trees of pine_forest |
| red_forest_dead | bet_pen_dead 28, pop_tre_dead 10, bet_pub_dead 5, aln_glu_dead 4, sal_fra_dead 4, sor_auc_dead 4, que_rob_dead 3 | the dead trees of red_forest |
| alder_swamp_dead | aln_glu_dead 80, bet_pub_dead 14, sal_fra_dead 3, fra_exc_dead 3 | the dead trees of alder_swamp |
| pine_birch_dead | bet_pen_dead 18, que_rob_dead 6, pop_tre_dead 4, sor_auc_dead 2 | the dead trees of pine_birch |
| l01_escape | bet_pen 20, pin_syl 16, mal_dom 10, pop_tre 9, que_rob 8, ace_neg 7, rob_pse 5, sal_fra 5, pyr_com 5, pru_dom 4, pop_nig 4, til_cor 3, aln_glu 2, jug_reg 2 | the trees of l01_escape |
| k00_marsh | aln_glu 36, bet_pub 18, sal_fra 12, sal_alb 10, bet_pen 6, pop_tre 5, fra_exc 4, ulm_lae 3, pop_nig 3, que_rob 2, pin_syl 1 | the trees of k00_marsh |
| l02_garbage | bet_pen 27, rob_pse 16, pop_tre 14, ace_neg 11, pop_nig 8, ulm_min 7, pin_syl 7, sal_fra 5, mal_dom 3, que_rob 2 | the trees of l02_garbage |
| l03_agroprom | que_rob 15, til_cor 12, car_bet 10, pin_syl 9, bet_pen 9, ace_pla 9, pic_abi 8, aes_hip 6, mal_dom 6, fra_exc 5, aln_glu 4, pyr_com 3, sal_fra 2, que_rub 2 | the trees of l03_agroprom, l03u_agr_underground |
| l04_darkvalley | car_bet 19, que_rob 17, pin_syl 13, bet_pen 11, til_cor 9, ace_pla 8, ulm_lae 6, fra_exc 6, aln_glu 5, pop_tre 4, sor_auc 2 | the trees of l04_darkvalley |
| k01_darkscape | que_rob 22, pin_syl 17, car_bet 13, bet_pen 11, fra_exc 8, til_cor 7, pop_tre 6, ace_pla 5, ulm_lae 4, sor_auc 4, pyr_com 3 | the trees of k01_darkscape |
| k02_trucks_cemetery | pin_syl 36, bet_pen 25, pop_tre 10, rob_pse 8, ace_neg 5, que_rob 4, sor_auc 4, pyr_com 3, bet_pub 3, sal_fra 2 | the trees of k02_trucks_cemetery |
| l05_bar | pop_can 17, ace_neg 14, rob_pse 12, bet_pen 12, ulm_min 10, pop_nig 9, fra_pen 7, til_cor 6, pop_tre 5, aes_hip 4, ace_pla 4 | the trees of l05_bar |
| l06_rostok | bet_pen 22, pop_tre 15, rob_pse 13, ace_neg 12, pop_can 10, pin_syl 8, ulm_min 7, sal_fra 6, pop_nig 4, que_rob 3 | the trees of l06_rostok |
| new_military | pin_syl 38, bet_pen 17, pic_abi 9, que_rob 7, pop_tre 6, pop_nig 5, til_cor 4, mal_dom 4, sor_auc 3, ace_neg 3, jug_reg 2, t_pru_cer 2 | the trees of l07_military, new_military |
| l08_yantar | aln_glu 24, pin_syl 17, bet_pub 15, sal_fra 11, bet_pen 10, pop_tre 8, sal_alb 6, que_rob 4, ulm_lae 3, sor_auc 2 | the trees of l08_yantar |
| l09_deadcity | ace_pla 17, til_cor 13, aes_hip 12, pop_nig 11, bet_pen 10, ace_neg 9, rob_pse 8, pin_syl 5, fra_pen 5, ulm_min 4, sor_auc 3, jug_reg 3 | the trees of l09_deadcity |
| l10_limansk | til_cor 15, aes_hip 13, ace_pla 11, pop_alb 9, mal_dom 8, ace_neg 8, jug_reg 7, bet_pen 7, rob_pse 6, fra_pen 4, pyr_com 4, t_pru_cer 4, ulm_lae 4 | the trees of l10_limansk |
| l10_radar | pin_syl 48, bet_pen 17, pic_abi 9, pop_tre 8, que_rob 5, sor_auc 5, bet_pub 4, aln_glu 2, que_rub 2 | the trees of l10_radar |
| l11_hospital | aes_hip 15, til_cor 14, ace_pse 12, bet_pen 12, pic_abi 10, ace_pla 9, pin_syl 9, rob_pse 6, pop_nig 5, fra_pen 4, ace_neg 4 | the trees of l11_hospital |
| l11_pripyat | ace_pla 20, pop_nig 13, bet_pen 12, til_cor 10, aes_hip 9, rob_pse 9, pop_tre 8, ace_neg 6, sor_auc 5, pin_syl 4, pop_can 3, que_rub 1 | the trees of l11_pripyat |
| pripyat | ace_pla 17, bet_pen 15, pin_syl 13, pop_nig 10, rob_pse 9, pop_tre 9, til_cor 8, ace_neg 6, sor_auc 4, pop_alb 3, mal_dom 3, aes_hip 2, que_rob 1 | the trees of pripyat |
| l12_stancia | pop_nig 20, pop_can 14, bet_pen 14, pin_syl 13, ace_neg 10, sal_alb 9, rob_pse 7, til_cor 6, ace_pla 5, fra_pen 2 | the trees of l12_stancia |
| l12_stancia_2 | bet_pen 20, pop_nig 14, sal_alb 12, pin_syl 12, pop_tre 11, sal_fra 9, aln_glu 8, ace_neg 8, rob_pse 6 | the trees of l12_stancia_2 |
| l13_generators | pin_syl 42, bet_pen 19, pop_tre 10, pic_abi 7, que_rob 6, sor_auc 5, bet_pub 4, aln_glu 4, sal_fra 3 | the trees of l13_generators |
| jupiter | bet_pen 17, pin_syl 15, pop_can 9, rob_pse 9, pop_nig 8, pop_tre 8, ace_neg 8, aln_glu 7, que_rob 6, ulm_min 4, sal_alb 3, til_cor 3, mal_dom 3 | the trees of jupiter, jupiter_underground |
| zaton | sal_alb 18, aln_glu 16, pop_nig 11, sal_fra 10, pop_alb 10, que_rob 9, bet_pen 8, ulm_lae 5, pin_syl 5, pop_tre 4, fra_exc 3, bet_pub 1 | the trees of zaton |

### Burnt variants

| variant | species | bark | scorch zone (m) | kinds (their mean height, m) |
|---|---|---|---|---|
| aln_glu_brn | aln_glu | charred base | 0.82-1.42 | 19e3c0cc30795fea (9.32) |
| bet_pen_brn | bet_pen | charred base | 0.7-1.3 | e3e12950c5b30f49 (4.57) |
| bet_pen_char | bet_pen | charred all the way up | - | 6fdf973e3bd9941f, a8fe9a99fa22283c (18.1) |
| bet_pub_brn | bet_pub | charred base | 0.7-1.3 | e3e12950c5b30f49 (4.57) |
| fra_pen_brn | fra_pen | charred base | 0.82-1.42 | 19e3c0cc30795fea (9.32) |
| pop_alb_brn | pop_alb | charred base | 0.82-1.42 | 19e3c0cc30795fea (9.32) |
| pop_nig_brn | pop_nig | charred base | 0.82-1.42 | 19e3c0cc30795fea (9.32) |
| pop_tre_brn | pop_tre | charred base | 0.7-1.3 | 19e3c0cc30795fea, e3e12950c5b30f49 (7.25) |
| que_rob_brn | que_rob | charred base | 0.82-1.42 | 19e3c0cc30795fea (9.32) |
| sal_alb_brn | sal_alb | charred base | 0.82-1.42 | 19e3c0cc30795fea (9.32) |
| sal_fra_brn | sal_fra | charred base | 0.7-1.3 | 19e3c0cc30795fea, e3e12950c5b30f49 (7.25) |
| sor_auc_brn | sor_auc | charred base | 0.7-1.3 | e3e12950c5b30f49 (4.57) |

### Dead variants

| variant | species | deadwood_bark -> deadwood_bare (m) | dead kinds | their placements |
|---|---|---|---|---|
| ace_neg_dead | ace_neg | 3-6 | 0 | 0 |
| ace_pla_dead | ace_pla | 3-6 | 0 | 0 |
| ace_pse_dead | ace_pse | 3-6 | 0 | 0 |
| aes_hip_dead | aes_hip | 3-6 | 0 | 0 |
| aln_glu_dead | aln_glu | 3-8 | 10 | 27 |
| bet_pen_dead | bet_pen | 3-6 | 29 | 947 |
| bet_pub_dead | bet_pub | 3-6 | 19 | 393 |
| car_bet_dead | car_bet | 3-6 | 0 | 0 |
| fra_exc_dead | fra_exc | 3-6 | 7 | 24 |
| fra_pen_dead | fra_pen | 3-6 | 0 | 0 |
| jug_reg_dead | jug_reg | 3-6 | 0 | 0 |
| mal_dom_dead | mal_dom | 3-6 | 0 | 0 |
| pic_abi_dead | pic_abi | 3-8 | 14 | 517 |
| pin_syl_dead | pin_syl | 3.5-8 | 18 | 2305 |
| pop_alb_dead | pop_alb | 3-6 | 0 | 0 |
| pop_can_dead | pop_can | 3-9 | 0 | 0 |
| pop_nig_dead | pop_nig | 3-9 | 0 | 0 |
| pop_tre_dead | pop_tre | 3-6 | 27 | 611 |
| pru_dom_dead | pru_dom | 3-6 | 0 | 0 |
| pyr_com_dead | pyr_com | 3-6 | 0 | 0 |
| que_rob_dead | que_rob | 4-10 | 18 | 245 |
| que_rub_dead | que_rub | 3-8 | 0 | 0 |
| rob_pse_dead | rob_pse | 3-6 | 0 | 0 |
| sal_alb_dead | sal_alb | 4-10 | 0 | 0 |
| sal_fra_dead | sal_fra | 4-10 | 19 | 393 |
| sor_auc_dead | sor_auc | 3-6 | 27 | 611 |
| t_pru_cer_dead | t_pru_cer | 3-6 | 0 | 0 |
| til_cor_dead | til_cor | 3-6 | 0 | 0 |
| ulm_lae_dead | ulm_lae | 3-6 | 0 | 0 |
| ulm_min_dead | ulm_min | 3-6 | 0 | 0 |

### Leaf elements and barks

The generator's elements at the species' mean sizes against the ones the layers' squares were fitted to (`tree_layers.json` `element`, `card_element`; m); `card`: the spray species' sprays. The bark: its layers and the tile scale (the upper layer's after a slash: `bark_scale_upper`). Dead wood wears its layers as they are (the dead and charred variants' own weathered barks).

| species | taken from the botany | leaf element | layers' | spray | layers' card | bark (scale) |
|---|---|---|---|---|---|---|
| pin_syl | leaf_spacing, needle_len | - | - | - | - | pine_plates / pine_mirror (8.3333 / 8) |
| pic_abi | leaf_spacing | - | - | - | - | spruce (4.1667) |
| bet_pen | leaf_angle, leaf_len, leaf_phyllo, leaf_spacing, leaf_wid, leaflets, spray_len | - | - | - | - | birch_base / birch_white (5.8333 / 2.1667) |
| bet_pub | leaf_len, leaf_phyllo, leaf_spacing, leaf_wid, leaflets, spray_len | - | - | - | - | birch_downy_base / birch_white (7.5 / 2.1667) |
| pop_tre | leaf_angle, leaf_len, leaf_spacing, leaf_wid, leaflets, petiole, spray_len | - | - | - | - | aspen_base / aspen_smooth (5.6667 / 2.1667) |
| que_rob | leaf_angle, leaf_len, leaf_phyllo, leaf_wid, leaflets, spray_len | - | - | - | - | oak / ash_young (4.5 / 3.6667) |
| car_bet | leaf_angle, leaf_len | - | - | - | - | hornbeam (2.5) |
| ace_pla | leaf_angle, leaf_kind, leaf_len, leaf_spacing, leaf_wid, leaflets, petiole, spray_len | - | - | - | - | maple (6.6667) |
| til_cor | leaf_angle, leaf_len, leaf_spacing, leaf_wid, spray_len | - | - | - | - | lime (8.3333) |
| fra_exc | leaf_len, leaflet_angle | - | - | - | - | ash_old / ash_young (9.1667 / 3.6667) |
| ulm_lae | leaf_angle, leaf_len, leaf_spacing, leaf_wid, petiole, spray_len | - | - | - | - | elm_white (6.3333) |
| ulm_min | leaf_angle, leaf_spacing, leaf_wid, leaflets, petiole, spray_len | - | - | - | - | elm_field (5) |
| sor_auc | leaf_len, leaflet_angle, leaflet_ratio, rachis | - | - | - | - | rowan / rowan_young (5.8333 / 1.8333) |
| aln_glu | leaf_angle, leaf_phyllo, leaf_spacing, leaf_wid, petiole, spray_len | - | - | - | - | alder_old / alder_young (5 / 3.3333) |
| sal_alb | leaf_len, leaf_spacing, leaf_wid, leaflets, spray_len | - | - | - | - | willow_white (7.5) |
| sal_fra | leaf_angle, leaf_spacing, spray_len | - | - | - | - | willow_crack (7.5) |
| pop_nig | leaf_len, leaf_spacing, leaf_wid, leaflets, spray_len | - | - | - | - | poplar_black (9.1667) |
| pop_alb | leaf_len, leaf_spacing, leaf_wid, petiole, spray_len | - | - | - | - | poplar_white_base / poplar_white (9.1667 / 5.8333) |
| pop_can | leaf_spacing, leaf_wid, spray_len | - | - | - | - | poplar_hybrid (9.1667) |
| rob_pse | leaf_len, leaf_wid, leaflet_ratio, rachis | - | - | - | - | robinia (6.6667) |
| ace_neg | leaf_len, leaf_wid, leaflet_angle | - | - | - | - | box_elder (4.1667) |
| ace_pse | leaf_angle, leaf_kind, leaf_len, leaf_spacing, leaf_wid, leaflets, petiole, spray_len | - | - | - | - | sycamore (8.3333) |
| aes_hip | leaf_len, leaf_wid, leaflet_angle, leaflet_ratio, rachis | - | - | - | - | horse_chestnut / horse_chestnut_young (7.5 / 2.1667) |
| que_rub | leaf_angle, leaf_kind, leaf_len, leaf_phyllo, leaf_spacing, leaf_wid, leaflets, petiole, spray_len | - | - | - | - | red_oak (8.3333) |
| fra_pen | leaf_len, leaflet_angle, leaflet_ratio, petiole | - | - | - | - | ash_green (9.1667) |
| mal_dom | leaf_angle, leaf_len, leaf_phyllo, leaf_spacing, leaf_wid, spray_len | - | - | - | - | apple (5) |
| pyr_com | leaf_angle, leaf_len, leaf_phyllo, leaf_spacing, spray_len | - | - | - | - | pear (4.5) |
| t_pru_cer | leaf_angle, leaf_spacing, leaflets, spray_len | 0.055 x 0.033 | 0.055 x 0.033 | 0.090 x 0.125 | 0.090 x 0.125 | cherry_tree (6.6667) |
| pru_dom | leaf_angle, leaf_len, leaf_spacing, spray_len | - | - | - | - | plum (2) |
| jug_reg | leaf_len, leaf_wid, leaflet_angle, leaflet_ratio, petiole, rachis | - | - | - | - | walnut / walnut_young (3.8333 / 2.3333) |

### Kinds

| class | species or community | kinds | keys | placements | of them dead kinds |
|---|---|---|---|---|---|
| STOCK | fallen | 15 | 18 | 364 | 0 |
| STOCK | log | 3 | 4 | 65 | 0 |
| STOCK | debris | 4 | 4 | 47 | 4 |
| STOCK | stump | 2 | 4 | 39 | 0 |
| TREE | community birch_aspen | 11 | 11 | 2502 | 0 |
| TREE | pin_syl | 29 | 30 | 2394 | 0 |
| TREE | pin_syl_dead | 18 | 20 | 2305 | 18 |
| TREE | pic_abi | 23 | 27 | 1897 | 0 |
| TREE | community town | 11 | 11 | 1878 | 0 |
| TREE | que_rob | 34 | 38 | 1307 | 0 |
| TREE | bet_pen | 19 | 19 | 1221 | 0 |
| TREE | aln_glu | 14 | 17 | 1086 | 0 |
| TREE | community pine_birch | 25 | 25 | 822 | 0 |
| TREE | pop_tre | 8 | 9 | 668 | 0 |
| TREE | community birch_aspen_dead | 9 | 11 | 366 | 9 |
| TREE | bet_pen_dead | 2 | 2 | 336 | 2 |
| TREE | pop_can | 6 | 6 | 334 | 0 |
| TREE | community pine_forest | 8 | 9 | 293 | 0 |
| TREE | pic_abi_dead | 5 | 5 | 288 | 5 |
| TREE | t_pru_cer | 12 | 13 | 245 | 0 |
| TREE | community red_forest | 18 | 18 | 179 | 0 |
| TREE | pop_nig | 6 | 6 | 179 | 0 |
| TREE | pop_alb | 3 | 3 | 167 | 0 |
| TREE | community pine_forest_dead | 10 | 10 | 142 | 10 |
| TREE | community oak_mixed | 2 | 3 | 126 | 0 |
| TREE | bet_pub | 3 | 3 | 111 | 0 |
| TREE | community pine_birch_dead | 5 | 5 | 100 | 5 |
| TREE | jug_reg | 10 | 10 | 79 | 0 |
| TREE | sal_alb | 5 | 6 | 44 | 0 |
| TREE | bet_pen_char | 2 | 2 | 35 | 2 |
| TREE | community alder_swamp_dead | 7 | 7 | 24 | 7 |
| TREE | community floodplain_brn | 1 | 1 | 22 | 0 |
| TREE | sal_fra | 3 | 4 | 19 | 0 |
| TREE | community birch_aspen_brn | 1 | 1 | 17 | 0 |
| TREE | community red_forest_dead | 3 | 3 | 3 | 3 |
| YOUNG | pic_abi_dead | 9 | 9 | 229 | 9 |
| YOUNG | pic_abi | 5 | 5 | 116 | 0 |
| YOUNG | community alder_swamp | 5 | 5 | 105 | 0 |
| YOUNG | community town | 5 | 6 | 96 | 0 |
| YOUNG | community birch_aspen | 3 | 5 | 81 | 0 |
| YOUNG | community pine_birch | 2 | 2 | 45 | 0 |
| YOUNG | community pine_forest | 2 | 3 | 36 | 0 |
| YOUNG | community floodplain | 10 | 10 | 26 | 0 |
| YOUNG | community red_forest | 3 | 3 | 23 | 0 |
| YOUNG | que_rob | 2 | 3 | 11 | 0 |
| YOUNG | community oak_mixed | 2 | 3 | 5 | 0 |

### Stock kinds with cards

Their card textures keep their seasonal looks (the textures of every upgraded kind are drawn by the module and need none).

| kind | category | cards (stock look) | placements |
|---|---|---|---|
| 104d869b43ba777d | FALLEN | trees_vetkasux2_red (bare) | 2 |
| 6069f4284bfdcd6c | FALLEN | trees_vetkasux2 (bare) | 1 |
| 66e7075ef2ac4403 | DEBRIS | trees_vetkasux2 (bare) | 17 |
| 7528df6210689758 | DEBRIS | trees_atp_sosnodub_branch (leafy) | 19 |
| 7ed68b59c2c4b605 | FALLEN | trees_vetkasux2 (bare) | 89 |
| 9a6bd71533223b23 | FALLEN | trees_vetkasux2 (bare) | 15 |
| 9dfb417107c603b2 | DEBRIS | trees_vetkasux2 (bare) | 1 |
| b38dd196e40c5e12 | FALLEN | trees_new_vetka (leafy) | 40 |
| b747bfe4f726a273 | FALLEN | trees_vetkasux2 (bare) | 6 |
| be71dbf314002db4 | DEBRIS | trees_atp_sosnodub_branch (leafy) | 10 |
