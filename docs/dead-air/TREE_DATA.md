# Tree data (generated)

Written by `tools/trees/make_trees.py` into `configs/dead_air_x64_trees.ltx` (docs/dead-air/TREES.md); the census of the stock trees by `tools/trees/census_trees.py` into `tools/trees/data/tree_kinds.json`. Edit the scripts, never the ltx.

## Census

- Kinds: STOCK 24 (30 keys, 515 placements), TREE 313 (335 keys, 19189 placements), YOUNG 48 (54 keys, 773 placements); 419 keys in `[tree_kinds]`, 375 signatures in `[tree_families]`.
- TREE: every standing tree (alive, dead, broken snags, the anomaly-sculpted and the burnt ones), a grown tree of its species fitted to its stock trunk; YOUNG: the oversize stock bushes the shrubs keep stock (tops over `[shrub_policy] max_top`), young grown trees; STOCK: the lying and dead-wood models - windfalls, logs, stumps, debris - leafy or not (the season looks of their cards stay: see the last table).
- Anomalies (the sculpted byaka and anomaly trunks): their species or community as any other model's (the cards' species, else the habitat's community); dead when their main cards are bare or dead or they have none, alive with leafy cards.
- Burnt trees: with foliage (leafy cards) alive and resprouting, `community=<habitat>_brn` of the variants `<id>_brn` - the species with a charred base: `bark_tex` the char layer, `bark_tex_upper` the species' main bark (its upper layer where its own zone ends by 3.5 m), `bark_zone` the scorch line (0.12 of the tree's height, 1-3 m) blended over 0.6 m; bare ones dead and charred all the way up, `species=<id>_char` (the commonest species of their habitat, `bark_tex_upper = -1`). The char: the photographed `char` layer.
- Dead trees (every `dead` kind but the burnt snags: the dead and broken snags, the bare anomalies, the Red Forest's pines): the variants `<id>_dead` of the species their pick can give them (`species=<id>_dead`, `community=<community>_dead` - conifers for a conifer kind, broadleaves for the others, at the community's shares) wear the dead barks: `deadwood_bark` (a dead pine's bleached plates, a third of them fallen) up the trunk, `deadwood_bare` (weathered silver-grey wood) above the species' own zone, 3-6 m at the least. 10 variants, 5 dead communities.
- Keys: da_shrubs.cpp read_part_keys / kind_of, reproduced by tools/trees/census_trees.py: part key = FNV-1a 64 of the lower-case shader string, its zero, the u32 triangle count of the full-detail window and the wrapping sum of the triangles' hashes (vertices as mm positions and uv mod 2048, sorted per triangle); kind key = FNV-1a 64 over the sorted part keys (u64 LE).
- Parity (the census code on the raw levels): 96 of 96 [shrub_kinds] keys computed; 96 of 96 [shrub_families] rows reproduced exactly; 419 of 419 tree-set keys of the inventory computed; 385 of 385 exported copies: the sidecar part keys equal this code's; the engine's own shrub census in a game log: l01_escape: equal (FLODs, bushes, oversize 2444/1267/28).
- Height (`h=`): the stock model's height (model space); its grown tree is its species' model of the nearest height scaled to it (0.6-1.4), the trunk fitted to the stock trunk's centre line (`[tree_trunks]`, tools/trees/data/tree_trunks.json).
- Species of a kind: its main cards (`species=`; a model in two species' cards takes the larger card area): pine `pin_syl`, spruce `pic_abi`, birch `bet_pen` (`bet_pub` where 60 % of its placements stand in the swamp levels), oak `que_rob`, alder `aln_glu`, cherry `t_pru_cer`, walnut `jug_reg`, willow `sal_alb` (tall, 18 m and more) or `sal_fra`, poplar `pop_nig` (a column: span under 0.4 of the height), `pop_tre` (models under 12 m: the aspen groves), `pop_alb` (tall, on wet ground) or `pop_can` (tall rows). The generic broadleaf cards and the bare dead trees take `community=` of the levels most of their placements stand in (LEVEL_COMMUNITY); the engine draws each placement's species from it (the conifer flag picks conifers, the rest broadleaves, at most `kinds_per_level_species` templates of a kind on a level).
- A kind flagged `habitat` (a generic broadleaf card, a spruce card, a poplar card that is no column, a living card without the species of its own) takes, on a level `[tree_levels]` names, that level's own community instead (ZONES: the species of the real Exclusion Zone place behind the level, by share; `thick` kinds the community's `_thick` list, the shade-tolerant ones of a dense stand): the engine draws up to `kinds_per_level_species` species for the kind by share, without repeats, among those whose models reach the kind's height. Elsewhere it keeps `species=` or `community=`. The Red Forest's red and dead kinds are never `habitat`. `cb=` and `w=` are the kind's crown base and crown width (m, the stock model's card extent): the template nearest that form is chosen and the grown crown fitted to it.
- Flags: `dead` - no live foliage, the twigs bare and grey, the dead barks (a dead pine grey, without needles); `red` - the Red Forest's stock: its tall red-carded pines (12 m and more) stand `dead, red`, the pines killed in 1986, and keep their dead needles in the species' `c_dead` (rust-red: the ginger forest) where a plain dead pine has none; the young red pines and spruces are the replanted generation, alive; the generic red cards take the `red_forest` community (the birch, aspen and alder regrowth); `conifer` - from a community the kind takes conifers only, the others broadleaves only.
- Textures: every species on its own layers, tree layers (tools/shrubs/textures/out/tree_layers.json).

