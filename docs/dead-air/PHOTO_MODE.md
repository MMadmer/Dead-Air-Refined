# The photo mode

A free camera over a world that stands still, with a lens, a light, a film and lamps of its own. Nothing of the interface is
in the picture.

## For the player

It opens by F11 (`photo_mode`, the page of the keys), by both sticks of the gamepad pressed together, and by a line of the
pause menu. It does not open while another window has the input, while the player is dead, or while a scene of the game has
taken the controls.

| | Gamepad | Keyboard and mouse |
|---|---|---|
| fly | left stick | the keys of walking |
| look | right stick | the mouse with its right button held; with the panel hidden, the mouse alone |
| down, up | LT, RT | crouch, jump |
| faster | L3 held | sprint |
| roll | the row of the panel | the row of the panel; with the panel hidden, the keys of leaning |
| focus | X: the middle | a click on the thing |
| time stands, goes | Y | T |
| slower, faster time | View: the next pace | `[` and `]` |
| take the picture | Menu | the key of screenshots; Enter with the panel hidden |
| hide, show the interface | R3 | Tab |
| pages | LB, RB | Q, E, or a click on the tab |
| rows, values | D-pad | arrows, or the mouse |
| act, turn over | A | Enter |
| leave | B | Esc |

The wheel of the mouse does nothing here.

The interface is laid out as that of the photo mode of The Witcher 3: the panel at the lower right corner with every page on a
tab of its own, five rows in sight, what the mode does written under it, and what flies the camera at the lower left corner.

**The time** stands when the mode opens. It goes at a tenth, a quarter, a half or its full pace; "Step forward" lets it go for
a tenth of a second. Its keys work with the panel hidden. Everything the mode changed comes back when it closes: the time, the
weather, the hour, the light, the camera and who was hidden.

Pictures go where screenshots go, cut to the chosen ratio.

## How it is built

`src/xrPhoto` is the mode itself: it knows no game and includes only the kernel.

| | |
|---|---|
| `Eye` | the camera and its flight: how it gathers pace, turns along the picture and slows with the lens |
| `Rows` | the table of what the panel turns: page, kind, limits, steps, unit. A new row is a line of it |
| `Session` | the mode while it is open: values, time, lamps, the shot |
| `World` | what it asks of a game |
| `Look` | what the renderer draws the frame by |

`xrGame/interface/PhotoWorld` answers as the game; `PhotoMode` opens and closes it and reads the devices. The window
(`xrInterface/Views/Photo`) sees only the model `ui::Photo`, which `sources/PhotoSource.cpp` fills.

- **The camera** is shown by `CameraRig::Look`, after the player's own (the row "photo mode" of `frame_systems.cpp`). It is a
  small ball in the collision of the level; "Through walls" lets it pass. It flies no farther from the eyes of the player than
  `[camera] reach` of `dead_air_x64_photo.ltx`, 20 metres, and slides along that edge.
- **The player in the picture** is the game's third-person figure, the model that casts his shadow in first person: the camera
  sees it, with what he carries, as soon as it is out of his head, and the hands of first person are not drawn. `CActor::Sitter` gives it another pose, turn and place, and
  the body in the game stays where it is. In the picture from behind the camera the body is the game's own and has no poses.
- **The lens, the light and the film** are `shaders/r3/da_photo.h`, called by both combine passes between the light of the
  scene and its curve. With the mode off they cost a branch.
- **The eye and the weather** go on by the clock of the room while the world stands (`Look::Seconds`), or an exposure and a
  weather that were changed would not be seen until the time goes.
- **The shot**: the panel leaves the picture, five frames gather what is gathered over frames, the last of them is copied
  (`SM_PHOTO`), and the panel returns.

`dead_air_x64_photo.ltx` also lists the weathers and the poses by the ids of their names; what the game at hand does not have is
not offered. A module adds its own by a patch of this file and a string.

## Checks

`GrizzlyTests photo` holds the flight, the rows, the time and the shot without a game; `interface_screens` the window.
