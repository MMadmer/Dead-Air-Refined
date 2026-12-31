# Effects and crowds (1.7.0)

Everything small that flies, burns, flows, crawls or shines in the game is an effect: a text in a language of its own
that says how particles are born, how they move, whom they tell of what happens to them and how they are drawn. The
engine compiles the text when it is needed, for the processor into machine code and for the video card into compute
shaders. The same system plays

- the effects of mods and of the engine, written in this language;
- every effect and group of `particles.xr` and of loose `.pe` and `.pg` files, which the engine writes anew in this
  language when they are played ("Old particles");
- camp fires, blasts and the fog of levels, as gas on the cells of grids ("Fires");
- crowds: particles that stay, know the ground and the ways of the level, heed one another and are drawn as animated
  models ("Crowds").

The first half of this document is for those who write effects, the second for those who work on the engine.

Sources: `src/xrEffects` (the language: `Language`, `Compile`, `Program`; the machine code: `Run`; the playing:
`Play`; the video card's half: `Card`; the old particles, fires and fog: `Classic`), `src/xrCrowd` (the ground, the
ways, the places and the lanes of crowds; `Far*`: the life beyond the online radius), `src/xrEngine/EffectStage.cpp` (the
stage of the frame), `src/xrEngine/FarStage.cpp` (the figures and lights of that life),
`src/xrEngine/EffectSounds.cpp`, `src/xrEngine/EffectBody.cpp`, `src/xrEngine/env/EffectsWorld.cpp` (what the world
answers), `src/xrEngine/Profile/EffectsTool.cpp` (the window), `src/Layers/Vulkan/Render/EffectPainter.cpp`,
`EffectVolumes.cpp`, `SmokeShade.h`, `EffectMeshes.cpp`, `EffectLights.cpp`, `EffectCard.cpp`, `MeshPoses.cpp` (the drawing), shaders
`r3/da_effect_*`, `src/xrGame/script/effects_script.cpp` (Lua). The library: `gamedata/effects/library`. The checks
outside the engine: `GrizzlyTests effects`, `effects_library`, `effects_fluids`, `effects_fires`, `effects_card`,
`smoke_shade`, `crowds`, `crowd_world`, `far_life`; in the game: `tools/qa/stand/Invoke-Stand.ps1 -Scenario effects_api`.

## A first effect

The file `gamedata\effects\my_mod\fountain.effect`:

```effect
effect fountain {
    user.rate = 50
    emitter drops {
        emitter.update { life_cycle(loops = once, duration = 4) spawn_rate(per_second = user.rate) }
        particle.spawn { particle.lifetime = 1  particle.velocity = (0, 5, 0) }
        particle.update { gravity() }
        sprites { texture = "pfx\pfx_spark_01" }
    }
}
```

For four seconds it gives birth to fifty particles a second. Each lives a second, is thrown up at five metres a second
and falls. `sprites` draws them as pictures. `user.rate` is a number that whoever plays the effect may set. A script
plays it with

```lua
local fountain = effects.play("my_mod\\fountain", db.actor:position())
fountain:set("rate", 100)
```

and everything of the game that takes the name of a particle effect plays it as well: a section's `idle_particles`,
the effects of a level, `particles_object` of a script, a `[particles:]` thing of a module (`XMS_ARCHITECTURE.md`,
8.5).

To try it without a script: the debug menu, the window "Effects", its name in "Play ahead of the camera". After a
change of the file the command `effects_reread` (or "Read the files again" in the window) compiles it anew, and what
plays begins again as it is now. What is wrong with a text stands in the log with its line and column:

```
! [effects] my_mod/fountain.effect(5,27): error: ...
```

## Files and names

**How a name is found.** A name goes without an extension; capitals and the kind of the slashes do not matter. For
`my_mod\fountain` the engine looks for

1. the file `gamedata\effects\my_mod\fountain.effect`, and in it for the effect `fountain`; when none is called so,
   the first effect of the file is played;
2. the file `gamedata\effects\my_mod.effect`, and in it for the effect `fountain`: one file may hold a whole set;
3. the texts the engine has written itself: the fires (`da_fire\...`) and the fogs of the level (`level_fog\...`);
4. the old definitions of `particles.xr` and the loose files over it.

So an effect of a mod with the name of an old effect or group takes its place wherever that name is played. (The parts
of an old group are not played by their names: to change one, the group is written anew.) The files are ordinary files
of the game: an archive, a loose folder and a module (`XMS_ARCHITECTURE.md`) provide them by the usual precedence.

**When it is compiled.** The first time its name is asked for, on a free thread. `play` of a name that is not ready
waits for it; an effect that others play is prepared together with them. A text with an error is not played, and the
log says why once. After `effects_reread` an effect whose new text is broken goes on with its old one.

**Commands.**

| Command | Values | What it does |
|---|---|---|
| `effects_reread` | - | reads the files of the effects again |
| `effects_list` | the beginning of a name | writes the effects that play into the log, the dearest first: milliseconds, instances, how many are in sight and at rest, particles on the processor and on the video card. With the beginning of a name only those, and where each of their instances is |
| `r__effects_quality` | 0 to 3 (3) | the quality: `engine.quality`, the settings that are given by quality, the emitters that have a least one, the detail of volumes |
| `r__effects_budget` | 0 to 50 ms (4) | how long all effects together may take a frame before they are thinned out ("What it costs"); 0 is no limit |
| `r3_volumetric_smoke` | on, off (on) | the fog volumes of levels |
| `r__particle_dist` | metres (150) | how far effects are drawn; over the last 15 % they fade |

The presets of the graphics set the quality (0, 0, 1, 2, 3 from the lowest to the highest), the budget (1, 1.5, 2, 3,
4 ms) and the fog (on with the two highest).

**The window "Effects"** of the debug menu shows how much is played, how long playing it and writing it down for the
picture take, and how hard the budget presses. "Pace" slows all effects down, "Step" goes on by one frame, "Bounds"
draws the boxes of the instances, a name in "Play ahead of the camera" plays it three metres ahead. The table lists
the effects; for the one that is chosen it shows its instances, their emitters and the least, the mean and the
greatest value of every number their particles keep.

## The language

### Files, blocks and words

A file holds, in any order:

| At the top of a file | What it is |
|---|---|
| `use "library/fluids.effect"` | takes over the modules, functions, effects, channels and kinds of another file; the path begins in `gamedata\effects` |
| `effect name { ... }` | an effect; a name with other signs than letters, digits and `_` stands in quotes: `effect "qa/api" { ... }` |
| `module name { ... }` | a piece of a program with inputs ("Modules and functions") |
| `function name(...) { ... }` | a piece of a program that answers a value |
| `channel name { field = value ... }` | a kind of news every effect and the scripts can tell and hear ("Events and channels") |
| `kind name { most = 3 ... }` | settings that several effects share, and a common limit of how many of them play at once |

An effect holds settings (`distance = 50`), numbers for whoever plays it (`user.rate = 50`), blocks of the whole
effect and its emitters and grids:

```effect
effect every_block {
    distance = 80               // settings of the effect
    user.strength = 1.0         // may be set from outside while it plays, by scripts and by the effect that plays it
    system.spawn { system.power = random(0.5, 1) }      // once, when it begins
    system.update { system.power += engine.dt * user.strength }     // every tick
    emitter sparks {
        most = 500              // settings of the emitter
        emitter.spawn { emitter.warmth = 1 }            // once, when it begins
        emitter.update { spawn_rate(per_second = 40) }  // every tick, before its particles
        particle.spawn { particle.lifetime = random(1, 2) particle.velocity = random_in_cone((0, 1, 0), 40) * 3 }
        particle.update { gravity() drag(amount = 0.5) }
        stage apart (pairs = 0.2) { push_apart(radius = 0.1) }      // after the update, any number of them
        on death of sparks (count = (0, 2)) { particle.position = event.position particle.lifetime = 0.2 }
        sprites { size = particle.size * system.power * emitter.warmth }
        light { intensity = system.power }
    }
}
```

An effect has at most 64 `user.` numbers; each is a number, a vector, `true` or `false`, or a whole number written
`int(3)`. A block may stand several times (`particle.update { } ... particle.update { }`): its parts run one after the
other. `agent.spawn` and `agent.update` are the same blocks as `particle.spawn` and `particle.update`, for crowds.

Comments are `//` to the end of the line and `/* ... */`. A statement ends with a new line, with `;`, before `}` or
where the next name begins, so several fit into a line without any sign between them. Names are made of letters,
digits and `_`; a text stands in `"` on one line.

### Types and values

| Type | Written | |
|---|---|---|
| `float` | `1`, `0.5`, `.5`, `1e-3` | 32 bits. A number without a point is a float as well, and becomes an `int` where one is wanted and it is whole |
| `vec2`, `vec3`, `vec4` | `(1, 2)`, `(0, 1, 0)`, `(1, 1, 1, 0.5)` | vectors; the brackets take numbers and vectors, `(particle.color.rgb, 0.5)` |
| `color` | `(1, 0.5, 0.2, 1)` | a `vec4`; a `vec3` that is given for one gets the alpha 1 |
| `quat` | `(0, 0, 0, 1)` | a turn, a `vec4`; made by `turn_about`, `turn_to`, `random_orientation` |
| `int` | `int(3)` | 32 bits, for numbers of things, bits and draws |
| `bool` | `true`, `false` | |

A single number goes with every part of a vector: `(1, 2, 3) * 2`, `particle.size = 0.3`. Parts are taken and written
by letters, `xyzw` or `rgba`, up to four in any order: `v.xz`, `particle.color.a = 0.5`. Whole numbers stay whole
among themselves in `+`, `-`, `*` and `%`; `/` of two of them is a float. The names of the types convert: `int(2.7)`
is 2, `float(particle.id)`, `vec3(particle.color)` takes the first three parts, `vec4(v, 1)`, `bool(x)` is `x != 0`.

### Statements

| Statement | What it does |
|---|---|
| `let x = v` | a value of its own name up to the end of the braces |
| `particle.position += v` | writes a name: `=`, `+=`, `-=`, `*=`, `/=`, of the whole or of parts |
| `gravity(scale = 0.5)` | runs a module; its inputs are given by their names |
| `event(hit, position = p) when found.hit` | a call that is made only under a condition |
| `if c { } else if d { } else { }` | |
| `for i in 0..4 { }` | `i` is 0, 1, 2, 3; the bounds are plain numbers, 64 turns at most. A block takes 131,072 statements at most, those of its loops and of what it calls among them |
| `return v` | the answer of a function, not under a condition that differs from particle to particle |

The operators, the weakest first: `? :`, `||`, `&&`, `== !=`, `< > <= >=`, `+ -`, `* / %`, and before a value `-` and
`!`. `<` and its like compare single numbers, `==` of vectors holds when all parts are equal, `%` has the sign of the
divisor.

Eight particles go through a program at once (or 64 on the video card), so both sides of an `if` are worked out and
the condition chooses between the values. What costs is therefore everything that is written, not what is chosen; only
a question to the world, an event, `play` and the like are done for nobody whose condition does not hold. A name that
is written on one side or on both has to be of one type after them: a whole number and a float become a float, while
numbers of different widths, a truth beside a number, or a text that differs are errors. A name that `let` makes within
the braces ends with them, and one of the same name outside is as it was.

A **curve** is a value over a number:

```effect
effect curves {
    emitter one {
        emitter.update { spawn_rate(per_second = 20) }
        particle.spawn { particle.lifetime = 2 }
        particle.update {
            particle.color.a = curve cubic (particle.normalized_age) { 0: 0, 0.2: 1, 1: 0 }
            particle.size = curve linear (particle.normalized_age) { 0: (0.1, 0.1), 1: (0.5, 1) }
        }
        sprites { }
    }
}
```

`cubic` is smooth and never swings beyond its keys, it is what is meant when the word is left out and its keys are
plain numbers; `linear` and `step` take any values. Before the first and after the last key the value stays.

### Names

What a name begins with says whose it is and when it can be read:

| Begins with | Whose | Written in | Read in |
|---|---|---|---|
| `system.` | the instance of the effect | `system.*` | everywhere |
| `emitter.` | the emitter of the instance | `emitter.*` | in its own blocks; that of another emitter by its name: `sparks.warmth` |
| `particle.`, `agent.` | the particle | the blocks and stages of particles, handlers | there and in renderers |
| `cell.` | the cell of a grid | `cell.*`, the stages of the grid | there and in renderers; others ask with `sample` |
| `transient.` | the particle, for one tick | the blocks of particles | behind it in the same tick |
| `user.` | whoever plays the effect | outside | everywhere |
| `engine.` | the engine | - | everywhere |
| `spawn.` | the birth | - | `particle.spawn`, handlers |
| `event.` | what has been told | - | `on` |
| `signal.` | the call | - | `signal` |
| `other.` | the one that is met | - | stages with `pairs` or `link` |
| `stage.turn` | the turn of a stage that repeats, from 0 | - | the stage |

Beyond the names the engine knows, any other may be invented: `particle.left = 3` in `particle.spawn` makes a number
every particle keeps. A name has to get its value before it is read, and what a particle is to keep has to get it at
its birth. Only what somebody reads later is kept: a number that never changes costs nothing, nor does one nobody asks
for. The names written as `agent.x` are always kept, for scripts may ask for them.

`or_else(name, value)` reads a name that may have none yet; `is_written(name)` and `has_run(module)` tell, when the
text is compiled, whether something before has written the name or run the module.

**Of a particle** (the value in brackets is that of the birth): `position` (that of the emitter), `velocity` (0),
`age` (0), `lifetime` (1), `normalized_age` (the share of the life that is over, not to be written), `id` (its number,
not to be written), `mass` (1), `color` (1, 1, 1, 1), `size` (1, 1), `rotation` (0, radians) and `rotation_rate` (0),
for sprites; `scale` (1, 1, 1), `orientation`, `angular_velocity` (0, radians a second), `mesh` (0), for models;
`frame` (0), `material` (0), `facing` (0, 0, 1), `alignment` (0, 1, 0), `camera_offset` (0); `ribbon` (0),
`ribbon_order` (0), `ribbon_width` (1), `ribbon_twist` (0), `ribbon_facing` (0); `light_radius` (1), `light_falloff`
(1), `decal_size` (1, 1, 1); `resting` (false). Of crowds: `goal`, `way_left` (-1), `node`, `push`, `radius` (0.3),
`motion`, `phase`, `lane`, `lane_at`, `place`, `waits`, `is_there`. `particle.initial.x` is what `x` was at the birth,
`particle.previous.x` what it was a tick ago. `particle.alive` tells whether `kill()` has been said in this tick.

**For the solver**, within a tick: `transient.force`, `transient.steady_force` (forces that do not depend on where the
particle is or how fast: they are solved without an error at any step), `transient.drag`, `transient.most_speed` (0
for none), `transient.torque`, `transient.rotational_drag`, and `transient.wish`, the velocity an agent wants. They
have to be written before `solve`.

