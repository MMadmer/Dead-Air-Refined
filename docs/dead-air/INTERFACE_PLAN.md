# The new interface: how it is to be built

A plan of 27.12.2026. Nothing of it is built. The look is decided by the design project "Ash" (`Пепел`), which draws
every window of the game in 16:9 and 4:3; this document says what stands under that look in the engine, so that the
windows can be moved one after another without a second way of doing anything. When the work is done, a document of the
interface as it is built takes the place of this plan.

The rules it follows are those of `ENGINE_ARCHITECTURE.md`: data goes down and events come up, one owner for every piece
of state, the frame is declared, one way of doing a thing, old content is untouched.

### The rule of the minimum

It stands over the whole design and decides what a screen may hold:

- **What a body feels and the game has no other way to tell must be shown.** A man knows where a blow came from; in the
  game only the red arc says it, so the arc is on by default and lies over an open window, for the game goes on under it.
  This rule stands above the others. Radiation is not of this kind: nobody feels it, and only a dosimeter tells it.
- **What the game tells by itself is not in the interface**: a sound, a look, the hands, the thing itself. The game is
  a hardcore one, and what it keeps silent about stays unsaid: the dose without a dosimeter, the reason of a refusal it
  does not name, a forecast, a chance, a threshold, a danger near by.
- **An erased picture and an empty string are decisions of the game's authors, not faults.** The shipped files hold both
  (`ui_inGame2_triangle_*`, `gun_jammed`, `st_game_over`); a new part never shows what they hide.
- **The first form that can be read is used**: a picture, a sign, a scale, a number, one word, a sentence. The same
  thing is told once on a screen. An empty list is empty.
- **A device is a device.** Without a charge its glass is black, with nothing on it and nothing about it.
- An exception is made only where the player asked for it: an option which is off by default, or a lesson, which has an
  option of its own.

### What keeps its form

The look is new, the places are not. A player of today finds every part where it was:

- **The menus keep their ground**: the gradient shade under the lines (`screens\menu_shade.dds` of the module, black at
  80 % which falls to nothing in the middle of the screen), the blur and the shade of the scene behind a window of the
  menu (`da_menu_blur.h`, `sys_shade`), and the same blur in the pause (`game_frame_blur`). No solid strip lies under
  the lines. The windows themselves have the steel frame and the plates of the kit.
- **The PDA keeps its layout**: the same six pages in the same order, the chosen task over the map, the button of the
  list and the four choices under it, the map to the edges, the nine buttons in its corner, the list of tasks as a sheet
  at the left. The marks of the map are the pictures of `map_spots(_16).xml` in their colours, without a plate under
  them; the map has its own colours. The hour and the date stand in the upper line of every page.
- **A task shows its steps** (`SGameTaskObjective`) wherever the task itself is listed: done, failed, going on, ahead,
  and whether the step has a place on the map. A hidden step and a step without a title are not shown.
- **The loading screens are finished and the credits wait**: neither is a part of this work.

## 1. What there is

Read in the sources and counted over the layouts and scripts the game mounts today.

| Finding | Where | What follows |
|---|---|---|
| Every shown window is visited twice a frame, once to update and once to draw, and asks each time whether the cursor is over it | `CUIWindow::Update`, `CUIWindow::Draw` | a still screen costs as much as a moving one |
| What a window draws is put together anew every frame, although the text's glyphs and the window's place are already kept | `UIShape::Draw`, `CUIStatic::DrawTexture`, `dxUIRender::DrawVertices` | the cache stops one step short of the result |
| Windows read the game themselves: 82 places of `src/xrGame/interface` ask for the actor | `CUIMainIngameWnd::Update`, `CUIHudStatesWnd` | a window cannot be opened, tested or drawn without a level |
| What is too dear to read every frame is read every tenth, twentieth or fiftieth | `CUIMainIngameWnd::Update` (`dwFrame % 10`), `UIZoneMap.cpp` (`% 20`), `UICharacterInfo.cpp` (`% 50`) | the indicators answer three times a second at 30 frames and fourteen times at 144 |
| The screen of the PDA in the hands is drawn every fourth frame whether or not it changed | `CHUDManager::RenderPdaScreenUIQuery` | work without a result, and a picture late by up to four frames |
| A script may override `Update` of its window and nothing else of its life: every `Draw` is the engine's | `UIScriptWnd_script.cpp` | what is drawn can be kept without asking any mod |
| 433 scripts hold 61 classes of windows and rows; they call `SetText` in 399 places, `InitTexture` in 42 | the game and this project | windows are changed through setters, and a setter knows whether anything changed |
| The layouts name textures 2030 times, but only 431 different ones: 29 names make half of the uses, 161 make four fifths | all layouts of `configs\ui` | the look of old windows is a short table, not 200 windows to rewrite |
| The interface has two palettes, the warm one and `sys_*` | `ui_theme.xml` | one theme cannot recolour the game |
| `CUIActorMenu` is the inventory, the trade, the search and the upgrade in one class over nine files | `src/xrGame/interface/ui/UIActorMenu*.cpp` | a change of one mode is a change of all |

