# The PDA in the hands

The PDA is a device the player holds: the body is a HUD model, the screen shows the game's own PDA dialog. The model, the
hand motions' source and the screen material are the Gunslinger team's (`ASSET_CREDITS.md`).

## How it is built

- **The window leads.** The PDA dialog being open on the device is the one truth: keys only open and close it
  (`src/xrGame/interface/da_pda3d.cpp`), and `PdaInHands` (`src/xrGame/player/PdaInHands.cpp`), a member of the player, raises or puts
  away the device in his frame to match.
- **The device is no item.** It asks for both hands like a scene or a ladder does (`hands::Owner::Pda`,
  `item/HandsDirector.h`), comes up once they are empty and gives them back when it is put away: the weapon returns by
  itself. Whoever is stronger - a roll, a faint, a scene of the scripts with an end - takes the hands at once and the device
  comes up again after him, its window open all the while. It is put into the hands as an item is (`InHands.h`,
  `player_hud::attach_item`), so it has the lit model, the shadow, the sway and the raise to the face of a weapon; no object
  is made, no slot is used and no script takes part. `CPda` is not touched.
- **The player's word for a slot puts it away** (a weapon's key, the wheel, the detector): the inventory keeps the word and
  raises the item when the hands are free. A script that activates a slot meanwhile is remembered the same way and does not
  close the PDA. An item of the animation slot, which scripts raise for a motion of their own, has the hands while it plays.
- **The screen is the dialog itself**, drawn into `$user$ui` by `CRender::BeforeWorldRender()` and put on the model by
  `shaders/r3/models_pda.s`: a forward, sorted, self-lit surface over the lit frame. One constant, `m_affects`, carries
  interference, power, boot and brightness; its thresholds are the shader's (`x` over 0.41 is a dead screen).
- **Two stages.** In the hands the dialog takes no input and the player keeps full control of the actor. Raised to the face
  (the zoom) the dialog has the cursor, and movement still goes to the actor. Without the zoom the text is 9-10 pixels high at
  1080p, which is why the second stage exists.
- **The first stage is what the PDA's button gives**, with a mouse and with a gamepad alike. The aim button (LT) begins the
  second one, the fire button (RT) only brings the device closer while it is held.
- **The cursor is the ordinary 2D cursor**: the canvas is the texture, one to one. The texture keeps the cursor of an earlier
  frame while nothing changes, and the cursor of the screen stays away then too (`CUICursor::StaysOnPdaScreen`).
- **The window lies in the part of the glass that is seen.** The body of the device covers the edges of the model's screen;
  `hidden_edges` says how much of each, and what is behind them stays black.
- **On the device the PDA is laid out by its 4:3 files**, whatever the screen of the game is (`UINarrowCanvas`): the letters
  on the small glass stay legible. The window is laid out anew at opening when the canvas changed; the filters of the map
  are kept.
- **A discharged PDA is a black glass** with nothing on it, and interference tears its rows, in the 2D window as well as on
  the device: there the shader of the glass does it, in the window `UIPdaNoise`.
- **Where the device cannot be, the PDA is the 2D window**: no section or no model for the hands, and wherever the player
  does not see his own hands - from behind his back, in a seat that leaves him none. The device in his hands is put away when
  the view changes to such a one. It is never a preset and never an option.
- Data: `configs/dead_air_x64_pda3d.ltx` (marks, levels, curves) and `dead_air_x64_pda3d_items.ltx` (the section of the
  device, in a weapon's words, and its HUD section). `scripts/dead_air_x64_pda3d.script` answers what the screen needs of the
  scripts, the charge and the interference: found once as the device rises, asked four times a second while it is up. The
  hands' motions are made by
  `tools/animation/pda_hands_da.py` and the model by `tools/animation/pda_device_scale.py`.

## What must stay so

- **The dialog is made with the level, always.** `CActor::save` reads four bytes of map filters live from the task window; a
  dialog made on first use would be a null pointer in a save.
- **The screen is drawn before the world.** `BeforeWorldRender` is outside of the parallel passes (the interface locks the
  dynamic vertex buffer they lock too), it does not freeze under the pause menu, and no target of the scene is bound yet.
- **The info portions `ui_pda` and those of the tabs are sent when the window opens and closes**, as before: they go into the
  save for good, and scripts count on the moment.
- **Section names stay** (`pda_show_animator`, `pda_show_animator_hud`), and so does the class `WP_PDA3D`: mods name them, and
  a save made while the device was an item holds one. The script lets it go on the first update.
- **In a zone without weapons the PDA still comes up**: the PDA is a stronger owner of the hands than a script that hides the
  weapon.
- The hands go in before a motion is looked up and out only after the item is detached: a motion id belongs to a hands model.
- The swing of headlamp and night vision keys is a motion alone; the light does not wait for it.

## Rejected, and why

| Idea | Why not |
| --- | --- |
| The material of the IX-Ray port (the texture as albedo and as emission) | Our combine multiplies the light by the albedo, so the interface would be squared: grey 0.5 becomes 0.25 |
| Drawing the interface in the world (`pttLIT`, `CUIHudUI`) | Fonts have no world vertex format, scissors do nothing there, the shader has no vertex colour, and every widget would have to name a shader |
| A ray from the eye into the screen's coordinates | It silently changes what `GetCursorPosition`, `FitInRect` and `GetAbsoluteRect` answer in scripts of mods |
| `CPda` as a HUD item | `CHudItem::Load` requires `animation_slot`, and four shipped sections of that class (an explosive charge among them) have none |
| The donor's animator manager (about 1500 lines) | It brings the backpack, burns and switches of another game; an owner of the hands does the work |
| An item of the animation slot as the device | An object made and released for a gesture, by a script the engine had to poll, with time limits for each step that might not come; and the slot is the scripts' own |
| `screen_kx` as a constant | It exists to rescale map spots of a PDA drawn in another aspect; here it would scale them twice |
| Slow motion for as long as the PDA is up | Minutes in the hands, fights included; it holds only while the interface has the cursor |
| A third input mode (raised, with the camera on the mouse), the joystick motions at the hip | Our second stage covers both of the donor's modes, which were apart because the text was unreadable without a zoom |
| The `_slow` motions | They equal their ordinary twins in the set: forty keys without a visible difference |
| Aiming while moving as a set of its own | Value for value the set of aiming |
| `zoom_dof_near = -100` of the original | In our depth of field it turns on what the original turns off |
| The scaffolding of a binary patcher (spawned animators per frame, assembler over virtual tables, a cache of ini values) | A second implementation of what the engine does by itself |
| Swapping the hands for the original's rig | Kept until the scene was fitted to our hands instead: positions times 0.652, constant corrections per bone, the device times 0.686. Moving the motions over at their natural size cannot work: the wrists' rest poses differ by 116 degrees, and a rigid device in both hands ends up 0.7-1.1 m away from one of them |

Faults of the original's data that are not carried over: `anm_idle_click_crouch` said twice (the second was meant to be
`_crouch_slow`), `anm_idle_sprint_end` asked for and absent, `animation_update_period` said twice (30 is the one that counts),
`blowout_anim_level = 4.5` against a level that ends at 1.
