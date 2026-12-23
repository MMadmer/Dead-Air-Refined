# The sound engine

`src/xrSound`: from a sound's name to what the speakers play. The module knows no game: the game tells it where the
listener is, starts and stops sounds, and hands it the level's collision. The words of the player's side of it - rooms,
muffling, ricochets, the streamer mode, screens and music - are in `MODDING.md`, the radio in `RADIO.md`.

## What mixes and places the sound

**OpenAL Soft mixes, places and puts out; the engine works out what reaches the listener.** One library does all that
has to run at the rate of the device - the voices, resampling, headphones (HRTF), every layout of speakers, the room
effects, the limiter, the device itself -, and the engine keeps what only it can know: what stands between a sound and
the listener, how it goes around it, what room both are in. The other candidate was Steam Audio (Valve, Apache 2.0,
4.8.1), a library of spatial processing to be put on top of a mixer.

| | OpenAL Soft 1.25 and the engine's propagation | Steam Audio on top of a mixer |
|---|---|---|
| Headphones | HRTF of its own for every voice, other sets of it as files; on by itself when the system reports headphones | HRTF for every voice, a slightly richer choice of sets (SOFA files) |
| Stereo | panning with the energy kept, or UHJ | panning |
| 5.1, 7.1 | every speaker of the layout the system reports, 7.1.4 too, with the distances of the speakers and a bass split | panning or ambisonics decoded up to 7.1, by hand into a mixer that has to be there |
| Device, following the system's, unplugged and back | in the library, the device changes without the sources noticing | none: a second library has to do it |
| A voice, of one core | 0.04 %, on speakers and in headphones (below) | an effect object of its own fed blocks of one fixed size from a callback of ours: a further buffer of latency |
| Occlusion and diffraction | the engine's: rays of its own collision tree, materials included, and the paths of the navigation graph | rays through callbacks into the engine's tree; paths over probes that are baked for a level beforehand |
| Doors, voxel terrain that is dug, wrecks | what the engine's collision holds this frame | instances of rigid meshes only, built again from triangles for everything else |
| Reflections | one shared reverb whose parameters come from the geometry around the listener | convolution traced in real time, on threads of its own |
| Linux | the same library, on every system it knows | the same |

What Steam Audio would add is traced reflections and baked paths; both ask for a level that does not change or for
threads the frame needs, and a mod's level of 2009 has no probes. Its rays would be the engine's own rays anyway. So
nothing of what it does well is out of reach, and what it lacks - a mixer and a device - is half of the work.

**What a voice costs**, measured with `GrizzlySound` (48 kHz, one thread, the listener turning, the best of three runs),
in milliseconds of the processor for a second of sound:

| Output | nothing plays | 64 voices | 256 voices | 64 voices and a room |
|---|---:|---:|---:|---:|
| Stereo | 10 | 37 | 109 | 45 |
| Headphones (HRTF) | 22 | 52 | 127 | 57 |
| 5.1 | 12 | 40 | 110 | 53 |
| 7.1 | 12 | 41 | 113 | 51 |

The mixer works on the thread of the device, never on the game's. The engine's own share - 256 sounds that play,
followed 60 times a second - is 5 ms of that second, less than a tenth of a millisecond a frame. What is bounded is the
number of voices that sound, not of sounds that play.

## The parts

| Part | Files | What it does |
|---|---|---|
| `SoundDevice` | `SoundDevice.{h,cpp}` | the output: opened with explicit settings, follows the system's device, comes back to the chosen one, offline a mixer that is asked for its samples |
| `CSoundRender_Core` | `SoundRender_Core.{h,cpp}` | one update and one render a frame, the sounds by name, who gets a voice, the listener's room |
| `CSoundRender_Emitter` | `SoundRender_Emitter.{h,cpp}` | one playing of a sound: where in the sound it is, how loud it reaches the listener, when the NPCs hear it - with a voice or without |
| `CSoundRender_Target` | `SoundRender_Target.{h,cpp}` | a voice: one source of OpenAL |
| `SoundCache`, `SoundStream` | | the samples of a voice: a short sound decoded whole and shared, a long one in blocks |
| `SoundCatalog`, `SoundFile` | | what a file says of itself, kept between runs; the Vorbis reader |
| `SoundEffects` | `SoundRender_Effects.{h,cpp}` | the reverb of the room and the filter of the walls (EFX) |
| `CSoundRender_Scene` | `SoundRender_Scene.{h,cpp}` | the emitters of a level or of the menu, occlusion and the room by the level's collision |
| The streamer mode | `SoundRender_Rights.cpp` | which sounds may play in a broadcast |
| The loading screen's music | `da_thread_music.cpp` | a thread and a context of its own on the same device |