**Of an emitter**: `age`, `loop_age` (of the loop it is in), `loops`, `state` (1 ends it), `spawn_scale` (1; the
modules of births multiply by it, scalability works through it), `count` (its living particles); `emitter.position`,
`rotation`, `scale` and `velocity` are those of the effect in the space of the particles, and `emitter.space == local`
asks for that space. A grid has `emitter.cells`, `emitter.cell_size` and `emitter.extent`. `system.age`,
`system.loop_age` and `system.state` are the same of the whole effect.

**Of the engine**: `dt` (the seconds of this tick), `time`, `tick`, `position`, `previous_position`, `velocity`,
`rotation`, `scale` (of the effect in the world), `seed` (a whole number of the instance), `quality` (0 to 3),
`camera_position`, `camera_forward`, `camera_up`, `camera_right`, `camera_distance`, `unseen_time` (seconds since it
was last in sight), `wind` (at the camera), `open_wind`, `gusts`, `exposure` (the share of the wind that reaches the
effect), `stopping` (it has been told to stop), `middle` and `radius` (of the ball round all its particles), `between`
(how far the picture is between the last two ticks).

**Of a birth**: `spawn.id` (the number of the particle), `spawn.index` (among those born in the same tick),
`spawn.count`, `spawn.group` (what the spawner has said), `spawn.fraction` (where in the tick it is born, 0 to 1),
`spawn.dt` (what is left of the tick).

### Built-in functions

The names of the types convert. Part by part for vectors: `abs floor ceil round frac sign saturate sqrt pow`,
`sin cos tan asin acos atan atan2 radians degrees`, `exp exp2 log log2`, `min max clamp lerp`, `step(edge, x)`,
`smoothstep(from, to, x)`. Of whole vectors: `dot length distance normalize cross`.

| Function | What it answers |
|---|---|
| `random()`, `random(most)`, `random(least, most)` | another draw each time; the parts of vectors are drawn one by one |
| `random_int(least, most)` | a whole number, both ends included |
| `fixed_random(channel)`, `fixed_random(channel, least, most)` | the same for a particle all its life; `channel` is any whole number, another one another draw |
| `hash(a)` to `hash(a, b, c, d)` | a whole number made out of one to four |
| `unit(i)`, `bits(i, first, count)` | a whole number, or some of its bits, as 0 to 1 |
| `bit_and`, `bit_or`, `bit_xor` | of whole numbers |
| `kill()` | the particle is no more after this tick |
| `spawn(count, first, every, group)` | only in `emitter.update`: gives birth to `count` (an `int`), the first after `first` seconds of the tick, the next ones every `every` seconds; `group` is told to them. The modules `spawn_rate` and `spawn_burst` are written with it |
| `picture("spot.tga", at)` | the colour of a picture, `at` 0 to 1 over it, a `vec4` |
| `field("swirl.fga", at)` | the vector of a field of vectors at a place in its own measure, 0 outside of it |
| `surface("model.ogf", pick)` | `.position` and `.normal` of one of 4096 points strewn evenly over a model, `pick` 0 to 1 |

Pictures (`.tga` of 8, 24 or 32 bits, up to some 131 000 points) and fields (`.fga`, 2 to 256 points a side) lie in
`gamedata\effects`, models in `gamedata\meshes`. They are read when the text is compiled.

### What asks the world

| Function | What it answers | Card |
|---|---|---|
| `ray(from, to)`, `ray(from, to, objects)` | what a line of the world's space hits: `.hit`, `.share` (of the way), `.position`, `.normal`, `.material` (the number of the game's material, 0 for an object); with `objects` what moves as well | in the depth of the last frame |
| `wind_at(position)` | the wind of the weather with its gusts, as much of it as reaches the effect, `vec3` | yes |
| `stir_at(position)` | what blasts, anomalies and rotors make of the air, `vec3` | yes |
| `is_stirred(position, radius)` | whether there is any of that | yes |
| `rain_at(position)` | the rain or the snow of that place, 0 to 1, as much of it as the roofs let through | no |
| `on_body(pick)` | a point of the skin of what the effect is played on: `.position`, `.normal`, `.velocity`; `pick` 0 to 1 chooses it. Only in the blocks of particles | yes |

An effect that asks `on_body` is played on the body of the object it is given to (`effects.play_on`, or the engine's
own effects of objects); alone in the world the points lie at its own place. The questions for crowds stand in
"Crowds".

### Modules and functions

```effect
// Rises the faster the hotter it is.
module draught {
    stages particle.update
    input float share = 1
    input float hottest = 2
    input symbol falls = never | cold
    code {
        let heat = saturate(particle.heat / hottest)
        transient.steady_force += way_from_world((0, falls == cold ? heat * 9 - 2 : heat * 9, 0)) * share
    }
}
function cooled(float heat, float rate = 0.5) { return heat * exp(-rate * engine.dt) }

effect embers {
    emitter one {
        emitter.update { spawn_rate(per_second = 30) }
        particle.spawn { particle.lifetime = 3 particle.heat = 2 }
        particle.update { draught(share = 0.8, falls = cold) particle.heat = cooled(particle.heat) }
        sprites { color = (glow_color(800 + particle.heat * 900), 1) }
    }
}
```

A module says in `stages` which blocks it may stand in: `system.spawn`, `system.update`, `emitter.spawn`,
`emitter.update`, `particle.spawn`, `particle.update`, `cell.spawn`, `cell.update` (the stages of a grid), `stage` (a
stage of particles); with none it may stand anywhere, as the modules of renderers do. Its inputs are of the types
above, `text` (a file, a name) or `symbol`: one of several words, the first of which is meant when none is given. An
input without a value has to be given; the value of one may use those before it and any name of the place it stands
in: `input float radius = particle.size.x * 0.5`. Inside of `code` an input is read by its name.

A function takes its values in their order or by their names, answers one value and may be called in every place. The
input type `text` lets it take the name of a cell's number:
`function around(text of) { return (beside(of, 1, 0) + beside(of, -1, 0)) / 2 }`.

A module or function of a file replaces that of the library with the same name for the effects of that file. The
library itself goes on with its own.

### `x like y`

```effect
effect flames {
    emitter flame {
        most = 300
        emitter.update { spawn_rate(per_second = 60) }
        particle.spawn { particle.lifetime = random(0.4, 0.8) place_in_disc(radius = 0.2) }
        particle.update { gravity(scale = -0.3) scale_size(by = 1 - particle.normalized_age) }
        sprites { texture = "pfx\pfx_spark_01" }
    }
    emitter small like flame {
        most = 50
        particle.spawn { particle.size = 0.3 }
    }
}
```

An emitter or a grid that is `like` another takes all of it first and then what it says itself: a setting, a renderer
of the same kind and name, a `stage` of the same name and a `signal` of the same name take the place of the model's;
the stage stays where it was in the order. The blocks `emitter.*` and `particle.*` and the handlers are added after
those of the model.

The model is looked for in the same effect, then in the other effects of the file, then in the files that are used,
the last one first; outside of the effect itself only what is written without a `like` of its own is found by its name
in the own file. `grid gas like library/fluids.effect/gas` looks in that file alone. The library's grids
are meant to be taken this way ("Grids and fluids").

### Events and channels

```effect
channel noise { position = (0, 0, 0) loudness = 1 }
effect rain {
    emitter drops {
        emitter.update { life_cycle(loops = once, duration = 1) spawn_burst(count = 10) }
        particle.spawn { particle.lifetime = 5 particle.position = (particle.id, 2, 0) particle.velocity = (0, -4, 0) }
        particle.update {
            let next = particle.position + particle.velocity * engine.dt
            let found = ray(particle.position, next)
            if found.hit {
                event(hit, position = found.position)
                event(noise, position = found.position, loudness = 3)
                kill()
            }
        }
        sprites { }
    }
    emitter splashes {
        on hit of drops (count = 4) { particle.position = event.position particle.lifetime = 0.5 }
        sprites { }
    }
}
effect ear {
    emitter heard {
        on noise of world { particle.position = event.position particle.size = event.loudness particle.lifetime = 10 }
        sprites { }
    }
}
```

**An event** is told by a particle and heard by the emitters of the same instance, in the same tick:
`event(name, field = value, ...)`. Its name and its fields are the author's; everywhere it is told it has to have the
same ones. An event nobody listens to costs nothing. Every emitter of particles tells two by itself: `birth` and
`death`, whose fields are the numbers of the particle (`event.position`, `event.velocity`, any `event.x` it keeps);
`collide` tells `collision`.

**A handler** `on hit of drops (count = 4, chance = 0.5) { ... }` gives birth to particles of its own emitter, `count`
for each event, a number or a range `(least, most)`, with a chance. `particle.spawn` of the emitter runs for them
first, then the handler. Without `of` it hears its own emitter. The cells of grids tell nothing.

**A channel** is an event for everybody. It is declared at the top of a file with its fields and their values, told
with the same `event`, where fields that are not given have the values of the channel, and heard with
`on noise of world`: by every effect that plays and uses a channel of this name, one frame later, and by scripts
(`effects.tell`, `effects.listen`). An effect that hears a channel takes every frame, in sight or not, whatever its
`tick` and `lod` say, so that it misses nothing.

### Signals

`signal frightened { agent.fear = signal.power agent.goal = agent.position * 2 - signal.place }` in an emitter says
what one of its particles does when the game calls it: `signal.place`, `signal.power`. A script calls one or all
within a radius (`call_one`, `call`). A particle that is called twice in a tick runs the block once, with the last
place and power. An emitter has 32 of them at most, on the processor only.

### Stages

A `stage` is a pass over all particles of an emitter after `particle.update`, or over all cells of a grid. Stages run
in the order they are written.

| In the brackets | Default | |
|---|---|---|
| `repeat` | 1 | how many times in a row, 0 to 64; `stage.turn` counts |
| `pairs` | - | the body runs for every other particle nearer than so many metres; 0 for all of them |
| `link` | - | the body runs for the particle whose `id` a number of this one says: `link = before`, or several, `link = (left, right, up, down)` |
| `of` | the own emitter | whose particles `pairs` and `link` mean |
| `levels` | all | of a crowd: only for those of the nearest so many levels |
| `before`, `after` | - | the name of a stage of the model it is put before or behind |
| `in_place` | false | of a grid: the cells see what the others have just become, not what they were before the pass |
| `once` | false | of a grid: only in the first tick, for what stays as it is |

```effect
effect thread {
    emitter beads {
        ages = false
        emitter.update { spawn_burst(count = 20) }
        particle.spawn {
            particle.position += (float(spawn.index) * 0.1, 0, 0)
            particle.before = spawn.id - 1
            particle.after = spawn.id + 1
        }
        particle.update { gravity() drag(amount = 0.2) }
        stage hold (link = (before, after), repeat = 8) { tie(length = 0.1, held = particle.id == 0) }
        ribbon { width = 0.02 }
    }
}
```

In a stage with `pairs` or `link` the other one is `other.position`, `other.x`; what is written with `+=` adds up over
all it meets. Everybody sees the others as they were before the pass, so a push is given half by each side, and no
order of the particles matters. A stage of this kind cannot say `kill()`; the next stage may. Both emitters have to
run at the same place and lie in the same space. A link whose particle is not there is not met.

### Effects, sounds

```effect
effect trail {
    emitter puffs {
        emitter.update { spawn_rate(per_second = 40) }
        particle.spawn { particle.lifetime = 0.5 particle.size = 0.2 }
        sprites { }
    }
}
effect rocket {
    emitter body {
        emitter.update { life_cycle(loops = once, duration = 0.5) spawn_burst(count = 1) }
        particle.spawn {
            particle.lifetime = 100
            particle.velocity = (0, 10, 0)
            particle.trail = play("trail", position = particle.position, repeats = true)
            particle.hiss = sound("explosions\hiss", volume = 0.5, repeats = true)
        }
        particle.update {
            solve()
            carry(particle.trail, position = particle.position)
            carry(particle.hiss, position = particle.position, pitch = 1 + particle.age * 0.2)
            if particle.age > 1.5 {
                end(particle.trail)
                end(particle.hiss)
                play("explosions\flash", position = particle.position, user.size = 3)
                kill()
            }
        }
        sprites { }
    }
}
```

- `play("name", position, rotation, velocity, scale, repeats, user.x = ...)` plays an effect, of the same file by its
  name alone, any other by its whole one. Without a position it is at the particle's. Up to four of its `user.`
  numbers can be given, single floats. It answers a ticket, an `int`.
- `sound("name", position, volume, pitch, repeats)` plays a sound of the game; of several takes with numbered names
  one is drawn. The game's creatures do not hear it.
- `carry(ticket, position, rotation, velocity, scale)`, or `volume` and `pitch` of a sound, moves it on; `end(ticket)`
  stops it. What `repeats` has to have its ticket kept in a number of the particle, or nobody could end it; it stops
  with the effect that plays it at the latest.

### On the processor and on the video card

`target = card` of an emitter or a grid gives all of its work to the video card, births, movement, events, stages,
sorting and drawing. The language is the same, and the results are the same but for the last digits. It is for
thousands of particles and for grids; a few hundred are as well off on the processor, where an emitter out of sight
costs less.

| | Processor | Video card |
|---|---|---|
| `play`, `sound`, `carry`, `end` | yes | no |
| Channels | told and heard | heard |
| Levels, signals, numbers for scripts, saves | yes | no; `save` leaves its particles out |
| `ray`, `on_body`, `wind_at`, `stir_at` | the level itself, the body itself | the depth of the last frame, some 1000 points of the skin, the field of the gusts |
| The questions of crowds | yes | no |
| Renderers | all | `sprites`, `ribbon`, `mesh` without `motions`, `volume`, `sheet` |
| Out of sight | goes on with fewer ticks | goes on |

Emitters of different targets cannot hear or meet one another nor ask one another's cells.

## Settings

A setting is a plain value: numbers, words, `true` and `false`, texts. A name that is not known is an error, but for
those of renderers.

### Of an effect

Every number of these may be given by quality, in brackets from the lowest up: `most = (4, 8, 16, 32)`; with fewer
values the last one stands for the higher ones.

