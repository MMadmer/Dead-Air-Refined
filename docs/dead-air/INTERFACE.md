# The interface

How the windows, the HUD and the PDA are built: what they know, what they cost, how the gamepad walks through them, where
their look comes from and how a window is added. The look itself was drawn first, every window in 16:9 and 4:3.

## 1. The rule of the minimum

It stands over everything a screen may hold:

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

## 2. What keeps its form

The look is new, the places are not. A player of the original finds every part where it was:

- **The menus keep their ground**: the gradient shade under the lines (`screens\menu_shade.dds` of the module, black at
  80 % which falls to nothing in the middle of the screen), the blur and the shade of the scene behind every window of
  the menu (`da_menu_blur.h`, `sys_shade`), and the same blur in the pause (`game_frame_blur`). No solid strip lies under
  the lines.
- **A window of the menu is a part of the menu.** The options, the weather, the saves and a new game keep the lines of the
  menu where they are and in the same look; what the window holds floats at the right of them. No window covers the menu
  whole.
- **The PDA keeps its layout**: the same six pages in the same order, the chosen task over the map, the button of the
  list and the four choices under it, the map to the edges, the nine buttons in its corner, the list of tasks as a sheet
  at the left. The marks of the map are the pictures of `map_spots(_16).xml` in their colours, without a plate under
  them; the map has its own colours. The hour and the date stand in the upper line of every page.
- **A medicine that works tells what it is.** Its sign stands on the HUD in a hatched ring that runs out, with the time left
  under it: seconds, minutes or hours, whichever says it shorter. Beside the inventory all of them stand in a list: the
  same ring and how strong it is, in the numbers of the card of the thing. The pane is as wide as the longest of them
  and grows upwards, away from the card of a thing. A round sign of the old HUD that a script shows joins the row on the
  HUD and is drawn as the rest of it.
- **Words are told with who says them.** In a talk every line stands at the left edge under the name of the one who says it;
  the player's are told by their colour and by the name of his character, or by the word for any player when
  `dar_talk_player_name` is 0. The card of the partner names his faction and his rank under his name. A message on the
  screen stands under the time it came and the name of its writer.
- **A task shows its steps** (`SGameTaskObjective`) wherever the task itself is listed: done, failed, going on, ahead,
  and whether the step has a place on the map. A hidden step and a step without a title are not shown.
- **A container has one window, whatever it holds** ([`CONTAINERS.md`](CONTAINERS.md), `CUIContainerWnd` over
  `ui::container()`): on the left the things of the rucksack that are of its kind, on the right the container and what lies
  in it. A press or A moves a thing to the other side; into a container of one thing it goes in place of what lies there.
  What is of the kind and has no room now is marked as refused. The window opens by the menu of the container, over the
  window of things, and goes with it. A thing dropped onto the cell of a container goes in without it.

## 3. The parts

```
 the game        xrGame/interface/sources     writes what is true into the models, does what the commands ask
                     |                                            ^
                     v                                            |
 xrInterface     Model     fields, lists, commands, queries       |
                     |  numbers of changes                        |
                     v                                            |
                 Views     HUD, items, PDA, talk, menus ... ------+
                     |
                 Stage     the stack of windows, the gamepad, input rows, the strip of hints, the table of screens
                     |
 xrUICore            controls, texts, theme, looks, focus, layouts
                     |  a window tells that it changed
                     v
 xrUICore/Paint      surfaces: what a window and all in it drew
                     |
                     v
 Layers/Vulkan       streams in the memory of the video card, the materials of xms_ui_shape
```

`xrInterface` is a module of its own. It includes nothing of `xrGame`, and `tools/check/layers.py` holds that. A window
therefore opens without a level, a save or an actor, and `GrizzlyTests` opens all of them.

| Folder of `src/xrInterface` | Holds |
|---|---|
| `Model` | what windows know and may ask: `Items`, `Inventory`, `Workshop`, `Map`, `Pda`, `Hud`, `Menu`, `Options` and the others, on `ViewModel.h` |
| `Stage` | `UIDialogHolder` (the stack), `PadStage`, `InputRow`, `UIHintStrip`, `UIPadKeyboard`, `Screens` (the table), `Audit` |
| `Views/<group>` | the windows, a folder a group; `Kit` holds what all of them use |

The game's side is `src/xrGame/interface/sources`: one file a group, with `attach_<group>()` and `detach_<group>()`. The names
the scripts know are bound in `src/xrGame/script/ui`.

## 4. Models

`Model/ViewModel.h` has five parts:

