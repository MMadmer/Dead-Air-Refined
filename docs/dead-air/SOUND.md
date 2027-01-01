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
| Occlusion and diffraction | the engine's: rays of its own collision tree, materials included, and paths that grow through the level's openings while it is played | rays through callbacks into the engine's tree; paths over probes that are baked for a level beforehand |
| Doors, voxel terrain that is dug, wrecks | what the engine's collision holds this frame | instances of rigid meshes only, built again from triangles for everything else |
| Reflections | four reverbs at a time - the room of the listener and those of the loudest sounds in other rooms -, measured by rays from wall to wall | convolution traced in real time, on threads of its own |
| Linux | the same library, on every system it knows | the same |

What Steam Audio would add is traced reflections and baked paths; both ask for a level that does not change or for
threads the frame needs, and a mod's level of 2009 has no probes. Its rays would be the engine's own rays anyway. So
nothing of what it does well is out of reach, and what it lacks - a mixer and a device - is half of the work.

**What it costs**, in milliseconds of the processor for a second of sound (`GrizzlySound play` and the suite `sound_bench`,
a Dev build, 48 kHz):

| What plays | The engine | Its longest update | The mixer |
|---|---:|---:|---:|
| 256 voices in stereo | 1.8 | | 46 |
| 256 voices in headphones (HRTF) | 1.7 | | 51 |
| 256 voices in 5.1 | 1.7 | | 47 |
| 256 voices in 7.1 | 1.7 | | 49 |
| A fight at 5 metres | 1.1 | 0.08 | 35 |
| A base by day | 1.0 | 0.09 | 48 |
| A laboratory underground | 1.3 | 0.16 | 35 |
| A swamp in the rain | 1.2 | 0.10 | 43 |
| The same under a roof | 1.6 | 0.11 | 54 |

The library mixes on the thread of the device, never on the game's. What is bounded is the number of voices that sound,
not of sounds that play.

## The parts

The game's side knows sounds; the mixer's side knows voices. The parts of the first table run on the game's threads, those
of the second on the mixer's, and the second alone speaks to OpenAL.

| The game's side | Files | What it does |
|---|---|---|
| `CSoundRender_Core` | `SoundRender_Core.{h,cpp}` | the sounds by name, one update a frame, who gets a voice, the listener's room, the choice of the device, whose music plays |
| `CSoundRender_Emitter` | `SoundRender_Emitter.{h,cpp}` | one playing of a sound: where in the sound it is, how loud it reaches the listener, when the NPCs hear it - with a voice or without |
| `CSoundRender_Scene` | `SoundRender_Scene.{h,cpp}` | the emitters of a level or of the menu, and its geometry |
| `SoundGeometry` | `SoundGeometry.{h,cpp}` | the walls and what moves among them as a sound meets them: what each lets through, swallows and scatters |
| `SoundPath` | `SoundPath.{h,cpp}` | the way of one sound: through the walls and round them |
| `SoundRoutes` | `SoundRoutes.{h,cpp}` | the ways to the listener through rooms, doors and windows, for all sounds at once |
| `SoundRooms` | `SoundRoom.{h,cpp}` | what a place answers to a sound, measured or authored, and which four are heard |
| `SoundSky` | `SoundSky.{h,cpp}` | how much of the open air comes in to the listener from each side, and the roof over him |
| `SoundBands`, `SoundAir`, `SoundWind` | `SoundAcoustics.h` | decibels in three bands, the air, the wind |
| `SoundSelection` | `SoundSelection.{h,cpp}` | which of the sounds that ask for a voice get one |
| The streamer mode | `SoundRender_Rights.cpp` | which sounds may play in a broadcast |
| `SoundEvent` | `SoundEvent.{h,cpp}` | a sound made of several that follow the numbers and the moments of a thing |
| `SoundMixTable` | `SoundMixTable.{h,cpp}` | the table of the mix: the buses, the player's volumes, where on him his own sounds are |
| `SoundRules` | `SoundRules.{h,cpp}` | the table of the rules: how every kind of sounds is heard, and which kind a sound is of |

| The mixer's side | Files | What it does |
|---|---|---|
| `SoundMixer` | `SoundMixer.{h,cpp}` | the thread `Sound`: takes the game's frames, gives sounds their voices, keeps the streams full |
| `SoundVoice` | `SoundVoice.{h,cpp}` | one source of OpenAL: starts, fades, pauses, what the source is told |
| `SoundMusic` | `SoundMusic.{h,cpp}` | the music of the menu and of the loading screens |
| `SoundFilms`, `SoundFeed` | `SoundFilms.{h,cpp}`, `SoundFeed.{h,cpp}` | the sound of films, which is decoded beside their pictures and fed to the mixer |
| `SoundMix` | `SoundMix.{h,cpp}` | what the buses make of the sounds on them: volumes, who steps back for whom, the ceiling |
| `SoundLevels` | `SoundLevels.{h,cpp}` | how loud a sound is, fiftieth by fiftieth of a second, measured as it is decoded |
| `SoundCache`, `SoundStream` | | the samples of a voice: a short sound decoded whole and shared, a long one in blocks |
| `SoundEffects` | `SoundRender_Effects.{h,cpp}` | four reverbs and the filters of a voice (EFX) |
| `SoundDevice` | `SoundDevice.{h,cpp}` | the output: opened with explicit settings, on the device `xrDevices` names ([`DEVICES.md`](DEVICES.md)), offline a mixer that is asked for its samples |

`SoundCatalog`, `SoundFindings` and `SoundFile` serve both: what a file says of itself and what is found in its samples,
kept between runs; the Vorbis reader.