## Keys beyond the shrubs' (for the engine)

| key | where | meaning |
|---|---|---|
| `bark_tex_upper`, `bark_zone`, `bark_zone_mode` | species | the upper bark layer and the heights (m above the root) over which it takes over from `bark_tex` (`height`; `bark_tex_upper = -1`: one bark all the way up) |
| `cone_share`, `cone_size`, `cone_droop` | conifers | cones on the young growth's tips; their look and season are the fruit keys (`fruit_shape = cone`) |
| `autumn_order` | species | the autumn's order leaf by leaf: the weight of the height (the top first) and of the shade (+ the inner leaves first: birch, aspen, poplars, willows, a conifer's old needles; - the outer ones: maples, oaks, lime) |
| `marcescent` | species | the share of its leaves a young tree keeps withered through the winter, its last to fall (pedunculate oak 0.6, red oak 0.5, hornbeam 0.4); the engine scales it by the tree's youth y, `lerp(0.08, 1, y)` |
| `young_h0`, `young_h1`, `young_lead` | `[tree_policy]` | a tree's youth y by its height (1 up to `young_h0` = 4 m, 0 from `young_h1` = 10 m; 1 for a YOUNG kind and a `sapling` kind): its spring up to `young_lead` = 8 days ahead of the old trees', its marcescence, 1 - y of its flowers, fruit and cones |
| `sapling` | `[tree_kinds]` flag | the stock's sapling models (the inventory's flag): young trees whatever their height |

