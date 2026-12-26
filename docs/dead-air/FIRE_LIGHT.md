# The light of an open fire (1.7.0)

The light a campfire casts is not steady. A real wood fire puffs: the flame rises, breaks off at
its top and draws itself in again, several times a second, and the light on everything around it
grows brighter and yellower with each puff and dimmer and redder between them. Every camp fire of
the game and every fire light of a module's level shines that way (`FireLight.h`, `FireLight.cpp`
in xrEngine). The flame itself is an effect ([`EFFECTS.md`](EFFECTS.md), "Fires"); this is its light.

## What the light does

A fire light is evaluated every frame from the game's clock, its own seed and the width of its
fuel bed. It gives four values: the brightness (a factor of the light's colour), the reach (a
factor of its range), the warmth (how far the colour leans toward yellow or red) and the offset of
the light's place from the fire's.

| Part | Rate | Share | What it stands for |
| --- | --- | --- | --- |
| Puffing | `1.5 / sqrt(D)` Hz, `D` the bed's width in metres (about 1.9 Hz for 0.6 m) | +-13 % | The buoyant flame's own oscillation: each puff sends a burst of flame up |
| Turbulence | three octaves at 3.1, 6.3 and 12.7 Hz, each half the last | +-9 % | The broadband flicker of a turbulent flame; it fades smoothly toward 10-20 Hz |
| Drift | about 0.2 Hz | +-6 % | Logs settling, the fire catching and dying back; a fire that has just dipped flickers harder |

- The puffing is a sine whose phase wanders and whose depth changes slowly, so two puffs are never
  alike; the second harmonic makes each puff grow slower than it collapses, as a flame whose top pinches off does.
- The brightness is kept between 0.45 and 1.6 of the light's colour. The reach follows the square
  root of the brightness: a puff lights a little farther, as a brighter source does.
- The warmth follows the brightness: a puff is yellower (green +12 %, blue +25 % of the colour at
  its brightest), a dip redder.
- The light's place rises with each puff and sways a little sideways, scaled by the bed's width:
  the flame's tip moves, and the shadows it casts move with it.
- Every fire has its own seed (a camp fire its object's id, a module's light its place), so two
  fires side by side never pulse together.

The fire is evaluated from the game's clock alone: no state is kept between frames, a save holds
nothing of it, and a light seen again after a minute away is exactly where the clock puts it.

## Where it applies

- **Camp fires** (`zone_campfire.ltx`, class `Z_CFIRE`): on by default. `idle_light_flicker =
  false` keeps a fire's light steady; `idle_light_fire_size` (0.6 m) is the width of its bed. Their
  light is updated every frame while the player is within 150 m of the fire; farther away it changes
  as seldom as the fire itself is updated.
- **Other zones** with an idle light: off unless their section says `idle_light_flicker = true`.
- **A module's level** (`overlay.things`, `XMS_ARCHITECTURE.md` 8.5): a `[light:]` with `flicker
  = fire` and `fire_size`. The editor writes it for a light whose Flicker is Fire. Such a fire is
  always lit, and the snow thaws round it as round a lit camp fire (WINTER.md, the stamps), its pit
  and thaw as much wider than a camp fire's as its bed is wider than 0.6 m - on a level of the game
  and on a level under the main menu alike.

## Sources

There is no measured figure for how deep a wood fire's light swings; the shares above were chosen
by eye within what the literature describes. The rates are measured:

- Cetegen, B. M., Ahmed, T. A. *Experiments on the periodic instability of buoyant plumes and pool
  fires*. Combustion and Flame 93 (1993): the puffing frequency of buoyant diffusion flames,
  `f = 1.5 / sqrt(D)` (https://www.osti.gov/biblio/6537545).
- Xia, X., Zhang, P. *A vortex-dynamical scaling theory for flickering buoyant diffusion flames*
  (2018, https://arxiv.org/pdf/1803.10400): why the puffing scales with the square root of the
  fire's size.
- NIST, *Fire detection by sensing flame flicker* (https://tsapps.nist.gov/publication/get_pdf.cfm?pub_id=916901):
  the flicker of open fires is broadband, strongest at a few hertz and falling off toward 10-20 Hz.
- *A review of research and experimental study on the pulsation of buoyant diffusion flames and
  pool fires*, Loughborough University
  (https://repository.lboro.ac.uk/articles/journal_contribution/A_review_of_research_and_experimental_study_on_the_pulsation_of_buoyant_diffusion_flames_and_pool_fires/9547682).