What is good and stays: the tree of windows and its Lua names, the XML layouts with the modules' patches, the theme with
its seeds, `xms_ui_shape`, the draw list that joins what one shader draws (`VULKAN_RENDERER.md`, section 16), the texts
laid out once, the focus system, `object/Screen.h` as the only door from the world to the interface.

No time was measured for this plan. The first step of the work is the counters (section 12); a gain is claimed after
them.

## 2. The shape of it

```
 game            object/Screen.h, Inventory::Revision(), tasks, services
                     |  values and one-off events                 ^
                     v                                            |  what the player asked for
 interface/facts     snapshots with a revision                 interface/acts
                     |                                            ^
                     v                                            |
 interface/screens   HUD, inventory, talk, PDA, menu, options ... (views; know no other screen)
                     |
 interface/stage     the table of screens, the layers, the input, the hint strip
                     |
 xrUICore            parts of the kit, theme, text, focus, motion, layouts
                     |  windows tell what became stale
                     v
 xrUICore/Paint      records of what was drawn, a surface a layer
                     |  runs and vertices, only when they changed
                     v
 Layers/Vulkan       the draw list, the materials of xms_ui_shape
```

| Folder | Holds | May not know |
|---|---|---|
| `xrUICore/Paint` | records, surfaces, what makes a record stale | the game, the renderer's types |
| `xrUICore/Motion` | what moves, fades and blinks without being drawn anew | what it moves |
| `xrUICore/Theme` | colours, looks, the looks of old textures | windows |
| `xrUICore/Parts` | the parts of the kit, one class a part | the game |
| `xrGame/interface/facts` | what windows may know of the game | windows |
| `xrGame/interface/acts` | what windows may ask of the game | windows |
| `xrGame/interface/stage` | the table of screens, layers, input, hints, lessons | any one screen |
| `xrGame/interface/screens/<name>` | one screen each | another screen, `player/`, `item/`, `creature/` |

`tools/check/layers.py` holds the last column over the `#include` lines, as it holds the modules. Its debt file starts
with the windows that are not moved yet and only shrinks.

## 3. Nothing is done twice: what is kept and what makes it stale

A chain of four, each asked only when the one before it changed:

1. **A fact** changes when its value *as shown* changes. Health of 71.3 and 71.4 per cent is the same bar.
2. **A window** is told by its view, compares, and marks itself stale only if the new value differs from what it shows.
   Every setter does this, so a script that says the same text every frame costs one comparison.
3. **A record** is what a window and its children drew: quads, lines and shapes in the order they were drawn, with their
   bounds. A stale window draws itself again, everything around it is taken from its record.
4. **A surface** (a layer of the interface) joins the records into runs and hands vertices to the video card. If no
   record of it changed, nothing is joined and nothing is copied: the calls of the last frame are given again over the
   same memory.

