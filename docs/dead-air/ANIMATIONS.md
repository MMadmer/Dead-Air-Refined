# First-person animation module

What the module is, how the engine supports it, what a modder can hook, and how it is tested.
Credits and licences are in [`ASSET_CREDITS.md`](ASSET_CREDITS.md); the content bundles that
carry the assets are described in [`CONTENT_BUNDLES.md`](CONTENT_BUNDLES.md).

## What the player gets

- **Item scenes** (FDDA): food, drinks, medical items and cigarettes are used in the hands
  instead of vanishing from the inventory.
- **Skinning** with a knife: a scene on the carcass, then the stock loot window. The scene owns
  the whole input (the pause key stays): the camera is turned onto the carcass and a walking or
  turning player only fought it. Death during the scene cancels it and the window does not open.
- **Pickup**: the hands play the take motion after an item is picked up from the ground (a
  one-hand scene when a weapon is held). Searching a dead body and looting a container open the
  stock windows at once, as in the original game.
- **Backpack**: the bag stays in the hands for as long as the inventory is open - drawn on the
  way in, held there while the window is up, put away when it closes. The bag model is the one
  the player wears (`da_backpack_<section>_hud`, else the common one). Pressing the key again
  mid-scene turns the hands around from the point they reached rather than from the first frame,
  so hammering the key cannot make the animation jump. "Game: instant inventory"
  (`dar_instant_inventory`, off by default) shows the window the moment the key is pressed and
  lets the scene run behind it; the bag itself is unaffected either way.
- **Wear**: putting on an outfit or a helmet from the inventory plays the equip scene with the
  new hands.
- **Parkour**: a jump into an obstacle with the jump key still held climbs onto it when the top
  is 1.4-2.5 m above the place he jumped from, flat, in view and with 1.3 m of room: under a low
  ceiling he arrives crouched. Release the key and the actor only bumps. On a ladder the press alone
  climbs onto a ledge in view (with one there the jump off waits 0.3 s for a script to begin the
  climb, and is made if none does); near the end of a ladder it does not throw the actor off, because he
  gets over the end by himself (`ElevatorState`, `clbGettingOver`). Leaves and water are no top (their material lets a body through). Stamina and satiety are spent by the load carried, and the climb starts only
  with the stamina it will spend (four thirds of the base drain). The first-person body is not
  drawn while the climb owns the camera (`CHUDManager::Tell_Scene` skips it whenever the actor
  has a script camera): the camera leaves the head and the legs would hang in the frame;
  the world shadow keeps going. A landing roll has a pose of its own for the body and shows it (`[landing_roll]`,
  "Landing roll" in MODDING.md). "Parkour (hold jump)".
- **Walls**: close to a wall, a door or a large object a firearm is drawn back and its barrel turns
  up, by as much as the weapon is too long for the room there is; it returns softly when there is
  room again. In the sights the weapon stays on the line. Every firearm does it, a mod's too, with
  nothing to configure. "Weapon reacts to walls" (`hud_wall_reaction`, on by default).

Nothing here spawns: every added config section is a hud section (hands seat, item model,
cycle names). Saves stay loadable in the original game and in every non-graphics mod.

## The engine side

