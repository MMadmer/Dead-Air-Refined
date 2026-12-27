# Render QA sweep

Reproducible frame-rate measurement on a loaded level, following the renderer test
procedure in [`PROJECT_RULES.md`](../../../PROJECT_RULES.md) section 8.1.

The harness measures the **installed** engine: it never copies binaries. Only the writable
state is isolated, so the player's `appdata`, `savedgames`, `gamedata`, `MODS` and JSGME
state are left untouched.

## What it builds

Under the game root, for a run labelled `render`:

- `_qa/render/appdata/` — logs, a `user.ltx` derived from the player's own settings with
  the procedure's knobs forced, and a byte-for-byte copy of the save group;
- `_qa/render/gamedata/` — a mirror of the player's loose gamedata plus
  `qa_render_profile.script`, registered in the mirrored `configs/script.ltx`;
- `qa_render.ltx` — an fsltx that keeps every content path pointing at the real game and
  redirects only `$app_data_root$` and `$game_data$`.

## Running

```powershell
tools\qa\render\Run-RenderQa.ps1 -SaveName optimization_test
```

The save name is the base name of the save group in `appdata\savedgames` (no extension,
no path). Useful switches: `-WindowMode fullscreen|borderless|windowed`, `-VSync on|off`,
`-VidMode 2560x1440`, `-FpsLimit 0` (0 = unlimited), `-Label` to run several
configurations side by side.

## Before trusting a number

1. The game must be closed; the script refuses to start otherwise.
2. Verify the physical DWM bounds are exactly `0,0` and `2560x1440` — a `user.ltx` alone is
   not enough, DPI virtualisation at 150% scaling turns the mode into logical `1707x960`.
   The installed executable already carries the `HIGHDPIAWARE` AppCompat layer; a test
   executable placed anywhere else needs the same layer for the duration of the run.
3. Compare like with like: foreground against foreground, background against background.
   `-always_active` does not make a mixed comparison valid.
4. The level must actually be loaded and unpaused — a startup smoke test is not a render
   test. The log line `[RENDER_QA] begin` marks the start of the measured window.

## Reading the log

`[RENDER_QA] waiting_for_first_update` → `stabilizing` → `begin` → one `sample` line per
second → `complete` with the average. The engine quits itself afterwards; check that no
`xrEngine` process is left behind, and scan the log for fatals, assertions, access
violations, reader overflows and Lua or UI lifecycle errors.

## Cleaning up

Remove `_qa/<label>/` and `qa_<label>.ltx` from the game root when the investigation is
over. They are temporary QA state and must not be left in a shipped installation.

## The compute shaders without the game

`gpu_compute.py` runs a compute shader of `gamedata/shaders/r3` on the graphics card by itself: it compiles the file the
way the game's pack does, gives it buffers, pictures and constants from numpy arrays, and reads back what it wrote and how
long it took. Nothing is opened, no game or window is needed. The checks made with it end with exit code 1 when something
is off:

- `wind_volume.py` - the volumes of the local sources of wind (`da_wind_local.cs`): the air of every shape against the
  formula the engine uses, the plants' springs at 30, 60 and 144 frames a second, the pass by the number of sources;
  `--out` draws the shapes from above;
- `stirred_air.py` - what flies in that air: that the haze goes with it and keeps its density, that rain and snow lean
  and are carried only where a source reaches, and what both cost; and that a roof in the rain's map of the sky keeps
  the drops and their splashes out from under it; `--out` draws the haze round a vortex;
- `sky_model.py` - the sky of the moment (`da_sky_*.cs`): that every sun's sky keeps one mean light, that the sun of a
  painted sky is found where it was painted and an even deck is left alone, that at its own hour a picture is itself,
  turned, and what each pass costs;
- `air_haze.py` - the volume of the frame's haze (`da_haze.cs`): what it hides at any pixel and distance against the
  formula of the fog, its colour without a sun and with one ahead of the eye and behind it, and what the pass costs.

The times are those of the card's own timestamps; run them while nothing else uses the card.

## A field of dense models

`dense_scene.py` writes a module that stands up to 4096 dense rigid models of its own making on a level, for the
measurement of the levels of detail and the impostors (docs/dead-air/CLUSTERS.md). It goes into the modules of the rig, never
into the game, and is deleted with the run.