| What happened | Stale |
|---|---|
| text, colour, texture, look, state of a button | the window |
| place, size, parent | the window and all in it |
| shown, hidden, attached, detached, order | the parent's list; the records of the others hold |
| the resolution, the theme, the language, the fonts, the bindings, the device in the player's hands, the mounts | every record: one stamp of these is compared a frame |
| the picture of an item is ready, a texture became what it will be | the windows that waited for it |
| a video, a GIF, a shader with time, the picture of the PDA | nothing: a record names a texture, not what is in it |
| an offset, a fade, a blink, a light animation | nothing: see motion |

- **Stale marks go up once.** A window marks its parents "something below is stale" until it meets one already marked. A
  walk enters only marked branches.
- **A window says how it lives.** `Kept` is every window by default. `Live` is drawn anew each frame because its
  geometry is of this frame: the crosshair, the arcs of hits, the wheel under the stick, the arrows of the map. The list
  of `Live` windows is short, named in one place and counted by the test of section 12.
- **A record holds no pointer to a window** and no pointer to a texture that may go: a run keeps the shader by
  reference, as today. A destroyed window leaves its parent's list, which makes the list stale.
- **Records are made in the Render phase on the primary thread**, where windows are drawn today. Lua is not entered
  there.

### Motion

What moves without changing is not drawn again. A window, a list being scrolled, a dot of the minimap, a notice coming
in belong to a *motion*: an offset in whole pixels, an opacity, a tint and a cut. It is a row of a small table; a run
carries the number of its row and the vertex shaders of the interface add it (`keeps_corners` knows which those are). A
fade of a window of 300 parts is one number a frame.

- Motions lie inside one another: a list that scrolls in a window that fades has the row of both, worked out once a frame.
- Curves are data: `appear`, `leave`, `step`, `blink_slow`, `blink_fast`, with the times of the design (100 ms for an
  answer to a press, 200 to 300 ms for a window). "Less motion" in the options makes them all steps.
- The game's light animations (`CUILightAnimColorConrollerImpl`) write the tint and opacity of a motion in place of the
  texture's colour.
- A shader of a mod with its own vertex shader does not know the table: its window is `Live` while its motion runs.
- Scrolling by a motion keeps letters sharp only at whole pixels, so the offset is rounded after the scale of the
  screen.

### Updating

`Update` is no longer a walk through all windows. A surface keeps a list of those awake:

- windows whose class is a script's with its own `Update`: every frame while shown, in the order of the tree, as before;
- windows with a time (`WakeAt`): a caret, a notice that ends, a countdown;
- a class of the engine that still has an `Update` of its own, until it is moved. There are 65; the end of the work is a
  list of the few that need one, with the reason.

The cursor is looked for when it moved or a surface was joined anew, over the flat list of rectangles the surface has
anyway. Entering and leaving are told to every window under the cursor, not only the topmost, and in the order of the
tree: scripts rely on both.

## 4. Facts and acts

**A fact** is a plain struct with a revision, owned by `interface/facts`. The system `facts` stands in the Interface
phase before the windows and reads the game in one place. A group is read only while something shown listens to it.

| Group | Source | When it is read |
|---|---|---|
| `Vitals` health, stamina, hunger, thirst, sleep, what a medicine does | the player's condition | each frame, in the steps the ticks show |
| `Dose` the dose last measured, or none | the dosimeter, at the end of a measurement | as an event; there is no fact of the true dose |
| `Hands` weapon, rounds, kind of round, mode, jam, battery | the item in the hands | `Inventory::Revision()` and the item's state |
| `Load` items, weight, limits, slots, belt | `Inventory` | `Inventory::Revision()` |
| `Partner` who is spoken to, searched or traded with, his money and mood | the talk, the box, the body | when it opens and by his revision |
| `Look` what the eye rests upon and what can be done with it | `InteractionFocus` | when the object or the offers change |
| `Danger` the side of a hit, a grenade near by | `screen::mark_damage` and its like | as events |
| `Place` level, hour, temperature, heading | the level, the weather | the hour by the minute, the heading as a motion |
| `Tasks`, `Contacts`, `News`, `Records` | the managers | by their revisions |
| `Rules` settings a window shows | the console | when a command is executed |
| `Services` updates, catalog, content, reports | `xrServices` | their snapshots, as today |