| Piece | Where | What it does |
| --- | --- | --- |
| Two hands, one model | `da_hud_hands.{h,cpp}`, `player_hud.{h,cpp}` | Each hand has a matrix, a seat and cycles of its own on one model: the trunk, the right arm and `lead_gun` are the right hand's, the left arm (the part of the partitions whose bones are the subtree of the left clavicle) the left hand's. The left hand's motions move the trunk too, and the model shows the right hand's: a second instance plays them all and says where they have the left clavicle and the left anchor, and a layer holds the clavicle there. It is never drawn. Hands whose motions have one part for both arms get every bone of the left arm held the same way. A one-hand scene owns one hand while the weapon keeps the other, seated where its own section puts it (`attach_pos/attach_rot`, `play_on_hands`, `calc_transform`); a two-hand scene owns both, whatever is held. |
| One pose a frame | `player_hud::pose`, the system "hands" (`frame_systems.cpp`) | `player_hud::update` takes the view and moves the clocks of the motions; the hands, the scene item and the items are placed and posed after everything else of the frame that moves them, so a scene a script or a window starts is drawn from its own first frame, seat and item included. A fire point asked for earlier (`setup_firedeps`) poses them then, and they are posed again only if a cycle started after it. |
| Scenes | `player_hud::scene_play/scene_stop/scene_hold/scene_active/scene_motion_length` | A hand cycle from any hud section with an optional item model in the hand (`item_visual`, `item_position/orientation/scale`, `item_attached`, `item_root_lock`, `lh_lead_gun`) and no `CHudItem` behind it. The cycle can be stretched to the scene length. A scene also ends by time, so a script that forgets to stop it cannot leave the item in the hands. Sections whose cycle is missing from the hands model are logged and skipped, never asserted. |
| Whose the hands are | `item/HandsDirector.{h,cpp}`, `item/HandsHold.h`, `player_hud::director` | Whoever needs the hands asks with a request (owner, hands, the slots that stay shut) and gets a ticket; the strongest owner has them, the others wait and have them back. A scene is one of them, by its rank above the PDA while it has an end and below it while it stands: one that has to wait is not drawn, keeps its ticket and its clock, and is laid on the hands where that clock stands once they are free. The weapon, the detector or a lamp stay in their slots: they are lowered and raised again by themselves. |
| Scene start offset | `player_hud::play_on_hands`, `scene_play(..., start_ms)` | A cycle can be started part way in (`CBlend::timeCurrent`), and the scene clock counts only what is left of it. This is what lets an interrupted scene pick its opposite up at the matching pose: half a draw becomes half a put-away, not a whole one from the first frame. |
| Held scene | `player_hud::scene_hold` | Clears the scene clock, so a scene stands until the script stops it. For a scene that has to last as long as a window is open - the backpack while the inventory is up - there is no length to give. `scene_active` is exported so a script can tell that a held scene survived into a fresh game session, where the script's own state did not. |
| Extra motion sets | `[da_hud_animations]` in `dead_air_x64_animations.ltx`, `hands_motions` in `da_hud_hands.cpp` | `model stem = omf path or dir\*.omf`: appended to the model's own motion sets when the hands load. Every Dead Air and DAR2 hands model is listed (43). The 3D PDA motions go to every hands model through `[player_hud_extra_omf]` (`dead_air_x64_pda3d.ltx`). |
| Script camera | `da_script_cam.{h,cpp}`, `CActor::script_cam_*` | An effector that owns the camera outright (position and HPB angles, frame-time-aware smoothing, `AbsolutePositioning`). Removed by type; the actor finds it among the effects of the rig, so it holds no handle that could go stale. |
| Input gate | `Level_input.cpp`, `game.only_allow_movekeys` | While a scene runs, only movement, look, pause, console, screenshot, quit and quick save/load presses pass. Releases always pass. The skinning scene adds `level.disable_input()`: its camera is scripted, so movement and look are taken too. The backpack scene deliberately does NOT use the gate: the inventory key is above `kCAM_1` and the gate would swallow the second press the scene needs to reverse. A weapon cannot be drawn during it anyway - `hide_weapon` sets `INV_STATE_BLOCK_ALL`, and `play_blend` drops non-scene hand cycles while a two-hand scene owns the hands. |
| Ladder gate | `xrPhysics/ElevatorState.cpp`, `game.set_actor_allow_ladder` | A climb takes the actor off a ladder and keeps it off. |
| Climb over a ledge | `player/LedgeSearch.{h,cpp}`, `player/ActorClimb.cpp`, `MoveMode::Climb` of `player/PlayerMovement.{h,cpp}`; `ledge_search`, `db.actor:begin_climb / climb_to / end_climb / is_climbing` | The rays that look for a ledge and the body on its way up. While a scene places the body the physics neither moves nor drops nor hurts it; half a second without a place, death or a seat ends the climb. |
| Hooks | `_G.da_before_item_use(npc, item)` (CInventory::Eat), `_G.da_before_inventory()` (UIGameSP kINVENTORY), `_G.da_before_wear(obj, slot)` (CUIActorMenu::ToSlot, outfit/helmet/backpack slots) | Each is asked BEFORE the stock action; a false answer cancels it and the script finishes the action itself when the scene is over. The body search has no hook: `CActor::ActorUse` opens the search window directly, as the original does. |
| Lua exports | `game.play_hud_motion(hand, section, anm, mix, speed[, target_ms[, start_ms]])`, `game.get_motion_length`, `game.stop_hud_motion`, `game.hold_hud_motion`, `game.scene_active`, `game.world2ui`, `game.only_movekeys_allowed`, `level.set_cam_custom_position_direction(pos, hpb[, smoothing[, hud[, hud_affect]]])`, `level.remove_cam_custom_position_direction`, `obj:iterate_belt`, `obj:get_actor_movement_state`, `obj:move_to_ruck`, `obj:move_to_slot`, `obj:unblock_all_slots`, `obj:change_power`, `obj:change_satiety`, `obj:get_additional_max_weight` / `get_additional_max_walk_weight` (outfits, backpacks and artefacts - Dead Air keeps its kits, class SCRPTART, in the backpack slot), `obj:set_actor_position(pos, skip_collision[, keep_speed])`, `CArtefact:AdditionalInventoryWeight` | The names the community's modded engines use, so Anomaly-born scripts port without renaming. |
| HUD cycle changes | `HudItem.cpp` (`OnMovementChanged`, `PlayHUDMotion`, `SprintTransition`), `da_hud_hands.cpp` (`hud_cycle_start`, `hud_cycle_carried`), `ActorAnimation.cpp` | A movement change that lands on the cycle already playing (another direction, the walk key, a stop while idle) keeps it running instead of starting it over against itself; crouching or walking while on the move picks the cycle again (moving / moving crouch). A looping cycle that takes over from another starts at `IKinematicsAnimated::LL_NearestMoment` of the hand's own bones and is played with `CycleStart::within` = `hud_carry_time` (0.2 s), so the shown pose is carried into it; the item model goes along. Clips that come to an end keep the times of their files, every idle and a holster that cuts a clip short are carried, a shot snaps in. Sprint transitions for content that has them: `anm_idle_sprint_start<suffix>` / `anm_idle_sprint_end<suffix>`, stop-at-end clips, the idle cycle picked again when they end. |
| Movement of the hands besides their clips | `da_hud_sway.{h,cpp}`, `player_hud::update` / `feel`, `CActor::MovesOfHands` | One critically damped spring for the place and one for the turn; the look, the step, starts and stops, a landing, a lean and the pitch set its goal or push it. In the sights the sway is a turn about the eye. |
| Moments of a motion | `combat/StateTimeline.h`, `hud_marks_def.{h,cpp}`, `HudItem.cpp` (`MarkTimeline`, `UpdateTimeline`) | The state a motion plays for runs by a clock of its own that takes the motion's length. The marks of the hud section (`marks_<motion>`, MODDING.md) and of the motion itself become moments on it: the act (`OnStateAct`: rounds in, strike, throw) and the windows from which on the player's fire, aim, reload or sprint ends the state. Each comes once and in order, whatever the length of a frame. |
| A key pressed early | `combat/InputBuffer.h`, `CHudItem::Action`, `Listens` | A press of fire, aim or reload the item does not act on is kept for 150 ms and given again once it listens. Only the player's. |
| Reload held | `CActor::HoldReload`, `LetReloadGo`, `PutHeldItemAway` | With something in the hands a tap reloads when the key is let go; 0.4 s of holding puts it away: the PDA, the weapon or what is thrown, else the detector. The slot keeps the thing. A mask wiped by the same key brings the thing back (`dead_air_x64_visor.script`). |
| Weapon in front of an obstacle | `da_hud_obstacle.{h,cpp}`, called last from `attachable_hud_item::update_hud_additional` | One offset multiplied into the hud matrix after the aim, sway and lean offsets (`apply` is given the view without any of them too), so the hands, the weapon, the muzzle flash, the shells and the hud shadow move together, mirrored hud included. The room the weapon needs is read from the weapon itself: the fire point and the grip as they were placed the last frame, taken back through that frame's matrix (the offset is not in it, so nothing feeds back); a section whose fire point is the origin of the model is measured by the bounds of the model, and a silencer that is shown counts. The probe is five rays from the eye to points round the barrel at the depth of the muzzle, against static geometry and objects; while nothing is near, two of them a frame. Creatures, bodies, inventory items, objects under 0.25 m and passable or actor-only materials do not count. The depths are averaged: a railing or a door edge is a part of a push, not a jump. The mean overhang runs through a critically damped spring (`springs::swing`, 16 1/s in, 8 1/s out), the same at any frame rate. The first centimetres are a push of the grip, up to a limit that depends on how far from the eye the grip is; the rest is a turn about the grip. It fades with the aim factor of either hand, drops to about a third for 1.2 s after a shot, and is off in scenes, vehicles, third person and the hud tuner. Bullets start at the camera and are not touched; `hud_obstacle::undo` gives the launch points of the under-barrel launcher and the RPG without the offset. The change of the hud field of view near a wall (`nearwall_*`, `CWeapon::GetHudFov`) stays only for what the motion does not serve. |
| Camera bob | `EffectorBobbing.cpp` | The step phase runs on at the current pace instead of time x pace, so walking, running and crouching change pace without the camera jumping to another phase; the amplitude follows the pace's own over `[bobbing_effector] amplitude_smooth_time` (0.15 s, 0 = at once). |
| Seamless loops | `xrCore/Animation/LoopSeam.{h,cpp}`, called from `motions_value::load` | Every cycled motion of every omf - the game's, a mod's, a module's - as it is read. A cycle runs over count-1 frames and shows the last key at the instant it turns back to the first (`CBlend::update_time`), so a clip must end on its first frame; one that ends a step or more short (most of DAR2's and the NPCs' cycles: the end 1.5-3 steps from the start) jumps there. The frame count and the length never change - marks, synced parts (hands and the item model, legs and torso), `time_perc` timings stay put; only key values near the seam do, and a rebuilt channel's last key becomes its first. A seam that kinks - harder than twice the clip's own 90th-percentile curvature (a jump, a plateau, a clip cut short, an overshoot) - is rebuilt: each channel's motion is learnt from the clip itself (Burg linear prediction, a local parabola where that predicts it better), carried forward from the end and backward from the start, the two joined with smootherstep weights (continuous speed and acceleration) over a window of a fifth of the clip, then smoothed until the window curves no harder than 1.5 times the clip. Accepted only when the seam gets better and the window gets no new hump. Left alone: stop-at-end and fx motions, root movers (flags as a module's description of the model sets them included), a clip whose end does not come back near its start (a one-shot marked as a cycle), a channel that drifts on purpose, a channel at rest on one side of the seam and moving on the other (how a one-shot starts or ends; an export plateau between two moving sides still counts as a loop), and a motion whose rebuild would part bones it holds together: channels are rebuilt one by one, while a hand holds the weapon across two chains, so every pair of bones of different chains is compared over the rebuilt frames, each in the other's space, and one that ends more than 3 mm farther off than the two move to each other in the clip leaves the whole motion as the file has it. Rotations are unwrapped along the clip, so a bone turning past half a turn is one curve (a rotor that turns whole revolutions does not come back in that space and is left). `-anim_raw_loops` turns it off; `-anim_loop_log` names every motion changed, with the seam's kink before and after, and every one left for its held bones. |
| Walking by the way ahead | `creature/stalker_matcher.{h,cpp}` (`StalkerMatcher`, the system "matches"), `xrCore/Animation/PoseSearch.{h,cpp}` | The clips of a set are found by name and then judged by their measured feet. A mod with clips of its own names them in the optional section `[motion_matching]`: `calm_walk_loops`, `calm_walk_stands`, `calm_walk_scenes`, `crouched_run_loops`, `crouched_run_stands`, `crouched_run_scenes`. Loops and stands are full names, the first loop is the one the body goes by; scenes are the beginnings of names. A set works only with two seconds of accepted travelling clips. |
| Config overlay | `xrEngine/Start/GameConfig.cpp`, `dead_air_x64_animations.ltx` | Merged on top of `system.ltx` like the 3D PDA sections; `#include`s the `items\items\items_anm_*.ltx` hud sections. No DA file is overridden. |

Console: `hud_scene_dbg 1` traces every hand cycle and scene; `hud_scene_item_pos/rot/scale`
tune the scene item seat in game and `hud_scene_item_dump` prints the config lines;
`hud_scene_seat_in/out` are the seat slide speeds of a one-hand scene.

## The script side

`packaging/dead-air-x64/compatibility/gamedata/scripts/`:

| Script | Role |
| --- | --- |
| `dead_air_x64_animations` | The glue, loaded from `script.ltx`: the `_G.da_before_item_use` registry, the `actor_effects.use_item` patch (stock effects muted only for what the module covers), the `knife_manager.can_loot` empty-hands guard. |
| `da_mod_compat` | The Anomaly helpers the addons capture at load (`normalize`, `clamp`, `IsMoveState`, `move_state`, `nextTick`, `GetEvent/SetEvent`, `SYS_GetParam`, `ui_options`, ...). Only names that do not exist yet. |
| `enhanced_animations`, `take_item_anim`, `ciga_effects`, `fov_anim_manager`, `ea_callbacks`, `ea_prefetcher` | FDDA. No helper inventory item, no version window, no key toggle. |
| `da_item_anims` | Answers "new" to the addons that ask which mode is active. The module is not optional: no option row, no key in `axr_options.ltx` or `user.ltx`. |
| `da_backpack_anim`, `da_wear_anims` | The two hook-driven scenes. A two-hand scene starts only when the weapon is away: the active slot has emptied (the holster cycle has ended) and the holster length has passed, the holster length plus a margin being the cap. Frames are not a clock here: a time event, once due, is called every frame. |
| `da_backpack_anim` states | `anm_ea_show` while the bag comes out, `anm_ea_idle` held by `game.hold_hud_motion` while the inventory is open, `anm_ea_hide` on the close. The window closing is read from `level.main_input_receiver()`, with a short grace after the script asks for the window: it does not appear in the same frame, and "closed" in those milliseconds would mean the player shut it. A press during either moving cycle starts the opposite one at `1 - progress`. |
| `da_pickup_anim` | The pickup scene, on `actor_on_item_take_from_ground` (the item is already in the backpack: a scene before the pickup would need an engine hook). Hud section `da_pickup_hud`. |
| `demonized_ledge_grabbing` (+ `_animation_data`, `demonized_geometry_ray`, `demonized_randomizing_functions`) | Parkour. Asks the engine for a ledge (`ledge_search`) only while the jump key is held and at most every 40 ms; a climb needs the key held 100 ms and the actor within 0.75 m of the wall. The lesson of the climb asks for a ledge without the key, four times a second until it has been told (`is_ledge_ahead()`). `probe_now()` runs one pass regardless of the key; `debug_log = true` explains a miss in the log. |

`configs/items/items/`: the FDDA lists (`anims_list.ltx`, `ea_addon_*.ltx`, `anims_skip.ltx`,
`anims_loot_list.ltx`, `anims_cigga_smoke.ltx`, the prefetch lists) and the hud sections
(`items_anm_*.ltx`). `animations_settings.ltx` carries `blood_particles` (the skinning
spray) and `cig_smoke_particle` (empty: the FDDA smoke effect is not in Dead Air's
`particles.xr`, and an unknown particle name is fatal).

## What was left out on purpose

- `items_anm_dummy`: FDDA spawned a helper item into the inventory during a scene. A section
  the original game does not know would land in a save taken mid-scene.
- FDDA's Anomaly version window, the MCM pages, `script_light`, `wallmarks_manager`.
- Upstream's press-to-climb and double-tap input methods, the BHS and helmet checks, the
  debug gizmos.

## Testing

Probes run on the hidden-desktop rig (`tools/qa`, see [`TESTING.md`](TESTING.md)):

- Sections and cycle lengths: `game.get_motion_length` of every scene section is non-zero
  with the bundles mounted and no loose assets.
- Item scene: spawn a `bread` into the inventory, `db.actor:eat(obj)`; the hook cancels the
  use, the weapon hides, the scene plays 7 s, the item is consumed mid-scene, the weapon
  comes back and the input gate lifts.
- Backpack: `_G.da_before_inventory()` returns false, the bag scene plays and the menu opens
  by itself at its end. Wear: `_G.da_before_wear(outfit, 7)` returns true, the outfit is in
  the slot and the equip scene plays on the new hands.
- Parkour: the probe samples a height field around the rookie village with down rays, puts
  the actor 0.45 m from a 1.8-2.4 m step looking 30 degrees up, and calls `probe_now()` then
  `tryToClimb(true)`. The gaze matters: the detection follows the view ray, so a level or
  downward look only finds steps up to eye height, and a steep look shortens the reach.
- The 3D PDA still raises and lowers on the hands.
