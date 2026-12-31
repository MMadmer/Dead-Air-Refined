# Third-party content: authors, licences, notifications

The content bundles of Dead Air: Refined carry work by other people. This page is the ledger of
who made what, on what terms it is used, and whom to notify. It is the place to check before a
release that changes the content set, and the list of addresses to write to.

Where a set was taken through the DeadAir-x64 project's redistribution
(`Dead-Air-x64-HD`, `DeadAir-x64-Animation`), the terms below are the ones its README states;
the sets are used unchanged.

## Sets and authors

| Set | Author | Terms | Used for |
| --- | --- | --- | --- |
| Environment textures (1.6.0) | Dead Air: Refined | Part of the mod | `textures/briks, crete, detail, door, floor, glas, glass, grnd, mtl, prop, roof, ston, tile, veh, wall, water, wind, wood`: Dead Air's own textures (or GSC's uncompressed CoP SDK sources of the same picture) upscaled 2-4x with Real-ESRGAN x4plus (BSD-3-Clause, a tool; the output is the project's), colour pinned to Dead Air's file at its own texel scale; bump pairs re-encoded the way the SDK does. Where the upscale gained nothing, Dead Air's own file is used |
| Tree and foliage cards (1.6.0) | Dead Air: Refined | Part of the mod | `textures/trees` and the season sets: branches grown procedurally inside the layout of Dead Air's card; leaves from ambientCG LeafSet004/006/007/008/009/012/013/014/016/024 (CC0), needle sprays from Poly Haven `fir_tree_01` and `pine_tree_01` (CC0), bark from ambientCG Bark001/006 (CC0); reeds, sedge, sprouts, forest walls and the bush from GSC's own CoP SDK pictures; colour statistics from Dead Air's cards (and, for summer, from the summer pack shipped with Dead Air - numbers only, no pixels). Dead Air's own `trees_atp_*` pictures are not used |
| Season sets (1.6.0) | Dead Air: Refined | Part of the mod | `textures/seasons/<winter, spring_early, spring_mid, spring_late, summer>`: the cards above that stock models still wear (reeds, sedge, duckweed, forest walls, the stock fallen trees and debris, props) in each look, their barks in winter, Dead Air's own terrain, grass atlas and PDA maps recoloured, the leaf decals and the ivy in winter. Winter's art direction followed screenshots of "Yet Another Winter Mod" (look only; the mod itself was not used) |
| Trees and shrubs (1.7.0) | Dead Air: Refined | Part of the mod | `meshes/da/trees`, `meshes/da/shrubs`: modelled for the project in the SpeedTree Modeler (`tools/trees/speedtree`). Their leaves and barks: [Tree photographs](#tree-photographs-170) |
| Bark upscale | DeadAir-x64 project (from the game's own textures) | Part of the port | Eight bark textures in `textures/trees` |
| Backpack scene bags (1.6.0) | Dead Air: Refined | Part of the mod | `meshes/dynamics/weapons/wpn_eat/backpack/dar_bag_*_hud.ogf`, `textures/act/dar_bag_*`: a bag for every kind of backpack the slot holds and a cheap default one, modelled and textured procedurally by the project (`tools/scene_bag`). Each sits on the original bag's two-bone skeleton and keeps its outer size, and the zipper runs along the pull's own path, so the hands meet the bag where they did; the motions stay Mirrowel's (row below) |
| Landing roll sound | Dead Air: Refined (the project's own recording, 05.09.2026) | Part of the mod | `sounds/actor/fall_roll.ogg` - converted to mono 44.1 kHz and given the X-Ray ogg comment by the project |
| Steps in snow (1.7.0) | **Corsica_S**, cut into single steps by **Iwan Gabovitch** (qubodup), <https://opengameart.org/content/41-snow-shoe-steps> | CC0 | `sounds/dead_air_x64/snow/step_*.ogg` - six takes, their rumble cut, brought to the loudness of the game's own steps by the project (`tools/audio/snow_step_sounds.py`) |
| Ricochets (1.7.0) | **cedarstudios**, recordings of real shooting outdoors: <https://freesound.org/s/148840/>, <https://freesound.org/s/148827/>, <https://freesound.org/s/148833/> | CC0 | `sounds/dead_air_x64/ricochet/ricochet_*.ogg`, cut and levelled by `tools/audio/ricochet_sounds.py` |
| Spent cases and ice (1.6.0) | Dead Air: Refined | Part of the mod | `meshes/dynamics/weapons/shells`, `textures/wpn/dar_shells*`, `sounds/dead_air_x64/shells`, `sounds/dead_air_x64/ice`: made by `tools/shells` and `tools/ice` |
| Night music of the levels (the original game's files) | **FugaSatanae**: "Shadows", "Cellardoor", "Behind the Mirror", the album "Project History", <https://archive.org/details/ooll-h007_201408> | CC BY-ND 3.0 | `sounds/music/night/night_amb01` (an excerpt), `night_amb05`, `night_amb06` and their copies `night_amb_01`, `_05`, `_06`: not altered, played with the streamer mode on as well |
| Music of the original game | **Not identified** by two fingerprint services and the published track lists | **Not established** | `sounds/music/menu`, `day/amb10`, `day/amb16`, `night/night_amb08`, `underground/undergrnd_02`, `_03`, `_04`, `guitar_28`; not in the streamer mode's list (`dead_air_x64_sound_rights.ltx`) for want of an owner |
| Menu music (1.7.0) | **Brylie Christopher Oxley**, <https://archive.org/details/BrylieChristopherOxleyGuitar20180331c> | CC0 | `addons/dead_air_refined/screens/music/brylie_guitar_2018_03_31.ogg` - guitar, 2018-03-31d |
| Menu music (1.7.0) | **Brylie Christopher Oxley**, <https://archive.org/details/BrylieChristopherOxleyGuitar20180409> | CC0 | `addons/dead_air_refined/screens/music/brylie_guitar_2018_04_09.ogg`, `_09b`, `_09c`, `_09d`, `_09e` - guitar, 2018-04-09 to 2018-04-09e |
| Pause menu music (1.7.0) | **Cyanide Bastard** (Yegor Smirnov), "Flight To Nowhere", <https://archive.org/details/GT599> | CC0 | `addons/dead_air_refined/screens/music/flight_to_nowhere.ogg` - unchanged |
| **FDDA 0.9b** (food, drink, drugs, harvest) | **Feel_Fried** | Public Domain | `enhanced_animations.script`, `take_item_anim.script`, `ciga_effects.script`, the `item_ea_*` hud sections, `meshes/dynamics/weapons/wpn_eat`, `meshes/anomaly_weapons/hud_hands_animation/zzzz_ea_*`, `textures/usable_items`, `sounds/interface/item_usage`, `anims/itemuse_anm_effects` |
| Sounds of the parkour (1.7.0): the strains | **Iwan Gabovitch** (qubodup), <https://opengameart.org/content/15-vocal-male-strainhurtpainjump-sounds> | CC0 | `sounds/dead_air_x64/parkour/effort_*.ogg`, cut and levelled by `tools/audio/parkour_sounds.py` |
| Sounds of the parkour (1.7.0): the slide | **FocusBay**, "Falling In Dirt", <https://freesound.org/people/FocusBay/sounds/210867/>; **Joao_Janz**, "Boots Dirt Foot Slide", <https://freesound.org/people/Joao_Janz/sounds/504290/> | CC0 | `sounds/dead_air_x64/parkour/slide_*.ogg` |
| Sounds of the parkour (1.7.0): the palms, the cloth, the breath | Sonniss GameAudioGDC bundle, part 9: "Foley T-Shirt" by InMotionAudio, "Vox Hominis" by SoundBits | Royalty free, for use in a game | `sounds/dead_air_x64/parkour/palm_*.ogg`, `cloth_*.ogg`, `breath_*.ogg` |
| Motions of the knife kills (1.7.0) | Dead Air: Refined | Part of the mod | `items_anm_knife_kills.ltx`, `knife_kills.omf`, `actors\knife_kills\men.omf`, made by `tools/animation/knife_kills.py`. The key poses of both people (`tools/animation/data/knife_kills_poses.json`) were measured from the silent kills of Metro: Last Light Redux and fitted to the skeletons, the knife and the timing of this game; no file of that game is in the mod |
| Flying blood (1.7.0) | Dead Air: Refined | Part of the mod | `textures/pfx/pfx_blood_drops.dds`, computed by `tools/graphics/gen_blood_drops.py` |
| Motions of the parkour and of the landing roll (1.7.0) | Dead Air: Refined | Part of the mod | `items_anm_parkour.ltx`, `items_anm_landing_roll.ltx`, written by hand; `parkour.omf`, `landing_roll.omf`, made from them |
| **FDDA Enhanced Animations - Food and Drinks** | **Mirrowel** | Creative Commons | `ea_addon_mirrowel.ltx`, `zzzz_ea_a_main.omf`, the matching item models; for the backpack scene only the motions: `zzzz_ea_backpack.omf` (hands) and `wpn_backpack_act_hud_anm.omf` (the zipper pull) |
| **Headgear Animations** (helmets) | **lizzardman** | Permission given publicly on 27.08.2026 ("everything in open access may be used freely") | `headgear_*` omfs, `meshes/dynamics/weapons/wpn_headgear`, `textures/headgear_hud`, `sounds/actor/headgear_hud` |
| **FDDA Redone / "Anomation"** (outfits, body search) | **lizzardman** | Same permission | `liz_*` omfs, `meshes/anomaly_weapons/liz_outfit_animations`, `textures/liz_outfit_animations`, `sounds/actor/liz_*` |
| **MFS bread and sausage anims** | **ZeburG** / MFS team, <https://www.moddb.com/members/zeburg> | Author's permission (via the DeadAir-x64 project) | `mfs_*` omfs, `meshes/dynamics/mfs`, `textures/usable_items/mfs`, `sounds/interface/item_usage/mfs_*` |
| 3D PDA | Gunslinger team | See `README.md` | `meshes/dynamics/devices/dev_pda`, `pda_hands_animation.omf`, `textures/item/item_kpk*`, `textures/ui/ui_deadpda*`, `ui_pda_loadscreen*`, `meshes/gwr`, `textures/gwr` |
| 3D PDA hand motions on the Dead Air hands rig | **Dead Air: Weapons Evolution** addon | Part of the addon | the show, holster and walk clips of `pda_hands_animation.omf` (the rest of the set is carried over by `tools/animation/pda_hands_da.py`, calibrated on the addon's rest pose); the device scale and its seat in the palms; the aim zoom of the game's weapons (`configs/dead_air_x64_aim_zoom.ltx`) |
| Start screen (1.7.0) | Dead Air: Refined; the typeface Anton by Vernon Adams, <https://fonts.google.com/specimen/Anton> | Part of the mod; the typeface is SIL Open Font License 1.1 | `textures/ui/ui_start_title.dds`: the title and the engine's lockup set in Anton and worn by the project (the picture only; no font file is shipped); `textures/ui/ui_start_smoke.dds`: GSC's own `pfx_smoke_a`, `_b`, `_c` from the CoP SDK, as one sheet |
| Outlines of the interface's letters (1.7.0) | GSC Game World and the authors of Dead Air: the letters of the game's own bitmap fonts (`textures/ui/ui_font_*`) | Traced from the pictures by `tools/ui/trace_fonts.py`; no font file of anybody was used | `fonts/*.ttf`, `configs/dead_air_x64_fonts.ltx` |
| The flesh of the cuts (1.7.0) | Dead Air: Refined; the nine cross-sections were generated for the project | Part of the mod | `textures/gore/gore_cut.dds`, `gore_cut_bump.dds`, `gore_cut_bump#.dds`: the relief and the gloss are worked out from the pictures |
| Wear of the interface and the pictures of its system windows (1.7.0) | Dead Air: Refined | Part of the mod | `textures/ui/ui_xms_material.dds`: noise made by `tools/graphics/make_ui_material_tile.py`; `textures/ui/ui_sys_update.dds`, `ui_sys_update_major.dds`, `ui_sys_content.dds`: screenshots of the mod itself |

## Tree photographs (1.7.0)

The trees' leaf, needle and bark layers (`textures/da/shrub_leaf_d|n`, `shrub_bark_d|n`) are made from scans and
photographs (`TREES_TEXTURES.md`): The Grove 11's bark scans and The Grove - Twigs' twig atlases (the author's licences
of the add-ons: the files themselves are not shipped, the game's own layers are made from them); CC0 scans of
ambientCG (Lennart Demes: Bark 004), Poly Haven (Charlotte Baglioni: bark_willow_02, sakura_bark) and Wikimedia
Commons (AnRo0002: 20140217Ulmus_minor1); and the Wikimedia Commons files below, each under the licence named - the
game's layers made from them are shared under the same terms. `sources.json` in the asset source's work folders
(`work/trees/textures/bark`, `.../leaf`) holds every source with its url.

| File (Wikimedia Commons) | Author | Licence | Used for |
| --- | --- | --- | --- |
| [2021-03-03 10 37 16 Box Elder bark along Terrace Boulevard in the Parkway Village section of Ewing Township, Mercer County, New Jersey.jpg](https://commons.wikimedia.org/wiki/File:2021-03-03_10_37_16_Box_Elder_bark_along_Terrace_Boulevard_in_the_Parkway_Village_section_of_Ewing_Township%2C_Mercer_County%2C_New_Jersey.jpg) | Famartin | CC BY-SA 4.0 | bark |
| [2023-03-24 16 09 01 Norway Spruce bark along Aquetong Lane in the Mountainview section of Ewing Township, Mercer County, New Jersey.jpg](https://commons.wikimedia.org/wiki/File:2023-03-24_16_09_01_Norway_Spruce_bark_along_Aquetong_Lane_in_the_Mountainview_section_of_Ewing_Township%2C_Mercer_County%2C_New_Jersey.jpg) | Famartin | CC BY-SA 4.0 | bark |
| [2023-06-19 11 18 53 Bark on a large Black Locust within the forest in Ann M. Banchoff Park in the Mountainview section of Ewing Township, Mercer County, New Jersey.jpg](https://commons.wikimedia.org/wiki/File:2023-06-19_11_18_53_Bark_on_a_large_Black_Locust_within_the_forest_in_Ann_M._Banchoff_Park_in_the_Mountainview_section_of_Ewing_Township%2C_Mercer_County%2C_New_Jersey.jpg) | Famartin | CC BY-SA 4.0 | bark |
| [2024-10-05 14 22 50 Apple tree bark along Westwood Drive in the Mountainview section of Ewing Township, Mercer County, New Jersey.jpg](https://commons.wikimedia.org/wiki/File:2024-10-05_14_22_50_Apple_tree_bark_along_Westwood_Drive_in_the_Mountainview_section_of_Ewing_Township%2C_Mercer_County%2C_New_Jersey.jpg) | Famartin | CC BY-SA 4.0 | bark |
| [Carpinus betulus trunk 01 by Line1.jpg](https://commons.wikimedia.org/wiki/File:Carpinus_betulus_trunk_01_by_Line1.jpg) | Liné1 | CC BY-SA 3.0 | bark |
| [Efremov Grove - 2026 - Oak bark.jpg](https://commons.wikimedia.org/wiki/File:Efremov_Grove_-_2026_-_Oak_bark.jpg) | Юрий Д.К. | CC BY 4.0 | bark |
| [Escorça de prunera per les Eres, Gata.jpg](https://commons.wikimedia.org/wiki/File:Escor%C3%A7a_de_prunera_per_les_Eres%2C_Gata.jpg) | Joanbanjo | CC BY-SA 4.0 | bark |
| [Juglans regia 03.JPG](https://commons.wikimedia.org/wiki/File:Juglans_regia_03.JPG) | Dalgial | CC BY-SA 3.0 | bark |
| [Kalchbühler Borke.JPG](https://commons.wikimedia.org/wiki/File:Kalchb%C3%BChler_Borke.JPG) | Joris Egger | CC BY-SA 3.0 | bark |
| [Kleve-Warbeyen Schaarweg 56 Walnussallee Hohe Weide PM19-04.jpg](https://commons.wikimedia.org/wiki/File:Kleve-Warbeyen_Schaarweg_56_Walnussallee_Hohe_Weide_PM19-04.jpg) | Pieter Delicaat | CC BY-SA 4.0 | bark |
| [Lenticels on Rowan bark, Chapeltoun, North Ayrshire.jpg](https://commons.wikimedia.org/wiki/File:Lenticels_on_Rowan_bark%2C_Chapeltoun%2C_North_Ayrshire.jpg) | Rosser1954 | CC BY 4.0 | bark |
| [Pinus sylvestris bark 2025.jpg](https://commons.wikimedia.org/wiki/File:Pinus_sylvestris_bark_2025.jpg) | Akkbula | CC BY-SA 4.0 | bark |
| [Ruhland, Gartenanlage Hundemeile, Schwarzerle am Schwarzwasser-Ufer, Rinde, Winter, 03.jpg](https://commons.wikimedia.org/wiki/File:Ruhland%2C_Gartenanlage_Hundemeile%2C_Schwarzerle_am_Schwarzwasser-Ufer%2C_Rinde%2C_Winter%2C_03.jpg) | Wilhelm Zimmerling PAR | CC BY-SA 4.0 | bark |
| [Бял бряст – кора 2.jpg](https://commons.wikimedia.org/wiki/File:%D0%91%D1%8F%D0%BB_%D0%B1%D1%80%D1%8F%D1%81%D1%82_%E2%80%93_%D0%BA%D0%BE%D1%80%D0%B0_2.jpg) | Димитър Найденов / Dimìtar Nàydenov | CC BY-SA 4.0 | bark |
| [Трепетлика – кора 6.jpg](https://commons.wikimedia.org/wiki/File:%D0%A2%D1%80%D0%B5%D0%BF%D0%B5%D1%82%D0%BB%D0%B8%D0%BA%D0%B0_%E2%80%93_%D0%BA%D0%BE%D1%80%D0%B0_6.jpg) | Utar Sigmal | CC BY-SA 4.0 | bark |
| [00553a02.tif](https://commons.wikimedia.org/wiki/File:00553a02.tif) | Klaus Rassinger (Museum Wiesbaden) | CC BY-SA 4.0 | leaves |
| [2020 year. Herbarium. Acer negundo. img-022.jpg](https://commons.wikimedia.org/wiki/File:2020_year._Herbarium._Acer_negundo._img-022.jpg) | Dmitry Makeev | CC BY-SA 4.0 | leaves |
| [2020 year. Herbarium. Acer negundo. img-024.jpg](https://commons.wikimedia.org/wiki/File:2020_year._Herbarium._Acer_negundo._img-024.jpg) | Dmitry Makeev | CC BY-SA 4.0 | leaves |
| [2020 year. Herbarium. Salix alba. img-007.jpg](https://commons.wikimedia.org/wiki/File:2020_year._Herbarium._Salix_alba._img-007.jpg) | Dmitry Makeev | CC BY-SA 4.0 | leaves |
| [2020 year. Herbarium. Salix alba. img-015.jpg](https://commons.wikimedia.org/wiki/File:2020_year._Herbarium._Salix_alba._img-015.jpg) | Dmitry Makeev | CC BY-SA 4.0 | leaves |
| [2020 year. Herbarium. Salix alba. img-019.jpg](https://commons.wikimedia.org/wiki/File:2020_year._Herbarium._Salix_alba._img-019.jpg) | Dmitry Makeev | CC BY-SA 4.0 | leaves |
| [2020 year. Herbarium. Sorbus aucuparia. img-032.jpg](https://commons.wikimedia.org/wiki/File:2020_year._Herbarium._Sorbus_aucuparia._img-032.jpg) | Dmitry Makeev | CC BY-SA 4.0 | leaves |
| [2020 year. Herbarium. Sorbus aucuparia. img-036.jpg](https://commons.wikimedia.org/wiki/File:2020_year._Herbarium._Sorbus_aucuparia._img-036.jpg) | Dmitry Makeev | CC BY-SA 4.0 | leaves |
| [Aesculus hippocastanum scanned leaf.png](https://commons.wikimedia.org/wiki/File:Aesculus_hippocastanum_scanned_leaf.png) | Andrikkos | CC BY-SA 3.0 | leaves |
| [Hering 02.023.jpg](https://commons.wikimedia.org/wiki/File:Hering_02.023.jpg) | Klaus Rassinger (Museum Wiesbaden) | CC BY-SA 4.0 | leaves |
| [Hering 19.362.jpg](https://commons.wikimedia.org/wiki/File:Hering_19.362.jpg) | Klaus Rassinger (Museum Wiesbaden) | CC BY-SA 4.0 | leaves |
| [Korina 2021-01-29 Robinia pseudoacacia.jpg](https://commons.wikimedia.org/wiki/File:Korina_2021-01-29_Robinia_pseudoacacia.jpg) | korina.info | CC BY-SA 4.0 | leaves |
| [Populus × canadensis (5002310169).jpg](https://commons.wikimedia.org/wiki/File:Populus_%C3%97_canadensis_%285002310169%29.jpg) | Matt Lavin from Bozeman, Montana, USA | CC BY-SA 2.0 | leaves |
| [Salix fragilis (s. str.) sl11.jpg](https://commons.wikimedia.org/wiki/File:Salix_fragilis_%28s._str.%29_sl11.jpg) | Stefan.lefnaer | CC BY-SA 4.0 | leaves |
| [Stellwaag 00174a01.jpg](https://commons.wikimedia.org/wiki/File:Stellwaag_00174a01.jpg) | Klaus Rassinger (Museum Wiesbaden) | CC BY-SA 4.0 | leaves |
| [Stellwaag 00176a01.jpg](https://commons.wikimedia.org/wiki/File:Stellwaag_00176a01.jpg) | Klaus Rassinger (Museum Wiesbaden) | CC BY-SA 4.0 | leaves |
| [Stellwaag 00486a02.jpg](https://commons.wikimedia.org/wiki/File:Stellwaag_00486a02.jpg) | Klaus Rassinger (Museum Wiesbaden) | CC BY-SA 4.0 | leaves |
| [Stellwaag 00550a02.tif](https://commons.wikimedia.org/wiki/File:Stellwaag_00550a02.tif) | Klaus Rassinger (Museum Wiesbaden) | CC BY-SA 4.0 | leaves |
| [Stellwaag 00587a01.tif](https://commons.wikimedia.org/wiki/File:Stellwaag_00587a01.tif) | Klaus Rassinger (Museum Wiesbaden) | CC BY-SA 4.0 | leaves |

## Who has to be notified

No set in the content bundles asks for a notification.

The animation authors did not ask for a notification; the terms are attribution (MIT and
Creative Commons require the notice to travel with the work, which this page and the readme
provide) and, for lizzardman and ZeburG, the permission already given. ModDB profiles, should a
question come up: lizzardman <https://www.moddb.com/members/lizzardman>, ZeburG
<https://www.moddb.com/members/zeburg>.

No e-mail address exists for Feel_Fried, Mirrowel, lizzardman or ZeburG in any
of the source repositories.

The pipeline that makes the project's textures (upscale, palette lock, bump re-encode, tree card
generator, season looks) is `tools/asset_pipeline`; the CC0 scans it reads sit next to the asset source,
in `Dead-Air-Refined_Assets\source\cc0`.

## What is deliberately not included

- `items_anm_dummy` - FDDA's helper inventory item. A section absent from the original game
  can land in a save and break it there; the module runs without it.
- FDDA's cigarette smoke particle (`damage_fx\mod_cig_smoke`) and its texture: the effect is
  not in Dead Air's `particles.xr`, and an unknown particle name is fatal in the engine.
- FDDA's Anomaly version window, MCM pages, `script_light`, `wallmarks_manager` paths.
- Nothing that spawns: no new weapons, items or NPCs. Every added config section is a hud
  section (hands seat, item model, cycle names), and saves stay compatible with the original.