| Setting | Default | |
|---|---|---|
| `most` | 0 | how many instances may play at once; 0 is no limit |
| `yields` | the farthest | who goes when there is one too many: with `oldest` the one that has played longest. A new one that is farther than all of them is not played. Effects with `culled = sleep` are not counted |
| `distance` | 0 | metres from the camera beyond which it is not played; 0 is no limit |
| `fade` | 0.75 of `distance` | from here to `distance` it gives birth to fewer and fewer |
| `culled` | `stop` | what happens to one that gets beyond `distance`: `stop` (no more births, it dies out), `remove` (at once), `sleep` (it stands still and goes on when the camera comes back) |
| `hidden` | goes on | what happens to one out of sight for `unseen` seconds: `sleep`, `stop`, `remove`; `play` goes on as well |
| `unseen` | 1 | seconds |
| `lod` | 1 | 0: it takes every frame, however small it is in the picture and whether it is in sight |
| `tick` | 0 | seconds of an even step, at most four of them a frame; what is drawn goes smoothly between two of them. 0 follows the frame, in steps of 0.1 s at most |
| `warm` | 0 | seconds it has been going on already when it begins, or `warm = user.lived` |
| `warm_tick` | 1/15 | the steps for that, at most 256 of them |
| `budget` | 1 | its weight when effects are thinned out ("What it costs"): 0 never is, 2 is twice as much |
| `margin` | 0 | metres its box is larger than its particles |
| `seed` | 0 | a number other than 0 makes every instance the same |
| `kind` | - | the name of a `kind` whose settings stand for those it does not give itself, and whose `most` counts all effects of the kind together |

An effect that hears a channel or has an emitter with levels takes every frame: its `lod` is 0 and its `tick` is 0.

### Of an emitter

| Setting | Default | |
|---|---|---|
| `target` | `processor` | or `card` |
| `space` | `world` | `world`: the particles stay behind when the effect moves; `local`: they move, turn and grow with it, and their numbers are in its own measure |
| `most` | 1000 | living particles of one instance, up to ten million; who does not fit is not born |
| `ages` | true | the age runs and ends the life at `lifetime`. Without it a particle lives until `kill()` |
| `motion` | `solved` | `solve` runs behind the modules of `particle.update`; `none`: the text moves the particles itself |
| `interpolate` | true | who is born within a tick lives the rest of the tick at once, so that births do not come in layers |
| `quality` | 0 | the least quality at which the emitter is there |
| `bounds` | measured | metres round the effect it never leaves: spares measuring the box |
| `levels` | - | of a crowd: up to three distances from the camera that part four levels, `(15, 40, 100)` |
| `ticks` | (1, 2, 4, 8) | every how many frames each level takes a turn, 60 at most |
| `most_near` | no limit | how many may be in each level; who does not fit goes to the next one |

### Of a grid

| Setting | Default | |
|---|---|---|
| `cells` | has to be given | three numbers, or two for a flat grid over x and z. Rounded up to whole bricks of 4 x 4 x 4 or 8 x 8 cells; up to 1024 a side and 2 097 152 together |
| `extent` | has to be given | the size of the box, metres, as many numbers |
| `at` | (0, 0, 0) | the middle of the box from the effect, along the axes of its space |
| `target`, `space`, `quality` | as above | in `world` the box goes with the effect, with what is in it, but is not turned nor scaled |
| `edge` | `clamp` | what lies beyond the box: the outermost cell (`clamp`), the other side (`wrap`), 0 (`nothing`) |
| `precision` | 4096 | steps of 1 in which `pour` adds; the sum has to stay below 2^31 of them |
| `halves` | - | `"smoke, heat"`: numbers that are kept in 16 bits on the video card, half the memory and faster to read |
| `lasts` | 0 | seconds the effect goes on when it has been told to stop and no particles are left |

## What is drawn

A renderer stands in an emitter or a grid, any number of them, with a name of its own when there are two of a kind
(`sprites halo { }`). What its module takes as an input may be any value worked out for every particle
(`size = particle.size * 2`); everything else is a setting. The modules are `show_sprites`, `show_ribbon`,
`show_mesh`, `show_light`, `show_decal`, `show_volume` and `show_sheet` ("The library" lists their inputs);
`by = my_module` puts one of the author's in the place, which writes `record.position`, `record.color` and so on
itself.

| Setting | Default | For |
|---|---|---|
| `texture`, `shader` | none; `particles\blend`, for decals `effects\wallmark` | sprites, ribbons, decals, sheets. Without a texture nothing is drawn, and the log says so |
| `sort` | `depth` | sprites, meshes: `none` draws in any order and is cheaper; what adds light needs no order |
| `cull` | `none` | sprites, ribbons: `front`, `back` |
| `soft` | that of the shader, some 0.77 | metres before a surface over which a particle vanishes into it; 0 is a hard edge |
| `frames` | one picture | `(columns, count)` of a sheet of pictures, with `(columns, count, width, height)` the size of one, shares of the sheet; `frame` chooses |
| `blended` | false | blends from one picture of the sheet into the next |
| `near`, `far` | 0, none | metres from the camera between which the renderer draws the instance |
| `unseen` | false | drawn for what stands behind the camera as well |
| `reach` | 1 | a factor of the size of the particles for the box of the effect; for grids metres (0) beyond the box |

**Sprites** face the camera; `facing = own` lies as `particle.orientation` says, `align = velocity` stands along the
way it flies and `stretch = 0.05` makes it longer by that share of its speed. The lit blend modes take the light of
the scene (`LIT_PARTICLES.md`).

**Ribbons**: the particles of one `ribbon` number are joined in the order of `ribbon_order`, or of their birth.
`shape = plane` turns its face to the camera or to `facing`, `tube` is round, `cross` puts `turns` planes across each other.
`steps` puts so many pieces between two particles, 0 as many as the bend asks for, 16 at most. `mapped = whole` lays
the picture `tiles` times over the whole, `mapped = metre` so many times over a metre, `mapped = given` takes the
input `along`. Along a ribbon the picture repeats, whatever the shader says of its edges; across it the shader decides.

**Meshes**: `models = "a, b, c"` names up to 16 models without a skeleton or with one, `mesh` chooses.
`motions = "run_0, idle_0"` names motions of their skeletons, `motion` chooses one and `phase` is the time in it, in
seconds; on the video card models stand still. All who are in the same motion at the same sixtieth of a second share
one set of skinned vertices, so a crowd costs what its different poses cost. Models cast shadows and are lit by the sky
at the middle of the instance. `largest` (1) is the greatest `scale` that occurs, for the box on the video card.

Every part of a model has a chain of up to eight levels of detail, each of half the triangles of the one before it
(CLUSTERS.md, "Automatic levels of detail"), made the first time an effect names the model and kept with the cooked data.
The particles of the processor are drawn in groups of one pose and of one step of size on the screen, with the coarsest
level whose deviation is not seen at that size; the smaller they are, the fewer poses of a second they show. Those past
the main view are drawn into the shadow maps alone, and a shadow takes a coarser level than its caster. Only those who
are great on the screen have the shader of near things with its tessellation. Particles of the video card, whose sizes
the processor does not know, are drawn whole.

**Lights** are lamps of the scene: at most 512 are kept, of many near ones those of alike reach are joined, and the
weakest for the eye fade out first. `volumetric` gives the light a glow in the air. **Decals** are boxes that lay
their picture on what they hold, along their z.

**Volumes** are the boxes of grids: smoke, fire, fog, liquids. A ray for each pixel (for each four pixels when the
volume is large in the picture) goes through the cells; the light of the sun is worked out through the volume itself,
the sky and the lamps light it as well.

What has `density` and is no liquid takes the sun from the world behind it: the ground, plants, particles, other volumes
and the air. Only `density` counts, not `glow`: a fire shades the ground by its soot. A volume casts while it is in
sight and great enough in the picture; from `r__effects_quality` 1 on, the greatest first:

| `r__effects_quality` | 0 | 1 | 2 | 3 |
|---|---|---|---|---|
| volumes that cast | 0 | 4 | 8 | 16 |
| from this part of the picture's height on, whole at twice as much | - | 0.06 | 0.04 | 0.025 |
| texels of a side of the shadow's map, at most 0.5 m each | - | 256 | 384 | 512 |

A volume out of sight casts as well, so long as its shadow may fall into the picture within 100 m of it.

| Setting | Default | |
|---|---|---|
| `edges` | 3 | cells over which the sides of the box are softened and its corners rounded |
| `detail`, `detail_size`, `detail_rise` | 0, 0.3, 1 | a fine noise folds what is seen by so many cells; its size in metres, and how fast it rises, metres a second. It carries nothing through a wall: where a module of the author's writes `record.solid`, 1 is a wall and 0, the default, open air |
| `lobe` | 0.5 | how much the sun shines through towards the eye, -0.95 to 0.95 |
| `brightest` | 0 | the glow is scaled down to no more than this by its strongest channel; 0 is no limit |
| `crisp` | 1 | 1 to 8: the power the glow is kept under, for flames with sharp edges |
| `warms` | 0 | the share of its glow that a surface right behind it takes |
| `surface` | 0 | the `density` at which a liquid has its surface; 0 is no liquid |
| `absorb`, `milky` | 0, 1 | of a liquid: what is lost in a metre, one number or one a colour, and how cloudy it is |

**Sheets** lay a surface through the middles of the cells of a flat grid, with any shader a level has: water, a flag.

## What it costs

Measured with the development build on the machine these documents are measured on (a notebook with an RTX 3070), as
the tests print it:

| What | Time |
|---|---|
| a thousand effects with 60 441 particles together, on the processor (`effects.many_play_at_once`) | 0.19 ms a frame |
| gas of 64 x 64 x 64 cells with its coarse grid (`effects_card.the_speed_of_gas`) | 21 ms a tick on the processor, 0.48 ms on the video card |
| a crowd of 100 000 at four levels that wanders and gives way (`crowds.speed`) | 1.1 ms a frame |
| 5000 of a crowd on their ways over 948 771 nodes (`crowd_world.speed`) | 2.9 ms a frame while the ways grow, 0.29 ms after |
| a herd of 33 000 animated beasts of seventeen models that heed one another, seen from above, release build, 2560 x 1440, preset Extreme with ray tracing and DLAA | 24 ms the whole frame |
| 13 000 of them running past an eye that stands among them, the same settings | 24 ms the whole frame |

What makes an effect cheap:

- **Its own limits**: `distance`, `most`, `unseen` with `hidden = sleep`, and an end (`life_cycle(loops = once)`).
- **What is small or out of sight takes fewer ticks** by itself: every second frame under 4 % of the picture's height,
  every fourth under 1 %, every eighth out of sight, never less than ten a second. The solver of the library is exact
  for steady forces and drag, so it goes the same way at any step.
- **An even `tick`** for what is dear and slow: at `tick = 0.0333` a grid takes thirty steps a second at any frame
  rate, and the picture goes smoothly between them.
- **Quality**: `most = (100, 300, 1000, 1000)`, an emitter with `quality = 2` for what is not missed, `engine.quality`
  in an expression.
- **The budget**: when all effects together take longer than `r__effects_budget`, a pressure from 0 to 1 rises by and
  by; at 1 an effect of weight 1 gives birth to half and is culled at half of its `distance`. When there is time again
  it goes.
- **What need not be sorted**: `sort = none` for what adds light.

`warm` is paid at once, in the frame the effect begins: 256 steps at the most.

## Grids and fluids

A grid is a box of cells that keep numbers as particles do. `cell.spawn` gives them their first values, its stages run
over all cells every tick. A stage reads the others as they were before it (with `in_place = true` as they have just
become):

| | |
|---|---|
| `cell.index`, `cell.position` | the number of the cell along each axis, a `vec3`, and its middle, a place in the grid's space |
| `beside(number, x, y, z)` | the number of the cell so many steps away; what is left out is 0. `edge = clamp`, `wrap` or `nothing` for this question alone |
| `cell_at(grid.number, x, y, z)` | that of the cell with this index |
| `sample(grid.number, place)` | what lies between the cells at a place of the space the asker is in. `held = value` keeps the answer between the least and the greatest of the cells around |
| `pour(grid.number, amount, place)` | adds to the cells round a place; for particles as well, on the processor and the card alike |
| `cell.poured.number` | what has been poured since; reading it in a stage empties it, for the last stage that does |

Without the name of a grid `beside`, `cell_at` and `sample` mean the grid the stage is in. What is poured must be a
number of the cells, not an `int`; it is added up in steps of 1 / `precision`.

```effect
module even_out {
    stages cell.update
    input float share = 0.5
    code {
        let around = beside(warmth, 1) + beside(warmth, -1) + beside(warmth, 0, 0, 1) + beside(warmth, 0, 0, -1)
        cell.warmth = lerp(cell.warmth, around / 4, share)
    }
}
effect warm_floor {
    grid floor {
        cells = (32, 32)
        extent = (8, 8)
        cell.spawn { cell.warmth = 0 }
        stage take { cell.warmth += cell.poured.warmth }
        stage spread (repeat = 4) { even_out(share = 0.8) }
        stage cool { cell.warmth *= exp(-0.5 * engine.dt) }
        sprites { size = (0.25, 0.25) color = (1, 0.4, 0.1, saturate(cell.warmth)) }
    }
    emitter coals {
        emitter.update { spawn_rate(per_second = 3) }
        particle.spawn { particle.lifetime = 1 place_in_box(size = (6, 0, 6)) }
        particle.update { pour(floor.warmth, engine.dt, particle.position) }
    }
}
```

A `cell.update` block in a grid is a stage without a name. A grid may have renderers of particles, one for each cell,
or a `volume` over its box, a flat one a `sheet`. An effect of grids alone does not end by itself: it is stopped, or
`system.state = 1` ends it.

### The fluids of the library

`use "library/fluids.effect"` brings grids and emitters to be taken with `like`. The numbers in the brackets are their
defaults and stand in `emitter.spawn`, where another block changes them.

```effect
use "library/fluids.effect"
effect smoke {
    tick = 0.0333
    grid gas_far like gas_far { target = card cells = (12, 24, 12) extent = (2, 4, 2) }
    grid gas like gas {
        target = card
        cells = (24, 48, 24)
        extent = (2, 4, 2)
        emitter.spawn { emitter.rise = 3 }
        cell.spawn { solid_ball(center = (0.2, 0, 0), radius = 0.3) }
        stage feed { gas_ball(center = (0, -1.5, 0), radius = 0.3, smoke = 1, heat = 0.5) gas_wind(share = 0.5) }
        volume { density = cell.smoke * 4 color = (0.6, 0.6, 0.6, 1) detail = 1 }
    }
}
```

- **Gas** (`gas` and `gas_far`): smoke, heat, fuel and speed. It is solved on two grids: the fine one settles its
  pressure with the cells near by, the coarse one over the whole box, so both have to be there, under these names,
  over the same box, the coarse one with half the cells along each axis. What is born stands in the empty stage
  `feed`, which is to be replaced. Tunables: `open_low` and `open_high` (1, 1, 1: which sides of the box are open, 0
  shuts one), `rise` (2: how the heat lifts it), `weigh` (0: how smoke pulls it down), `swirl` (0.3: the eddies the
  cells smear are given back), `smoke_fades` (0.3 a second), `smoke_goes` (0), `heat_fades` (1), `heat_goes` (0),
  `burns` (2: fuel a second), `kindles` (0.1: the heat it takes), `burning_heat` (1), `burning_smoke` (0.2),
  `burning_swells` (1). Solid things are written into `cell.solid` in `cell.spawn`: `solid_ball`, `solid_box`,
  `solid_world`. Particles go with it by `carried_by_gas` and feed it by `pour_gas`.