- **A view binds a fact to a setter** (`Bind(facts.vitals, &HudVitals::Show)`) and hears it when the revision it saw is
  not the present one. A screen that was hidden catches up at its opening. There are no subscriptions to undo and no
  call into a destroyed window.
- **An event** (an item taken, a hit, a line of news) is a row of a list of the frame, read by whoever shows it and then
  gone.
- **`object/Screen.h` stays the door from below.** Its answers in `Screen.cpp` write facts and events; they no longer
  call windows.

**An act** is a function of `interface/acts` that asks the game to do something: move, use, split, trade, install,
answer, mark on the map, set an option. It returns whether it was done and why not, as an id of a string. The screen
decides whether the player is told: a control which cannot be used is dim, and a reason is written only where the game
writes one today.

A window therefore knows structs and functions, and `GrizzlyTests` opens any screen with made-up facts and no level.

## 5. Screens and layers

The windows of the game are a table, like the services of the start and the systems of the frame:

```cpp
{"inventory", Layer::Dialog, &make<InventoryScreen>, Keep::Built, Pauses::No, Behind::Dim, Facts::Load | Facts::Vitals, inventory_input},
```

| Layer, bottom to top | Holds | Surface |
|---|---|---|
| Hud | the quiet HUD | one |
| Notice | news, subtitles, lessons, custom statics of scripts | one |
| Dialog | the stack of windows, scripts' windows among them | one a window |
| Pain | the arcs of hits, over an open window, for the game does not stop under it | one |
| Modal | questions, over everything that asked | one |
| System | the save sign, the loading, the console, the cursor, hints | one |
| Device | the PDA and screens of devices in the hands | one a device, drawn into its texture when its surface changed |

- `CDialogHolder` becomes the stack of the Dialog and Modal layers. What a window hides, whether it pauses and what lies
  behind it are columns of the table, not calls in its `Show`. A script's window enters the same stack by `ShowDialog`
  with the row "script".
- Only the window on top is updated and has the input; those under it stay drawn. Today a countdown runs on beneath an
  open help page.
- `Keep::Built`: the HUD, the inventory and the PDA are made with the level. Others are made at their first opening and
  kept until the interface is reset. An opening may not take more than the frame it is asked in.
- Every screen of the design is a row; a row names its layout. The 135 layouts of today have no such list: what exists
  had to be found by reading scripts and sources.

**Splitting the actor menu.** `Bag` (a grid over `Load`), `Outfit` (slots, belt, quick slots), `Bargain`, `Search`,
`Bench` (upgrades) are parts with their own layouts; inventory, trade, search and upgrade are four screens put together
from them.

**The HUD** is a list of parts, each with a rule of when it is seen, written over facts: *on change*, *while critical*,
*while held*, *always*, *never*, with the time it stays. The player's options and the mods change the rule, not the
code. A part that is not seen is not awake and has no record. The parts are those of today: the minimap with the hour,
health, stamina, the rounds and the mode of fire, the crosshair, the signs of medicines, news, the act the eye rests
upon, a grenade, the side of a hit; and with their options, off by default, the enemy's health, the distance, the belt.

The side of a hit keeps its option (`dar_damage_indicator`, on as today) and has a layer of its own, `Pain`, over the
dialogs. Today `CHUDManager::RenderUI` draws the arcs before the windows, and an open inventory hides them while the
player is being shot at.

## 6. The kit

One class a part, named as on the page "Детали" of the design; a layout names it by `shape` and its attributes, so a mod
gets the same parts: slab (a button and its states), tab, row, field, tick box, slider, spin, list, tick gauge, load
beam, item cell, name plate with its net, rail, glass, screen glass of a device, stencil frame, light bar, card of an
item, question, notice, sign of a key.

- **States are the kit's work**: normal, under the cursor, pressed, chosen, off, waiting, empty, failed. A screen does
  not draw a state.
- **The stencil frame is one window**, the cursor of the pad and the keyboard. It moves by a motion to what has the
  focus; nothing else is redrawn.
- **Items** are shown by the inventory's own cell everywhere (`create_cell_item`), its picture kept by the record.
- **Signs of keys** are written once (`$$ACTION_<name>$$`, `UIPadGlyph`) and change with the bindings and the device in
  the hands. Xbox stands first.