**One frame.** `update` (main thread): the device and the player's choice of it, every emitter moves on, the most
important sounds without a voice take one, the room glides, the sounds the NPCs hear are told. `render` (a task beside
the renderer's): all of it goes to the mixer between two calls that make it be heard together. Nothing in either waits
for a disk, a decoder or the device; the NPCs' sound players start and stop sounds from tasks of their own at the same
time, so voices are changed under `voices_lock`.

**Time.** The place of an emitter is kept in seconds of the sound itself and moves by the clock of the game times its
speed, also without a voice: a sound that comes back into earshot goes on where it would be. A voice that waits for its
first samples holds the emitter still, and a stream that ran dry in a long stall tells it where it goes on, so what is
heard and what the emitter believes never drift apart.

**Voices.** `snd_targets` (256) of them. An emitter asks for one while it is audible: louder than a hundredth of the full
scale by its own numbers - the player's volume makes everything quieter alike and hides nothing -, and within its
greatest distance. When all are taken, the least important of the sounding ones gives its voice to a more important one:
importance is the volume at the listener times the priority the game gives.

## The samples

- **A sound of 3 seconds or less is decoded whole, once**, by a task, into 16 bits with a dither, and every voice that
  plays it uses that one buffer; the mixer loops it by itself, to the sample. `snd_cache_size` (96 MB, 64 to 512) bounds
  them: over it, those not played for longest go until a tenth of it is free. A sound that plays is never one of them.
- **A longer one, or a chain of a sound and its tails, is streamed**: ten blocks of a tenth of a second in floats, kept
  full by a task. The first is heard as soon as it is decoded; the second of sound behind it is longer than any stall of
  a frame.
- **Nothing is decoded ahead of the first play.** A short sound takes a worker a few milliseconds, less than a frame,
  and a level names several thousand sounds of which an hour of play uses some hundreds: decoding at the name would cost
  more memory than the budget holds and evict what is played.
- Channels: one is a sound in the world, two are a flat one - its position is ignored. More are refused by name in the
  log, as are a file without length and one that is no Vorbis.

## The catalog

`<app data>\cache\sounds.bin` keeps what is told by a sound's header - rate, channels, length, the distances, the volume,
the type and the range of the NPCs' hearing from the comment -, by the file's name, checksum, size and time. A header
takes a third of a millisecond to read and a level names thousands of sounds; with the catalog a sound is named without
being opened, and a start of the game opens only what is new. The file is derived: deleted, it is
made again; another version of the format or a wrong checksum is no file. It is written by a task when nothing new has
come for ten seconds, and at the end. There is no search of all sounds in the background: each is read when the game
first names it, and most never are.

A module's description of a sound (`.sndasset`) is laid over what the catalog answers, so it is never kept in it.

**The parameters in the comment**: a version (1 to 3), the least distance (full volume up to it), the greatest (silent
past it), the volume, the type for the NPCs, how far they hear it. `level` files of the same name win over the game's.

## The device and its options

| Command | |
|---|---|
| `snd_device` | the output by the name the menu shows; `system_default` is whatever the system plays on, whenever it changes. Takes over while the game runs. One that is away is stood in for by the system's until it is back, and stays the player's choice |
| `snd_headphones` | `headphones_auto` asks the system, `headphones_on`, `headphones_off`: Options, Sound, Headphones |
| `snd_restart` | the output opened anew |
| `snd_efx` | rooms and muffling |
| `snd_targets`, `snd_cache_size` | the voices, the memory for decoded sounds |
| `snd_volume_eff`, `snd_volume_music` | |
| `snd_acceleration`, `snd_use_float32`, `snd_precache_all` | taken from older configurations, change nothing |

The mixer runs at the rate of the device, with its limiter on. What is no place in the world - the interface, music, a
weapon in the player's own hands - goes to the front speakers as it is, never through the filters of a head: two
channels each to its own, one channel to both, or nearer to one side when its position names one, as loud as a sound of
the world from there. Rooms
are heard on what sounds in the world, the player's own weapon included; music and the interface are in none. A user's
`alsoft.ini` still overrides the library's own settings.

A change of the output, the player's or the system's, is made by a task while the sounds go on; the frame does not wait
for it. A game that starts on a computer with no output at all stays silent until its next start.

## The check without a device

The engine's own emitters, voices and mixer play a scene written as text into a recording, and the recording is measured:
no device, no window, no game, the same samples at every run. It is how a change of the sound engine is proved.

    GrizzlySound check src\tests\data\sound
    GrizzlySound play  src\tests\data\sound\wall.ltx --output 7.1 --wave <folder>
    GrizzlySound list  weapons\ --game "<game>\fsgame.ltx"

`GrizzlySound` (`src/utils/GrizzlySound`, `cmake --build ... --target GrizzlySound`) is a program of a few modules, a
matter of seconds to build. `check` plays every scene twice, wants the same samples both times and what the scene expects;
the suite `sound` of `GrizzlyTests` does the same (`src/tests/sound_tests.cpp`). `list` prints a row for every sound of a
game with its length, parameters, loudness and peak; it writes nothing into the game.

**A scene** (`src/tests/data/sound/*.ltx`; the test sounds are made by `tools/qa/sound/make_test_sounds.py`):

| Section | Keys |
|---|---|
| `[scene]` | `seconds`; `output` headphones, stereo, quad, 5.1, 7.1; `rate` (48000); `step` seconds of a frame; `hitch` = when, how long a frame takes that long; `room` on for the reverb and the muffling |
| `[listener]` | `position`, `velocity`, `direction`, `turn` in degrees a second to the right |
| `[sound]`, `[sound.<name>]` | `file`, `tail`; `start`, `stop`, `fades`; `position` (without one the sound is flat), `velocity`; `flat`, `looped`, `music`; `volume`, `speed`, `from` seconds into the sound; `count` and `radius` of a circle of them |
| `[wall]`, `[wall.<name>]` | `from`, `to`: two corners of a solid box |
| `[expect]` | below; every key may be followed by a point and a name |

| Expectation | Value |
|---|---|
| `loudness` | LUFS, within |
| `peak_below` | the true peak in dB |
| `starts` | how many times a sound begins |
| `start` | seconds, within |
| `level` | from, to, a speaker or `all`, the least and the greatest dB |
| `balance` | from, to, `all`, the least and the greatest dB the left is louder than the right |
| `step` | from, to, `all`, the least and the greatest step between two samples: a click is a large one |

**What is measured** (`src/tests/sound/SoundMeter.cpp`): integrated loudness by EBU R 128 with its two gates and the
loudest 400 ms (ITU-R BS.1770-4, the filters worked out for any rate), the true peak at four times the rate, the level of
each channel as a whole and in ten octaves, when sounds begin. The meter has tests of its own against signals whose
numbers are known.