- **Fog** (`fog` and `fog_far`, named `gas` and `gas_far` in the effect): gas in a closed box on the video card that
  goes with its effect, drawn by `show_fog`. `fog_pours` fills it.
- **A liquid** (`liquid`, `drops`): particles that make a liquid of a constant volume by way of the cells. `drops` has
  `lively` (0.95: 0 is thick, 1 splashes most), `liquid` has `dense` (8 drops in a full cell). The box is shut but for
  its lid. Both names have to stay.
- **Shallow water** (`water`): a height of water over a bottom, for puddles, floods, a stream; not a drop is lost.
  `cell.bottom` and `cell.depth` are given in `cell.spawn`; what comes and goes stands in the empty stage `feed` or is
  poured into `depth`. `pull` (9.81), `rubs` (0.02), `calms` (0.05); `cell.flow` and `cell.foam` are for the picture.
- **Ripples** (`ripples`): a skin that swings; what is poured into `height` goes round in rings. `pace` (0.8 metres a
  second), `calms` (1.5).
- **Grains** (`grains`): balls that lie on one another and rub, up to 4096: sand, gravel, shells. The stages `touch`,
  `land` and `rest` may be written again with other inputs; `pairs` of `touch` is the size of the largest.

## Fires

`use "library/fires.effect"` builds camp fires and blasts on the gas.

```effect
use "library/fires.effect"
effect hearth {
    tick = 0.0333
    system.spawn { fire_begins() }
    system.update { fire_goes() }
    grid gas_far like fire_far { cells = (28, 42, 28) extent = (2.24, 3.36, 2.24) at = (0, 1.2, 0) }
    grid gas like fire { cells = (56, 84, 56) extent = (2.24, 3.36, 2.24) at = (0, 1.2, 0) }
    grid plume like fire_plume { cells = (48, 32, 48) extent = (14, 9, 14) at = (0, 4, 0) }
    emitter holds like fire_holds { }
}
```

