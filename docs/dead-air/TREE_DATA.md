# Tree data (generated)

Written by `tools/trees/make_trees.py` into `configs/dead_air_x64_trees.ltx` (docs/dead-air/TREES.md); the census of the stock trees by `tools/trees/census_trees.py` into `tools/trees/data/tree_kinds.json`. Edit the scripts, never the ltx.

## Census

- Kinds: STOCK 24 (30 keys, 515 placements), TREE 313 (335 keys, 19189 placements), YOUNG 48 (54 keys, 773 placements); 419 keys in `[tree_kinds]`, 375 signatures in `[tree_families]`.
- TREE: every standing tree (alive, dead, broken snags, the anomaly-sculpted and the burnt ones), a SpeedTree model of its species fitted to its height; YOUNG: the oversize stock bushes the shrubs keep stock (tops over `[shrub_policy] max_top`), young trees; STOCK: the lying and dead-wood models - windfalls, logs, stumps, debris - leafy or not (the season looks of their cards stay: see the last table).
- Anomalies (the sculpted byaka and anomaly trunks): their species or community as any other model's (the cards' species, else the habitat's community); dead when their main cards are bare or dead or they have none, alive with leafy cards.
- Burnt trees: with foliage (leafy cards) alive and resprouting, `community=<habitat>_brn` of the variants `<id>_brn` - the species with a charred base: `bark_tex` the char layer, `bark_tex_upper` the species' main bark (its upper layer where its own zone ends by 3.5 m), `bark_zone` the scorch line (0.12 of the tree's height, 1-3 m) blended over 0.6 m; bare ones dead and charred all the way up, `species=<id>_char` (the commonest species of their habitat, `bark_tex_upper = -1`). The char: the photographed `char` layer.
- Dead trees (every `dead` kind but the burnt snags: the dead and broken snags, the bare anomalies, the Red Forest's pines): the variants `<id>_dead` of the species their pick can give them (`species=<id>_dead`, `community=<community>_dead` - conifers for a conifer kind, broadleaves for the others, at the community's shares) wear the dead barks: `deadwood_bark` (a dead pine's bleached plates, a third of them fallen) up the trunk, `deadwood_bare` (weathered silver-grey wood) above the species' own zone, 3-6 m at the least. 1 variants, 8 dead communities.
- Keys: da_shrubs.cpp read_part_keys / kind_of, reproduced by tools/trees/census_trees.py: part key = FNV-1a 64 of the lower-case shader string, its zero, the u32 triangle count of the full-detail window and the wrapping sum of the triangles' hashes (vertices as mm positions and uv mod 2048, sorted per triangle); kind key = FNV-1a 64 over the sorted part keys (u64 LE).
- Parity (the census code on the raw levels): 96 of 96 [shrub_kinds] keys computed; 96 of 96 [shrub_families] rows reproduced exactly; 419 of 419 tree-set keys of the inventory computed; 385 of 385 exported copies: the sidecar part keys equal this code's; the engine's own shrub census in a game log: l01_escape: equal (FLODs, bushes, oversize 2444/1267/28).
- Height (`h=`): the stock model's height (model space); its tree is its species' SpeedTree model nearest in height and crown, scaled to it; the stock trunk's centre line (`[tree_trunks]`, tools/trees/data/tree_trunks.json) finds the stock trunk's collision.
- Species: only those with SpeedTree models (the keys of `tools/trees/speedtree/models.json`) and the variants the kinds reach (`_dead`, `_brn`, `_char`); a kind whose own species has none takes its habitat's community as a generic kind does; a community lists only such species (the others dropped, the rest keeping their shares; one left with none takes every modelled species at equal shares).
- Species of a kind: its main cards (`species=`; a model in two species' cards takes the larger card area): pine `pin_syl`, spruce `pic_abi`, birch `bet_pen` (`bet_pub` where 60 % of its placements stand in the swamp levels), oak `que_rob`, alder `aln_glu`, cherry `t_pru_cer`, walnut `jug_reg`, willow `sal_alb` (tall, 18 m and more) or `sal_fra`, poplar `pop_nig` (a column: span under 0.4 of the height), `pop_tre` (models under 12 m: the aspen groves), `pop_alb` (tall, on wet ground) or `pop_can` (tall rows). The generic broadleaf cards and the bare dead trees take `community=` of the levels most of their placements stand in (LEVEL_COMMUNITY); the engine draws each placement's species from it (the conifer flag picks conifers, the rest broadleaves, at most `kinds_per_level_species` templates of a kind on a level).
- A kind flagged `habitat` (a generic broadleaf card, a spruce card, a poplar card that is no column, a living card without the species of its own or with a species without models) takes, on a level `[tree_levels]` names, that level's own community instead (ZONES: the species of the real Exclusion Zone place behind the level, by share; `thick` kinds the community's `_thick` list, the shade-tolerant ones of a dense stand): the engine draws up to `kinds_per_level_species` species for the kind by share, without repeats, among those whose models reach the kind's height. Elsewhere it keeps `species=` or `community=`. The Red Forest's red and dead kinds are never `habitat`. `cb=` and `w=` are the kind's crown base and crown width (m, the stock model's card extent): the SpeedTree model nearest that form is chosen.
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