**The hint strip** is not written by hand. A screen declares its input as rows: the action, the key and the button it
has by default, the label, when it is possible, what it runs. The strip, the pad, the keyboard and the page of controls
read the same rows. The strip shows at most three rows marked as special to the screen, and "Back". Lua windows keep
`OnKeyboard`.

**Lessons** are a table as well: the fact that shows the player needs it, the action it names, how often it may appear,
what counts as learnt. What was learnt is kept with the player's settings, not in the save. One option turns all of them
off.

## 7. The look: theme and materials

- **One palette.** `ui_theme.xml` gets the ash seeds; `sys_*` become names for the common colours, so themes of mods
  that set them still work, and then the system windows follow the seeds as all others do. "Rust", the look of today, is
  a theme the player can choose.
- **Materials are kinds of `xms_ui_shape`**: worn slab, glass with soot and scratches, punched net, rail, ticks, stencil
  frame, torn edge (the cards of the lessons only), scan lines. They are computed from the pixel's place, so they are
  sharp at every resolution and take the theme's colours. The noise is read from one small tile, not computed in octaves
  for each pixel, because a window covers the whole screen.
- **No texture is needed for the interface itself.** Pictures are items, faces, patches of factions, maps and their
  marks, screenshots of saves and backgrounds.

### Old windows get the look without being rewritten

A look may be given to the *name of a texture*:

```xml
<texture name="ui_ingame2_mp_bigbuttone" shape="slab"/>
<texture name="ui_ingame2_message_box"   shape="glass_window"/>
```

`CUITextureMaster` answers with the look wherever a layout or a script asks for that name: windows of Dead Air
and of mods written years ago change together. Nothing in the engine or in the table knows a mod by name. The rules:

- it holds only while the picture is the game's own. If a mod ships its own file for the sheet, or gives the name
  another place, the mod's picture is drawn: a mod replaces an element, nothing is laid over it. The game's own file is
  known by its checksum, as with the fonts (`FONTS.md`);
- a texture used for something else than its usual part (a frame as a line) is told apart by the node's kind and
  proportions, or named in the layout;
- `InitTexture` from a script goes the same way, so a button that changes its picture changes its look;
- what is not in the table is drawn as it is. The first table has the 161 names that make four fifths of all uses.

The windows of the design that need another arrangement get new layouts on top of this; the table is what makes the rest
consistent from the first day.

## 8. Layouts, 4:3 and mods

- **The pair of files stays**: `name.xml` for 4:3 and `name_16.xml`, because mods replace and patch them by these names.
  Both are written from one description by a tool of `tools/ui`, as the actor menu is today; `check.py` compares what is
  shipped with what the tool writes.
- **Names of nodes are a contract.** For every layout the names that scripts of the game and patches of modules ask for
  are listed by a tool, and a layout that loses one fails the check. By reading, the window of a new game lacks such
  nodes in 4:3: the check will tell.
- **A layout a mod replaced whole still works**: a part whose node is missing is not shown, and the log names it once.
- **No window counts its parts.** Rows, check boxes, buttons, tabs, lines of a menu and pages are as many as the layout,
  the script and the modules give: a column scrolls, a line of tabs shares its width. A node the new look does not know
  is drawn where the file puts it, in the look of its texture's name.
- **The window of a new game** (`ui_mm_faction_select(_16).xml`) is the measure of this. Scripts of the game, our
  `dead_air_x64_mode_select.script` and `dead_air_x64_world_choices(_16).xml`, the patch
  `dead_air_x64_newgame_band.xmlp`, check boxes of modules (`xms_checks`) and whole replaced files all work on its nodes
  by name. It keeps the name, the two lists with their points, the full words of a set, the line of modes and world
  rules of modules, the column of modes and the column of options. The difficulty stays a page of the main menu
  (`menu_new_game`), with the lines its file holds.
- Sizes are in the units of 768 lines, strings are ids. A text that does not fit is cut with dots and shown whole by the
  hint; `ui_audit` lists every such place.

### Where today's windows grow