**A fire.** The cells the level goes through are solid (`solid_world`). Its bed is found once: the cells right over a
solid one, within `emitter.radius` of the middle and `emitter.deep` of the height `emitter.base` over the effect, so
the flame stands on whatever is there, logs or ground, and one that hangs in the air burns from a disc. It keeps clear
of walls: nothing burns on the rim of a barrel, behind it or within `clear` metres of its sides, so the flame stands in
the middle and rises out of it instead of licking over the iron. A wall is what is solid 0.14 m higher than a floor looks
in cells of that size (0.24 m in the near fire's) and is met after some air on the way from the middle: a heap of wood in
the middle is fuel, not a wall. The bed gives
off fuel in spots that come and go; fuel that is hot enough burns to heat and smoke, the heat lifts it, the wind bends
it the more the higher it is over the bed, and cooling ends the flame. What leaves the box of the flame goes on in
`plume`, large cells in a box of its own. Hot soot glows, soot that has cooled absorbs and scatters the light.

`fire_begins` and `fire_goes` lead it: `system.alight` rises within `lights_up` (1.2 s). When the effect is told to
stop the flame dies within `goes_out` (0.7 s), the bed steams and smokes for `smokes_on` (14 s) and the effect ends;
`holds` keeps it until then. A fire that begins with `lived` seconds behind it and with `warm` as many is burning when
it is first seen; `hides` lets it burn unseen for some seconds. `nearest` and `farthest` tell how far from the camera
this one is the one that is shown: told to stop anywhere else it only fades.

**A blast** is `system.spawn { blast_begins() }`, `system.update { blast_goes() }`, `grid gas_far like fire_far`,
`grid gas like blast` and `emitter holds like fire_holds`: a ball of burning fuel thrown apart for `throws` seconds
(0.2), torn by eddies into lobes; what is hot swells for `swells_for` and sinks a little as the air comes back; along
the ground it runs out in a ring with the dust of it. After `lasts` seconds (2.6) it is over, thinning out over the
last `fades` (0.9).

### The configuration of the game's fires

`dead_air_x64_fire.ltx` says which effects of `particles.xr` burn as gas. The engine writes an effect for each preset
it names; the effect of `particles.xr` keeps its name, its group and whoever plays it.

| Section | |
|---|---|
| `[shader_fire]`, `[shader_volume]` | the name of a sprite effect = a preset, or `off`: it draws nothing |
| `[shader_blast]` | the same for blasts |
| `[shader_blast_group]` | the name of a group = a preset: the group gets a blast in addition |
| `[shader_blast_mute]` | the sprite effects that are silent within those groups, and only there |
| `[shader_blast_<name>]` | the preset of a blast; where it is, the preset is one |
| `[hot_air]` | the name of a sprite effect = how strongly it bends the picture behind it, 0 to 1; 1 where it is not named |
| `[shader_volume_<name>]`, `[shader_fire_<name>]` | the preset of a fire: the first of them where the file has it. The shipped ones inherit the second |

A fire exists twice, as `da_fire\<name>` with fine cells and `da_fire\<name>\far` with half as many along each axis.
Within 45 m, at the highest quality (30 and 15 m at the lower ones, none at the lowest), the fine one burns, beyond it
the coarse one; the one that takes over burns unseen for some seconds before the other fades. A fire takes 30 steps a
second, sleeps when it has been out of sight for 9 seconds and is not played beyond 150 m. A blast chooses once, at 60
m, takes 60 steps (the coarse one 30) and is played up to 400 m. Any number of fires burn at once.

The keys of a fire, with the value that stands for one that is missing:

| Key | | What it changes in the effect |
|---|---|---|
| `fluid_cell` | 0.035 | the size of the box: 64 x 96 x 64 of them, in 56 x 84 x 56 cells; 0.015 to 0.12 |
| `fluid_base` | 0.12 | `base`, the height of the bed over the effect; the box begins 0.6 m under it |
| `fluid_radius` | 0 | `radius`; 0 takes `radius` x 1.15 |
| `fluid_bed` | 0.35 | `deep` |
| `fluid_fuel`, `fluid_couple`, `fluid_inject` | 0.8, 4, 0.35 | `fuel_there`; `catches`, twice as much; `blows`, 2.5 times as much |
| `fluid_burn`, `fluid_ignition` | 6, 0.08 | `burns` x 1.5; `kindles` |
| `fluid_t_per_burn`, `fluid_smoke_per_burn`, `fluid_expansion` | 1.5, 0.6, 0.5 | `burning_heat`; `burning_smoke` x 5; `burning_swells` x 2 |
| `fluid_cooling` | 2.2 | `heat_fades` x 0.85 and `heat_goes` x 0.55: the height of the flame |
| `fluid_buoyancy`, `fluid_smoke_lift`, `fluid_vorticity` | 20, 0, 0.12 | `rise` x 0.55; `weigh`, with the other sign; `swirl` x 3 |
| `fluid_smoke_fade` | 0.4 | `smoke_fades` |
| `fluid_douse`, `fluid_smoulder`, `fluid_smoulder_soot` | 1.2, 10, 0.5 | `goes_out`; `smokes_on`, 1.5 at the least; `smoulders` x 2 |
| `fluid_flame`, `fluid_emission_pow`, `fluid_core_t` | 10, 3, 1.8 | `glows` x 3.5; `power` + 0.5; `hottest` x 0.75 |
| `fluid_absorb`, `fluid_absorb_hot`, `fluid_albedo` | 2, 0, 0.6 | `absorbs` (of the plume twice as much); `absorbs_hot`; `albedo` |
| `fluid_detail`, `fluid_detail_size`, `fluid_detail_rise` | 0, 0.3, 1.6 | `detail` x 0.5, up to 4 before; the other two as they are |
| `fluid_ceiling`, `fluid_ember` | 1.3, 1.1 | `brightest` x 1.15; `warms` |

Those of a blast:

| Key | | What it changes in the effect |
|---|---|---|
| `blast_cell` | 0.17 | the size of one of its 64 x 96 x 64 cells; 0.02 to 0.25 |
| `blast_lift`, `blast_radius` | 0.85, 1.45 | the middle of the charge over the effect, and its radius |
| `blast_duration`, `blast_fade` | 2.6, 0.9 | `lasts`, 0.3 at the least; `fades` |
| `blast_inject`, `blast_speed` | 0.2, 10 | `throws` of `blast_begins`; `throws` of the grid, 60 times as much |
| `blast_pilot` | 1.5 | the heat the charge goes in with |
| `blast_divergence`, `blast_divergence_tau` | 8.5, 0.22 | `swells` x 0.82; `swells_for` |
| `blast_divergence_neg`, `blast_divergence_neg_tau` | 0.18, 0.42 | `sinks`; `sinks_for` |
| `blast_ring`, `blast_dust` | 2.2, 1.6 | what runs along the ground, and its dust |
| `blast_wind_floor`, `fluid_wind_relax` | 0.4, 2 | the share of the wind at the ground, and how fast it takes the gas |
| `fluid_fuel`, `fluid_couple`, `fluid_burn`, `fluid_ignition`, `fluid_t_per_burn`, `fluid_smoke_per_burn`, `fluid_expansion`, `fluid_smoke_fade` | as above | without a factor |
| `fluid_cooling`, `fluid_buoyancy`, `fluid_smoke_lift`, `fluid_vorticity` | as above | x 1.6 and x 0.42; x 0.36; x 0.5 with the other sign; `churns` x 20 |
| `fluid_emission`, `fluid_emission_pow`, `fluid_core_t` | 130, 3, 1.8 | `glows`, `power`, `hottest` |
| `fluid_absorb`, `fluid_smoke_gain`, `fluid_absorb_hot`, `fluid_albedo` | 2, 1, 0, 0.6 | the product of the first two is `absorbs`; the others as they are |
| `fluid_edge_fade` | 11 | `edges` |

Any other key of a preset is read by nobody: `base_height`, `intensity`, `heat_kw`, `smoke` and the `smoke_*` of the
plume, `fluid_steam*`, `fluid_smoulder_rate`, `fluid_iterations`, `fluid_shadow`, `fluid_drain*`, `fluid_vel_damp`,
and for camp fires `fluid_emission` and `fluid_wind_relax`.

What a preset does not reach is reached by an effect of one's own. The files come before what the engine has written,
so `gamedata\effects\da_fire\campfire.effect` with an `effect campfire` such as the `hearth` above and an `effect far`
of larger cells takes the place of both fires of that preset. They are played with `user.lived` (the seconds the fire
has burned), `user.hides` and `user.within` (the metres at which the two change). The light of a camp fire is not the
flame's but the zone's (`FIRE_LIGHT.md`).

### The fog of levels

The fog volumes of a level (`level.fog_vol`) and those modules put beside them (`[fog:<name>]`, `XMS_ARCHITECTURE.md`,
8.5) are effects as well. For each volume the engine writes one out of its profile, with `fog` over a box of some 200
000 cells (8 to 192 a side) and `fog_far` with half as many a side, thirty steps a second, and plays it at the place
of the box. Of the profile it takes `Decay`, `ConfinementScale`, `GravityBuoyancy`, `Hemi` and `EmittersNum` of
`[volume]`, and of each `[emitterNN]` `Type`, `Position` (in the 64 x 96 x 64 cells the profiles were written for, y
down) or `WorldPosition`, `Radius`, `Density`, `FlowDirection`, `FlowSpeed`, `ApplyDensity` and `ApplyImpulse`; a
`SimpleDraught` sways by `DraughtAmp`, `DraughtPeriod` and `DraughtPhase`. The boxes it flows around are solid cells.
`r3_volumetric_smoke` turns these fogs, and nothing else, off and on at once.

## The library

`library\standard.effect` is used by every effect without being asked for: it brings all files below but
`fluids.effect` and `fires.effect`, which have to be named with `use`. An input without `=` has to be given. In the
modules for particles `agent.x` and `particle.x` are the same.

### life: births and ends

| Module | Stands in | Inputs | What it does |
|---|---|---|---|
| `spawn_rate` | `emitter.update` | `float per_second = 10`; `int group = 0` | So many a second, evenly over the ticks |
| `spawn_burst` | `emitter.update` | `float count = 10`; `float at = 0`; `float every = 0`; `int times = 0`; `float chance = 1`; `int group = 0` | All at once at a moment of the loop, and again every `every` seconds when it is given, `times` times or without end |
| `spawn_per_frame` | `emitter.update` | `float count = 1`; `int group = 0` | So many every tick |
| `spawn_when` | `emitter.update` | `bool condition`; `float count = 10`; `int group = 0` | A burst each time a condition becomes true |
| `spawn_per_meter` | `emitter.update` | `float per_meter = 10`; `int group = 0` | So many for each metre the effect moves |
| `end_when_empty` | `emitter.update` | `float after = 0.1` | Ends the emitter when no particle is left and nothing has been born for so long |
| `kill_far` | `particle.update` | `float radius`; `vec3 center = engine.camera_position` | Removes what is further than `radius` metres from `center` (of the world) |
| `kill_in` | `particle.update` | `symbol shape = ball \| box \| below`; `vec3 center = (0, 0, 0)`; `float radius = 1`; `vec3 size = (1, 1, 1)`; `bool outside = false` | Removes what is in a ball, in a box or below a height of the effect's own space, or outside of it |
| `life_cycle` | `emitter.update` | `symbol loops = forever \| once \| times`; `int times = 1`; `float duration = 1`; `float delay = 0` | How often and how long the emitter goes on; without it, it goes on until it is stopped |

### places: where particles are born

The shapes stand in the effect's own space about its middle, `turned` and `stretch` change them before they are moved
to `center`. Each leaves the direction outwards in `particle.normal`. They add to `particle.position`, so they may be
combined.

| Module | Stands in | Inputs | What it does |
|---|---|---|---|
| `place_at` | `particle.spawn` | `vec3 offset`; `vec3 jitter = (0, 0, 0)` | At an offset, with a jitter to either side |
| `place_in_ball` | `particle.spawn` | `float radius = 1`; `float hollow = 0`; `float angle = 360`; `symbol spread = random \| even`; `vec3 center = (0, 0, 0)`; `quat turned = (0, 0, 0, 1)`; `vec3 stretch = (1, 1, 1)` | A ball, a shell or a part of either: `hollow` is the share of the radius that stays empty (1 for the surface), `angle` opens the ball like a cone |
| `place_in_box` | `particle.spawn` | `vec3 size = (1, 1, 1)`; `symbol on = volume \| surface \| edges`; `vec3 center = (0, 0, 0)`; `quat turned = (0, 0, 0, 1)` | In a box, on its sides or on its edges |
| `place_in_cylinder` | `particle.spawn` | `float radius = 1`; `float height = 1`; `float hollow = 0`; `float angle = 360`; `symbol spread = random \| even`; `vec3 center = (0, 0, 0)`; `quat turned = (0, 0, 0, 1)`; `vec3 stretch = (1, 1, 1)` | An upright cylinder about its middle |
| `place_in_disc` | `particle.spawn` | `float radius = 1`; `float hollow = 0`; `float angle = 360`; `symbol spread = random \| even`; `vec3 center = (0, 0, 0)`; `quat turned = (0, 0, 0, 1)`; `vec3 stretch = (1, 1, 1)` | A flat disc; `hollow = 1` makes it a circle |
| `place_in_cone` | `particle.spawn` | `float length = 1`; `float angle = 40`; `float hollow = 0`; `float from = 0`; `vec3 center = (0, 0, 0)`; `quat turned = (0, 0, 0, 1)` | A cone from its tip upwards, the angle from side to side |
| `place_on_plane` | `particle.spawn` | `vec2 size = (1, 1)`; `symbol on = surface \| edges`; `vec3 center = (0, 0, 0)`; `quat turned = (0, 0, 0, 1)` | A flat rectangle or its edges |
| `place_in_torus` | `particle.spawn` | `float radius = 1`; `float thickness = 0.25`; `float hollow = 0`; `float angle = 360`; `vec3 center = (0, 0, 0)`; `quat turned = (0, 0, 0, 1)`; `vec3 stretch = (1, 1, 1)` | A flat ring of a given thickness |
| `place_on_knot` | `particle.spawn` | `float radius = 1`; `float thickness = 0.4`; `int around = 2`; `int through = 3`; `float jitter = 0`; `symbol spread = random \| even`; `vec3 center = (0, 0, 0)`; `quat turned = (0, 0, 0, 1)` | A line that winds round a ring `around` times one way and `through` times the other |
| `place_on_line` | `particle.spawn` | `vec3 from = (0, 0, 0)`; `vec3 to = (0, 1, 0)`; `symbol spread = random \| even`; `float jitter = 0` | On a line segment |
| `place_on_grid` | `particle.spawn` | `vec3 cells = (10, 1, 10)`; `vec3 spacing = (1, 1, 1)`; `vec3 jitter = (0, 0, 0)`; `int index = particle.id`; `vec3 center = (0, 0, 0)`; `quat turned = (0, 0, 0, 1)` | One in each cell of a lattice, row after row, layer after layer |
| `place_on_ground` | `particle.spawn` | `float above = 2`; `float below = 10`; `float height = 0`; `bool objects = false` | On the ground under each of them, looked for from `above` to `below`; who finds none is not born |
| `place_on_model` | `particle.spawn` | `text model`; `float out = 0`; `symbol spread = random \| even`; `vec3 center = (0, 0, 0)`; `quat turned = (0, 0, 0, 1)`; `vec3 stretch = (1, 1, 1)` | On the surface of a model at rest: `model` is a file of the game's models, `out` metres off the surface |
| `place_on_body` | `particle.spawn` | `float out = 0`; `float share = 1` | On the skin of what the effect is played on, with a share of its velocity there |
| `hold_to_body` | `particle.update` | `float out = 0` | Keeps the particle where on the skin it was born. Before the solver |
| `turn_around` | `particle.update` | `vec3 center = (0, 0, 0)`; `vec3 axis = (0, 1, 0)`; `float degrees_per_second = 90` | Goes round an axis through a point |
| `jitter` | `particle.update` | `float amount = 0.1`; `float per_second = 10` | A step aside every so often |
| `wrap_round_camera` | `particle.spawn`, `particle.update` | `vec3 size = (20, 10, 20)`; `vec3 center = engine.camera_position` | A box about the camera for dust, snow or spores: who leaves it on one side enters on the other |

| Function | Takes | What it answers |
|---|---|---|
| `own_place` | `vec3 p, vec3 center, quat turned, vec3 stretch` | A place of a shape as the particles have it |
| `own_way` | `vec3 way, quat turned, vec3 stretch` | The same for a direction |
| `birth_share` | - | The place of the birth among those of its tick, 0 to 1 |

### motion: forces and speeds

Forces add up in `transient.force` and `transient.steady_force`; `solve` makes a movement of them at the end. `world`
says whether a vector is meant in the world's space or in the effect's own.

| Module | Stands in | Inputs | What it does |
|---|---|---|---|
| `gravity` | `particle.update` | `vec3 amount = (0, -9.81, 0)`; `float scale = 1` | Weight |
| `accelerate` | `particle.update` | `vec3 amount`; `bool world = true` | An acceleration, whatever the mass |
| `force` | `particle.update` | `vec3 amount`; `bool world = true` | A force, newtons with a mass in kilograms |
| `drag` | `particle.update` | `float amount = 1`; `float rotational = 0` | The share of the velocity that is lost in a second, the same for any step |
| `carried` | `particle.update` | `vec3 flow`; `float share = 1`; `bool world = true` | Takes on the velocity of something that flows, the sooner the greater the share |
| `curl_noise` | `particle.update` | `float strength = 1`; `float size = 1`; `vec3 drift = (0, 0, 0)`; `symbol mode = force \| flow`; `float share = 2`; `int octaves = 1`; `vec3 stretch = (1, 1, 1)` | Whirls: as a force they push, as a flow the particle goes with them. `octaves` adds finer ones, `drift` moves the field |
| `shake` | `particle.update` | `float strength = 1`; `float per_second = 30` | Another push in any direction, so many times a second |
| `attract` | `particle.update` | `vec3 to = emitter.position`; `float strength = 1`; `float radius = 10`; `float falloff = 1`; `float stop = 0` | Towards a point; `stop` removes who has come so near |
| `attract_to_line` | `particle.update` | `vec3 from = emitter.position`; `vec3 to = emitter.position + (0, 1, 0)`; `float strength = 1`; `float radius = 10`; `float falloff = 1` | Towards a line segment |
| `spring` | `particle.update` | `vec3 to = emitter.position`; `float stiffness = 10`; `float damping = 1`; `float length = 0` | A spring, stable at any stiffness |
| `vortex` | `particle.update` | `vec3 center = emitter.position`; `vec3 axis = (0, 1, 0)`; `float strength = 1`; `float pull = 0`; `float lift = 0`; `float radius = 0`; `float falloff = 1` | Round an axis: `strength` along the circle, `pull` inwards, `lift` along the axis |
| `avoid` | `particle.update` | `vec3 center`; `float radius = 1`; `float strength = 10` | Away from a ball |
| `match_velocity` | `particle.update` | `vec3 velocity = engine.velocity`; `float share = 1` | A force towards a velocity |
| `flutter` | `particle.update` | `vec3 air = (0, 0, 0)`; `float area = 1`; `float edge = 0.05`; `float turning = 6`; `float damping = 1.5` | A leaf, a sheet of paper: the air presses on its flat side, which faces along z of its orientation, and turns it |
| `limit_force` | `particle.update` | `float most` | After the forces: no more than so much together |
| `limit_speed` | `particle.update` | `float most` | No faster than so many metres a second |
| `scale_velocity` | `particle.update` | `vec3 by` | The velocity of the birth, scaled |
| `add_velocity` | `particle.spawn` | `vec3 amount`; `bool world = false` | Adds a velocity |
| `velocity_in_cone` | `particle.spawn` | `vec3 axis = (0, 1, 0)`; `float angle = 30`; `float speed = 1`; `float falloff = 0`; `bool world = false` | A speed in a direction within a cone, degrees from side to side; with `falloff` the outer ones are slower |
| `velocity_from_point` | `particle.spawn` | `vec3 center = emitter.position`; `float speed = 1`; `float radius = 0` | Away from a point; with `radius` the slower the further |
| `velocity_outwards` | `particle.spawn` | `float speed = 1` | Along `particle.normal`, which the modules of places leave |
| `inherit_velocity` | `particle.spawn` | `float share = 1`; `float most = 0` | A share of the effect's own velocity |
| `solve` | `particle.update` | - | Turns the forces into a velocity and a place. It runs by itself after the modules of `particle.update`, or where it is written |

| Function | Takes | What it answers |
|---|---|---|
| `turns` | `vec3 rate` | Whether a rate of turning is not 0 |

### collide: walls, floors and one another

These stand after the modules that move the particle, and run the solver first.

| Module | Stands in | Inputs | What it does |
|---|---|---|---|
| `collide` | `particle.update` | `float bounce = 0.3`; `float friction = 0.3`; `float radius = 0`; `float roughness = 0`; `float rest_below = 0.15`; `int passes = 1`; `bool objects = false`; `bool sticks = false`; `bool kills = false` | Collision with the level, and with what moves when `objects` is set; on the video card with what the last frame has shown. `rest_below` is the speed under which it comes to rest (`particle.resting`), `passes` the number of bounces looked for in a tick. What it hit stands in `transient.touched` and `transient.touch_normal`, and the event `collision` tells `position`, `normal`, `velocity` (of the blow) and `material` |
| `collide_with_plane` | `particle.update` | `vec3 point = (0, 0, 0)`; `vec3 normal = (0, 1, 0)`; `float bounce = 0.3`; `float friction = 0.3`; `float radius = 0`; `bool kills = false` | One plane in the effect's own space: the cheapest floor |
| `keep_in` | `particle.update` | `symbol shape = ball \| box`; `vec3 center = (0, 0, 0)`; `float radius = 1`; `vec3 size = (1, 1, 1)`; `float bounce = 0.3`; `float friction = 0`; `bool outside = false` | A ball or a box in the effect's own space that no particle leaves, or none enters when `outside` is set |
| `keep_distance` | `particle.update` | `vec3 to = emitter.position`; `float length = 1`; `symbol how = rod \| rope`; `float stiffness = 1` | Held to a point by a rod or a rope: a pendulum under `gravity` |
| `push_apart` | `stage` | `float radius = particle.size.x * 0.5`; `float other_radius = other.size.x * 0.5`; `float stiffness = 1` | For a stage of pairs: two that overlap part, each by its half |
| `tie` | `stage` | `float length = 0.1`; `float stiffness = 1`; `symbol how = rod \| rope`; `bool held = false` | For a stage of links: ties the two together by a rod or a rope of a given length, each giving way by half; `held` keeps this one where it is |
| `flock` | `stage` | `float apart = 1`; `float along = 0.5`; `float together = 0.2` | For a stage of pairs: near ones keep apart, take the common direction and stay together |

| Function | Takes | What it answers |
|---|---|---|
| `bounced` | `vec3 velocity, vec3 normal, float bounce, float friction` | What is left of a velocity that hits a surface |

### turning

| Module | Stands in | Inputs | What it does |
|---|---|---|---|
| `random_orientation_at_birth` | `particle.spawn` | - | Turned in any way |
| `spin_sprite` | `particle.spawn` | `float from = 0`; `float to = 360`; `float slowest = 0`; `float fastest = 0`; `bool both_ways = true` | Degrees: the turn of a sprite at its birth, and a second between the slowest and the fastest |
| `spin` | `particle.spawn` | `vec3 rate = (0, 0, 0)`; `float random_rate = 0` | Radians a second about each axis, or about a random one |
| `torque` | `particle.update` | `vec3 amount` | Turns it faster |
| `face_velocity` | `particle.spawn`, `particle.update` | `vec3 up = (0, 1, 0)`; `float share_per_second = 0` | The z axis of a model along its velocity, at once or by the share a second |
| `face_point` | `particle.spawn`, `particle.update` | `vec3 point = engine.camera_position`; `vec3 up = (0, 1, 0)`; `float share_per_second = 0` | The z axis towards a point |
| `align` | `particle.spawn`, `particle.update` | `vec3 to`; `vec3 axis = (0, 1, 0)`; `float share_per_second = 0` | An axis of the model along a direction, however it is turned about it |
| `roll` | `particle.update` | `float radius = 0.05`; `vec3 axis = (0, 0, 0)`; `float settling = 8` | After `collide`: what it touches makes it roll, and at last lie on its side `axis` |

### look: size, colour and pictures over a life

| Module | Stands in | Inputs | What it does |
|---|---|---|---|
| `scale_size` | `particle.update` | `vec2 by` | Multiplies the size: of the birth, or the one written before it in this tick, so that several stand in a row |
| `scale_mesh` | `particle.update` | `vec3 by` | The same for the scale of a mesh |
| `scale_color` | `particle.update` | `vec4 by` | The same for the colour |
| `scale_light` | `particle.update` | `float by` | The same for the radius of a light |
| `fade` | `particle.update` | `float rise = 0.1`; `float fall = 0.5` | Appears over the first `rise` of its life and disappears from `fall` on: shares of the life, by the alpha |
| `size_by_speed` | `particle.update` | `float slow = 0`; `float fast = 10`; `vec2 at_slow = (1, 1)`; `vec2 at_fast = (1, 2)` | Scales the size by the speed, metres a second |
| `color_by_speed` | `particle.update` | `float slow = 0`; `float fast = 10`; `vec4 at_slow = (1, 1, 1, 0)`; `vec4 at_fast = (1, 1, 1, 1)` | Scales the colour by the speed |
| `keep_visible` | `particle.update` | `float least = 0.001` | Never smaller in the picture than such a share of its height |
| `fade_by_distance` | `particle.update` | `float near_gone = 0`; `float near_whole = 1`; `float far_whole = 100000`; `float far_gone = 200000` | Disappears close to the eyes and far away; metres |
| `random_color` | `particle.spawn` | `vec4 from`; `vec4 to` | A colour between two |
| `vary_color` | `particle.spawn` | `float hue = 0.05`; `float saturation = 0`; `float value = 0.1` | Varies the colour it has by so many shares of the circle of hues, of saturation and of brightness |
| `glow` | `particle.update` | `float kelvin = 2500`; `float cooling = 0.5`; `float brightness = 1` | Glows by its heat, which it loses: kelvins at the birth, `cooling` a second |
| `flipbook` | `particle.spawn`, `particle.update` | `float first = 0`; `float count = 16`; `symbol over = life \| time`; `float per_second = 25`; `float times = 1`; `bool from_random = false`; `bool blend = true` | Runs through the pictures of a sheet over the life or by time; `blend` leaves fractions of a frame for `blended` of the renderer |
| `random_frame` | `particle.spawn` | `int first = 0`; `int count = 4` | One picture of a sheet |
| `mass_by_size` | `particle.spawn` | `float density = 1000`; `symbol shape = ball \| box` | The mass out of `particle.scale` and the kilograms of a cubic metre |
| `scale_with_effect` | `particle.spawn` | - | Particles of the world's space grow with the scale of the effect that made them |

### beams

| Module | Stands in | Inputs | What it does |
|---|---|---|---|
| `beam_points` | `particle.spawn` | `int beam = spawn.group` | Tells every point of a beam where on it it lies (`particle.along`, 0 to 1) and which ribbon it belongs to. All points of a beam are born at once: `spawn_burst(count = 32)`, `beam_points()`, then `beam` in both stages |
| `beam` | `particle.spawn`, `particle.update` | `vec3 from = (0, 0, 0)`; `vec3 to`; `vec3 leaves = (0, 0, 0)`; `vec3 comes = (0, 0, 0)`; `bool world = false` | Lays the points on a curve from one place to another that leaves the first along `leaves` and arrives at the second along `comes`; without them it is a straight line. The places are in the effect's own space, or in the world's with `world` |
| `beam_crooked` | `particle.update` | `float amount = 0.2`; `float size = 0.5`; `float per_second = 20`; `int octaves = 3`; `float ends = 0.1`; `float drift = 0` | After `beam`: the crooked way of lightning, another one `per_second` times a second; `ends` is the share of the length at either end over which it comes back to the line |
| `taper` | `particle.spawn`, `particle.update` | `float from = 1`; `float to = 0`; `float power = 1` | The width of the ribbon from one end to the other |
| `trail_points` | `particle.spawn` | `int trail = 0` | The points of a trail behind an effect that moves: after `spawn_per_meter`; they stay where they were born |

### weather

| Module | Stands in | Inputs | What it does |
|---|---|---|---|
| `in_air` | `particle.update` | `float share = 1`; `float weather = 1`; `float stirred = 1` | Goes with the air: the wind of the weather where it is, and what blasts, anomalies and rotors stir up. Light things take a great share |
| `wind` | `particle.update` | `float share = 1` | The same wind for all particles, as it blows at the camera: the cheapest |

| Function | Takes | What it answers |
|---|---|---|
| `gust_hash` | `vec2 cell` | Parts of the field of the gusts |
| `gust_noise` | `vec2 at` | The same |
| `wind_at_on_card` | `vec3 position` | What `wind_at` is on the video card: the field of the gusts |

### show: what a renderer writes for each particle

| Module | Stands in | Inputs | What it does |
|---|---|---|---|
| `show_sprites` | anywhere | `vec3 position = particle.position`; `vec2 size = particle.size`; `float rotation = particle.rotation`; `color color = particle.color`; `float frame = particle.frame`; `vec2 pivot = (0.5, 0.5)`; `vec2 uv_offset = (0, 0)`; `vec2 uv_scale = (1, 1)`; `vec4 material = particle.material`; `symbol facing = camera \| point \| direction \| own`; `quat orientation = particle.orientation`; `symbol align = none \| velocity \| direction`; `vec3 direction = particle.facing`; `vec3 alignment = particle.alignment`; `vec3 velocity = particle.velocity`; `float stretch = 0`; `float camera_offset = particle.camera_offset`; `bool visible = true` | A picture. `facing` says where its face looks, `align` what its upright side follows (`stretch` lengthens it by the speed), `camera_offset` moves it towards the eyes |
| `show_ribbon` | anywhere | `vec3 position = particle.position`; `float width = particle.ribbon_width`; `color color = particle.color`; `int ribbon = particle.ribbon`; `float order = is_written(particle.ribbon_order) ? particle.ribbon_order : float(particle.id)`; `vec3 facing = particle.ribbon_facing`; `float twist = particle.ribbon_twist`; `float along = 0`; `vec4 material = particle.material`; `bool visible = true` | Particles of one `ribbon` are one strip, in the order of `order`; without `particle.ribbon_order` in the order of birth |
| `show_mesh` | anywhere | `vec3 position = particle.position`; `quat orientation = particle.orientation`; `vec3 scale = particle.scale`; `color color = particle.color`; `int mesh = particle.mesh`; `float frame = particle.frame`; `vec3 velocity = particle.velocity`; `vec4 material = particle.material`; `int motion = particle.motion`; `float phase = particle.phase`; `symbol facing = own \| velocity \| camera`; `bool visible = true` | A model; `mesh` chooses among those of the renderer, `motion` and `phase` among its motions |
| `show_light` | anywhere | `vec3 position = particle.position`; `vec3 offset = (0, 0, 0)`; `vec3 color = particle.color.rgb * particle.color.a`; `float intensity = 1`; `float radius = particle.light_radius`; `float falloff = particle.light_falloff`; `float volumetric = 0`; `bool visible = true` | A lamp |
| `show_decal` | anywhere | `vec3 position = particle.position`; `quat orientation = particle.orientation`; `vec3 size = particle.decal_size`; `color color = particle.color`; `float frame = particle.frame`; `vec4 material = particle.material`; `bool visible = true` | A decal: a box that projects its picture along z |
| `show_volume` | anywhere | `float density = 0`; `color color = (1, 1, 1, 1)`; `vec3 glow = (0, 0, 0)`; `bool visible = true` | What fills the box of a grid: `density` is the share of the light lost in a metre, `color` what the rest is scattered with, `glow` the light it gives itself |
| `show_sheet` | anywhere | `vec3 position = particle.position`; `vec3 offset = (0, 0, 0)`; `color color = particle.color`; `vec2 uv = vec2(cell.index.x, cell.index.z) * vec2(emitter.cell_size.x, emitter.cell_size.z)`; `vec2 material = (1, 0)`; `bool visible = true` | A sheet through the middles of the cells of a flat grid: water, a cloth |

### crowds

What an agent wants adds up in `transient.wish`; `go` makes a velocity of it.

| Module | Stands in | Inputs | What it does |
|---|---|---|---|
| `wander` | `particle.update` | `float speed = 1`; `float turns = 0.3` | Walks without a goal and changes its direction `turns` times a second on average |
| `seek` | `particle.update` | `vec3 to = particle.goal`; `float speed = 1.5`; `float stop = 0.3` | Straight to a place, slower over the last of the way |
| `flee` | `particle.update` | `vec3 from`; `float radius = 10`; `float speed = 4` | Away from a place, the faster the nearer it is |
| `follow_way` | `particle.update` | `vec3 to = particle.goal`; `float speed = 1.5`; `float stop = 0.5` | To a place by the ways of the level (`way_to`); while there is no way yet it waits. What is left of it stands in `agent.way_left` |
| `begin_on_lane` | `particle.spawn` | `text kind = "any"`; `float radius = 50` | Chooses the lane of a kind that is nearest to where it is born; `agent.lane` is 0 when there is none within the radius |
| `follow_lane` | `particle.update` | `float speed = 1.5`; `float side = 0.5`; `float ahead = 1.5` | Along the lane, `side` metres to the right of its middle, aiming `ahead` metres on, and into one of the lanes behind it; before a closed one it waits |
| `visit_place` | `particle.update` | `text kind`; `bool wants = true`; `float radius = 30`; `float speed = 1.5`; `float again = 3` | Looks for the nearest free place of a kind, goes there, takes it and stays as long as `wants` holds; `agent.is_there` tells that it has arrived. After a search without a result it tries again in `again` seconds |
| `avoid_bodies` | `particle.update` | `float room = 1`; `float speed = 3` | Makes room for the player and the other living creatures of the level (`crowding`) |
| `give_way` | `stage` | `float ahead = 1.2`; `float speed = 2` | For a stage of pairs: looks `ahead` seconds on and steers aside of those it would run into |
| `go` | `particle.update` | `float share = 5`; `float most = 0` | Turns what the modules before it wish (`transient.wish`) into a velocity, the sooner the greater `share` is; `most` limits the speed |
| `stand_on_ground` | `particle.spawn` | - | Puts it on the ground of the navigation under it (`agent.node`); without any it stays where it is, with the node 0 |
| `stay_on_ground` | `particle.update` | `float rises = 12` | Keeps it on nodes where one can stand and carries it up and down with the ground, `rises` a second. After the modules that move it |
| `face_way` | `particle.update` | `float share_per_second = 8`; `float least_speed = 0.1` | Turns it the way it goes |
| `play_motion` | `particle.update` | `int motion = 0`; `float rate = 1`; `float from = 0` | One of the motions its renderer names, by time; a motion that has just been chosen begins at `from` seconds |
| `walk_motion` | `particle.update` | `int motion = 0`; `float pace = 1` | A motion of walking by the ground it covers: `pace` is the speed, metres a second, the motion was made for |

### maths


| Function | Takes | What it answers |
|---|---|---|
| `rotate` | `quat q, vec3 v` | `v` turned by `q` |
| `unrotate` | `quat q, vec3 v` | `v` turned back |
| `turn` | `quat a, quat b` | Both turns, first `b`, then `a` |
| `turn_about` | `vec3 axis, float angle` | Radians about an axis of length one |
| `turn_between` | `vec3 from, vec3 to` | The shortest turn from one direction to another, both of length one |
| `turn_to` | `vec3 forward, vec3 up = (0, 1, 0)` | The turn that looks along `forward`, as near to `up` as it goes |
| `turned_by` | `quat q, vec3 rate, float time` | A turn that goes on by so many radians a second |
| `to_world` | `vec3 p` | A place from the emitter's space to the world's |
| `from_world` | `vec3 p` | A place from the world's space to the emitter's |
| `way_to_world` | `vec3 v` | A direction to the world's space |
| `way_from_world` | `vec3 v` | A direction from the world's space |
| `as_way` | `vec3 v, float is_world` | A direction of the effect's own space (0) or of the world's (1) as the particles have it |
| `as_own` | `vec3 p` | A particle's place in the effect's own space, whatever the emitter's is |
| `from_own` | `vec3 p` | A place of the effect's own space as the particles have it |
| `length2` | `vec3 v` | The square of the length |
| `direction_or` | `vec3 v, vec3 otherwise` | The direction of `v`, or `otherwise` when it has no length |
| `remap` | `float x, float a, float b, float c, float d` | `x` of the range `a`..`b` in the range `c`..`d` |
| `share_of` | `float x, float a, float b` | How far `x` is on the way from `a` to `b`, 0 to 1 |
| `snap` | `float x, float step_of` | The nearest multiple of a step |
| `there_and_back` | `float x` | Up to 1 and down again, over and over |
| `smooth_min` | `float a, float b, float over` | The smaller of two, rounded where they meet |
| `angle_between` | `vec3 a, vec3 b` | Radians between two directions |
| `rotate2` | `vec2 v, float angle` | A vector of two parts turned |
| `closest_on_line` | `vec3 p, vec3 from, vec3 to` | The point of a line segment nearest to `p` |
| `slerp` | `quat a, quat b, float share` | Part of the way from one turn to another |
| `sine_wave` | `float x` | Waves from -1 to 1, one for each whole number |
| `triangle_wave` | `float x` | The same, straight |
| `saw_wave` | `float x` | The same, rising and falling at once |
| `square_wave` | `float x, float share = 0.5` | The same, 1 for `share` of it and -1 for the rest |
| `ramp_in` | `float x, float over` | 0 to 1 over the first `over` of a life |
| `ramp_out` | `float x, float from` | 1 to 0 from `from` on |
| `ramp_in_out` | `float x, float over, float from` | Both |
| `ease_in` | `float x, float power = 2` | Slow at the beginning |
| `ease_out` | `float x, float power = 2` | Slow at the end |
| `ease_in_out` | `float x, float power = 2` | Both |
| `settle` | `float x, float times = 3, float stiffness = 6` | Beyond 1 and back a few times until it stays there |
| `bezier` | `vec3 a, vec3 b, vec3 c, vec3 d, float t` | A curve that leaves `a` towards `b` and arrives at `d` from `c` |
| `bezier_way` | `vec3 a, vec3 b, vec3 c, vec3 d, float t` | Its direction |
| `random_direction` | - | Evenly over a sphere of radius one |
| `random_in_ball` | - | In a ball |
| `random_on_circle` | - | On a circle |
| `random_in_disc` | - | In a disc |
| `random_in_cone` | `vec3 axis, float angle` | Evenly over the cap a cone cuts out of a sphere; the angle in degrees from side to side |
| `random_between` | `vec3 a, vec3 b` | A point between two; one draw for all parts |
| `random_sign` | `float chance = 0.5` | 1 or -1 |
| `random_normal` | `float middle = 0, float spread = 1` | By the bell curve |
| `random_in_box` | `vec3 size` | In a box about 0 |
| `random_orientation` | - | Any turn |
| `even_direction` | `float index, float count` | The directions of `count` points that lie evenly over a sphere, one after another |
| `hsv_to_rgb` | `vec3 hsv` | Hue, saturation and value, 0 to 1, to a colour |
| `rgb_to_hsv` | `vec3 rgb` | The way back |
| `shift_hue` | `vec3 rgb, float by` | A colour with its hue moved |
| `luminance` | `vec3 rgb` | The brightness of a colour |
| `glow_color` | `float kelvin` | The colour of what glows at so many kelvins, its brightest part 1 |
| `noise_corner` | `int x, int y, int z, vec3 from, int seed` | One corner of the lattice of `noise` |
| `noise` | `vec3 p, float seed = 0` | Smooth noise from -1 to 1 in w and its slope in xyz |
| `curl` | `vec3 p` | A field that whirls without sources or sinks |
| `rough_noise` | `vec3 p, int octaves = 4, float seed = 0` | Noise with finer and finer parts, each half as strong as the one before; as `noise` |
| `cells` | `vec3 p, float seed = 0` | How far the nearest of points strewn over space is, one in every cell of size 1 |

### fluids (`use "library/fluids.effect"`)

| Module | Stands in | Inputs | What it does |
|---|---|---|---|
| `find_faces` | `cell.update` | - | Which faces of the cells are open, from `cell.solid`, `emitter.open_low` and `emitter.open_high` |
| `find_divergence` | `cell.update` | `float swells = 0` | How much more leaves a cell in a second than enters it; `swells` is what is made in it |
| `relax_pressure` | `cell.update` | `float eager = 1.7`; `float holds = 1`; `bool calm = false` | One sweep of the pressure over one colour of a chessboard: its stage has `in_place = true` and an even `repeat`. `eager` over 1 goes further than it has to, `calm` ends that in the last sweeps, `holds` is above 0 where there is fluid |
| `find_rest` | `cell.update` | - | What the pressure has not settled yet, for the coarse grid to solve |
| `follow_pressure` | `cell.update` | - | Takes the gradient of the pressure from the speeds; those of shut faces are nothing |
| `solid_ball` | `cell.spawn`, `cell.update` | `vec3 center = (0, 0, 0)`; `float radius = 0.5` | A solid ball, for `cell.spawn`; one that moves needs a stage of its own before `faces`, and `faces` and `shape` written again without `once` |
| `solid_box` | `cell.spawn`, `cell.update` | `vec3 center = (0, 0, 0)`; `vec3 size = (1, 1, 1)`; `quat turned = (0, 0, 0, 1)` | The same for a box |
| `solid_world` | `cell.spawn` | - | The cells that a triangle of the level goes through are solid |
| `gas_ball` | `cell.update` | `vec3 center = (0, 0, 0)`; `float radius = 0.3`; `float smoke = 0`; `float heat = 0`; `float fuel = 0`; `vec3 push = (0, 0, 0)` | Smoke, heat and fuel born in a ball, by the second; `push` is a speed it is given |
| `gas_wind` | `cell.update` | `float share = 1` | The wind of the weather and what stirs the air take the gas along, by the share of a second |
| `gas_stir` | `cell.update` | `float strength = 1`; `float size = 0.5`; `float speed = 1` | Small eddies that are finer than the cells |
| `fog_pours` | `cell.update` | `vec3 center = (0, 0, 0)`; `vec3 size = (1, 1, 1)`; `float smoke = 1`; `vec3 push = (0, 0, 0)`; `float drives = 1`; `float sways = 0`; `float period = 1`; `float phase = 0` | Fog out of a place without an edge: a bell as wide as `size`. The fog in it is as dense as `smoke` says, and the air takes the velocity `push`, which sways with the period when `sways` is above 0 |
| `show_fog` | anywhere | `float absorbs = 1`; `float albedo = 0.9` | The record of a `volume` for fog of `cell.smoke` |
| `carried_by_gas` | `particle.update` | `float drag = 5` | A particle goes with the gas of the grid `gas` of the same effect |
| `pour_gas` | `particle.update` | `float smoke = 0`; `float heat = 0`; `float fuel = 0`; `vec3 push = (0, 0, 0)` | A particle gives the grid `gas` smoke, heat, fuel and speed, by the second |
| `rub_grains` | `stage` | `float friction = 0.6`; `float stiffness = 0.4` | For a stage of pairs: two grains part, each by its half, and rub as far as they press on one another |
| `land_grains` | `stage` | `float height = -1000000`; `bool world = false`; `float friction = 0.6` | Grains on a plane at `height` metres of the effect's own space, and on the ground of the level with `world` |
| `rest_grains` | `stage` | `float calms = 0.5` | The velocity of a grain out of the way it has gone; one that hardly moves lies still |
| `pour_drop` | `particle.update` | `vec3 speed` | Pours the mass and the speed of a drop into the grid `liquid` |

| Function | Takes | What it answers |
|---|---|---|
| `per_cell` | - | 1 over the size of a cell; 0 along an axis with a single cell |
| `flow_above` | - | The speeds on the upper faces of the cell |
| `flow_within` | - | The velocity in the middle of the cell |
| `is_past_end` | - | Whether the cell lies beyond an open upper side: the outermost layer of such a side belongs to the outside |
| `carried_flow` | `float time` | The speeds of the faces after they have been carried along with themselves |
| `flow_at` | `vec3 place` | The velocity at a place between the cells |
| `came_from` | - | Where the gas of the cell was a tick ago |
| `in_ball` | `vec3 center, float radius` | How much of the cell lies in a ball, with an edge one cell soft; a circle in a flat grid |
| `gas_flow` | `vec3 place` | For particles: the velocity of the grid `gas` at a place |
| `liquid_half_cell` | - | Half of the size of a cell of `liquid` |
| `liquid_extent` | - | The size of the box of `liquid` |
| `liquid_flow` | `vec3 place` | The velocity of `liquid` at a place, after its pressure |
| `liquid_flow_before` | `vec3 place` | The same before its pressure |

The effect `fluids` of the file holds the grids `gas_far`, `gas`, `fog_far`, `fog`, `liquid`, `water`, `ripples` and
the emitters `drops` and `grains` ("Grids and fluids").

### fires (`use "library/fires.effect"`)

| Module | Stands in | Inputs | What it does |
|---|---|---|---|
| `show_fire` | anywhere | `bool blast = false`; `float glows = 160`; `float power = 3.5`; `float hottest = 1.8`; `float absorbs = 2`; `float absorbs_hot = 0`; `float albedo = 0.6`; `float lights = 0.7`; `float share = system.share` | The record of a `volume` for flames: hot soot glows by a power of its heat, cooled soot absorbs and scatters. `glows` is the light of a metre, `hottest` the heat of the core, `absorbs_hot` the share of the absorption that soot keeps while it glows, `lights` how much of the fire's light its own smoke receives |
| `show_plume` | anywhere | `float absorbs = 6`; `float albedo = 0.6`; `float lights = 0.7`; `vec3 flame = (0, 1, 0)`; `float share = system.share` | The record of a `volume` for the smoke far from the flame, lit by the fire at `flame` as well |
| `fire_bed` | `cell.update` | `float clear = 0.12` | Finds the bed: the air directly over solid cells near the height of the fire, and a little of that at the height itself, so that a fire in the air burns as well. `clear` is how far from a wall it burns in full |
| `fire_feeds` | `cell.update` | - | What the bed gives off: fuel and heat, unevenly and with the rhythm of a fire of its size, and steam and smoke once it has gone out |
| `fire_wind` | `cell.update` | `float share = 2`; `float sheltered = 0.5`; `float at_ground = 0` | The wind takes the gas along, the more the higher it is above what shelters it; `sheltered` is that height in metres, `at_ground` the share at the very bottom |
| `fire_flickers` | `cell.update` | `float strength = 7`; `float size = 0.22` | Small eddies that are finer than the cells and tear a flame into tongues |
| `fire_burns` | `cell.update` | - | The burning itself: fuel hotter than `emitter.kindles` becomes heat and smoke |
| `fire_begins` | `system.spawn` | `float lights_up = 1.2`; `float goes_out = 0.7`; `float smokes_on = 14`; `vec3 box = (2.24, 3.36, 2.24)`; `vec3 middle = (0, 1.2, 0)`; `float edge = 0.3`; `float lived = 0`; `float hides = 0`; `float nearest = 0`; `float farthest = 1000000` | The state of a fire for the whole effect; see "Fires" |
| `fire_goes` | `system.update` | - | Its course, tick by tick, and its end after `stop` |
| `blast_throws` | `cell.update` | - | A charge of burning fuel thrown apart, torn by eddies, with a ring of dust along the ground |
| `blast_begins` | `system.spawn` | `float lasts = 2.6`; `float fades = 0.9`; `float throws = 0.2`; `float swells = 7`; `float swells_for = 0.22`; `float sinks = 0.18`; `float sinks_for = 0.42` | The state of a blast for the whole effect; see "Fires" |
| `blast_goes` | `system.update` | - | Its course, tick by tick |

| Function | Takes | What it answers |
|---|---|---|
| `flame_color` | `float t` | The colour of soot at 1100 to 1500 K by its share of the hottest |
| `fireball_color` | `float t` | The same for a ball of burning fuel, up to a blinding white |
| `in_flame` | `vec3 own` | How deep in the box of the flame a place lies: 1 inside, 0 at its sides and beyond |

The effect `fires` of the file holds the emitter `fire_holds` and the grids `fire_far`, `fire`, `blast` and
`fire_plume` ("Fires").

### classic

The modules and functions `classic_*` of `classic.effect` are the actions of `particles.xr`, one for each kind of
action, in its own measure and with its steps of 33 ms. The engine writes them into the old effects; a new effect has
no use for them. `classic_fire(fine, coarse, within = 45)` and `classic_blast(fine, coarse, within = 60)` play the
fires of "Fires".

## Scripts

Effects of any kind, old ones too, and crowds are given to Lua as two tables, `effects` and `crowds`, and the class
`effect_object`.

### `effects`

| Call | What it does |
|---|---|
| `effects.play(name, position)` | plays an effect in the world and answers an `effect_object`. What scripts have begun goes with them when the level is left or a game is loaded |
| `effects.play(name, position, direction)` | the same with the effect's z axis along a direction |
| `effects.play(name, matrix)` | the same with a place, a turn and a scale |
| `effects.play_on(object, name)`, `effects.play_on(object, name, bone)` | plays it on a game object, or on a bone of it by its name: it goes with it every frame, holds to its skin when it asks `on_body`, and stops when the object leaves |
| `effects.load(bytes)` | plays on what `save` has kept |
| `effects.exists(name)` | whether there is such an effect that can be played |
| `effects.tell(channel, record)` | tells all effects that hear the channel; `record` is a table of its fields, those left out are 0. False when no effect that knows the channel has been played yet |
| `effects.listen(channel, function(record, by) ... end)` | the function is called for everything that effects tell on the channel, with a table of the fields and the `effect_object` that has told it. Answers a number |
| `effects.forget(number)` | ends the listening |

### `effect_object`

| Method | What it does |
|---|---|
| `playing()` | whether it still plays; an object whose effect was never found answers false |
| `stop()` | no more births: it dies out |
| `remove()` | it is gone at once |
| `restart()` | begins anew |
| `pause(on)`, `hide(on)` | stands still; is not drawn |
| `speed(factor)` | its own pace, 1 is the usual one |
| `move(position)`, `move(position, direction)`, `move(matrix)` | moves it |
| `position()` | where it is |
| `count()` | its living particles, those of the video card a few frames late |
| `set(name, value)` | writes `user.name`: a number, `true` or `false`, a vector, or a list of up to four numbers. False when there is no such number |
| `tell(channel, record)` | tells this effect alone |
| `save()` | its state as a string of bytes, empty when it does not play |
| `near(emitter, position, radius)` | a list of the numbers of the agents of an emitter within a radius |
| `get_of(emitter, id, name)` | a number of one of them: a number, `true` or `false`, a vector or a list; `nil` when it is gone or keeps no such number |
| `set_of(emitter, id, name, value)` | writes it; false for the same reasons |
| `call(emitter, signal, position, radius, power)` | calls a `signal` for all within a radius (0 for all of them), and answers how many heard it |
| `call_one(emitter, id, signal, position, power)` | calls one |
| `remove_one(emitter, id)` | takes one out |

The methods for agents work for every emitter on the processor that has a `signal`, `levels` or numbers written as
`agent.x`. A vector stands for a `vec3`, a list for the wider ones and for a `vec2`.

```lua
local pack = effects.play("my_mod\\rats", db.actor:position())
pack:set("count", 60)

-- A shot frightens those about.
function on_shot(position)
    pack:call("rats", "frightened", position, 15, 1)
end

-- What an effect tells with event(bite, position = ..., power = ...) on the channel "bite".
local listener = effects.listen("bite", function(record, by)
    if record.position:distance_to(db.actor:position()) < 1 then
        db.actor.health = -0.01 * record.power -- adds to it
    end
end)
```

**Saves.** The engine keeps nothing of effects by itself; those of the level's objects begin anew with them. A script
that wants its effect back keeps the string of `save()` with its own data and gives it to `effects.load`. The string
holds the place, the time, all numbers of the effect and its emitters and all particles of the processor, each number
under its name: a changed text of the effect takes what it still knows, and what is new begins with its standard
value. The effects and the sounds that repeat which its particles carry are in it as well and come back with new
tickets. Not in it are the particles of the video card and the cells of grids, which begin anew.

## Crowds

An agent is a particle that stays: `ages = false`, `agent.spawn` and `agent.update` instead of the blocks of
particles, `levels` so that the far ones are thought about less often, stages of pairs so that they heed one another.
A crowd is no population of creatures: nobody of it has an inventory, a mind or a place in the save by itself. It is
for rats, birds, crows on a carcass, passers-by in the distance, thousands of them.

```effect
effect rats {
    user.count = 60
    emitter rats {
        most = 300   ages = false   interpolate = false
        levels = (15, 40, 100)
        emitter.update { life_cycle(loops = once, duration = 1) spawn_burst(count = user.count) }
        agent.spawn {
            place_in_disc(radius = 8)
            stand_on_ground()
            agent.radius = 0.2
            agent.fear = 0
        }
        agent.update {
            if agent.fear > 0 { flee(from = agent.goal, radius = 15, speed = 5) } else { wander(speed = 1.2) }
            agent.fear = max(agent.fear - engine.dt, 0)
            avoid_bodies(room = 0.5)
            go()
            stay_on_ground()
            face_way()
            walk_motion(motion = agent.fear > 0 ? int(1) : int(0), pace = agent.fear > 0 ? 4 : 1.2)
        }
        stage aside (pairs = 1, levels = 3) { give_way() }
        signal frightened { agent.goal = signal.place agent.fear = signal.power * 4 }
        mesh { models = "my_mod\rat" motions = "walk_0, run_0" }
    }
}
```

**The ground** is that of the creatures: the navigation of the level (`node_at`). Restrictors do not hold a crowd.

**Ways.** `way_to(goal, position, node)` answers which way leads to a goal and how far it is (`left`, below 0 while
there is none). A way is a field that grows from the goal over the nodes, on free threads, some 24 000 nodes a turn;
all who go to the same goal share it, and it goes when nobody has asked for it for 300 ticks. All fields together hold
96 MB at most. Nodes by walls cost more, so nobody scrapes along them. A goal that moves less than three metres keeps
its field for the moment.

**Places** are what an agent goes to and takes: a seat, a carcass, a burrow. A script makes them by their kind,
`take_place` gives one that is free to who asks first, and it is his for as long as he asks `hold_place` at least
every three seconds.

**Lanes** are lines to walk along, one after the other: every patrol path of the level is a lane of the kind of its
name, cut where paths begin, end or part, and scripts add their own. A lane that is closed (`crowds.open_lane`) is
waited before: a gate, a crossing.

| Function | What it answers |
|---|---|
| `node_at(position)`, `node_at(position, node)` | `.node` (0: none), `.place` on the ground, `.normal`, `.open` (one can stand there); with the last node of the agent it is quicker |
| `way_to(goal, position, node)` | `.way`, `.left` |
| `crowding(position, radius)` | how the player and the creatures about push, `vec3` |
| `nearest_lane(kind, position, radius)` | `.lane` (0: none), `.at`; the kind `"any"` is every one |
| `along(lane, distance)`, `along(lane, distance, choice)` | `.position`, `.way`, `.length`, `.next` (of several one by `choice`), `.goes_on` (there is one, and it is open) |
| `take_place(kind, position, radius)` | the number of the nearest free one, now taken; 0 for none |
| `hold_place(place)` | `.held`, `.position`, `.way` |
| `leave_place(place)` | gives it back |

The table `crowds` of the scripts:

| Call | What it does |
|---|---|
| `crowds.add_place(kind, position, direction)` | adds a place, answers its number, 0 when it cannot |
| `crowds.remove_place(place)` | takes it out |
| `crowds.is_taken(place)` | whether somebody holds it |
| `crowds.add_lane(kind, points)` | adds a lane along a list of vectors, two at the least; answers its number, 0 when it cannot |
| `crowds.lead_lane(from, to)` | the first goes on into the second |
| `crowds.open_lane(lane, open)` | opens or closes it |

Places and lanes go with the level, and so do those a script has made.

**A bullet** reaches one of a crowd by `effects::Player::call_along`: the first agent that stands within a radius of the
way from one point to another answers a signal, and its number comes back. The engine's small animals are shot by it.

**The engine's own crowds** are the small animals of the levels: crows over the bodies, rats at night
(`gamedata\effects\animals.effect`; `MODDING.md`, "Small animals"). A module adds kinds of its own by a config, without a
script.

**One of them becomes a creature** when a script wants it: `near` finds it, `get_of` answers its place and its
numbers, the script creates the creature there and `remove_one` takes the agent out in the same frame. The way back is
a call to an effect that hears a channel and gives birth to one at `event.position`.

**Levels.** The distance of a page of 64 agents decides, with a tenth to spare in both directions so that nobody goes
to and fro. An agent of level 3 lives through eight frames at once, which its modules see as one step of `engine.dt`;
between them it goes on along its velocity. Agents are kept in the order of a curve through space, so those of a page
are neighbours.

## Life beyond the online radius

A creature is an object of the game near the player only: from about 225 metres on it becomes one, and past about 275 it
stops being one. Beyond that the simulation moves its squad from one point of its graph to the next. The squads of the
level that is up are shown there all the same: figures where they can be seen, torches and camp fires as points of light at
night. It is a picture. No script finds or counts a figure, no creature senses one, nothing hits one, none makes a sound,
and nothing of it is saved.

**The life is read, never changed.** `src/xrGame/alife/far_reader.h` is the one source of the picture. It answers from the
published state of the life of the world (`src/xrGame/alife/life_view.h`, [`LIFE.md`](LIFE.md), "Near and far"): which stretch of
its way a squad is on and how far along it, at which place it stays, what each of its people is about and where he has his
seat. From the simulator, held by a `const` reference, come the bodies: who lives, how he looks and what he carries, the
squads a script leads, and creatures without a squad. As long as there is no life - in the first moments of a world - the
simulator answers for all of them, and with the first state of the life everything is read anew. No table of a script is
read, and no job and no community is known by name: whether a torch may burn is a property of the community and of the
occupation in the rules of the life (`lamps`, `lit`). `src/xrGame/run/life_far.cpp` gives the source to the stage as a level
comes up, and tells it every frame where the player is and which torches and camp fires burn. What shows the squads knows the
interface `crowd::far_life::Source` alone (`src/xrCrowd/FarReport.h`), every method of which is `const` and gives copies. The
two files have rules of their own in `tools/check/layers.py`, which refuse every name that could change, choose or note
anything, and every one of a script. In a frame 16 of all squads and lone creatures are looked at, 8 squads and 12 members are
read; only as a level comes up all of them are gone through once.

**Where a figure is** (`FarRoutes`, `FarSquads`). A squad on its way goes from point to point over the ground of the level
(`Ways`, as a crowd does) at the pace the life has, two metres behind the place it says. Nobody goes through a wall:
where no way over the ground is known yet nobody is shown. A squad that rests stands where its members will become objects:
each at his seat - of whoever walks a way, at the point of it he has come to by now - and without one where the simulator
has him. What he does there is what his occupation shows: he sits, sleeps, keeps guard, walks about or stands; beasts walk
about. So a figure and the object it becomes are at the same place and at the same thing. As the
player comes nearer, the time until the squad becomes real is foretold from his distance and speed, and each member goes to
his place in that time. A squad that is put somewhere else at once - more than twenty metres from where it is shown - is
taken there at once: the figures fade where they are and appear at the other place.

**The change to the object and back** (`src/xrEngine/FarStage.cpp`). When the object of a member has come, it appears over
0.3 seconds by the dither of the draw distances, and the figure keeps exactly the pixels the object leaves
(`vis_data::rest`): together they are one body. The figure slides to the place of the object meanwhile. The figure waits up to five
seconds for an object the simulation has promised. When an object goes, its place, look and motion are kept, the figure begins
with them in the same frame and passes over to its own motion.

**Who is seen.** The unit is a squad with a box round its members. It is asked in this order, and the first no ends it:
is it nearer than the limit and than the far plane of the weather, is it large enough or has it a light, is it in the camera's
view, does the occlusion picture of the frame show it (`VULKAN_RENDERER.md`, 18.1; a level without `level.hom` has none), does a ray
reach it. Rays are sent by a task, 16 a frame at the most, to a member in turn, against the collision mesh of the level, and
answered in the next frame; a squad in view is asked about five times a second. An answer holds for 0.7 seconds, and whoever
comes into the picture unasked is taken for seen until the first one. A ray goes a little over the head of its target, so
whoever comes out from behind a hill is there in time. Trees have no part in it, as they have none in the collision mesh.

| Step | A squad nobody sees | A squad that is seen |
|---|---|---|
| Reading | the same few of all, every frame | the same |
| The place | a few numbers, every fourth frame | a few numbers every frame, and a step over the ground for each member |
| The test | a box against four planes; in the view the occlusion picture; behind something a ray five times a second | the same |
| The figure | none: out of the lists of the renderer at once, its model let go after ten seconds | a skinned model at the level of detail its distance gives, posed by the jobs of the frame; below 12 pixels by every third frame |
| The weapon | none | one more model from 24 pixels on |
| Shadow | none | where the sun's cascades reach |
| Light | none | a point in the one draw of all far lights |

No figure is less than 4 pixels high. Models come through the lane of assets and are asked for when the squad is within
the view or ten degrees beside it; one is made a frame. The quality of the effects sets the limits:

| Quality | Figures | Farthest, metres | Lights |
|---|---|---|---|
| 0 | 16 | 350 | 64 |
| 1 | 32 | 500 | 128 |
| 2 | 64 | 700 | 192 |
| 3 | 96 | 1000 | 256 |

The nearest go first. Where the weather hides everything beyond the online radius, and on a level that is smaller than it,
nothing of all this runs.

**Lights.** People light their torches at the hours the scripts have (from 19 o'clock on until the hour of 5 is over), but for
those of a community without lamps and those whose occupation is done without a light. A torch is brightest to whoever stands in its way and faint from the side and from
behind; nearer than 500 metres it has a faint patch on the ground before it. When its owner has become an object, the point
burns as his torch does and fades between 200 and 120 metres. A camp fire burns when people of a resting squad are within 14
metres of it, unless the rain puts it out under the open sky; one that is an object burns as the object does. Its glow stands
in from 130 metres on, where the effect of the fire is no longer drawn. The lights are quads added to the picture in one draw
(`src/Layers/Vulkan/Render/da_far_lights.cpp`, shader `r3/da_far_light`), behind the haze and the depth of the scene. None of them lights anything.

**What is not the same as the object.** A script that gives a creature another look as it spawns makes it change its clothes
in those 0.3 seconds. Who has never been an object may have no weapon until its script gives it one. The route
back is the same way turned round. A creature whose model has no walk or no idle motion of the usual names is not shown.
Poltergeists are not either.

## Old particles

`particles.xr` and the loose files over it (`MODDING.md`, "Loose particle overrides") are read at the start as they
always were. An effect or a group that is played is written in the language of this document, with the modules
`classic_*`, and compiled as any other. What is kept:

- every action of the lists, in the order they have, with the same formulas and in steps of 33 ms;
- the draws, frames, sizes, colours in 255 steps, the alignment to the path and the planes, time limits, collisions
  and what is born and dies with them;
- groups: the times their effects begin and end at, `play` of the effects along, at the birth and at the death of a
  particle, and the soft or sudden stop;
- the names, and whoever plays them: `CParticlesObject`, `particles_object` of the scripts, the sections of weapons
  and anomalies, the hit effects of materials.

All 1521 effects and 611 groups of the game were compared with the old simulation over 32 runs each. What is new for
them: the wind of `[particle_wind]` (`dead_air_x64_wind.ltx`), the light of the lit blend modes, the fires, the budget
and the quality. An old effect has at most 65 536 particles and no limit of distance but `r__particle_dist`.

An effect without an end that nobody owns is not played, and the log says so; one that has been stopped and does not
end is removed after 15 seconds.

| Line of the log | |
|---|---|
| `* [effects] ... effects and ... groups of particles.xr, ... of them in loose files, ... broken` | what has been read |
| `! [effects] the file ... is left out: ...` | a loose file that does not read, and why |
| `! [effects] There is no effect '...': the action list of '...' has the action ... of ... of no type the game knows` | a broken action list, when the effect is asked for |
| `! Particle group '...' does not play the effect '...': ...` | a part of a group that is left out |
| `* [wind] particle wind: ...`, `* [fire] shader fire: ...` | how many effects take the wind and burn as gas |

## How it works

**From the text to programs.** The parser makes blocks and statements; the compiler runs the statements of each block
with values that are nodes of a graph instead of numbers (`Compile/Script.cpp`), so modules and functions are gone,
constants are folded and what is asked twice is worked out once. Then it asks backwards from what is drawn, told and
decided which numbers have to be kept; the rest is not computed at all. A block becomes a program of simple operations
on single numbers.

**On the processor** (`Run`) a program becomes machine code for eight particles at once when the processor has AVX2,
or is interpreted; both give the same bits. Programs that differ only in their numbers share one code. Particles lie
in pages of 64, a column for each number. The instances of an effect lie in folds of eight, and their own programs run
for eight at once.

**A frame** (`Play/Player.cpp`, `EffectStage`) is one stage of the frame's table after the camera
(`ENGINE_ARCHITECTURE.md`, section 3), on all threads. What was told on channels in the last frame is given out; each
fold weighs its instances (too far, out of sight, small), updates systems and emitters, then page after page the older
particles, the births of the spawners, those of the events, and the stages. A stage of pairs compares the boxes of
the pages with its reach before it looks at particles, finds who is near each particle, and then runs for eight at once,
each of which goes from one of its own neighbours to the next; pages hold what lies side by side, for the particles are
sorted along a curve through space as soon as they have mixed. In an effect with grids all emitters are updated and born before the
stages of all of them run, and the events of those stages are answered after them. An emitter that tells events goes
before those that hear them, wherever they are written; of two that hear one another the first one written begins. What was told, played and asked for stands in order at the end, whatever thread was faster.
`Show` then writes the records of what is seen: 64 bytes for a sprite, mostly in 16-bit numbers.

**On the video card** (`Card`) the same graph becomes a compute shader for each block. All particles lie in one buffer
in pages (a head of 16 words, then 64 for each number); the processor plans which pages are given to which instance
and learns some frames later how many still live. A phase of the frame (births, life, events, a turn of a stage, the
records of what is drawn, sorting) is one dispatch for each kernel over the list of all its pages. Sorted emitters go
through a radix sort by their depth; the draws are indirect, their numbers written by the card. When the answers of
the card are more than 16 rounds late, the time of its effects stands still rather than run ahead of what is known.
Memory nobody uses goes back after 128 rounds.

**Drawing.** Sprites and ribbons become vertices in one compute pass at the beginning of the picture
(`da_effect_sprites.cs`, `da_effect_ribbons.cs`), read by every pass that shows them; meshes are drawn by instances in
every view, from the skinned poses of `MeshPoses.cpp`; volumes are filled, lit through themselves
(`da_effect_volume_light.cs`), marched and laid over the picture in the forward stage. `r__gpu_log` shows them as
`effect_vol`, with what they cast.

**What volumes cast** (`EffectVolumes::cast`, `SmokeShade.h`) is made at the beginning of the picture, before anything
is lit:

- **The sun's shadow** is one map across the light, laid round the volumes that cast. `da_effect_volume_shade.cs` sends a
  ray through each volume for every texel its box covers and leaves the optical depth and the layer the smoke lies in: what
  stands before the layer towards the sun is not shaded, what stands in it by its share. Volumes behind one another on a
  line become one layer that has the depth, the middle and the spread of both. The map's texels stay on a lattice and
  change their size by half octaves, so a shadow at rest does not swim. A group of volumes wider than the map leaves out
  those that do not fit, the smallest in the picture first.
- `da_smoke_shadow.h` reads it: `sunmask` of `shadow.h`, where the clouds' shadow is read, for every surface and plant;
  `da_particle_light.h` for particles, rain and glass; the integration of the air; and the light of a volume itself, which
  asks at the place where its ray to the sun leaves its own box and so takes the others alone.
- **The air** gets the density in a grid over the view, a cell for 16 pixels a side and 64 slices
  (`da_effect_volume_air.cs`): VOLUMETRIC_LIGHT.md, section 2.

Without a volume that casts there is no pass and no memory: the map is a texel of zeros and its matrix puts every place
outside of it. The memory goes back 600 frames after the last one. The traced reflections and the traced light do not see
the shadow, the fine noise of `detail` is not in it, and the smoke takes nothing of the light of lamps on surfaces.

**Limits.**

| | |
|---|---|
| instances that play at once | 16 384 |
| particles of an emitter | 10 000 000 |
| ticks of a frame | 4 of 0.1 s at most |
| `user.` numbers of an effect | 64 |
| signals of an emitter | 32 |
| cells of a grid | 2 097 152, 1024 along an axis |
| calls within calls, blocks within blocks | 48, 64 |
| turns of a `for` | 64 |
| what is heard of one event on the video card in a round | 8192 |
| sounds that begin in a tick | 32 |
| lamps | 512 |
| models of a renderer | 16 |

**New modules** of the library stand in its files alone; the test `effects_library.every_module_plays` plays each of
them. A new kind of question to the world is a row in `Program/Functions.cpp`, a function of `World` and an answer in
`EffectsWorld.cpp`, and for the card a text in `Card/Kernel.cpp`.

## What is wrong

- **Nothing is there.** The log: `There is no effect '...'`, or the errors of the text with line and column. An error
  in a text is an error of the whole effect. A number of a line beyond the end of the file is a line of the file it
  uses.
- **It is there and not seen.** The window "Effects": does it play, has it living particles, is it in sight? "Bounds"
  shows whether the box holds what is drawn: a grid or a module of one's own in `by` may need `reach`, `margin` or
  `bounds`. Without `texture` a renderer draws nothing and says so once.
- **`! ... names no texture`** and nothing for a mesh: the setting is `models`, and a setting of a renderer that
  nobody knows is taken without a word.
- **`'...' is given to some only`**: a number is written under a condition and has no value from the birth. Give it
  one in `particle.spawn`.
- **It is thinner than it should be.** The pressure in the window; `r__effects_budget 0` takes it out of the question.
  Or `most` of the emitter is reached: the window writes both numbers beside its name.
- **It jumps when the camera turns to it.** It went on with few ticks or slept: `warm`, `unseen`, `lod = 0`.
- **It is dear.** `effects_list`, the dearest first. For grids the number of cells times `tick`; for particles `most`,
  stages of pairs with a great reach and `ray` in every tick.
- **On the video card only.** The same text with `target = processor` tells the two apart; the suite `effects_card`
  compares both number by number.