| Part | What it is |
|---|---|
| `Field<T>` | a value; what equals the one shown changes nothing |
| `List<T>` | rows with keys; a row that stayed what it was keeps its number, so a view touches only the others |
| `Command<Args...>` | what the player may ask; it answers with the id of the string that says why not, or with nothing |
| `Query<Result, Args...>` | a question about one thing of too many to be a list; without a game the default comes |
| `Binder` | of a view: which part of a model goes to which setter |

- **A model is asked, it does not tell.** A source runs at most once a frame, and only while a view that is shown looks at the
  model. A hidden window costs nothing and shows on opening what changed since.
- **A window is updated once a frame**: those of the game by the system `game interface`, those of the menu by `main menu`.
- **A source rounds to what is seen.** Health of 71.3 and 71.4 per cent is one bar; the source writes the step of the bar.
- **Every change has a number.** A view whose model did not change compares two numbers and is done.
- There are no subscriptions, so nothing calls a window that is gone.

A view that follows a model stays awake while it is shown (`StayAwake(true)`) and calls `m_binder.Show(model)` in its
`Update`. An act of the player ends in `Expire()` of the model it changed, so the window shows the result in the same frame.

## 5. Nothing is done twice

A chain of four, each asked only if the one before it changed:

1. a **source** writes a field; an equal value stops here;
2. a **setter** of a window compares and calls `Stale()` only if what is drawn changes. A script that sets the same text
   every frame costs one comparison;
3. a **surface** (`xrUICore/Paint/UICanvas.h`) is one window of the topmost level with all in it, drawn into the memory of the
   video card. The windows marked stale draw themselves again, everything around them is copied from what the surface held;
4. the **stream** of a surface is joined into calls and written for the card only where it differs from the last one.

With nothing marked a surface is shown by the calls of the last frame, and no window is asked anything.

- **Windows do not run by default.** `Update` goes only into windows that are awake: those of scripts, those with a model or
  a time of their own, and the parents of these (`CUIWindow::StayAwake`).
- **Motion is not drawing.** What moves, fades or blinks without changing lies under a motion: a row of offset, tint and cut
  the vertex shader adds. A fade of a window of three hundred parts is one row a frame.
- What every window shows (the resolution, the theme, the language, the fonts, the bindings, the device in the player's
  hands) is one number, `UICanvas::Restyle()`.
- A window which draws something that is not there yet says `UICanvas::Unready()` and is drawn again in the next frame; one
  that cannot tell when its drawing changes says `UICanvas::Unsure()`.
- The screen of the PDA is drawn into its texture when its surface changed, and not otherwise.

**The one mistake this allows** is a change nobody told of. `dar_ui_compare 1` draws every surface from nothing now and
then, compares it with what is shown and names the window that differs.

### What it costs

| At rest | Limit |
|---|---|
| surfaces drawn anew, HUD shown, nothing happening | 0 |
| bytes written for the card | 0 |
| the same with the inventory open and the cursor still | 0 and 0 |
| the cursor goes from one cell to the next | the two cells and the hint |

`dar_ui_stats` says what a frame cost since its last call: surfaces, commands drawn and copied, calls, bytes. The suite
`interface_screens` holds the zeros for every window it can open.

## 6. The look

**A window floats over what is already on the screen.** This rule has no exception among the windows:

- 54 pixels of a screen of 1080 lines stay free at every edge (`AIR` of `tools/ui/layout.py`). Nothing of a window touches
  an edge of the screen: no frame, no strip, no sheet from side to side. A shade over the whole screen is not a part of a
  window and may lie under it.
- A window is one pane (`case`), a little see-through, with a soft shadow. It has no steel round it: rails stand only between
  its compartments.
- The hints of the buttons stand under the window on nothing, in the free edge. What the main menu keeps there, its links, is
  not shown while a window lies over the menu.
- A control stays in its compartment: a row of tools is no wider than the cells it belongs to.

**Everything is drawn by one shader**, `xms_ui_shape.ps`: boxes, frames, scales, signs of buttons, pictograms and the
materials of `xms_ui_materials.h` (worn slab, glass with soot, punched sheet, rail, ticks, stencil frame, torn edge, scan
lines). It is computed from the place of the pixel and sharp at every resolution. The one texture is a tile of wear, 512 by
512. Pictures are what is a picture: items, faces, patches, maps and their marks, screenshots, backgrounds.

**A look** is a name in `ui_theme.xml` with states (`normal`, `highlight`, `pushed`, `checked`, `disabled`), each a list of
shapes. A layout names it by `shape="..."`, a colour by `$name`. The attributes `frame` and `frame_out` say how the frame of
the focus stands round it.