Read from the layouts, the scripts and the sources on 27.12.2026. Each of these stays open in the new window:

| Window | What a mod or a script adds, in any number |
|---|---|
| Things | actions in `actor_menu_tools.xml`; lines of the item's menu by `use1_functor` to `use4_functor` and `default_use_text`; keys by `inventory_hotkeys_<name>.xml`; rows and profiles of the comparison by `item_compare_<name>.ltx`; cells of the belt by `artefact_count` of the suit, for everything with `belt = true` |
| Upgrades | templates of a tree in `inventory_upgrade.xml`: columns and cells (up to 5, 9 and 8 cells today); properties of `upgrades_properties.ltx`; the words of a refusal in `inventory_upgrades.cur_hint`; the text of the repair question |
| Workshop, stove, carcass | recipes and materials of their tables; any number of parts of a mutant |
| Talk | replies, turns, turns with a picture (`iconed_answer_item`), lines of trade (`iconed_trade_info`) |
| Options | rows by `[rows]` of `dead_air_x64_<page>_options.ltx` and its `.ltxp`; rows of the game by `menu.gameplay_options` in `opt_menu_on_init`, with a group of their own; keys by `ui_keybinding.xml`; levels and weathers of the climate |
| Debug menu, developer's window | tabs by `add_tab(id, caption, provider)` and by a class `debug_ui_<id>` |
| Questions | templates of `message_box.xml` or a file of their own, with a text of any length and fields `edit_*` |
| HUD | custom statics of `ui_custom_msgs.xml`; quick slots `quick_slot<N>`; marks of `map_spots*.xml` on both maps |
| PDA | pages by `.pdaasset` and by the script of `xms_pda`; marks, contacts and articles |

- The new pages of the options keep the ids of today's groups. A table says on which page each group stands; a group
  nobody knows gets a section on the page of the mods.
- **A node that is not seen today stays a node.** The quick slots of the HUD lie below the screen, the signs of hunger,
  wear and hazards have empty pictures. A mod which gives them a place or a picture shows them again.
- The PDA gets one new node, `clock_date_wnd`, for the date in numbers. `UIPdaWnd.cpp` writes only the hour today; a
  layout without the node shows the hour alone, as before.

## 9. What is promised to mods

| Stays as it is | Where it is held |
|---|---|
| names and methods of the Lua classes, messages, the order of callbacks, `Update` every frame while shown | a golden list of the script interface |
| layouts, their names, `.xmlp` patches, `ui_theme_*.xml` | `check.py`, `Run-OldModulesQa.ps1` |
| `AddCustomStatic`, `ui_custom_msgs.xml`, `level.show_indicators` and the like | the Notice layer and the rules of the HUD |
| `.pdaasset`, `[screens]`, `[cursor]`, fonts and icons of modules | their own chapters of `MODDING.md` |
| a texture or a window of a mod in place of the game's | section 7 |

New for mods, and all of it optional: parts of the kit in a layout, looks for names of textures, rules of HUD parts,
rows of the lesson table. There is no new language of layouts.

Nothing of the interface goes into a save.

## 10. The renderer's side

- `IUIRender` learns records: begin, end, give again. Everything a window calls today (`DrawQuads`, `DrawLines`,
  `DrawShapes`, `SetScissor`, `DrawModelPicture`) is caught by the record that is open, so no `Draw` changes for it.
- `UIDrawList` joins primitives as now, but once for a changed surface. Its rules about order stay, and so does the test
  that paints both orders.
- The vertices of a surface lie in memory of their own that is written when the surface changes. The frames still on the
  card keep the old piece until they are done.
- `Flush` stands where it stands: a surface is given at the same places of the frame. A target of its own (the PDA, a
  device) is cleared and drawn only if its surface changed or the target was made anew.
- The key of a run gets the row of its motion. Runs of different motions are not joined, and a window at rest has none.

## 11. What was refused

