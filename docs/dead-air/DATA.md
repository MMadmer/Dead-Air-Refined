# The data of the engine

The engine holds mechanisms. What decides how a thing behaves, looks, sounds and how long it takes stands in data, where a
module changes it without a build; and every state of the game has one owner. This document says what goes where.

## 1. One owner for every state

A state is what the game remembers: a relation, the hour, the condition of a thing, a setting, who leads a squad, whether a
window is open. It has one owner, which keeps it, changes it, saves it and answers what it is.

- Everybody else asks the owner at the moment of use. Nobody keeps a copy "for speed": what a frame needs often is made
  cheap to ask, or is handed on as an argument.
- A value computed from a state is not a second state while it is made anew from it. Where it has to be kept (a cache, a
  buffer of the card, an index), the owner keeps it, one place makes it, and every change of the source reaches it.
- A script asks the engine for what the engine owns, and the engine asks nobody for what it owns itself. Where the original
  scripts of Dead Air keep a table of their own, the functions of theirs that mods call stay, and answer out of the owner.
- A save holds a state once. The formats stay readable: a field that has become superfluous is still read and written as it
  was, from the owner's value.
- A constant is a state too: a number two files need is written in one of them, or in the data, never in both. The C++ and
  the shaders share `shaders\r3\shared\*.h`.

## 2. Data and mechanism

Data, out of the code:

- amounts of the game: damage, speeds, distances, heights, angles, times, chances, weights, thresholds, prices, counts;
- amounts of the look and the sound: colours, sizes, intensities, fades, curves, volumes, pitches, the pace of an animation;
- amounts of the work that is seen or felt: how far something is drawn, how many of it there may be, how often it is
  updated, how long it is kept;
- names of contents: sections, sounds, particles, textures, models, bones, motions, post-process effects, and every list of
  them;
- tables: what belongs to what, which case gets which amount, orders and priorities.

Mechanism, in the code:

- mathematics and physics as such: PI, a conversion of units, a half of a sum, the coefficients of a known formula;
- what the machine or a format demands: alignments, sizes of buffers and arrays, limits of an index, bit masks, versions and
  tags of files, sizes of groups of a shader, packing of a target; a count that is the size of an array in the code stays
  there, and the data of it is checked against it;
- protection of the arithmetic: EPS, a guard against a division by zero;
- neutral values: 0, 1, `false`, an empty name, "no limit";
- console variables: the variable is the owner, its default and its range stand where it is registered;
- identifiers: names of classes, commands, render targets, shader constants, keys of a config, nodes of a layout, ids of
  texts;
- protocols and addresses of services, and the conduct of the machine: threads, retries of a request, waits of the system.

A number with a meaning in the game goes out even when it is used once and nobody is known to want it changed. When it is a
part of a formula and has no meaning apart from it, it stays.

## 3. Where it stands

A property of one thing (this weapon, this monster, this anomaly, this weather) stands in the section of that thing, which
the game has already. What holds for all things of a kind, or belongs to no thing, stands in `configs\engine\<subject>.ltx`,
a file for a subject: `lightning.ltx`, `bleeding.ltx`, `grenade_throw.ltx`. The subject is what the numbers are about, not the
file of the code they came from.

```ini
; Lightning: where a discharge stands, how it looks and how it is heard. A pair is the least and the most of a roll.

[engine_lightning]
hidden_share = 0.4            ; of the discharges stays in the cloud
hidden_life = 0.6, 1.8        ; seconds
```

- A section begins with `engine_`; the name after it is the subject, and a second part where there are several:
  `engine_lightning_thunder`. A name belongs to one file.
- A key says what the amount is in words of the game, in lower case; its comment says the unit and what it does, in English.
  The file is ASCII with CRLF lines. Angles are in degrees unless the comment says radians, times in seconds unless it says
  milliseconds: the unit the code uses is the one to keep.
- Keys of one thing stand together; a list is one key (`a, b, c`) or a section of its own, a line for each.
- The configs `dead_air_x64_*.ltx` the engine had before are data already. They keep their names, their sections and the
  tolerance of their readers, for a mod may carry a copy of an older one.
- What a thing's own section may say too is asked there first, and the engine's table is the answer of a section that is
  silent: `READ_IF_EXISTS(pSettings, r_float, section, "recoil_back", g_recoil->back)`.

## 4. How the code reads it

`xrCore/Tuning.h`. A subject is a struct with a `Read`, and a table of the whole life of the program, in the file that uses
it (in a header only when several files do):

```cpp
struct Thunder
{
    float speed_of_sound;
    Fvector2 delay;
    void Read(const Tuning::Section& in)
    {
        in(speed_of_sound, "speed_of_sound", 1.f);
        in(delay, "delay");
    }
};
const Tuning::Table<Thunder> g_thunder{"engine_lightning_thunder"};
...
behind / g_thunder->speed_of_sound
```

- `ComposeGameConfig` lays every file of `configs\engine` over `system.ltx`, then the modules, then reads all tables: before
  anything of the game is made. A table is no answer earlier than that, so no other global is made out of one.
- A key that is missing, or stands out of the bounds given to `in`, is named and stops the start. The code has no value of
  its own to fall back on. Bounds are given where a value outside would break the program: an index, a divisor, a size.
- Reading a table is reading a member. In the inner loop of a hot path a value is taken into a local constant first.
- A name that is a `shared_str` in the table is compared as a pointer, and is made once.
- What was `constexpr` only for its value becomes a member; what the compiler needs (an array's size, a template's
  argument) stays.
- A module that links without the engine reads its tables the same way: `xrCore` has them. `GrizzlyShaders`, `GrizzlyPack`,
  `GrizzlyDelta` and `dead-air-setup` read no tables, so the code they use (`src/Layers/Vulkan/Shader`) has none.
- `GrizzlyTests` reads the tables out of this tree before every suite (`src/tests/engine_data.h`), so a test sees the
  values the game ships.

A script reads the same sections: `system_ini():r_float("engine_camp_talk", "pause")`, into a local of its own file, when it
starts.

## 5. What a module does

A module changes a key as it changes any other of the game's, with `configs\xms\*.ltx` or a `.ltxp`:

```ini
[engine_lightning]
hidden_share = 0.1
```

It never carries a copy of a whole file of `configs\engine`: the next version of the game adds keys to it.

`xms_why engine_lightning` names the module a value comes from. The tuning panel of the profiler changes a key in the running
game: the tables are read again at once.

## 6. What proves it

The suite `tuning`: every key in `configs\engine` is asked for by a table or stands in a section a script names, every
table finds its keys, and every section is the engine's own.