`[tree_kinds]` carries no flags but `dead`, `red`, `conifer`, `sapling`, `habitat` and `thick`, and no keys but `species`, `community`, `h`, `cb` and `w`.

## Inputs a re-run picks up

- `tools/shrubs/textures/out/tree_layers.json` (the tree layers in the shrubs' arrays): `species` - per species id the layers `leaf_a`, `leaf_b`, `card`, `leaflet`, `needles`, `bark`, `bark_upper` with `leaf_fit`, `card_fit`, `leaf_hull`, a photographed species' `card_cover` (its card's coverage of its square, the species' `card_cover` key) (computed from the layers' `box_mm` as the shrubs' are where an entry has none); `bark_types` - the `char` layer of the burnt variants and every bark layer's tile scale (the species' `bark_scale`: its lower bark's, a burnt variant's main bark's, a snag's char's); the far tiers' bark from `texture_stats.json`. `bark_types` gives the dead barks too (`deadwood_bark`, `deadwood_bare`: the dead variants).
- `tools/shrubs/textures/tree_leaf_botany.py`: the leaf elements (sizes, sprays, compound leaves, tufts) the species take.
- `tools/trees/speedtree/models.json` (the SpeedTree models): `gamedata/meshes/da/trees/*.st9` in the asset source.
- `tools/trees/data/*.json`: re-run `census_trees.py` only when the levels or the inventory change.

## Species, communities, kinds

| # | id | species | height (m) | leaves | flowers | fruit | catkins / cones | leaf out / full | flowers | ripe | autumn peak | bare | autumn order | bark zone (m) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 1 | que_rob | *Quercus robur L.* | 20-28 | spray (6) lobed | none | nut | hanging | 127 / 150 | 126-140 | 262 | 300 | 320 | top 0.45, shade -0.3, marcescent 0.6 | 4-10 |
| 2 | que_rob_brn | *Quercus robur L. - burnt: a charred base* | 20-28 | spray (6) lobed | none | nut | hanging | 127 / 150 | 126-140 | 262 | 300 | 320 | top 0.45, shade -0.3, marcescent 0.6 | 0.7-1.3 |
| 3 | que_rob_char | *Quercus robur L. - burnt: charred all the way up* | 20-28 | spray (6) lobed | none | nut | hanging | 127 / 150 | 126-140 | 262 | 300 | 320 | top 0.45, shade -0.3, marcescent 0.6 | - |
| 4 | que_rob_dead | *Quercus robur L. - dead: the dead barks* | 20-28 | spray (6) lobed | none | nut | hanging | 127 / 150 | 126-140 | 262 | 300 | 320 | top 0.45, shade -0.3, marcescent 0.6 | 4-10 |

### Communities

| community | species (share %) | the trees that take it |
|---|---|---|
| pine_forest | que_rob 2 | the generic trees of k02_trucks_cemetery, l10_radar |
| pine_birch | que_rob 6 | the generic trees of k01_darkscape, l04_darkvalley, l13_generators, new_military |
| birch_aspen | que_rob 1 | the generic trees of l02_garbage, l06_rostok |
| alder_swamp | que_rob 1 | the generic trees of k00_marsh, l08_yantar, l08u_brainlab |
| floodplain | que_rob 10 | the generic trees of zaton |
| oak_mixed | que_rob 38 | the generic trees of l03_agroprom, l03u_agr_underground |
| village | que_rob 1 | the generic trees of jupiter, l01_escape |
| orchard | que_rob 1 | - |
| red_forest | que_rob 2 | the habitat trees of l10_red_forest |
| roadside | que_rob 1 | the generic trees of l12_stancia, l12_stancia_2 |
| town | que_rob 1 | the generic trees of jupiter_underground, l05_bar, l09_deadcity, l10_limansk, l11_hospital, l11_pripyat, pripyat |
| floodplain_brn | que_rob_brn 10 | the burnt trees with foliage whose habitat is floodplain |
| birch_aspen_brn | que_rob_brn 1 | the burnt trees with foliage whose habitat is birch_aspen |
| floodplain_dead | que_rob_dead 10 | the dead trees of floodplain |
| birch_aspen_dead | que_rob_dead 1 | the dead trees of birch_aspen |
| pine_forest_dead | que_rob_dead 2 | the dead trees of pine_forest |
| red_forest_dead | que_rob_dead 2 | the dead trees of red_forest |
| alder_swamp_dead | que_rob_dead 1 | the dead trees of alder_swamp |
| pine_birch_dead | que_rob_dead 6 | the dead trees of pine_birch |
| town_dead | que_rob_dead 1 | the dead trees of town |
| village_dead | que_rob_dead 1 | the dead trees of village |
| zone_village | que_rob 4 | the habitat trees of k02_trucks_cemetery, l01_escape |
| zone_village_thick | que_rob 4 | the generic trees of zone_village with a thick trunk |
| zone_garbage | que_rob 4 | the habitat trees of l02_garbage |
| zone_garbage_thick | que_rob 4 | the generic trees of zone_garbage with a thick trunk |
| zone_agroprom | que_rob 18 | the habitat trees of l03_agroprom |
| zone_agroprom_thick | que_rob 18 | the generic trees of zone_agroprom with a thick trunk |
| zone_oak_hornbeam | que_rob 18 | the habitat trees of k01_darkscape, l04_darkvalley |
| zone_oak_hornbeam_thick | que_rob 18 | the generic trees of zone_oak_hornbeam with a thick trunk |
| zone_rostok | que_rob 1 | the habitat trees of l05_bar, l06_rostok |
| zone_rostok_thick | que_rob 1 | the generic trees of zone_rostok with a thick trunk |
| zone_military | que_rob 5 | the habitat trees of l07_military, new_military |
| zone_military_thick | que_rob 5 | the generic trees of zone_military with a thick trunk |
| zone_yantar | que_rob 3 | the habitat trees of l08_yantar |
| zone_yantar_thick | que_rob 3 | the generic trees of zone_yantar with a thick trunk |
| zone_pripyat | que_rob 3 | the habitat trees of l09_deadcity, l11_hospital, l11_pripyat, pripyat |
| zone_pripyat_thick | que_rob 3 | the generic trees of zone_pripyat with a thick trunk |
| zone_radar | que_rob 4 | the habitat trees of l10_radar |
| zone_radar_thick | que_rob 4 | the generic trees of zone_radar with a thick trunk |
| zone_town | que_rob 1 | the habitat trees of l10_limansk |
| zone_town_thick | que_rob 1 | the generic trees of zone_town with a thick trunk |
| zone_npp | que_rob 1 | the habitat trees of l12_stancia, l12_stancia_2 |
| zone_npp_thick | que_rob 1 | the generic trees of zone_npp with a thick trunk |
| zone_pine | que_rob 4 | the habitat trees of l13_generators |
| zone_pine_thick | que_rob 4 | the generic trees of zone_pine with a thick trunk |
| zone_marsh | que_rob 1 | the habitat trees of k00_marsh |
| zone_marsh_thick | que_rob 1 | the generic trees of zone_marsh with a thick trunk |
| zone_jupiter | que_rob 2 | the habitat trees of jupiter |
| zone_jupiter_thick | que_rob 2 | the generic trees of zone_jupiter with a thick trunk |
| zone_zaton | que_rob 4 | the habitat trees of zaton |
| zone_zaton_thick | que_rob 4 | the generic trees of zone_zaton with a thick trunk |

### Burnt variants

| variant | species | bark | scorch zone (m) | kinds (their mean height, m) |
|---|---|---|---|---|
| que_rob_brn | que_rob | charred base | 0.7-1.3 | 19e3c0cc30795fea, e3e12950c5b30f49 (7.25) |
| que_rob_char | que_rob | charred all the way up | - | 6fdf973e3bd9941f, a8fe9a99fa22283c (18.1) |

### Dead variants

| variant | species | deadwood_bark -> deadwood_bare (m) | dead kinds | their placements |
|---|---|---|---|---|
| que_rob_dead | que_rob | 4-10 | 68 | 3793 |

### Leaf elements and barks

The generator's elements at the species' mean sizes against the ones the layers' squares were fitted to (`tree_layers.json` `element`, `card_element`; m); `card`: the spray species' sprays. The bark: its layers and the tile scale (the upper layer's after a slash: `bark_scale_upper`). Dead wood wears its layers as they are (the dead and charred variants' own weathered barks).

| species | taken from the botany | leaf element | layers' | spray | layers' card | bark (scale) |
|---|---|---|---|---|---|---|
| que_rob | leaf_angle, leaf_len, leaf_phyllo, leaf_wid, leaflets, spray_len | - | - | - | - | oak / ash_young (4.5 / 3.6667) |

### Kinds

| class | species or community | kinds | keys | placements | of them dead kinds |
|---|---|---|---|---|---|
| STOCK | fallen | 15 | 18 | 364 | 0 |
| STOCK | log | 3 | 4 | 65 | 0 |
| STOCK | debris | 4 | 4 | 47 | 4 |
| STOCK | stump | 2 | 4 | 39 | 0 |
| TREE | que_rob | 101 | 109 | 4074 | 0 |
| TREE | community birch_aspen | 13 | 19 | 3496 | 0 |
| TREE | community village | 42 | 42 | 2581 | 0 |
| TREE | community town | 11 | 11 | 1398 | 0 |
| TREE | community pine_forest_dead | 17 | 18 | 1236 | 17 |
| TREE | community pine_forest | 18 | 19 | 1135 | 0 |
| TREE | community floodplain | 18 | 18 | 1111 | 0 |
| TREE | community pine_birch | 17 | 17 | 876 | 0 |
| TREE | community red_forest_dead | 7 | 8 | 751 | 7 |
| TREE | community birch_aspen_dead | 11 | 13 | 702 | 11 |
| TREE | community alder_swamp | 13 | 14 | 449 | 0 |
| TREE | community red_forest | 17 | 19 | 431 | 0 |
| TREE | community pine_birch_dead | 7 | 7 | 394 | 7 |
| TREE | community floodplain_dead | 6 | 6 | 265 | 6 |
| TREE | community village_dead | 3 | 3 | 191 | 3 |
| TREE | que_rob_char | 2 | 2 | 35 | 2 |
| TREE | community alder_swamp_dead | 7 | 7 | 24 | 7 |
| TREE | community floodplain_brn | 1 | 1 | 22 | 0 |
| TREE | community birch_aspen_brn | 1 | 1 | 17 | 0 |
| TREE | community town_dead | 1 | 1 | 1 | 1 |
| YOUNG | community floodplain_dead | 3 | 3 | 146 | 3 |
| YOUNG | community pine_birch | 4 | 4 | 136 | 0 |
| YOUNG | community alder_swamp | 5 | 5 | 105 | 0 |
| YOUNG | community birch_aspen | 4 | 6 | 103 | 0 |
| YOUNG | community town | 5 | 6 | 96 | 0 |
| YOUNG | community pine_birch_dead | 2 | 2 | 70 | 2 |
| YOUNG | community pine_forest | 2 | 3 | 36 | 0 |
| YOUNG | community floodplain | 10 | 10 | 26 | 0 |
| YOUNG | community red_forest | 5 | 5 | 26 | 0 |
| YOUNG | que_rob | 2 | 3 | 11 | 0 |
| YOUNG | community pine_forest_dead | 3 | 3 | 10 | 3 |
| YOUNG | community oak_mixed | 2 | 3 | 5 | 0 |
| YOUNG | community birch_aspen_dead | 1 | 1 | 3 | 1 |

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