**A theme** is two seeds, and every colour that follows one turns with it. `ui_themes.xml` has four, "Ash" the first; the
player chooses one in the options (`ui_theme <name>`) or sets the two colours himself (`ui_color_main`, `ui_color_accent`):
on the wheel of hues, by the scales and numbers beside it or by a hex.
A module adds one by a patch of the file or by its own `ui_themes_<name>.xml`:

```xml
<w>
    <theme name="night" title="st_my_theme_night">
        <seed name="main" value="#0B0D14"/>
        <seed name="accent" value="#8FA0D8"/>
        <color name="text" value="#D8DCE8"/>
    </theme>
</w>
```

**Old windows change with the rest.** `ui_looks.xml` says which look stands for which picture of the game's own sheets. A
window of the game or of a mod that names such a picture is drawn by the look, at once and everywhere. The rule has one
limit: a sheet is known by its checksum, and a mod that ships its own sheet or its own place in one keeps its picture. A mod
replaces an element and nothing is laid over it. The table is written by `tools/ui/stock_looks.py`.

## 7. The gamepad

The windows are made for it as much as for the mouse.

| Control | In a window |
|---|---|
| directional pad | steps to the nearest thing that can be chosen; held, it repeats and goes faster |
| left stick | the player's legs in a window he may walk with (the bag, the PDA), the same steps in any other |
| right stick | scrolls what lies under the focus, changes no value; in a talk it moves what has been said. How far it is pushed is how fast it goes, smoothly: a window that scrolls takes it in `CUIWindow::ScrollAt`, one that knows the wheel alone gets turns of the wheel. The focus goes with the rows and never moves the list back. The wheel of a mouse leaves the sliders of a list alone too |
| A, B | choose, back |
| LT in the bag, a search, a trade and at the bench | the other side of the window, and back to the place left there |
| the right stick pressed in the bag, a search and a trade | sorts the side it is on (T on the keyboard) |
| the triggers otherwise, the rest | the rows of the window; a trigger without a row does nothing, only A presses |

In the game itself the right stick pressed is the quick strike with the knife or the butt (T on the keyboard), and the lamp is
switched from the wheel. The PDA is only taken out by its button or by the wheel: LT raises it to the face with the cursor,
RT brings it closer for as long as it is held, while the player walks on, and B lets go of the cursor. The mouse does the same
with its two buttons.

The keyboard does the same where the player does not walk: the arrows and WASD step, Enter and F choose, Shift applies,
Esc goes back.

- **The frame of the focus** is one element, drawn round what the pad stands on and nowhere else. A step brings a row of a
  list into sight. A window under another keeps its place and gets it back.
- **A window of two parts** (`SetPadParts`), a column of pages and the page, is walked one part at a time: a choice in the
  column goes into the page, B or Esc comes back to the column, and from the column closes the window.
- **The nearest is measured from edge to edge**, and in what has rows (`CUIWindow::HasRows`) a step up or down goes to the next
  row, so nothing is passed over.
- **The sign on a button is what the button does.** In a question A stands on the answer under the focus, B on the refusal.
- **A step is offered to the window first** (`OnControllerAction` with `kUI_MOVE_LEFT` and its like), so a slider, a scale or
  a choice takes left and right itself.
- **A script from before the gamepad answers "taken" to any key.** Its answer to a button counts only when a control of the
  window took the button or the window on top changed; otherwise the pad does its usual (`UIScriptWnd_script.cpp`).
- **A window says what its buttons do once**, by `AddInput(SInputRow)`: the button, the key, the words, whether it can be done
  now and what it does. The pad, the keyboard and the strip of hints read the same rows. The strip shows at most three of
  them and the way back.
- **Signs of buttons** follow the device in the hands and the bindings, Xbox first. In a text of the game `$$ACTION_name$$` is
  such a sign.
- **Text** is typed by the pad with a keyboard on the screen, which opens by itself.
- `pad_ui_stick` lets the left stick move a cursor instead. A window that points freely, as the map, has the cursor always.
- The device is taken up and laid down on the fly: the hints change with the first press.

### For who sees, hears or moves otherwise

The page "Accessibility" of the options is for them: a section for each limitation, and nothing on it is a matter of taste.
What serves others as well has its place on another page and is a guest here. The switches are `acc_*` of the console,
`AccessibilityOptions` in the code (`xrEngine/Accessibility.h`); as they come the game is what it was made, except that a
system with a screen reader or a high contrast of its own (`Platform::assistance`) gives the defaults of the narrator and of
the contrast. Those of the interface:

- **The narrator** (`acc_narrator`, `Stage/Narrator.h`) reads what the focus or the mouse comes to in the system's own voice
  (`Platform::Speech`: SAPI of Windows, Speech Dispatcher of Linux). A control says its name by `CUIWindow::Spoken` and its
  value by `SpokenValue`; one that says nothing is read by the texts of its pieces, a row of the options by its caption. A
  window of a mod needs nothing for it. A button that is a picture is called by its hint. `-log_narrator` writes what is said
  to the log.
- **What is around** (`kTELL_AROUND`, Home): the narrator says the health, the ammunition, who and what is in sight and on which
  side, and where the task leads (`interface/Surroundings.h`). Nothing behind a wall is told.
- **The contrast** (`acc_contrast`) puts `<contrast>` of `ui_themes.xml` over the chosen theme and the player's own colours, which
  come back with it off.
- **The signs of sounds** (`acc_sounds`) stand round the crosshair on the side of a sound: `ui::Hud::Hear`, drawn by
  `CUIDangers`.
- **The dot in the middle** (`acc_middle_dot`) stays without a crosshair as well.
- **Subtitles** have three sizes (`ui_captions_large`): the nodes `large` and `huge` of a caption.

## 8. Layouts

A window has two files, `name.xml` for 4:3 and `name_16.xml` for 16:9, for mods replace and patch them by these names. Both
are written from one description by `tools/ui/layout.py`: lengths are pixels of a screen of 1080 lines, the parts are those of
the kit. `tools/ui/layout_preview.py` draws a file as far as rectangles and words go. `tools/check/interface.py` holds that
the two files have the same nodes and that every look and colour they name is in the theme; `tools/check/texts.py` holds that
every language has every text.

- **Names of nodes are a contract.** Scripts, patches of modules and old layouts ask for them. A node that is not seen today
  stays a node: a mod which gives it a place or a picture shows it again.
- **A layout a mod replaced whole still works**: a part whose node is missing is not shown.
- **No window counts its parts.** Rows, check boxes, buttons, tabs, lines of a menu and pages are as many as the layout, the
  script and the modules give: a column scrolls, a line of tabs shares its width.
- A text that does not fit is cut with dots and shown whole by the hint.
- **Places are counted from the pane.** `p.aired()` of the generator moves the corner of a description into the free edge and
  makes `p.W` and `p.H` those of the window; `p.whole(tag)` is a node over the whole screen for what the code hangs its own
  windows on, `p.screen` the place of the screen from the moved corner.
- **Nothing is measured in pixels of the screen.** Places, borders, the wear of the steel and the letters take the same share
  of a screen of 720, 1080 or 2160 lines, and nothing is a stretched picture: shapes are drawn by the shader, letters from
  their outlines (`FONTS.md`, "The size of a text"). Every text of a layout names its size, `font_size`.

### Two versions of one window

A mod may have a window of the game, and so have we. The files of the port are mounted among the last, so without more ado
they would hide it. Three versions tell what each side meant: the game's, ours, the mod's (`src/xrCore/XML/XmlLayers.h`).

- What the mod added to the game's file joins ours; what it changed and we left alone is taken as well, and what a later
  mod took out goes.
- Where both changed one node of a window, the window of a mod that is mounted after ours or lies loose on the disk is
  taken whole: a window is right as a whole or not at all. Of a mod mounted before ours only what it added is taken.
- Files that hold things of their own (`message_box.xml`, `ui_custom_msgs.xml`, `scroll_bar.xml`) are judged thing by thing.
- A form goes with its script (`src/xrCore/XML/ModScript.h`): where the script of a mod is read in place of ours, a layout
  the mod has changed is taken whole, wherever its archive stands. What a mod added to a form has its place in the form of
  the game, not in ours. A mod that made such a form for the wide screen alone (`name_16.xml`) has it on any screen.
- A mod that has changed `name.xml` of a window the game has no `name_16.xml` for is seen by our `name_16.xml` too.

An element a window cannot be without is never missing: what the layout on the top lacks is taken from the version beneath
it, ours under a layout of a mod, the game's under ours when a mod's script asks for it (`XMLDocument::Demand`). So an old
layout of a mod opens under a newer script of ours, and the other way round.

A layout of ours says how it may be laid under by the attribute `under_mods` of its root, `whole` or `nodes`, and whose
window it is by `script`; the generator writes both. Module patches (`.xmlp`) are applied to what came out.