**Between the two** goes one thing, `SoundFrame`: where the listener is, the room, the volumes of the buses, the dynamic range, and for every voice what it
plays and how it is to be heard: on which bus, from where, how large, how loud, with which highs, and how much of it which room gets. It is a whole picture, not a list of changes: the latest one counts, a missed one is
missed by nobody, and until there is another everything sounds on as it says. Three of them go round under a lock that
is held for a swap of pointers, so neither side waits for the other. Back comes `SoundMixer::Report`: for how long a
voice has stood still, and the counters. Pausing, stopping and the end of a level's scene are told at once, without a
frame.

**One frame.** `listen` (the camera's phase): where the player listens from, and the sound events that play turn the
numbers they were told into the volumes and speeds of their loops. `update` (beside the renderer): every
emitter moves on, those that are due look for their ways side by side on the job system, the
rooms glide, the voices are given out, the mixer gets its frame, the sounds the NPCs hear are told.

What plays is under one lock, `update_lock`: the NPCs' sound players start sounds from tasks that run side by side, and
the main thread may pause them while the update runs. Who holds the clock of the game and its sounds stands in one list
(`pauseMngr`, `xrCore/FTimer.h`): each claims them under a name of his own through `Device.Pause` and lets go of his own
hold alone; a sound keeps nothing but when it began, and is held by whoever has come after. The update takes it twice, each time for as long as it goes through
the sounds once. In between it casts its rays - by the places the sounds and the listener had at its beginning - under
`world_lock`, which is of the scenes and what stands in them and is wanted by a level that loads, never by a sound that
starts. Whoever hears a sound is told when both are free. Whoever needs both takes `world_lock` first.

**The mixer's thread** looks every ten milliseconds, every four while something fades, and at once when a frame comes or
a sound is decoded. It is why a sound goes on through whatever the game does: a level loads for twenty seconds without a
frame, and what plays plays on.

**Again.** A sound that is played while it plays begins again as a playing of its own (`CSoundRender_Emitter::follow_on`):
its place, volume, range, speed and size stay as the game has set them, whether it is looped too, and everything else is
as at any beginning - it asks for a voice, is on its way for as long as the distance takes, and the world hears it anew.
What the last playing has sounded by then is heard to its end.

**One after another in one sound.** Up to two sounds follow a sound without a gap (`ref_sound::attach_tail`). One added
when both places are taken gets that of the one played the longest ago, so a list may go on for as long as somebody adds
to it; all of it is as much louder as its first sound.

**Time.** The place of an emitter is kept in seconds of the sound itself and moves by the mixer's clock times its speed
and the game's time factor, also without a voice: a sound that comes back into earshot goes on where it would be. What a
voice stood still for - its first samples, a stream that ran dry - it reports, and the emitter takes it off, so what is
heard and what the emitter believes never drift apart. A sound that is to begin later is handed over a tenth of a second
before its time and begins by the clock of the device, to the sample, whatever the frames are; two sounds told to begin
together do. A paused sound, or one whose speed is below a hundredth, stands still in silence.

**Voices.** `snd_targets` (4 to 256) of them, and sixteen more for what fades out while others are in its place.

- A sound asks for a voice while it is audible: louder than a hundredth of the full scale by its own numbers - the
  player's volume makes everything quieter alike and hides nothing -, and within its greatest distance. One that went
  out of hearing asks again 3 dB above the limit, or at 97 % of the distance. Both limits are those of the sound as the
  wind leaves it.
- When more ask than there are, the most important get them. Importance is the volume at the listener times the priority
  the game gives; a short sound loses half of it towards its end, a paused one has none. Who has a voice counts 3 dB
  more and keeps a new one for 150 ms at least, and of two alike the older goes first: voices do not go to and fro.
- Of what falls and rolls no more than 12 sound at once, of the steps of others no more than 16 (`SoundSelection::MOST`),
  whatever room there is: more of them are a noise, not more sounds.
- A short sound (below) that got none when it mattered stays out; a long or looped one comes in when there is room.
- Nothing begins or ends with a step in the wave. A voice that is taken, stopped, paused or moved within its sound fades
  for 30 ms, one that begins halfway fades in. Only a sound that ends by itself is heard to its last sample.
- What the NPCs hear does not depend on voices.

**The music** of the menu and of the loading screens (`ISoundManager::play_music`) belongs to no scene and to no frame: a
list plays for whoever asked last. The list that plays already goes on where it is when it is asked for again, another
one takes over by a crossfade of 0.8 s, and `keep_music` hands what plays on to the next owner: the menu's music plays
through the load of a level unless a module's loading screen has its own. The menu asks for its music as its window is made and
begins it once it has been in the picture (`CMainMenu::BeHeard`), the world under it with it. The next track of a list begins at the very
sample the last one ends at. A pause of the game that is older than the music does not hold it. It is on
the bus `music`.

**A film** of a loading screen (`xrEngine/da_media.h`, `CDaMediaSource::OpenFilm`) is heard like the music: on the same
bus, from no place, through the same device, dynamic range and ceiling, held when the music is. Its own thread decodes
the picture and the sound (`xrCore/Platform/VideoFile.h`) and puts the samples into a `SoundFeed`
(`ISoundManager::play_film`), a second of them at most, brought to two channels; the mixer takes them from there block by
block and says how far the listener has come, with the time the device itself takes. The picture goes by that and by no
clock of its own, so it waits when the sound does. A loop is as long as the file says, for both. When the film goes, its
sound fades out in a quarter of a second from what is decoded already. Four films are heard at once, a fifth is silent.

## From the sound to the listener

Everything here is worked out by the engine and told to the library as numbers of a source; the library's own model of
distance is off. Losses are decibels in three bands (250 Hz, 1250 Hz, 5 kHz), and a voice is told a gain and a gain of
the highs that say the same.

**Distance.** A sound has its full volume up to the least distance of its file, gets quieter past it as fast as its rule
says (`falloff`), and goes out over the last tenth of the greatest distance instead of being cut there. Its rule holds
both distances between bounds ("The rules").

**Size.** What sounds is a ball, not a point: the owner says its radius (`ref_sound::set_size`), else its rule does: a
share of the least distance, a twentieth and no more than half a metre where it says nothing. Near it the sound comes
from a broad side, inside it from everywhere, and nothing that goes past the ear jumps from one to the other.

**The air** swallows by ISO 9613-1, the highs first: at 100 m and 15 degrees 5 kHz loses 3 dB, at 500 m it is gone. Its
temperature and humidity are the weather's (`ISoundManager::set_air`). **A sound is on its way**: past 10 m it begins
later by the rest of the distance at the speed of sound, and one that stops is heard to stop as late; nearer, what is
done is heard as it is done. One that is stopped before it has come is over for the game and for whoever hears it there,
and the listener still hears as much of it as it sounded. Lightning is therefore heard after it is seen without the game counting anything. **What
comes nearer sounds higher** (Doppler), by the distance itself, the listener's own motion included: from 3 m/s on, whole
from 12 m/s, so walking detunes nothing, and what is put somewhere else does not howl.

**The wind** carries what comes with it and thins what comes against it ("The wind", below).

**Through the walls.** A ray from the listener to the source collects every face it meets; a wall takes what its
material says of a sheet of it (`GameMtlLib.cpp`: absorption, transmission and scattering by the material's name), and
6 dB more with every doubling of its thickness past a quarter of a metre. Of a large source several points are looked
at, one more at every look. `[engine_sound_walls]` of `configs\engine\sound_walls.ltx` bounds the loss: however thick the walls, no more than two and a half
times the decibels of `[sound] occlusion_scale` and the highs of `snd_occlusion_hf` go, so that somebody behind a wall
is still there. Passable materials - a crown, a bush, an invisible wall - are nothing. What the level's author drew to muffle (`level.som`) counts
for the volume as before.

**Round them.** While the straight way is blocked, a way by two corners is looked for: points on either side of what
blocks it, beside the straight line and along the wall, near ones first, to the sides more than up. A way that is found
is kept, tried again at every look and drawn tight like a string, so it settles on the edge of the door or of the wall;
a shorter one takes its place. Bends cost by their detour (Maekawa), the longer way costs what the distance does, and the
sound is heard from where the way comes in, as far as more comes round than the walls really let through. A look of a new
sound tries 48 ways, a later one 6.

**Through the rooms between.** Where two corners are not enough or take too much, a tree of points answers that grows from
the listener through doors, windows and along corridors, each point in plain sight of the one before (`SoundRoutes`): at
most 256 points and 80 m of way, six new ones tried and eight old ones looked at in a frame, more after a door has moved.
It goes along with the listener. The way from the point a sound sees is drawn tight, every bend of it counts, the
sharpest whole and the others by a third, and the sound comes from the last door on it.

**What moves.** The game tells the scene of the doors, cars and large things near the listener ten times a second
(`ISoundScene::set_obstacles`, `sound_obstacles.cpp`): all of them within 40 m, as boxes with a material, each under a
number of its own, by which the engine tells what has moved from what the listener has walked up to or away from. The
nearest 48 count. A door that shuts muffles, and the ways and the rooms are looked at anew; walking past what stands
still forgets nothing. A sound that goes with an object, or with a bone of it, is told so once where it starts
(`carry_sound`, `carried_sounds.cpp`) and is moved every frame, however seldom its object thinks: what comes nearer in
steps would howl. The voices of creatures go with their own frame (`CSoundPlayer`).

**Rooms.** Sixty-four rays leave a place in all directions and go from wall to wall up to eight times, losing what each
material swallows and scattering as it says; out of when and from where the energy comes back - and of what goes out
through the openings - come the level, delay and direction of the early reflections, the reverberation, its length in the
lows and highs. The listener's room is measured anew when he has gone three quarters of a metre, and glides; a zone with
a room of its own (`level.snd_env`) stands in for it. A sound in another room is heard with that
room's reverb too, coming from the opening it is heard through: the three loudest such rooms sound beside the listener's.
Ninety-six places are remembered.

**The open air.** Rain, wind and the weather's random sounds have no place of their own (`sm_OpenAir`): a hundred rays in
turns ask how much of each of six sides, and of the sky overhead, is outside - open to the sky, whether at the end of the
street or in the next yard -, and what the walls let in of the rest. Such a sound is as loud as its side is open and comes
from the middle of what is open there: the window, the door. The sounds of weather go through it by themselves. A level
under the ground, which has no sky, muffles nothing of the kind; one with a voxel terrain always has a sky.
`ISoundManager::roof` tells the game what is over the listener; the rain on it is the game's sound (`RainSound.cpp`), a
sheet of metal drums, concrete is nearly silent.

The rain is six sounds of one recording, a side each, and the rain on a roof three of another, so in rain up to nine
voices are taken by the weather. Their rule has `shared`: a recording is decoded once, by a task as the rain begins, and
the sides read the same samples, each at a place of its own - a minute of one channel is 5 MB of `snd_cache_size`, held
while it rains. A swamp in the rain takes the mixer 43 ms of a second, 54 under a roof (the table above).

**What it costs is bounded.** An update looks for the ways of 40 sounds at most, four to a job. Those that begin go
first, the loudest before the others, and 24 of them try many ways; 16 places are kept for the sounds that have looked
before. When more begin at once, the rest are heard through what stands on the straight line, one ray each, until it is
their turn. How often a sound looks goes by its distance: every 0.08 s within 15 m, every 0.3 s far away.

What is asked all the time goes by time and not by frames (`SoundPace`), so that 240 frames in a second cost what 60 do:
the tree of ways through the rooms tries 375 new points and looks at 500 old ones in a second - 2,000 and 3,000 for a
moment after a level begins, the listener is put elsewhere or a door moves, a quarter of it once nothing has changed for
three seconds -, the rooms send out 1,000 first rays each way, the open air 875, and 220 while the listener stands.

`rs_stats` shows the last update and the longest of the last second, the sounds that looked and the rays of the rooms, the
tree and the open air ("Ways, rays"), and the same two times of the mixer. What
an update costs in nine places of the game is in the table above: a tenth of a millisecond, on the thread beside the
picture and its jobs.

**Near, far and after.** A recording is made next to a weapon in some open place, and there it is right. What it is
beside that is data, `dead_air_x64_sounds.ltx`: one section for shots, one for explosions, played over every weapon and
explosive of the game and of a module without a word of theirs (`SoundLayers.cpp`). Far away the own recording goes out
and one that was made far away comes in; in the open the country answers, more the more of the sky is over the shot, and
not where the recording brings an answer of its own; under a roof the recording ends before the answer of the open place
it was made in, and the measured room answers. The layers are pieces of recordings the game has (`SoundPart`: where a
piece begins, how long it is). Which section it is the rule of the sound says (`layers`): a shot through a silencer has
none. A weapon that is made of layers itself (`snd_1_layer`) or names another section has said it all.

What NPCs hear is none of this: they hear a sound when it is made, by the rules of `NPC_AI.md`.

## The wind

The wind is slower at the ground than above it. A sound that goes with it is therefore bent down and passes over what the
ground takes; one that goes against it is bent up, and past some fifty metres the listener stands in a shadow that only
the unrest of the air lets some of it into. So a howl from upwind is near and one from downwind is thin, and where the
wind comes from is to be heard. `SoundWind` is the one term for it, in the three bands of every loss, and in still air
it is nothing: every volume is what it is without it.

    loss = most(with or against) * (1 - 20 h / d) * (1 - exp(-(|v| - 0.35) / 1.4))

- `v` is the part of the wind that blows along the way from the sound to the listener, in metres a second. Below 0.35 it
  changes nothing, so a wind that turns across the way passes through nothing at all on its way from one to the other.
- `d` is as much of the way as lies under the open sky, and `h` the height that part runs over the ground, 2.5 m at the
  least. Nothing happens before 20 h, which is 50 m for whoever stands on the ground; at 100 m it is half of the most, at
  200 m three quarters. A helicopter 80 m up has none of it nearer than 800 m.
- The most, in decibels at 250 Hz, 1250 Hz and 5 kHz, is a gain of 3, 4 and 5 with the wind and a loss of 6, 10 and 12
  against it.

**Where it comes from.**

- The bands and the speeds are those of the CONCAWE model of noise in the open ([report 4/81][concawe], section 4 and
  appendix II), which was measured in winds up to 7 m/s. In air that is neither stable nor unstable its meteorological
  term is nothing for a component of the wind within 0.5 m/s, and past 3 m/s it is whole. Far away it makes, at 250 Hz,
  1 kHz and 4 kHz, 6, 12 and 8 dB of loss against the wind and 6, 5 and 7 dB of gain with it; at 200 m between a half and
  nine tenths of that. The report has the wind at 11 m; at 2.5 m over the ground of the Zone the same wind is two thirds
  as fast, so 0.35 m/s stand for its 0.5, and at its 3 m/s seven tenths of the most are reached: where the report steps
  from category to category, the term goes on smoothly.
- What the report gains with the wind is mostly what the ground had taken in still air. A sound of the game loses nothing
  to the ground in still air, so it gains less here. Of the loss the highest band has a little more than was measured: a
  shadow is the deeper the higher the tone.
- The distance goes by the meteorological term of ISO 9613-2 (1996, section 8), which is nothing up to ten times the
  heights of both ends together and grows as `1 - 10 (hs + hr) / d` from there. Shadows are known to begin some 50 m
  from a source at the ground and to take 20 to 30 dB at their deepest ([L. Hannah, New Zealand Acoustics 20/1][hannah]);
  the game stops well before that, so that a shot against the wind is thin and not gone.

**The wind it goes by** is that of the wind service (`WindFrame::SteadyBreeze`, 2.5 m over the ground), gusts and lulls
included; the game tells it once a frame with the air (`ISoundManager::set_air`). A way of some hundred metres lies
across many tongues of the field of gusts, so the one at the listener's place is left out. The sound engine follows it in
three seconds: a gust is heard to bring a far sound nearer, and nothing warbles.

**What lies in the wind** a sound finds out with the looks for its way (`SoundPath`). Eight places in a row along the
straight way are asked whether anything is over them and how far the ground is under them: all at the first look, one at
every further one, two rays each at the most. The part of a way in a house, in a tunnel or in the ground is out of the
wind; a level without a sky has none, and neither has a sound nearer than 50 m: for them, and in still air, no ray is
cast. The corners of a way round are too near to the straight line to matter at such a distance.

**How far a sound carries** goes with it. A sound that the wind makes louder has its greatest distance farther out by as
much as it is louder, by a half at the very most; against the wind the distance stays, and the sound falls below the
limit of hearing sooner. A sound that only the wind could bring into hearing looks for its way before it is given up.
No sound is louder for the wind than it is beside its source.

**What has no wind.** The sounds of the weather and the ambience of the world, which come from everywhere; everything flat;
and what has `occlusion = 0` in its rule, the beds of places. The delay of a sound is that of still air: a gale changes it
by three hundredths. **The NPCs hear as they did**: how far a sound reaches them is a rule of the game, on which stealth
and the scripts of mods rest, and no wind changes it.

[concawe]: https://www.concawe.eu/wp-content/uploads/rpt_81-4ocr-2004-01264-01-e-1.pdf
[hannah]: https://www.acoustics.org.nz/sites/www.acoustics.org.nz/files/journal/pdfs/Hannah_L_NZA2007_b.pdf

## The mix

`configs\dead_air_x64_sound_mix.ltx` is the one table of it, read once as the game starts, before the sound engine. A
module changes it and adds to it by a mix of its own, `gamedata\sounds\**\*.sndmix` (MODDING.md, "The mix of a module"),
whose rows go over the table in the order of the modules, or by a patch (`#file dead_air_x64_sound_mix.ltx`). The words
of every section are explained in the file.

**Buses.** Every sound is on one: `voices`, `radio`, `interface`, `weapons`, `body` (what the player wears, handles and
walks on), `inner` (what is in his head), `creatures`, `surfaces`, `ambience`, `score` (music the scripts play as a
sound), `vehicles`, `world` for the rest, `music`, or `menu` for the music of the main menu, the menu over the game and
the loading screens. All but the last two belong to `effects`. Sixteen at most, each after the one it belongs to. Which
one a sound is on is said, the first that says anything winning, by

1. whoever plays it (`ref_sound::set_bus`),
2. the module's description of the sound (`bus = "voices"` in its `.sndasset`),
3. its rule ("The rules").

A sound of type `st_Music` is always on a bus of the music, any other never; without a word of anybody it is on
`effects`. What stands in for a copyrighted sound is on that sound's bus.

**A volume** is the product of the table's (`volume`, decibels), the player's for this bus (`slider`) and those of the
bus it belongs to. `snd_volume_eff`, `snd_volume_music` and `snd_volume_menu` stand at the three roots, so with the new
volumes at their full, where they are at first, everything is as loud as it was; the volume of the menu is that of the
music for a player who has not set it yet. A script of the game that turns the effects or the music down holds them
(`xrSound/VolumeHold.h`): the player's number stays what it is, in the options and in `user.ltx`. A change is a glide of a tenth of a second. A bus says besides
how much of the rooms is heard on its sounds, in the world (`room`) and without a place in it (`flat_room`), and how much
one playing may differ from the next in pitch and level (`vary_pitch`, `vary_level`): what is drawn goes by the number of
the playing and is the same at every run of a scene. A looped sound does not vary.

**What steps back for what.** While the buses of `by` are heard - their sounds added up, by the loudness the ear gives
them (ITU-R BS.1770) -, those of `of` go down: from the loudness `from` on, all the way at `full`, by `amount`. Speech
takes 4 dB off music, radio and ambience, and 5 dB more off a radio when somebody talks close by; shots take 6 dB off
ambience and radio.

**The mixer hears ahead.** The levels of a sound are measured when it is decoded - loudness and true peak, between the
samples too, in slices of a fiftieth of a second -, so 30 ms before a shot is heard the mix knows what it will be. What
steps back is down when the shot begins, and so is the mix as a whole, if the shot would lift the wave over the ceiling
of the range: peaks that have nothing to do with each other are added like noise, the highest counts whole. It goes down
at once and comes back within a second. OpenAL Soft's limiter behind it catches what no sum foretells - reverbs, waves
that meet in phase -, and changes nothing else.

**The dynamic range** (`snd_dynamic_range`; Options, Sound, Dynamic range) brings the loud and the quiet nearer to each
other, sound by sound: by the loudness a sound as a whole has at the listener it is raised or lowered, and what is loud
and quiet within it stays. `range_headphones` leaves it whole, `range_speakers` narrows it a little, `range_night` a lot
and keeps the peaks 9 dB down; `range_auto` is headphones or speakers as the output is. Music has its range from its
makers and is held by the ceiling alone.

**What has no place in the world.** Two channels that are in no place are played untouched, each to its own speaker. One
channel that somebody plays has a place on the player himself, which its rule names (`[place_*]`): what he holds is in
front of him below his eyes and turns with them, his steps are at his feet and turn with his body, and both go through
the filters of the head in headphones like anything else that has a place. What its rule gives no place - the interface,
breath, a heart, music - stays in the head, in the middle or on the side its position names. No place changes how loud a
sound is.

**No recording twice in a row.** Wherever the engine has several recordings of one sound - shots, hits, collisions,
ricochets, replies, the weather's random sounds, the music of a level - the next one is any but the last (`AnyButLast`).

**The states.** What the game is in for a while changes the mix as a whole: `[state_<name>]` says how loud a bus is in it
and how much is left of its tones above 5 kHz (`bus_<name> = share, highs`, `others` for the rest of the effects), and how
long it comes and goes (`enter`, `leave`). `[mix] states` lists them, sixteen at most. The game goes into five by itself:
`stunned` for as long as a blast close by has a hold of the player, `psi` as deep as the psi effect has got beyond the first
30 %, which may last for days, `pause` while the world is held, `talk`, and `breath` for as long as the player holds his
for an aim. The table of the game has only the last of them, so the standard mode sounds as it always has; the official
module of the new mode brings the other four (`sounds\dead_air_refined.sndmix`). The player tells the mix what he is in
anew every frame, and the volume scripts turn (`level.set_snd_volume`) is nobody's but theirs: a script that reads it to
give it back later reads what scripts have set, never a moment of a shock or of a held breath. Whoever turns a state on is its owner
(`ISoundManager::set_state(state, owner, share)`): of several owners the one who wants the most of it has it, and several
states at once are multiplied. A level takes its states with it when it is left, and what its scripts have turned down. The filter of a bus is the filter of
each of its voices, on top of what the walls and the air took, so it costs what one voice's costs, once each, and nothing
where a state has none.

**The limits.** `[limit_<name>]` says how many sounds of a kind there are at once (`at_once`), the loudest of them, and
whose they are: `types`, or the word `limit` of a rule. Of two for one type the later one holds, so a module's goes over
the game's. A shower of casings or of splinters takes no voices from speech.
What is over the limit goes on in time and comes in when there is room, as anything that has no voice does.

**Sound events.** What changes while it sounds - an engine by its turns and load, an aircraft, a machine of a script - is
a `SoundEvent`: loops that all play, each as loud and as fast as the thing's numbers say, and sounds of its moments. The
description is a module's `.sndevent` (the words are in MODDING.md, *A sound event*), found by the name the thing gives
its sound; with no such description the event is one loop of the recording. Loops of one stretch of a number take over
from each other by a quarter of a sine and a cosine, so together they are as loud all the way; a number reaches its new
value by an exponential of its `settles`. A loop that is silent at these numbers costs no voice: it goes on in time as
any unheard sound does and comes in where it would be. The creatures hear one sound of it, from one distance and at the
event's own volume, whatever the player hears it made of (`CSound_emitter::set_ai_hearing`).

**One after another.** What is stopped goes out for `fade_out` seconds where its bus has them, and where a bus has
`crossfade` a sound takes over from one of the same owner that was stopped in the same frame: the two together are as
loud as either (radio, music of a level, music of the scripts).

**From scripts.** `sound_object:set_bus("<name>")` and `:set_rule("<section>")` say it of one sound, `false` when the
tables have no such name. `level.has_sound_state("<name>")`, `level.get_sound_state("<name>")` and
`level.set_sound_state("<name>", share[, owner])` ask and turn a state: the share is from 0 to 1, and an owner keeps two
scripts from turning off each other's.

`rs_stats` shows the loudness of every bus, how far it steps back, the states the mix is in and what the ceiling holds
back.

## The rules

The sounds of the game come from many hands: two shots recorded alike differ by 10 dB, a whisper carries as far as a
shout, a click sits at the end of a file. `configs\dead_air_x64_sound_rules.ltx` says once how each kind is heard; no
file is changed. It is read with the mix, and a module adds to it by a patch (`#file dead_air_x64_sound_rules.ltx`). The
words are explained in the file.

**Whose a sound is** is said, the first that says anything winning, by

1. the sound itself: `rule` in the module's description of it, or a line of `[names]` with its whole name,
2. what it is used for (`ref_sound::set_rule`): the engine says it of a weapon's shot, reload, draw, holster and switches,
   of a blade, a launcher and an explosion, whatever the files are called,
3. the closest line of `[names]`: the mask with the most letters of its own,
4. the closest line of `[types]`: the type the NPCs know it by,
5. the closest line of `[otherwise]`, which ends in `*`.

So a sound of an old mod, whose name, type or use is the game's, follows the rule of its kind, and its author has done
nothing for it.

**What a rule says.** What it leaves out is as the recording has it.

| Key | |
|---|---|
| `loudness` | LUFS where the sound is loud, its own volume included, and how far off it may be: a recording within that is not touched, any other is brought to the nearer edge |
| `min_distance`, `max_distance` | the bounds the recording's own distances are held between; one a module's description gives is taken as it is, unless it only repeats the recording |
| `falloff` | how fast it gets quieter past the first of them; 1 is a point in the open, 0.75 without a word |
| `size` | the radius of what it comes from: a share of the least distance, and the most in metres |
| `spread` | metres between its two channels in the world, of a recording its description or `[names]` knows; without it two channels are in no place there |
| `occlusion` | how much of what stands in its way counts |
| `priority` | against others as loud when there are more than there are voices |
| `shared` | a steady noise that is played many times at once: up to two minutes long it is decoded whole, once for all |
| `layers` | the section of `dead_air_x64_sounds.ltx` that is heard beside it |
| `bus`, `place`, `limit` | in the mix |

**How loud a recording is** (`SoundFindings`): the energy of every 400 ms of it as the ear takes it (ITU-R BS.1770), the
pauses left out, and of these the one that 95 of a hundred do not exceed. A recording is heard with silence before and
after it, so a blow at its very end counts whole; one longer than a minute is looked at in 24 places. `[limits]` bounds what is done with it: a recording is
raised by 22 dB at most and until its wave is 6 dB over the full scale - the ceiling of the mix is above that -, and one
quieter than -60 LUFS is meant to be silent. It is measured by a task at its first play, before it is heard, and kept in
the catalog. The two sides of a piece of music in two files are measured as one. What NPCs hear is not
touched: their distance is the recording's own, and the loudness they hear by is what whoever plays it says.

**Two channels in the world.** With a `spread` a recording of two channels that the table knows by its name, or whose
description names its rule, stands where it is played; one that only its type, its use or `[otherwise]` tells of is in no
place, as in the original game: whoever made it made it for that. Its channels stand as
far apart as the rule says, across the way to it, so it is wide near by and a point far away, and turns as the listener
does. The angles are `AL_STEREO_ANGLES`, and the radius of the source is what opens the pair by as much. Beds, the
interface and music have no spread and stay in the head, as does what is played without a position.

**What is wrong with single files** is in the same table. `[cuts]`: seconds at the beginning and at the end that are no
part of the sound - an editor's click, a voice that is somebody else's; they are silence, and the length stays.
`[instead]`: a sound the game names and does not have, and the one that plays in its place; `$no_sound` for none.
`ISoundManager::exists` answers for both. What a machine can tell needs no line: samples over the full scale in the first
or last 256 frames beside a wave that is nothing like them are silenced by themselves.

## The samples

- **No sound begins or ends with a step.** A recording cut in the middle of its wave clicks: the step at its first and at
  its last sample is let go over 96 frames. Where a loop begins again or a tail follows its sound, the wave goes on from
  where it was and comes to where it should be within 10 ms, unless it fits as it is. A short loop that does not is
  streamed.
- **A sound of 3 seconds or less is decoded whole, once**, by a task, into 16 bits with a dither - scaled down when its
  wave goes over the full scale, and the voice up by as much -, and every voice that
  plays it uses that one buffer; the mixer loops it by itself, to the sample. `snd_cache_size` (96 MB, 64 to 512; a number
  outside, as older files have it, is taken at the nearest bound) limits them: over it, those not played for longest go
  until a tenth of it is free. A sound that plays is never one of them.
- **A longer one is decoded whole as well when its rule has it `shared`**, up to two minutes. Where such a loop begins
  again its wave is let go to nothing and comes back, 96 frames each way, which the noise it is hides.
- **Any other, or a chain of a sound and its tails, is streamed**: fifteen blocks of a tenth of a second in floats,
  decoded by the mixer's thread, the stream that has the least left first. The first is heard as soon as it is decoded;
  the second and a half behind it covers a disk that is busy with something else.
- **Nothing is decoded ahead of the first play.** A short sound takes a worker a few milliseconds, less than a frame,
  and a level names several thousand sounds of which an hour of play uses some hundreds: decoding at the name would cost
  more memory than the budget holds and evict what is played.
- Channels: one is a sound in the world; two are one there when the table knows the recording and its rule has a
  `spread`, or when the sound is played as one point (`sm_Point`), and else its position is ignored. More are refused by name in the log, as are a file without
  length and one that is no Vorbis.

## The catalog

`<app data>\cache\sounds.bin` keeps what is told by a sound's header - rate, channels, length, the distances, the volume,
the type and the range of the NPCs' hearing from the comment -, and what was found in its samples when it first played -
loudness, peak, the steps and what is broken at its ends -, by the file's name, checksum, size and time. A header
takes a third of a millisecond to read and a level names thousands of sounds; with the catalog a sound is named without
being opened, and a start of the game opens only what is new. The file is derived: deleted, it is
made again; another version of the format or a wrong checksum is no file. It is written by a task when nothing new has
come for ten seconds, a minute after the first new thing at the latest, and at the end.

**All sounds are read ahead.** From the first frame on the catalog lists the files of `$game_sounds$` and reads the
headers it does not have, 32 to a job of low priority, one job at a time: the first run of the game reads every sound
there is, the next ones what an update or a module has brought. A sound the game names before its turn has come is opened
where it is named. It takes a third of a millisecond a sound when the disk has it at hand.

`ISoundManager::prepare` names a sound ahead from any thread, so that its first `create` opens nothing. The level does it
for every sound the section of an object to come names (`Spawner`), the numbered ones and the owner's voice included.

**The recordings of one thing are a series**: `kill_`, `kill_0`, `kill_1` and so on. `ISoundManager::series` answers which
of them there are by two looks into the sorted names of the file system, one for `$level$` and one for `$game_sounds$`,
and not by a question for every number; name by name is asked only where `[instead]` may have a sound for one that is not
there. The voices of creatures and of people, the talk of the squads and Lua's `iterate_sounds` go by it.

A module's description of a sound (`.sndasset`) is laid over what the catalog answers, so it is never kept in it.

**The parameters in the comment**: a version (1 to 3), the least distance (full volume up to it), the greatest (silent
past it), the volume, the type for the NPCs, how far they hear it. All but the last two go through the sound's rule.
`level` files of the same name win over the game's.

## The device and its options

| Command | |
|---|---|
| `snd_device` | the output by the name the menu shows; `system_default` is whatever the system plays on, whenever it changes. Takes over while the game runs. One that is away is stood in for by the system's until it is back, and stays the player's choice |
| `snd_headphones` | `headphones_auto` asks the system, `headphones_on`, `headphones_off`: Options, Sound, Headphones |
| `snd_restart` | the output opened anew |
| `snd_efx` | rooms, and the highs that walls and air take |
| `snd_geom_reverb` | 1; 0: no room but the authored ones, 2: the log tells what is measured. Session only |
| `snd_occlusion_hf` | 2000: the highs a wall takes at most, beside the volume. Session only |
| `snd_targets`, `snd_cache_size` | the voices, the memory for decoded sounds |
| `snd_volume_eff`, `snd_volume_music`, `snd_volume_menu` | of everything that is no music, of music in the game, and of the music of the menus and the loading screens |
| `snd_volume_voices`, `snd_volume_ambience`, `snd_volume_radio`, `snd_volume_interface` | of buses that belong to the effects, on top of `snd_volume_eff`: Options, Sound, Volume |
| `snd_dynamic_range` | `range_auto`, `range_headphones`, `range_speakers`, `range_night`: Options, Sound, Dynamic range |
| `snd_acceleration`, `snd_use_float32`, `snd_precache_all` | taken from older configurations, change nothing |

The mixer runs at the rate of the device, with its limiter on. What has no place - the interface, music, everything of two
channels - goes to the front speakers as it is, never through the filters of a head: two
channels each to its own, one channel to both, or nearer to one side when its position names one, as loud as a sound of
the world from there. A user's `alsoft.ini` still overrides the library's own settings.

The outputs are listed and watched by the module of devices ([`DEVICES.md`](DEVICES.md)). A change of the output, the
player's or the system's, is made by the mixer's thread; the frame does not wait for it. A
game that starts on a computer with no output at all stays silent until its next start.

## The check without a device

The engine's own emitters, voices and mixer, without its thread, play a scene written as text into a recording, and the
recording is measured: no device, no window, no game, the same samples at every run. It is how a change of the sound
engine is proved.

    GrizzlySound check src\tests\data\sound
    GrizzlySound play  src\tests\data\sound\wall.ltx --output 7.1 --wave <folder>
    GrizzlySound listen src\tests\data\sound\hitch_long.ltx
    GrizzlySound list  weapons\ --game "<game>\fsgame.ltx"
    GrizzlySound play  <scene with a level>.ltx --game "<game>\fsgame.ltx"
    GrizzlySound check tools\qa\sound\scenes --game "<game>\fsgame.ltx" --tables <folder of the two tables>
    GrizzlySound audit weapons\ --game "<game>\fsgame.ltx" --tables <folder of the two tables>

`GrizzlySound` (`src/utils/GrizzlySound`, `cmake --build ... --target GrizzlySound`) is a program of a few modules, a
matter of seconds to build. `play` prints beside the measurement what the scene costs: the engine's updates, the longest
of them, its rays, the mixer. `check` plays every scene twice, wants the same samples both times and what the scene expects;
the suite `sound` of `GrizzlyTests` does the same (`src/tests/sound_tests.cpp`). `listen` plays scenes aloud: on the
system's device, in their own time and with the mixer's thread, as the game does; with `ALSOFT_DRIVERS=null` in the
environment nobody hears it and the thread is exercised all the same. `list` prints a row for every sound of a game with
its length, parameters, loudness and peak; it writes nothing into the game.

`audit` plays every sound of a game, or those with a part of the name, through the engine in an open place: beside the
listener, at the least distance its rule leaves it, and at three quarters of the greatest. A row each: the rule, what the
recording has, what is done with it, what is heard at the three places, and what is wrong - not to be played, off its
rule by more than 3 dB, louder at its distance than beside it, as loud far away. How many of every rule are off is said
at the end, and the exit code is 1 when any is. `--tables` takes the tables of a folder in place of the installed
game's: those of the sources, before they are shipped.

`tools/qa/sound/scenes` holds nine places of the game with its own sounds and tables: a fight at 5, 50 and 300 metres, a
base by day, a swamp in the rain outside and under a roof, a laboratory underground, a lorry passing, somebody talking
beside a radio. Each says how loud it is to be as a whole and that what matters in it is heard.

The rules, the layers and the limits are held by results: `check` over the scenes, the nine places, and `audit` over all
29,087 sounds of the game, none of which is off its rule.

**A scene** (`src/tests/data/sound/*.ltx`; the test sounds are made by `tools/qa/sound/make_test_sounds.py`):

| Section | Keys |
|---|---|
| `[scene]` | `level` the collision and the materials of a level of the game (`--game`) in place of walls; `seconds`; `output` headphones, stereo, quad, 5.1, 7.1; `rate` (48000); `step` seconds of a frame; `hitch` = when, how long a frame takes that long; `pause` = from, to; `voices` how many there are; `game_tables` on: the game's tables of the mix and of the rules in place of the scene's own; `room` on for the reverb and the muffling; `range` auto, headphones, speakers or night; `wind` metres a second and where to |
| `[listener]` | `position`, `velocity`, `direction`, `turn` in degrees a second to the right |
| `[sound]`, `[sound.<name>]` | `file`, `tail`, `after` = when, file, when, file, ...: sounds that are added to it as it plays; `start`, `again` when it is played once more, `stop`, `fades`; `delay` the engine is to begin it after; `position` (without one the sound is flat), `velocity`; `flat`, `looped`, `music`, `open_air`, `point`; `part` = from, seconds: a piece of it; `volume`, `speed`, `from` seconds into the sound; `range` the least and the greatest distance, `size`; `count` and `radius` of a circle of them; `owned` on: somebody plays it; `bus`, `rule` that whoever plays it gives it |
| `[event.<name>]` | a sound event: `file`, a `.sndevent` among the test sounds; `position`, `velocity`, `size`, `volume`; `start`, `stop`, `fades`; `number.<name>` = when, how much, when, how much, ..., straight in between; `moment.<name>` = when, when, ... |
| `[mix]`, `[bus_*]`, `[duck_*]`, `[range_*]`, `[place_*]`, `[state_*]`, `[limit_*]` | the table of the mix, as in the game's file; without them everything is on the effects or the music |
| `[limits]`, `[rule_*]`, `[names]`, `[types]`, `[otherwise]`, `[cuts]`, `[instead]` | the table of the rules, the same way; without them every sound is as it was recorded |
| `[music]` | `tracks`, `next_track`, `start`, `stop` |
| `[wall]`, `[wall.<name>]` | `from`, `to`: two corners of a solid box; `material` |
| `[door.<name>]` | the same, of what moves: `shut` = from, to in seconds |
| `[material.<name>]` | `absorption`, `transmission` in three bands, `scattering` |
| `[expect]` | below; every key may be followed by a point and a name |

| Expectation | Value |
|---|---|
| `loudness` | LUFS, within |
| `peak_below` | the true peak in dB |
| `starts` | how many times a sound begins |
| `start` | seconds, within |
| `level` | from, to, a speaker or `all`, the least and the greatest dB |
| `balance` | from, to, `all`, the least and the greatest dB the left is louder than the right |
| `pitch` | from, to, `all`, the least and the greatest frequency of a tone |
| `step` | from, to, `all`, the least and the greatest step between two samples: a click is a large one |

**What is measured** (`src/tests/sound/SoundMeter.cpp`): integrated loudness by EBU R 128 with its two gates and the
loudest 400 ms (ITU-R BS.1770-4, the filters worked out for any rate), the true peak at four times the rate, the level of
each channel as a whole and in ten octaves, when sounds begin. The meter has tests of its own against signals whose
numbers are known.