| Idea | Why not |
|---|---|
| Keep each window as a picture | 33 MB for a screen of 4K each, letters lose their sharpness on a second blend, and the card is not what the interface waits for |
| Draw the interface on another thread | the scripts of the windows run on the primary thread; with records there is little left to move |
| A new library (HTML, a retained library of another engine) | no old layout, script or patch would work in it |
| Properties with reflection and binding in XML | the views are the engine's; a typed struct and a setter are checked by the compiler |
| New classes of windows beside the old | two ways of doing a thing, and scripts know the old ones |
| Rewrite the windows of scripts first | the table of section 7 gives four fifths of the look at once |

## 12. How it is proved

Counts, not times, decide: they are the same on every machine.

| At rest | Limit |
|---|---|
| windows updated in a frame, HUD shown, nothing happening | 0 of the engine's |
| records made in that frame | 0 but for the `Live` ones |
| bytes written for the card | 0 |
| the inventory open with 400 cells, the cursor still | the same zeros |
| the cursor moves from a cell to the next | the two cells and the hint |
| a list is scrolled | records of the rows that came in |

- `dar_ui_stats` shows for each surface: windows, awake, records made, joined runs, bytes, time. The zones "windows" and
  "windows: draw" of the profiler give the time before and after.
- **Golden records.** A suite opens every screen of the table with facts from a file, in both formats and both
  languages, and compares what it records with the kept list of primitives. It needs no video card and no level.
- **The same picture.** Before the look changes, the record must give the very pixels of the present drawing:
  `ui_paper.h` already paints a list on the processor.
- **A stale mark forgotten** is the one new kind of bug. In a debug build a surface draws everything anew every sixtieth
  frame and compares it with the records; a difference names the window.
- `ui_audit` in the console walks through the screens and lists texts that are cut, parts outside the screen, nodes
  without a string, focus that cannot be reached.
- The scripts' windows: the open and close of all of them on the test bench, with the modules of `tools/qa/module/old`
  loaded.

## 13. The order

Each step leaves one way of doing a thing: what it replaces is deleted in it. All of the code comes before the one
common build.

| Step | Work | Deleted by it |
|---|---|---|
| 1 | Counters; the chapter of `ENGINE_ARCHITECTURE.md`; the names of nodes and the script interface as golden lists | |
| 2 | Records, surfaces, motions; setters that compare; the picture stays the same to the pixel | the drawing anew, `UIQuads` buffers of windows that keep one, the PDA's every fourth frame |
| 3 | The list of those awake, the cursor over rectangles, texts that tell their window | the walk of `Update`, `dwFrame % n` |
| 4 | Facts and acts; the HUD on them, with its rules | the 82 places that ask for the actor, as each window moves |
| 5 | Materials, one palette, looks for names of textures: the whole game is ash | `sys_*` as a palette of its own, the old sheets where nobody draws them |
| 6 | The table of screens, layers, input rows, hint strip | the flags of `CDialogHolder`, hand-written hints |
| 7 | Screens by groups: things (inventory, trade, search, hints of items); upgrade and workshop; talk, sleep, camp; PDA; menu, saves, options; mods and system windows | the class and the layouts of each |
| 8 | Lessons, presets of colour, pages of the options | the window of the weather; a module which replaces its script or its layout still opens it |
| 9 | The document of the interface in place of this plan, chapters of `MODDING.md`, `ui_audit` over everything | this file |

Steps 2 and 3 change nothing the player sees and can go into the game alone. Step 5 can go before 4. From step 7 on the
groups do not depend on one another, as no screen knows another, so they can be done at the same time.

## 14. Risks

| Risk | Answer |
|---|---|
| A window changes by a way around the setters and stays old on the screen | all fields of the drawn state become private in step 2; the comparison in debug finds the rest |
| A script counts on `Update` of a window of the engine that no longer runs | only classes of scripts can override it, and they stay awake; for the engine's own the golden list of messages |
| A look given to a texture's name does not fit some window | the name of a node's own `shape` goes over the table; `ui_audit` makes a sheet of all old windows |
| Mods with their own layouts of the inventory lack new nodes | parts are optional; the module check opens such a layout |
| Two teams of work in one tree | the interface touches `xrUICore`, `xrGame/interface`, `dxUIRender` and `configs\ui`; of the shared files only the frame's table and the architecture |