A script of ours that shows the same as the game's in another way begins with the line `-- Gives way to the script of a
mod.` and is not read when a mod has a version of its own. What such a script gives to others beyond the game's functions
lies in a file of its own, or its caller asks whether it is there.

### Where the windows grow

What a mod or a script adds, in any number:

| Window | What a mod or a script adds, in any number |
|---|---|
| Things | actions in `actor_menu_tools.xml`; lines of the item's menu by `use1_functor` to `use4_functor` and `default_use_text`; keys by `inventory_hotkeys_<name>.xml`; rows and profiles of the comparison by `item_compare_<name>.ltx`; cells of the belt by `artefact_count` of the suit, for everything with `belt = true`; containers by `holds` of an item (`CONTAINERS.md`) |
| Upgrades | templates of a tree in `inventory_upgrade.xml`: columns and cells (up to 5, 9 and 8 cells today); properties of `upgrades_properties.ltx`; the words of a refusal in `inventory_upgrades.cur_hint`; the text of the repair question |
| Workshop, stove, carcass | recipes and materials of their tables; any number of parts of a mutant |
| Talk | replies, turns, turns with a picture (`iconed_answer_item`), lines of trade (`iconed_trade_info`) |
| Options | rows by `[rows]` of `dead_air_x64_<page>_options.ltx` and its `.ltxp`; rows of the game by `menu.gameplay_options` in `opt_menu_on_init`, with a group of their own; keys by `ui_keybinding.xml`; levels and weathers of the climate |
| Debug menu, developer's window | tabs by `add_tab(id, caption, provider)` and by a class `debug_ui_<id>` |
| Questions | templates of `message_box.xml` or a file of their own, with a text of any length and fields `edit_*` |
| HUD | the signs of medicines: `boosters_right` and `boosters_step` of `main`, with a node `time` in a sign; custom statics of `ui_custom_msgs.xml`; quick slots `quick_slot<N>`; marks of `map_spots*.xml` on both maps |
| PDA | pages by `.pdaasset` and by the script of `xms_pda`; marks, contacts and articles |

- The new pages of the options keep the ids of today's groups. A table says on which page each group stands; a group
  nobody knows gets a section on the page of the mods.
- **A node that is not seen today stays a node.** The quick slots of the HUD lie below the screen, the signs of hunger,
  wear and hazards have empty pictures. A mod which gives them a place or a picture shows them again.
- The PDA gets one new node, `clock_date_wnd`, for the date in numbers. `UIPdaWnd.cpp` writes only the hour today; a
  layout without the node shows the hour alone, as before.

## 9. What is promised to mods

- The names and methods of the Lua classes, the messages, the order of callbacks and `Update` every frame of a script's window
  while it is shown.
- Layouts, their names and `.xmlp` patches; `ui_theme.xml` and `ui_theme_<name>.xml`.
- `AddCustomStatic`, `ui_custom_msgs.xml`, `level.show_indicators` and their like.
- `.pdaasset`, `[screens]`, `[cursor]`, the fonts and the icons of modules (`MODDING.md`).
- What modules add by rows of data: to the menu of a thing (`[item_menu]`), to the row of medicines (`[boosters]`) and to the places
  of the inventory (`[inventory_places]`). Nothing of it is on the screen until a module asks, and the nodes `dragdrop_<name>` and
  `indicator_booster_<name>` belong to them.
- A texture or a window of a mod stands in place of the game's (sections 6 and 8).

Nothing of the interface is written into a save, but what the player set is in `user.ltx`.

## 10. How a window is added

1. Its model: a struct of fields, lists and commands in `src/xrInterface/Model`, or a part of the group's model.
2. Its source: what is written into the model, in the group's file of `xrGame/interface/sources`.
3. Its layout: a description by `tools/ui/layout.py`, which writes both files.
4. Its class in `src/xrInterface/Views/<group>`: `CUIDialogWnd` for a window, `CUIWindow` for a part. It binds the model to
   setters, names its input rows and draws nothing by itself.
5. Its row in `Views/<group>/Screens.cpp`: the name, the layout and a function that makes the window over its models as they
   are. From then on the test opens it and the console walks through it.

## 11. How it is checked

- `tools/check/interface.py` refuses a layout with a pane, a rail or a strip at an edge of the screen.
- `interface_screens` opens every window of the table without a game, in both formats: nothing lies outside the screen, and
  what does not change is not drawn again.
- `interface_model`, `interface_theme`, `interface_pad`: the binder, the palettes with their contrast, the steps of the focus.
- `dar_ui_audit` in the console walks through the same table with the game's texts and fonts and names a text that is cut or
  has no string, a part outside the screen, something that can be chosen and has no size. It asks the window on top as well.
- `dar_ui_compare` finds a change nobody told of, `dar_ui_stats` counts and names the windows that were drawn anew.
- `tools\qa\water\interface.lua` opens every window in the real game, over real people and things, and leaves a picture and
  an audit of each: by mouse, with a gamepad (`qa_pad`), in another palette (`qa_theme`).