The trees write no `max_leaves`: the generator sizes a tree's leaves by its own crown (the species' LAI over the crown field, on the share `crown_fill` fills). The leaf elements are the texture botany's (`tools/shrubs/textures/tree_leaf_botany.py`: the sizes the layers are drawn at, their squares fitted to them); the barks are photographed tiles graded to their species' photographs (no `bark_tint` or `bark_contrast`: the engine's 1), `bark_scale` the tile scale of the layer on the most wood.

`[tree_kinds]` carries no flags but `dead`, `red`, `conifer`, `sapling`, `habitat` and `thick`, and no keys but `species`, `community`, `h`, `cb` and `w`.

## Inputs a re-run picks up

- `tools/shrubs/textures/out/tree_layers.json` (the tree layers in the shrubs' arrays): `species` - per species id the layers `leaf_a`, `leaf_b`, `card`, `leaflet`, `needles`, `bark`, `bark_upper` with `leaf_fit`, `card_fit`, `leaf_hull`, a photographed species' `card_cover` (its card's coverage of its square, the species' `card_cover` key) (computed from the layers' `box_mm` as the shrubs' are where an entry has none); `bark_types` - the `char` layer of the burnt variants and every bark layer's tile scale (the species' `bark_scale`: its lower bark's, a burnt variant's main bark's, a snag's char's); the far tiers' bark from `texture_stats.json`. `bark_types` gives the dead barks too (`deadwood_bark`, `deadwood_bare`: the dead variants).
- `tools/shrubs/textures/tree_leaf_botany.py`: the leaf elements (sizes, sprays, compound leaves, tufts) the species take.
- `tools/trees/grove/build_grown.py` (the grown trees): `gamedata/meshes/da/trees/*.dtgr` in the asset source.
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
| 29 | pru_dom | *Prunus domestica L.* | 4-12 | spray (5) elliptic | single | drupe | none | 110 / 133 | 108-122 | 235 | 295 | 313 | top 0.4, shade -0.1 | 1-3 |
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
| 43 | aln_glu_dead | *Alnus glutinosa (L.) Gaertn. - dead: the dead barks* | 18-25 | spray (5) round | none | cone | hanging | 115 / 140 | 65-85 | 270 | 292 | 310 | top 0.3, shade +0.2 | 3-8 |
| 44 | bet_pen_dead | *Betula pendula Roth - dead: the dead barks* | 16-25 | spray (5) ovate | none | cone | hanging | 110 / 135 | 104-118 | 235 | 279 | 305 | top 0.45, shade +0.4 | 3-6 |
| 45 | bet_pub_dead | *Betula pubescens Ehrh. - dead: the dead barks* | 12-20 | spray (5) ovate | none | cone | hanging | 118 / 140 | 113-127 | 240 | 288 | 310 | top 0.45, shade +0.4 | 3-6 |
| 46 | fra_exc_dead | *Fraxinus excelsior L. - dead: the dead barks* | 15-25 | compound (11) lanceolate | panicle | pod | none | 135 / 158 | 105-120 | 265 | 295 | 310 | top 0.4, shade +0 | 3-6 |
| 47 | pic_abi_dead | *Picea abies (L.) H.Karst. - dead: the dead barks* | 18-30 | needles narrow | cone | cone | cones 13 cm | evergreen / - | 128-146 | 285 | 280 | 305 | inner needles (top 0.1, shade +0.6) | 3-8 |
| 48 | pin_syl_dead | *Pinus sylvestris L. - dead: the dead barks* | 15-30 | needles narrow | cone | cone | cones 4.5 cm | evergreen / - | 133-150 | 285 | 272 | 300 | inner needles (top 0.1, shade +0.7) | 3.5-8 |
| 49 | pop_tre_dead | *Populus tremula L. - dead: the dead barks* | 18-25 | spray (4) round | none | cotton | hanging | 120 / 142 | 85-105 | 140 | 281 | 303 | top 0.45, shade +0.4 | 3-6 |
| 50 | que_rob_dead | *Quercus robur L. - dead: the dead barks* | 20-28 | spray (6) lobed | none | nut | hanging | 127 / 150 | 126-140 | 262 | 300 | 320 | top 0.45, shade -0.3, marcescent 0.6 | 4-10 |
| 51 | sal_fra_dead | *Salix x fragilis L. - dead: the dead barks* | 15-22 | spray (7) lanceolate | none | cotton | upright | 110 / 133 | 105-118 | 150 | 303 | 322 | top 0.45, shade +0.4 | 4-10 |
| 52 | sor_auc_dead | *Sorbus aucuparia L. - dead: the dead barks* | 5-12 | compound (13) lanceolate | corymb | berry | none | 112 / 135 | 135-150 | 225 | 272 | 298 | top 0.4, shade +0.2 | 3-6 |

### Communities

| community | species (share %) | the trees that take it |
|---|---|---|
| pine_forest | pin_syl 86, bet_pen 9, que_rob 2, pop_tre 2, sor_auc 1 | the generic trees of k02_trucks_cemetery, l10_radar |
| pine_birch | pin_syl 68, bet_pen 18, que_rob 6, pop_tre 4, sor_auc 2, pic_abi 2 | the generic trees of k01_darkscape, l04_darkvalley, l13_generators, new_military |
| birch_aspen | bet_pen 66, pop_tre 16, pin_syl 8, bet_pub 6, sor_auc 2, sal_fra 2 | the generic trees of l02_garbage, l06_rostok |
| alder_swamp | aln_glu 80, bet_pub 14, sal_fra 3, fra_exc 3 | the generic trees of k00_marsh, l08_yantar, l08u_brainlab |
| floodplain | sal_alb 24, sal_fra 18, pop_nig 14, pop_alb 12, pop_tre 10, que_rob 10, fra_pen 6, aln_glu 6 | the generic trees of zaton |
| oak_mixed | que_rob 38, car_bet 18, pin_syl 12, til_cor 10, ace_pla 8, fra_exc 6, ulm_lae 4, pop_tre 4 | the generic trees of l03_agroprom, l03u_agr_underground |
| village | ace_neg 25, pru_dom 15, rob_pse 15, bet_pen 6, mal_dom 6, ace_pla 6, pop_alb 5, pop_tre 4, pyr_com 4, t_pru_cer 4, fra_exc 3, ulm_lae 2 | the generic trees of jupiter, l01_escape |
| orchard | mal_dom 35, pru_dom 25, pyr_com 15, t_pru_cer 12, ace_neg 8, jug_reg 5 | - |
| red_forest | pin_syl 45, bet_pen 35, pop_tre 8, aln_glu 4, bet_pub 3, sal_fra 3, que_rob 2 | the habitat trees of l10_red_forest |
| roadside | pop_can 22, pop_nig 14, bet_pen 14, rob_pse 10, ace_neg 10, til_cor 8, ace_pla 7, fra_pen 6, que_rub 5, aes_hip 4, ulm_min 3 | the generic trees of l12_stancia, l12_stancia_2 |
| town | ace_pla 24, bet_pen 14, til_cor 12, pop_tre 10, aes_hip 8, pop_nig 8, ace_neg 8, pop_alb 5, rob_pse 5, ace_pse 3, fra_exc 3 | the generic trees of jupiter_underground, l05_bar, l09_deadcity, l10_limansk, l11_hospital, l11_pripyat, pripyat |
| floodplain_brn | sal_alb_brn 24, sal_fra_brn 18, pop_nig_brn 14, pop_alb_brn 12, pop_tre_brn 10, que_rob_brn 10, fra_pen_brn 6, aln_glu_brn 6 | the burnt trees with foliage whose habitat is floodplain |
| birch_aspen_brn | bet_pen_brn 66, pop_tre_brn 16, bet_pub_brn 6, sor_auc_brn 2, sal_fra_brn 2 | the burnt trees with foliage whose habitat is birch_aspen |
| pine_birch_thick | que_rob 6, pop_tre 4 | the generic trees of pine_birch with a thick trunk |
| birch_aspen_dead | bet_pen_dead 66, pop_tre_dead 16, bet_pub_dead 6, sor_auc_dead 2, sal_fra_dead 2 | the dead trees of birch_aspen |
| pine_forest_dead | bet_pen_dead 9, que_rob_dead 2, pop_tre_dead 2, sor_auc_dead 1 | the dead trees of pine_forest |
| red_forest_dead | bet_pen_dead 35, pop_tre_dead 8, aln_glu_dead 4, bet_pub_dead 3, sal_fra_dead 3, que_rob_dead 2 | the dead trees of red_forest |
| alder_swamp_dead | aln_glu_dead 80, bet_pub_dead 14, sal_fra_dead 3, fra_exc_dead 3 | the dead trees of alder_swamp |
| pine_birch_dead | bet_pen_dead 18, que_rob_dead 6, pop_tre_dead 4, sor_auc_dead 2 | the dead trees of pine_birch |
| town_thick | pop_tre 10, pop_nig 8, pop_alb 5 | the generic trees of town with a thick trunk |
| pine_forest_thick | que_rob 2, pop_tre 2 | the generic trees of pine_forest with a thick trunk |
| red_forest_thick | pop_tre 8, aln_glu 4, sal_fra 3, que_rob 2 | the generic trees of red_forest with a thick trunk |
| zone_village | bet_pen 30, pin_syl 18, pop_tre 12, mal_dom 8, aln_glu 6, ace_neg 6, rob_pse 5, que_rob 4, fra_exc 3, pop_nig 3, sal_fra 2, til_cor 1, ulm_lae 1, pyr_com 1 | the habitat trees of k02_trucks_cemetery, l01_escape |
| zone_village_thick | pop_tre 12, aln_glu 6, que_rob 4, pop_nig 3, sal_fra 2 | the generic trees of zone_village with a thick trunk |
| zone_garbage | bet_pen 38, pop_tre 12, pin_syl 10, rob_pse 10, mal_dom 8, aln_glu 6, ace_neg 6, que_rob 4, fra_exc 3, pop_nig 3, sal_fra 2, til_cor 1, ulm_lae 1, pyr_com 1 | the habitat trees of l02_garbage |
| zone_garbage_thick | pop_tre 12, aln_glu 6, que_rob 4, pop_nig 3, sal_fra 2 | the generic trees of zone_garbage with a thick trunk |
| zone_agroprom | pin_syl 30, que_rob 18, bet_pen 14, car_bet 8, pop_tre 8, til_cor 6, mal_dom 6, ace_pla 5, fra_exc 4, aln_glu 3, ulm_lae 2, sor_auc 2, pyr_com 2 | the habitat trees of l03_agroprom |
| zone_agroprom_thick | que_rob 18, pop_tre 8, aln_glu 3 | the generic trees of zone_agroprom with a thick trunk |
| zone_oak_hornbeam | pin_syl 30, que_rob 18, bet_pen 14, car_bet 8, pop_tre 8, til_cor 6, ace_pla 5, fra_exc 4, aln_glu 3, ulm_lae 2, sor_auc 2 | the habitat trees of k01_darkscape, l04_darkvalley |
| zone_oak_hornbeam_thick | que_rob 18, pop_tre 8, aln_glu 3 | the generic trees of zone_oak_hornbeam with a thick trunk |
| zone_rostok | pin_syl 45, bet_pen 24, ace_neg 17, pop_nig 14, rob_pse 8, pop_tre 8, ace_pla 6, til_cor 4, sal_alb 4, fra_pen 3, ulm_min 3 | the habitat trees of l05_bar, l06_rostok |
| zone_rostok_thick | pop_nig 14, pop_tre 8, sal_alb 4 | the generic trees of zone_rostok with a thick trunk |
| zone_military | pin_syl 55, bet_pen 22, pop_tre 7, que_rob 5, aln_glu 4, rob_pse 3, ace_neg 2, pop_nig 2 | the habitat trees of l07_military, new_military |
| zone_military_thick | pop_tre 7, que_rob 5, aln_glu 4, pop_nig 2 | the generic trees of zone_military with a thick trunk |
| zone_yantar | aln_glu 30, pin_syl 20, bet_pub 20, bet_pen 14, sal_fra 6, pop_tre 5, que_rob 3, fra_exc 2 | the habitat trees of l08_yantar |
| zone_yantar_thick | aln_glu 30, sal_fra 6, pop_tre 5, que_rob 3 | the generic trees of zone_yantar with a thick trunk |
| zone_pripyat | ace_pla 22, pop_nig 14, rob_pse 12, pin_syl 12, ace_neg 8, bet_pen 8, til_cor 6, aes_hip 4, pop_tre 4, fra_pen 3, que_rob 3, pop_can 2, sor_auc 2 | the habitat trees of l09_deadcity, l11_hospital, l11_pripyat, pripyat |
| zone_pripyat_thick | pop_nig 14, pop_tre 4, que_rob 3, pop_can 2 | the generic trees of zone_pripyat with a thick trunk |
| zone_radar | pin_syl 68, bet_pen 16, pop_tre 5, que_rob 4, aln_glu 3, bet_pub 2, pic_abi 2 | the habitat trees of l10_radar |
| zone_radar_thick | pop_tre 5, que_rob 4, aln_glu 3 | the generic trees of zone_radar with a thick trunk |
| zone_town | ace_neg 14, ace_pla 14, bet_pen 10, pop_nig 10, rob_pse 10, mal_dom 8, fra_pen 8, pin_syl 8, til_cor 6, aes_hip 4, ulm_lae 3, pop_alb 3, jug_reg 2 | the habitat trees of l10_limansk |
| zone_town_thick | pop_nig 10, pop_alb 3 | the generic trees of zone_town with a thick trunk |
| zone_npp | pin_syl 30, pop_nig 14, bet_pen 14, ace_neg 8, rob_pse 8, pop_can 6, ace_pla 6, til_cor 4, sal_alb 4, fra_pen 3, ulm_min 3 | the habitat trees of l12_stancia, l12_stancia_2 |
| zone_npp_thick | pop_nig 14, pop_can 6, sal_alb 4 | the generic trees of zone_npp with a thick trunk |
| zone_pine | pin_syl 62, bet_pen 18, pop_tre 6, que_rob 4, aln_glu 4, bet_pub 3, sor_auc 2, pic_abi 1 | the habitat trees of l13_generators |
| zone_pine_thick | pop_tre 6, que_rob 4, aln_glu 4 | the generic trees of zone_pine with a thick trunk |
| zone_marsh | aln_glu 55, bet_pub 15, bet_pen 12, sal_fra 5, pop_tre 5, pin_syl 5, fra_exc 3 | the habitat trees of k00_marsh |
| zone_marsh_thick | aln_glu 55, sal_fra 5, pop_tre 5 | the generic trees of zone_marsh with a thick trunk |
| zone_jupiter | pin_syl 15, pop_nig 14, sal_alb 13, aln_glu 12, bet_pen 7, sal_fra 5, ace_neg 4, rob_pse 4, pop_alb 4, pop_can 3, ace_pla 3, bet_pub 3, til_cor 2, pop_tre 2, que_rob 2, fra_exc 2 | the habitat trees of jupiter |
| zone_jupiter_thick | pop_nig 14, sal_alb 13, aln_glu 12, sal_fra 5, pop_alb 4, pop_can 3, pop_tre 2, que_rob 2 | the generic trees of zone_jupiter with a thick trunk |
| zone_zaton | aln_glu 24, sal_alb 18, pop_nig 14, sal_fra 10, pop_alb 8, pin_syl 8, bet_pub 6, pop_tre 4, que_rob 4, ulm_lae 4, fra_exc 4, ace_neg 4 | the habitat trees of zaton |
| zone_zaton_thick | aln_glu 24, sal_alb 18, pop_nig 14, sal_fra 10, pop_alb 8, pop_tre 4, que_rob 4 | the generic trees of zone_zaton with a thick trunk |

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
| aln_glu_dead | aln_glu | 3-8 | 10 | 27 |
| bet_pen_dead | bet_pen | 3-6 | 29 | 947 |
| bet_pub_dead | bet_pub | 3-6 | 19 | 393 |
| fra_exc_dead | fra_exc | 3-6 | 7 | 24 |
| pic_abi_dead | pic_abi | 3-8 | 14 | 517 |
| pin_syl_dead | pin_syl | 3.5-8 | 18 | 2305 |
| pop_tre_dead | pop_tre | 3-6 | 27 | 611 |
| que_rob_dead | que_rob | 4-10 | 18 | 245 |
| sal_fra_dead | sal_fra | 4-10 | 19 | 393 |
| sor_auc_dead | sor_auc | 3-6 | 24 | 608 |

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
| TREE | pin_syl | 29 | 30 | 2394 | 0 |
| TREE | pin_syl_dead | 18 | 20 | 2305 | 18 |
| TREE | pic_abi | 23 | 27 | 1897 | 0 |
| TREE | pop_tre | 13 | 14 | 1752 | 0 |
| TREE | que_rob | 36 | 41 | 1433 | 0 |
| TREE | community birch_aspen | 6 | 6 | 1418 | 0 |
| TREE | community town | 6 | 6 | 1282 | 0 |
| TREE | bet_pen | 19 | 19 | 1221 | 0 |
| TREE | aln_glu | 14 | 17 | 1086 | 0 |
| TREE | community town_thick | 5 | 5 | 596 | 0 |
| TREE | community pine_birch | 8 | 8 | 551 | 0 |
| TREE | community birch_aspen_dead | 9 | 11 | 366 | 9 |
| TREE | bet_pen_dead | 2 | 2 | 336 | 2 |
| TREE | pop_can | 6 | 6 | 334 | 0 |
| TREE | pic_abi_dead | 5 | 5 | 288 | 5 |
| TREE | community pine_birch_thick | 17 | 17 | 271 | 0 |
| TREE | t_pru_cer | 12 | 13 | 245 | 0 |
| TREE | community pine_forest_thick | 4 | 5 | 215 | 0 |
| TREE | pop_nig | 6 | 6 | 179 | 0 |
| TREE | pop_alb | 3 | 3 | 167 | 0 |
| TREE | community pine_forest_dead | 10 | 10 | 142 | 10 |
| TREE | bet_pub | 3 | 3 | 111 | 0 |
| TREE | community pine_birch_dead | 5 | 5 | 100 | 5 |
| TREE | community red_forest_thick | 7 | 7 | 90 | 0 |
| TREE | community red_forest | 11 | 11 | 89 | 0 |
| TREE | jug_reg | 10 | 10 | 79 | 0 |
| TREE | community pine_forest | 4 | 4 | 78 | 0 |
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
