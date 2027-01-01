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

The owners of what more than one place once remembered. Whoever needs one of these asks here:

| State | Its owner |
|---|---|
| The purse, community, rank and reputation of a person | the game's record of him, `CSE_ALifeTraderAbstract`; the life of the world is told every change as a difference, and the character online learns it in `CInventoryOwner::LearnOf` alone |
| The relations of communities, and where an enemy ends and a friend begins | `RELATION_REGISTRY`, by the borders of `[game_relations]`; the steps of rank stand there too. What a new game began with: `relations_at_first` of the save (`dead_air_x64_relations.script`) |
| Who leads a squad | the life of the world, and `LeaderChoice` for those it does not know (`level.ai_squad_leader`). Whether a script leads a squad: its brain, `IsLedByScript` |
| The terrain, the sympathy and the companions of a squad | the squad: `smart_id`, `sympathy`; `companion_squads` of `axr_companions.script` |
| What somebody has done in his life, and the need a task was taken from | the life of the world: `life_engine.word_tally`, `word_life` |
| When the game began, the usual pace of its clock and who holds another one | `CALifeTimeManager`: `level.usual_time_factor`, `hold_time_factor`, `release_time_factor` |
| The pace of the program under a window, and the pause | `UITimeDilator`; `pauseMngr` (`xrCore/FTimer.h`), each hold under a name |
| The cycle of the weather, an effect over it and when that ends | `env::Weather` (`level.climate_cycle`, `level.climate_set_cycle`) |
| How far a surge or a psi storm has come | its manager: `started`, `inited_time` (WEATHER.md, "The surge and the psi storm"). Day or night: the hour of the sky |
| The condition of a thing | the object while it is online, which writes it into its record (`CInventoryItem::TellEntity`); the record while it is not |
| What a weapon is loaded with | the magazine (`LoadedAmmoType`); how it fires: the fire mode |
| The lamps of the torch, the headlamp and the night vision | `CTorch` |
| What lasts of a medicine; what the player may carry; whether he can walk under it | `vitals::Needs`; worked out anew in `ActorCondition` whenever it is asked |
| Who leads a body, what bears it, how fast it goes | `IPhysicsShellHolder::ObjectIsLed`; `Bearers` (`src/xrPhysics/Bearers.h`); `CPHCharacter::OwnVelocity` |
| Whether a campfire burns | `CZoneCampfire` |
| The tasks and their steps, the marks of the map and the kinds of them that are shown | the PDA's `CGameTask`; `CMapManager` |
| The open articles of the guide, the stashes that are known | `xr_statistic.actor_statistic.guide_articles`; the table `caches` of the treasure manager |
| The modes of the game that are on | `XMS::SetActiveModes`, whose every change goes through `XmsGame::ChangeModes` |
| The kinds of goods, the rules a mode can set | the lists of the engine: `life_engine.goods_kinds`, `xms.world.rules` |
| Whether the indicators and the crosshair are shown | `CGameUI`, which asks the open windows what they hide (`CDialogHolder::HidesIndicators`) |
| The language, the palette of the interface | `Localization::current()`; `UITheme::ChosenPalette` |
| A setting of the player | its console variable. A scene lays its own over it for as long as it lasts (`VolumeHold`, `level.set_scene_hud_fov`) and never writes it; a second name of a setting is an alias (`CCC_Alias`) |
| What a quality preset sets | `configs\engine\quality_presets.ltx` |
| What an option of the scripts is until the player chooses | its row, or `configs\engine\option_defaults.ltx` |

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
a file for a subject: `lightning.ltx`, `wounds.ltx`, `stalker_grenade.ltx`. The subject is what the numbers are about, not the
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
- The configs `dead_air_x64_*.ltx` the engine had before hold what is a list of things: the trees, the shrubs, the days of the
  season, the levels of the waters, the peoples and their profiles. They keep their names, their sections and the tolerance of
  their readers, for a mod may carry a copy of an older one.
- A number stands once. The amounts those files had stand in `configs\engine` alone, and the section there says where; a line
  of a module under the old name still goes before the engine's. A file the game brings never repeats a key of the engine's.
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

A script reads the same sections: `system_ini():r_float("engine_company_acts", "looks_every")`, into a local of its own file, when it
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

## 7. What there is

Every file of `configs\engine` and what it decides. A new file gets its line here; a subject that has a file already gets
its section in that file.

**The player**

| File | What it decides |
|---|---|
| `accessibility.ltx` | What is left of the game for a player who has asked it to go easy on him: the page "Accessibility" of the options |
| `aim_assist.ltx` | The help with aiming for who plays with a gamepad |
| `camera_change.ltx` | The way of the view from one camera to another, and from what an effect has left of a shake to rest |
| `condition.ltx` | The condition of the player, as the scripts of the game change it |
| `creature_eyes.ltx` | A script may let the player see by the eyes of a creature: the picture over the world and the camera in its head |
| `drawn_weapon.ltx` | People and the weapon in the hands of the player: how they move, look and speak |
| `ladders.ltx` | A ladder: how near to it who climbs it is, how one gets on it, climbs it and leaves it |
| `living.ltx` | A living body: the player, people, beasts |
| `mind_control.ltx` | The player's view while somebody else holds his mind and turns him |
| `news.ltx` | How long a piece of news is shown, and how much of the log is kept |
| `parkour.ltx` | The parkour beside what `[parkour]` and its motions say: what stands in for their keys, what a man dares, what is heard |
| `person_card.ltx` | The card of a person: the face, the name, the faction, what he is to the player |
| `player.ltx` | The player himself: his body, what he senses, what he drops, what is heard and felt of what happens to him |
| `player_condition.ltx` | The condition of the player beside what its own sections say, and what of it is seen and heard |
| `player_devices.ltx` | The devices of the player the scripts ask for |
| `player_gait.ltx` | How the player goes: what stands in for the keys of an actor's section, the stick, his feet on the ground and in a jump |
| `player_hands.ltx` | The hands of the player: what stands in for the keys of an actor's section, and what he means by a look |
| `player_motions.ltx` | The motions of the player as others see him (cycles of his model), and how his body keeps to his look |
| `player_view.ltx` | The view of the player: how wide it is, where the eye is and what sways it |
| `player_voice.ltx` | The sounds the player's own body makes in his ears: his breath, his blood, his sense of danger |
| `use_key.ltx` | How far the Use key reaches a thing that says nothing of it |
| `wading.ltx` | The player and the others in water |

**His hands, weapons and things**

| File | What it decides |
|---|---|
| `artefacts.ltx` | Artefacts that lie in the world. What each of them does is in its own section |
| `backpacks.ltx` | The backpacks: each keeps its things in a box of its own, which stands where nobody sees it |
| `barrel.ltx` | How the body of a person brings the barrel to where he aims, and how far aside of it a round still goes to the point |
| `body_armour.ltx` | What gets through the armour of a character all the same, where its section does not say |
| `bullet_flight.ltx` | A bullet or a fragment in the air and at what it strikes |
| `bullet_traces.ltx` | What a flying bullet shows of itself: its tracer, and the plants that shiver where it has passed |
| `carried_items.ltx` | What an owner has on him, what he trades with, and what his gear and its upgrades are worth |
| `cigarette_smoke.ltx` | The smoke of a cigarette the player smokes |
| `container_artefacts.ltx` | Artefacts that lie in containers: how often they are counted, how they wear out there, when a container loses its charge |
| `containers.ltx` | What goes into what: containers and the kinds of items |
| `crafting.ltx` | What is made by the recipes of modules (`[xms_craft]`), and the window of the crafting when it shows one of them |
| `detectors.ltx` | The detectors of artefacts: what each of them finds, what on their models shines and shows, how they sound and how they are held |
| `dropped_items.ltx` | When what people and the player drop is removed from the world (`enable_release_dropped_items`) |
| `evaluation.ltx` | The scale of what the trained tables of `gamedata\ai` are asked about: they were trained with these ends |
| `explosions.ltx` | What goes off: what a charge does to the air, the water, the things and the view around it |
| `first_person_hands.ltx` | The hands of the first-person view and what they hold: motions, sway, a wall before them, their picture and their shadow |
| `hand_lamp.ltx` | The lamp a person carries: what stands in for the keys its section has not, and how its beam moves |
| `hand_scenes.ltx` | The scenes the hands of the player act out for the scripts: the backpack with the inventory, a thing picked up, a thing put on |
| `hazard_instruments.ltx` | The instruments that tell the player of the hazards round him: the clicks and what the indicators show |
| `headlamp_flicker.ltx` | The headlamp on a failing battery |
| `inventory.ltx` | What the section `[inventory]` does not say, by the names it has there |
| `item_scenes.ltx` | The scene of an item the player eats, drinks, smokes or puts on a wound, as his hands show it |
| `knife_blows.ltx` | The blows of a knife in the hands. What each does is in the section of the knife |
| `knife_kill.ltx` | A kill with a knife, beside what `[knife_kills]` says of it |
| `mounted_guns.ltx` | Guns that stand on something: on a vehicle, on a helicopter, on the ground |
| `night_vision.ltx` | A night vision device: how it comes and goes |
| `resting_things.ltx` | Things that came to rest: how long the server hears of them |
| `restless_artefacts.ltx` | What a restless artefact does while it lies on the ground |
| `script_bullets.ltx` | Bullets the scripts of a module fire |
| `skinning.ltx` | The skinning of a mutant, when its carcass is opened and when parts are cut out of it |
| `spent_cases.ltx` | The spent cases that fly out of a weapon: how they fly, ring, roll, rest and are kicked |
| `thrown_things.ltx` | Things that are thrown, launched and dropped: how they fly and when they are gone |
| `trade_prices.ltx` | The price of a thing between two who trade |
| `trader.ltx` | A trader behind his counter: how far he sees, how often he thinks, how he turns his head |
| `upgrade_costs.ltx` | The upgrades modules bring: they are priced and shown as `inventory_upgrades.script` of the game does its own |
| `visor.ltx` | The glass of a mask: the water that runs down it and the hand that wipes it off |
| `weapon_choice.ltx` | Which weapons a person keeps when he looks over what he has |
| `weapon_handling.ltx` | How a person handles what he has in his hands: the times of his movements with it, and how he keeps its barrel on what he looks at |
| `weapon_in_hands.ltx` | A weapon that is carried: the parts of its model and what it does besides its shots |
| `weapons.ltx` | Weapons: what holds for one whose own section is silent, how it wears out and misfires, and how far a module may change it |
| `worn_parts.ltx` | The faults of a weapon: parts foul, bend and break |

**Blows, wounds and death**

| File | What it decides |
|---|---|
| `blow_feel.ltx` | How a blow is felt besides the wound |
| `blow_motions.ltx` | The motions a struck man plays over his own: a shoulder thrown back, the spine bent the way the blow went |
| `body_falls.ltx` | A body that dies falls with the speed it went with |
| `breaking.ltx` | How bodies come apart. What the parts and the joints of one bear, its model says |
| `dead_bodies.ltx` | What is done with a body once it is dead |
| `death_motions.ltx` | When a person killed by the player falls by one of the motions kept for a special shot (`kill_...` of his section) |
| `dragged_bodies.ltx` | How somebody drags a body he has taken hold of |
| `dying_muscles.ltx` | What is left of the will of a body that dies: its joints go on with the motions it was in, weaker and weaker |
| `gore.ltx` | How the dead come apart, and the blood of it |
| `hit_kinds.ltx` | What a hit of each type harms, and which immunity and boosters answer it |
| `struck_body.ltx` | How the body of a creature takes a blow, and how it dies |
| `struck_bones.ltx` | The body of a living creature gives way where it is struck: every bone from the struck one up to the spine swings and comes back |
| `struck_things.ltx` | What blows and falls do to things, and what comes off them |
| `torn_limb.ltx` | A limb that has come off: where the skin is cut, the flesh that closes the cut and the bones that stand out of it |
| `wounds.ltx` | The wounds of a living body: how they come, bleed and burn |

**People**

| File | What it decides |
|---|---|
| `character_choice.ltx` | Which character a person of the simulation becomes, and what he has beside the supplies of it |
| `characters.ltx` | Characters whose files leave something out |
| `companion_patrol.ltx` | When a companion of the player on a patrol goes on to the next point |
| `cover.ltx` | The covers of a level: which places are ones, and how somebody chooses among them |
| `cover_fight.ltx` | A fight from cover, and a mate in the line of fire |
| `danger_conduct.ltx` | What people do upon a danger they were told of, a body they find, an attack of somebody they do not see and a danger at their post |
| `dialogs.ltx` | The topic of a talk that gives back a mended thing |
| `gunners.ltx` | Who sits at a gun and nobody steers for |
| `npc_comms.ltx` | How people tell each other what they know: by voice, by radio, by hand signs and on the PDA |
| `npc_gear.ltx` | What the weapon and the suit of a person are worth in a fight |
| `npc_knowledge.ltx` | What a person of the Zone knows of where somebody is, and how wrong he is about it |
| `npc_meeting.ltx` | How a person meets the player who is no enemy of his, beside what `[ai_social...]` of `dead_air_x64_ai.ltx` says |
| `npc_minds.ltx` | How much thinking the people of the Zone are given |
| `npc_morale.ltx` | The courage of a person: what gives it and takes it, how he runs away, hides or surrenders, how he tires and when he calls for help |
| `npc_orders.ltx` | What people do by the word of a quest: the steps of a behaviour graph and the standing orders (`[xms_order]` of a placed one too) |
| `npc_profile.ltx` | How a person fights, speaks, fears and searches where no profile of his says it |
| `npc_search.ltx` | How people look for an enemy they have lost, and go and see what was suspicious |
| `npc_senses.ltx` | What a person hears, and what tells him of a light |
| `npc_tactics.ltx` | How people fight by what they know: covers, fire, roles, grenades |
| `npc_talk.ltx` | What people say to one who speaks to them |
| `repair_scripts.ltx` | The technicians and the workbench in the scripts |
| `smart_cover.ltx` | A stalker in a smart cover: how he comes to it, chooses his loophole and fires from it |
| `squad.ltx` | How the people of one squad keep clear of each other and of a grenade |
| `squad_places.ltx` | Squads of the simulation where the player comes near |
| `squad_turns.ltx` | The turns of the squads of the simulation of life: how often a squad is looked at and asks for a goal |
| `stalker.ltx` | A stalker himself: what of him belongs to none of the other files of his |
| `stalker_bursts.ltx` | How a stalker fires: a burst of so many rounds, then a pause, by the kind of his weapon and the distance |
| `stalker_combat.ltx` | A stalker in a fight: when he fires, how he looks out and holds, how he comes near and how he finishes a wounded enemy |
| `stalker_cover.ltx` | The covers of a stalker: what he looks for, how far, and how long he keeps to one |
| `stalker_danger.ltx` | A stalker who knows of a danger and sees no enemy |
| `stalker_fire.ltx` | The shot of a stalker: how true it is and when it is worth firing |
| `stalker_gait.ltx` | How the legs of a stalker follow his way: which of the four ways of walking he goes by, where a gait begins, how he turns on the spot |
| `stalker_grenade.ltx` | When and how a stalker throws a grenade |
| `stalker_head.ltx` | Where a person turns his head on his way: to the side with the least cover |
| `stalker_motions.ltx` | The names of a stalker's motions, put together of their parts |
| `stalker_movement.ltx` | How a stalker goes: how he turns on his way, how he gathers his speed and loses it, when he looks for another way |
| `stalker_sight.ltx` | Where a stalker looks and how his look moves: the head, the shoulders and the spine share every turn of it |
| `stalker_voice.ltx` | Which phrase of a stalker goes before which, and how long he waits with one and keeps silent after it |
| `stash_theft.ltx` | A stalker searches a stash near him and takes what is in it |
| `terrain_turns.ltx` | The turns of a terrain in the scripts |
| `torch_discipline.ltx` | Who puts his torch out at work |
| `wounded_help.ltx` | Help to a wounded mate, and what a wounded one does for himself |

**Creatures, whoever they are**

| File | What it decides |
|---|---|
| `coming_online.ltx` | Those who come online on the level the player is on: whose turn it is, a few a frame, and their sounds ahead of them |
| `creature_drives.ltx` | What moves the body of a creature: it goes, crawls over walls, hangs over the ground or flies |
| `creature_senses.ltx` | What a creature hears and sees, and what it keeps of that |
| `creatures.ltx` | What is the same for everybody who lives in the Zone, people and beasts |
| `dangers.ltx` | What people and monsters take for a danger, and which of several they answer to |
| `enemy_choice.ltx` | Whom a person or a monster takes for his enemy of several: the one with the least weight |
| `entity_states.ltx` | What a save holds of the things of the player's level |
| `new_objects.ltx` | What an object of the simulation has before its record is read: a script that makes one without a record leaves it so |
| `object_turns.ltx` | How often an object of a level thinks, by how much it matters now |
| `objects.ltx` | What holds for every object of a level: the search by places, and how often its scripts are asked |
| `offline_pace.ltx` | The simulation round the player and far from him: how the time of a frame is shared among its objects |
| `population_choices.ltx` | How many people and mutants there may be: what the options offer, as shares of the intended number |
| `restrictions.ltx` | Where creatures may go: the restrictors of a level, and the lists of them each creature minds |
| `triggers.ltx` | The volumes of a level that say who enters and leaves them |

**Mutants**

| File | What it decides |
|---|---|
| `anti_aim.ltx` | A mutant that throws off the aim of the player, where its section does not say it |
| `aura.ltx` | What the player hears and sees of the aura of a mutant |
| `beast_bend.ltx` | How the body of a mutant bends over its motions: into its way, after its enemy, down to a victim that lies |
| `beast_blows.ltx` | How a blow of a mutant is found in the motion that shows it, and when it has struck |
| `beast_cover.ltx` | Where a mutant takes cover, and which way the place it stands in is open |
| `beast_gait.ltx` | How the body of a mutant goes, turns, looks and begins its motions |
| `beast_hit_felt.ltx` | What a blow or a stomp of a mutant does to the player's view |
| `beast_leap.ltx` | How a mutant leaps at somebody, corrects itself in the air and turns about with a leap |
| `beast_senses.ltx` | What a mutant remembers and takes for danger, whom it can get at, and what else its body heeds |
| `burer.ltx` | The burer. What it does with things and waves stands in its own section and in the tables of those |
| `carry_off.ltx` | A monster sent by a script to take a body in its jaws and to leap away with it: the motions of its model for that |
| `chimera.ltx` | How the chimera attacks: it runs about the enemy, and leaps at him and around him |
| `crow.ltx` | A crow: it flies round the player, perches, and falls when it is shot |
| `crowds.ltx` | What a crowd of small creatures knows of the level: the ground, the ways over it, the places they can take |
| `fake_death.ltx` | A monster that falls as if it were dead and stands up again |
| `flames.ltx` | The flames that strike at the player out of the air around him |
| `flying_things.ltx` | Things a monster raises into the air by its will, holds there and throws |
| `gravi_shield.ltx` | The shield a monster holds against shots |
| `gravi_wave.ltx` | The wave a monster sends along the ground at its enemy |
| `heavy_step.ltx` | The step of a giant shakes the view of the player |
| `invisibility.ltx` | Monsters that hide from their enemy |
| `minds.ltx` | The minds of mutants: the skills each chooses between, asked from the most important one down |
| `monster_attack.ltx` | How monsters attack: what they do about their enemy, from the first run to the last blow |
| `monster_fear.ltx` | How monsters run away: from an enemy they fear, and from a blow or a shot out of nowhere |
| `monster_friends.ltx` | Whom a monster with friends of its own does not touch, where its section does not say (`friend_sections`) |
| `monster_glow.ltx` | The light of a monster that glows, where its section does not say (`light_bone`) |
| `monster_hearing.ltx` | What monsters do about the sounds they hear |
| `monster_home.ltx` | The home of a monster, the places it finds round it, and what it does there when an enemy is near |
| `monster_meal.ltx` | How monsters eat the dead they find |
| `monster_rest.ltx` | How monsters rest: alone, about their home, in a pack and under a controller |
| `monster_search.ltx` | How monsters look for an enemy they lost |
| `monster_squad.ltx` | A squad of monsters, and how one led by a script keeps near its leader |
| `monster_voice.ltx` | The voice of monsters: how many sounds of a kind it may have, and how much each matters |
| `monster_ways.ltx` | How monsters go: how they look for a way, the covers they choose, and when they have come where they go |
| `monsters.ltx` | What holds for every monster. It may have most of these in its own section; what stands here is for the one that is silent |
| `pack_attack.ltx` | How a pack attacks: it comes up to the enemy step by step, growls, and then falls on him from several sides |
| `pack_life.ltx` | The life of a pack at rest: how its members pass the time, sleep and sniff their way about |
| `pack_rest.ltx` | How a pack lives about its home |
| `phantom_body.ltx` | A phantom that flies at the player and bursts on him |
| `phantoms.ltx` | The copies of itself a monster sends at its enemy, and the picture before the eyes of the player they trouble |
| `poltergeist.ltx` | How a poltergeist no one has found yet goes about the one it plays with |
| `psy_detection.ltx` | How a monster that cannot see the player feels him by his steps, and when it has found him |
| `psy_grip.ltx` | The grip of a mind on the player: it seizes him from afar, draws his eyes to itself and strikes |
| `psy_strike_view.ltx` | The view of the player while a controller strikes his mind |
| `rat.ltx` | The rat. Its speeds, its bite and its fears stand in its own section |
| `small_animals.ltx` | Rats, crows and whatever else small a module lets live on the levels |
| `special_blows.ltx` | What a blow of some monsters does besides the damage |
| `species.ltx` | The species of creatures as rows: the motions of the model, the moves, the habits and the parts of each |
| `stomp.ltx` | The blow of a giant at the ground. Its damage and its distances stand in the section of the monster |
| `swoop.ltx` | The swoop of one that flies: up over the enemy, down on him, a blow as it passes, and up again |
| `vampirism.ltx` | How a thirsty monster seizes the player and drinks |
| `wings.ltx` | A monster that walks and flies: when it takes wing, and how it swerves out of the line of a shot |
| `zombie.ltx` | How a zombie comes to its enemy |

**The life of the world**

| File | What it decides |
|---|---|
| `company_acts.ltx` | What two companies do when they meet near the player: greetings, a common fire, a toll, treatment, goods, a march |
| `day_near_player.ltx` | The day of the people on the player's level |
| `far_fight.ltx` | A fight of companies beyond the reach where people come online: what the player hears and sees of it |
| `far_figures.ltx` | The life beyond the online radius as it is shown: figures, torches and camp fires as points of light, and the change to the object and back |
| `far_squads.ltx` | Squads and packs beyond the online radius, which the simulation moves and the player sees from far away |
| `kept_fires.ltx` | The fires of the terrains: they burn while somebody keeps them |
| `life_air.ltx` | What the people of the life write over the air, as the player meets with it: when a line comes before his eyes, and what it is worth to him |
| `life_bodies.ltx` | The dead of the life of the world |
| `life_choice.ltx` | What the people of the life of the world choose: outings, occupations, seats and posts |
| `life_evidence.ltx` | How the life of the world reads the data of the game |
| `life_measures.ltx` | The numbers of the systems of the life: fights, companies, meetings, the choice, places, shifts, stores, calls and roads |
| `life_factions.ltx` | The factions of the life of the world: what they fight for, hold and settle |
| `life_goods.ltx` | What people of the life have with them: how their things follow the counts the life keeps, and what they are given |
| `life_hazards.ltx` | The emissions and storms of the life as the scripts of the game have them, and the beasts they drive past the player |
| `life_map.ltx` | The life of the world drawn over the map of the PDA by the command `life_map` |
| `life_matters.ltx` | What the player hears over the air and settles with whoever spoke |
| `life_meetings.ltx` | Two companies of the life of the world meet: help, robbery, fights, hunting |
| `life_pace.ltx` | The pace of the life of the world: what it may take of a frame, and how much of its tables is gone through in one |
| `life_packs.ltx` | The beasts of the life of the world: where packs go, where they live and what drives them away |
| `life_people.ltx` | The people of the life of the world |
| `life_scripts.ltx` | What modules ask of the life of the world (`xms.life`), what they wish of it, and how they hear of it |
| `life_squads.ltx` | The squads of the game as the companies of the life: who is changed out of sight, and where a squad likes to go |
| `life_stores.ltx` | Bases, caravans, artefacts and money in the life of the world |
| `life_stories.ltx` | The stories of the life (`*.storyasset`), where a file of one does not say |
| `life_talks.ltx` | What people write to each other over the air and what they do because of it |
| `life_tasks.ltx` | The tasks and the acquaintances of the player that come out of the life |
| `life_terrains.ltx` | Where the life of the world finds places and seats |
| `life_toll.ltx` | A toll people on a road ask of the player |
| `life_trade_near.ltx` | The trade of the people near the player |
| `life_unseen.ltx` | Where the player does not see somebody of the life: there he may be put to his spot at once |
| `life_weights.ltx` | The life of the world: what an event leaves behind |
| `life_word.ltx` | What the people of the life say of themselves, living and dead |
| `life_world.ltx` | The life of the world: what holds everywhere, the journal and what bases ask for |
| `zone_speeds.ltx` | The zone of the life in the scripts |

**Bodies and their motions**

| File | What it decides |
|---|---|
| `body_bounds.ltx` | The box round a body, which answers how near something comes to it |
| `body_motions.ltx` | The motions of the whole body: the landing roll, the parkour and the kills with a knife |
| `body_surface.ltx` | The models of bodies: what is made of their skin |
| `dangling_parts.ltx` | What hangs on a body and swings with it: a pouch, a hose, the ears of a dog |
| `feet_on_ground.ltx` | The foot of a creature between its motion and the ground |
| `human_bones.ltx` | The names of the bones of a man |
| `hung_models.ltx` | Models the scripts of modules hang on an object (`xms.visuals`): what a script may ask for |
| `legs.ltx` | The legs of the creatures on the ground: where a foot stands, what it does on a stair and how the body comes along |
| `motion_change.ltx` | One motion of a skeleton gives way to another |
| `motion_collision.ltx` | A body a motion leads against the walls: a death that is played, a monster in a leap |
| `motion_loops.ltx` | A motion that repeats must not jerk where its end meets its beginning |
| `motion_matching.ltx` | A stalker goes by the clip of his movements that is nearest to how his body moves now |
| `motion_search.ltx` | How a body goes on with the moment of its motions that is the nearest to what it does now |
| `motion_steps.ltx` | What the feet of a motion say of it: how fast the body has to go for them not to slide, and when each of them is on the ground |
| `motion_way.ltx` | A motion that carries its body: its way is bent so that it ends where it was told to |
| `turning_bones.ltx` | The sound of a bone that turns: a fan, a wheel |

**Ways**

| File | What it decides |
|---|---|
| `air_ways.ltx` | The air of a level for whatever flies, and the ways through it |
| `climb_surfaces.ltx` | How walls, ceilings and roofs of a level are made into places a body can cling to, and into the ways between them |
| `climbing.ltx` | The way of whoever crawls over walls and ceilings, and his leaps from one to another |
| `doors.ltx` | How people and monsters go through doors: when they ask for one, and how near to a leaf a body passes |
| `flight.ltx` | How whatever flies keeps to its way, comes to a seat, leaves it and shies away |
| `flight_figures.ltx` | How a body in the air keeps its speed, and the figures it flies besides the straight way |
| `ground_ways.ltx` | How a way over the ground is looked for |
| `level_links.ltx` | How a body goes over a link of a level: a ladder, a ledge, a leap, a door |
| `level_ways.ltx` | The ways through the air, over the roads and along the walls of a level, which are made piece by piece as somebody asks for them |
| `movement.ltx` | How creatures on their feet follow a way: what every one of them has in common |
| `moving_body.ltx` | A body that goes by itself: the player, people, beasts |
| `on_feet.ltx` | How a body on its feet goes: the player's and everybody else's |
| `passing.ltx` | How those who walk, crawl, drive and fly mind one another on their ways and go round what stands there |
| `standing_room.ltx` | Whether a body fits where it stands up, crouches or is made |
| `voxel_navigation.ltx` | Where creatures may go on a terrain of voxels after it was changed: the points of the level on it, their covers, the ways over it |
| `way_blocked.ltx` | Somebody who walks and something that moves by itself: a door, a gate, a lift, a platform |
| `way_goals.ltx` | When a way is looked for again because its goal has become another |
| `way_obstacles.ltx` | Things of the physics that stand in the way of those who walk |

**Vehicles**

| File | What it decides |
|---|---|
| `car_body.ltx` | The old cars: their doors, their seats and what breaks on them |
| `helicopter.ltx` | A helicopter: its body, its way and its fire |
| `holder_seat.ltx` | The place behind an object a person may take hold of (a turret, a winch): what such an object does not say itself |
| `seats.ltx` | The seats of vehicles and guns: who sits down, where he gets out and how he drives when nobody steers for him |
| `vehicle_drivers.ltx` | What a driver of a vehicle sees of the road and how he goes among others |
| `vehicle_riders.ltx` | How an NPC takes a seat in a vehicle and leaves it (the scheme `vehicle`, `xr_vehicle.script`) |
| `vehicle_steering.ltx` | How a driver keeps a vehicle on its line: the pedals and the wheel |
| `vehicle_ways.ltx` | The way of a vehicle: over the nodes of the ground, then by arcs it can turn |
| `vehicles.ltx` | How every vehicle drives. What one of them has, its section says |
| `wheels.ltx` | The wheels of a body that drives: how they hang, stand and turn |

**Things of the physics**

| File | What it decides |
|---|---|
| `bodies_outdoors.ltx` | What the weather does to the things of the physics |
| `debris.ltx` | The pieces of broken things: how they fall, when they rest and when they go |
| `footsteps.ltx` | When a foot is heard, and how loudly: of everything that walks |
| `free_bodies.ltx` | Bodies that forces and contacts move: things, the dead, what has come off something |
| `loose_things.ltx` | Small things that lie about: shells, splinters, pieces |
| `moving_things.ltx` | What moves on a level by itself or by a hand: doors, gates, lifts, platforms |
| `panes.ltx` | A pane that breaks: what becomes of its shards |
| `physical_things.ltx` | Things that physics moves |
| `presence.ltx` | How the world answers to a body in it: the player, a creature, a vehicle |
| `surface_contacts.ltx` | What happens where something meets a surface: a foot comes down, a body falls, a thing strikes |
| `walkers.ltx` | Creatures whose feet disturb the loose things on the ground |

**Anomalies**

| File | What it decides |
|---|---|
| `anomalies.ltx` | The anomalies: what holds for all of them, what each kind of force does, and how they are seen, heard and felt in the air |
| `anomaly_contact.ltx` | When a strike of an anomaly counts, and what a bolt shows of it |
| `whirlwind.ltx` | A whirlwind that holds things in the air, tears them and throws them out |

**The weather and the sky**

| File | What it decides |
|---|---|
| `calendar.ltx` | The calendar of the seasons, by the words of `r__season` |
| `climate.ltx` | The climate of the Zone: what the sky does, what falls, what it leaves on the ground and on the water, and how that looks |
| `climate_skies.ltx` | The skies of the climate and the weather of AtmosFear |
| `cloud_cover.ltx` | How much of the sky the clouds of a weather cover, of 1, and how far such a sky darkens |
| `cloud_deck.ltx` | The deck of clouds: how it is drawn, and what of it lies before the sun |
| `cloud_layers.ltx` | The two sheets of cloud a weather's sky has where it draws them as layers on a dome |
| `day_hours.ltx` | The hours of the sky (the clock moved by the length of the season's day) the scripts of the game ask about |
| `environment.ltx` | What the environment tells its services beside the weather |
| `fog_distance.ltx` | How far the fog of a weather stands |
| `lightning.ltx` | Lightning: where a discharge stands, how it looks and how it is heard |
| `low_sun.ltx` | The sun as the weather's light: where the stock one stands, and what becomes of it at the horizon |
| `module_weather.ltx` | What a module lays over the weather |
| `rain.ltx` | The rain where the player stands: how much of it comes to him and how it is heard |
| `rain_sheet.ltx` | The sheet of what falls round the player: rain, snow, lifted grains, and the crowns drops leave |
| `rain_shelter.ltx` | What keeps the rain off the ground round the camera: a square seen from the sky (`engine_sky_maps_rain`) |
| `raindrop_rings.ltx` | The rings the drops of the rain draw on standing water |
| `seasons.ltx` | The calendar winter, and what stands for a line a copy of `dead_air_x64_seasons.ltx` does not have |
| `showers.ltx` | Where the rain of a country falls: heavy rain everywhere, light rain in showers with dry ground between them |
| `sky_maps.ltx` | The maps of what stands round the camera, seen from the sky: for what falls, for a lightning and for the sun |
| `sky_reflected.ltx` | The sky of the moment as what reflects it and is lit by it reads it: two cubes made of the weather's pictures |
| `storm.ltx` | A storm: where its cell stands and how its discharges follow one another |
| `sun_flare.ltx` | The disc of the sun, its flare and its glare |
| `weather.ltx` | How the engine mixes the weather out of its keys, by what clock, and what a storm's timeline adds to it |
| `weather_choice.ltx` | The weather as the player chooses it in the options: what stands while he has chosen nothing |
| `wind.ltx` | The wind service: how the wind lives within what the weather says, what rides on it, and what whoever walks, shoots and blows up does to it |
| `wind_sources.ltx` | The local sources of wind: blasts, anomalies, rotors, fans |

**The ground, the snow and the water**

| File | What it decides |
|---|---|
| `ground_prints.ltx` | How ground without snow gives. Who treads it is `soft_ground.ltx`, how the prints are kept is `tracks.ltx` |
| `level_water.ltx` | The water of a level as it is told from the level's collision: its depth, its banks, where the rain would pool, what runs or stands under a roof |
| `snow_drawn.ltx` | Snow as it is drawn: the surface of it round the player, its light, its weight and what stains it |
| `snow_field.ltx` | The snow field of a level: what of the level is ground, where the snow drifts, thins out and melts, and how it gathers through the year |
| `snow_ground.ltx` | The ground the snow lies on as the renderer sees it, and the snow on roofs |
| `snow_prints.ltx` | What presses the snow and what it leaves there: feet, bodies, things at rest and in motion, blasts, bullets, fires and trodden places |
| `soft_ground.ltx` | What leaves prints in ground without snow: feet, things in motion, the dead, blasts |
| `tracks.ltx` | Tracks: what feet, paws and wheels leave in snow and in soft ground |
| `voxel_edits.ltx` | The changes a module makes to a terrain of voxels (`overlay.voxels`), and what may collide with that terrain |
| `voxel_terrain.ltx` | The terrain a level has as a field of voxels |
| `water.ltx` | The water of a level as the engine works it out: where a point is in it, its rings and wakes, its waves |
| `water_response.ltx` | What water does when something falls into it: puddles, lakes and rivers alike |
| `water_rings.ltx` | The rings on water: of what falls into it, of who wades in it and of the rain |
| `weak_ice.ltx` | The ice of the ponds and the rivers under a weight, a bullet and a blast: where it cracks and gives way, and when its holes close |
| `wet_ground.ltx` | The water on the ground: how the rain wets it and how it dries |
| `winter_materials.ltx` | The materials a winter adds to those of `gamemtl.xr` as the game starts |

**Plants**

| File | What it decides |
|---|---|
| `bushes.ltx` | The bushes that stand where a level's stock ones stood |
| `grass.ltx` | Blade grass: how far and how densely it stands, how it looks and moves, what it is where the data of the seasons are silent |
| `grass_cards.ltx` | The grass of the cards a level was compiled with (its detail objects) |
| `leaf_cards.ltx` | The outline each layer of the leaves' textures is drawn within (`tools/shrubs/textures/leaf_cards.py` writes it) |
| `level_trees.ltx` | The trees a level was compiled with (the tree visuals of its geometry): their light, their wind and the fallen ones |
| `openness.ltx` | What reaches a place of a level: the sky, the wind, the sun |
| `plants.ltx` | The bushes, the trees and the reeds that stand in for a level's stock vegetation: the amounts all of them share |
| `reed_beds.ltx` | The reed beds the blades of grass grow where a level's stock reeds stood |
| `rustle.ltx` | What the wind and the walkers make the plants sound like |
| `tree_billboards.ltx` | The pictures the far trees are drawn with: when they are taken again of the trees as these stand, and with what work |
| `trees.ltx` | The trees that stand where a level's stock ones stood |

**Effects and fires**

| File | What it decides |
|---|---|
| `campfire.ltx` | A campfire: how it flares up and goes out, what the rain does to it and what it does to the snow |
| `classic_effects.ltx` | The effects of `particles.xr` and of loose `.pe` and `.pg` files, which are played as effects of the engine's own language |
| `effect_lights.ltx` | The sparks and the flames that light: lamps without a shadow, as many as an effect has particles |
| `effect_materials.ltx` | What a renderer of an effect is drawn with when it names a texture and no shader |
| `effect_meshes.ltx` | The models an effect throws about: stones, splinters, leaves, birds |
| `effect_sounds.ltx` | The sounds of effects |
| `effect_volumes.ltx` | The smoke and the fire an effect draws as a volume: what one is whose settings say nothing, the rays through it and the shadow it casts |
| `effects.ltx` | How the effects of the world are played: what one costs, when it goes on, who is thinned out |
| `fire_light.ltx` | The light an open fire throws, as it changes from moment to moment |
| `fog_boxes.ltx` | The simulated fog of a level's boxes, which the games it was made for kept in profiles of their own |
| `marks.ltx` | The marks a hit leaves - bullet holes, blood, scorch - on the level and on bodies |
| `simulated_fires.ltx` | Fires and blasts that are gas on cells in place of sprites |
| `smoke_shadow_map.ltx` | The map of the shadows that smoke and the other volumes of effects cast |

**The light and the picture**

| File | What it decides |
|---|---|
| `air_light.ltx` | The light the air shows: the shafts of the sun, the beams of the lamps and of the player's torch |
| `bloom.ltx` | The halo of what is brighter than the picture holds |
| `bounced_light.ltx` | The light of the lamps a surface throws back into the room (`r2_gi`) |
| `depth_of_field.ltx` | What the camera is focused on, beside the settings `r2_dof` |
| `exposure.ltx` | How the picture finds its brightness |
| `extra_light.ltx` | The round light beside the light of a thing, for what the walls throw back (`use_extra_light`) |
| `film.ltx` | Films and moving pictures shown by the interface |
| `finished_picture.ltx` | What the last pass lays over the picture of the world |
| `footage.ltx` | The frames a recording of the game is made of (`r__capture_cine_frames`) |
| `gathered_frames.ltx` | The picture gathered out of several frames, each drawn a part of a pixel aside: the anti-aliasing and the upscalers |
| `glossy_reflections.ltx` | Reflections in glossy surfaces: which of them mirror, and how far the screen itself is asked for the picture |
| `hdr_display.ltx` | A display of high dynamic range: how bright the white of the picture is on it and where its highlights end |
| `lamp_glows.ltx` | The glows a module puts at the lamps of a level |
| `lamp_light.ltx` | How the lamps light, the same for every surface, for the air and for the traced shadows |
| `lamp_shadows.ltx` | The shadows of the lamps: which lamps have them, how large their maps are made, how these are drawn and how long they are kept |
| `lamps.ltx` | The lamps: what one is whose owner says nothing of it, and when it counts as out of sight |
| `lighting_quality.ltx` | What the lamps and the other lights of objects have by `r2_lighting_quality` |
| `material_sets.ltx` | The materials painted for physically based light: a texture with a set of maps of its own |
| `object_light.ltx` | The light on a thing that moves: what of the sky and of the sun reaches it, which lamps do, and how wet the rain has it |
| `quality_presets.ltx` | Quality presets: what a tier pays for with the GPU's time and memory |
| `ray_tracing.ltx` | Ray tracing: what every tier of `r__rt_quality` buys, and how the traced light is gathered, kept and smoothed |
| `returned_light.ltx` | The eyes of animals and the road signs that return the light of a lamp |
| `screen_effects.ltx` | The effects over the whole picture: the blur, the grain, the doubled sight, the colours |
| `screenshot.ltx` | The picture a player takes of the game |
| `seen_marks.ltx` | Who is an enemy, who is a friend and what can be taken, shown in colours of their own when the player has asked for it |
| `shading_rate.ltx` | Where the picture is shaded coarser (`r__vrs`) |
| `sun_light.ltx` | The sun as a lamp: it stands over the player and shines along the weather's direction |
| `sun_shadows.ltx` | The maps of the shadows the sun casts: a square round the camera each, seen from the sun |
| `surface_light.ltx` | How much of the sky's and of the sun's light falls on a thing that moves, and the highlight of a dim lamp |
| `surface_shine.ltx` | How the four kinds of surfaces shine: every power makes a light narrower |
| `surface_textures.ltx` | Textures the picture is made with that no material of a level or of a model names |
| `upscaling.ltx` | The upscalers: how much smaller than the screen the picture is that they are given, and what they draw with |

**What is drawn and what is kept**

| File | What it decides |
|---|---|
| `far_cards.ltx` | The pictures that stand for what is far: the trees of a level, its reeds, the bodies |
| `held_ready.ltx` | What a level holds in memory from its beginning, before anybody needs it |
| `impostors.ltx` | Impostors: the pictures a model that is small on the screen is drawn by |
| `kept_memory.ltx` | What is made once and kept for the next time it is needed |
| `level_distance.ltx` | The static geometry of a level: how far its pieces are drawn |
| `level_dress.ltx` | What a module stands on a level of the game: models, particles, fires |
| `level_lamps.ltx` | The lamps that belong to a level. What the level or the section of a lamp says itself is asked there first |
| `level_leaves.ltx` | The leaves of a level: the pieces its static geometry is drawn in, each within its own draw distance (`level_distance.ltx`) |
| `level_particles.ltx` | The particles that stand in a level from the start: fires, smoke, steam |
| `level_pieces.ltx` | The pieces of a level a module adds to its picture: when one is read and when it goes again |
| `level_sectors.ltx` | The sectors of a level and its portals: in which one a thing stands |
| `loading_ahead.ltx` | What lies on the camera's way is asked for before it is near: pieces of a level, its textures |
| `model_levels.ltx` | The coarser levels made for a model that ships without its own, each of half the triangles of the one before |
| `occlusion.ltx` | What the walls of a level hide (its occluders, `level.hom`) |
| `script_memory.ltx` | When the collector of the scripts' memory works, and how much a frame |
| `size_on_screen.ltx` | How large a thing is on the screen, by which the picture leaves things out, changes their models and draws the relief |
| `subdivision.ltx` | How finely the edges of a model are split near by: a whole number of parts, by the fifth power of its level of detail |
| `texture_streaming.ltx` | How the larger pictures of the textures come and go by what is seen of them |

**The sound**

| File | What it decides |
|---|---|
| `ambience.ltx` | The sounds and effects of the weather round the player |
| `level_music.ltx` | The music a level plays by itself: music_tracks of its section |
| `level_sounds.ltx` | The sounds of a level: those its own file names (`[sounds_random]`) come one by one round the camera |
| `material_acoustics.ltx` | How the materials of the world take sound, for those `gamemtl.xr` gives no acoustics of their own |
| `music_order.ltx` | The places of the lists of music: a list goes on where it ended, in the next start of the game as well |
| `radio.ltx` | The radio of the actor and its stations |
| `sound_air.ltx` | What takes of a sound on its way through the open: the air, a bend round an edge, the wind |
| `sound_events.ltx` | Recordings that follow the numbers of a thing, its turns or its load (`gamedata\sounds\**\*.sndevent`) |
| `sound_layers.ltx` | What a loud sound is heard as beside its own recording |
| `sound_mixing.ltx` | The mix of all that is heard and what a row of its tables has where it says nothing |
| `sound_obstacles.ltx` | What stands in the way of a sound besides the level itself: vehicles, doors, things |
| `sound_open_air.ltx` | What the open air is full of, rain, wind and thunder, as it comes to the listener |
| `sound_playing.ltx` | One sound while it plays: when it is heard, how it comes and goes, how wide and how late it is, and which get a voice |
| `sound_recordings.ltx` | A recording as a file: what it has where it says nothing of itself, and how two pieces are joined |
| `sound_rooms.ltx` | The room a sound is made in and the one the listener is in, as their walls give it |
| `sound_walls.ltx` | The level as a sound meets it: its walls, the sky over it and what a scene asks of it |
| `sound_ways.ltx` | The way of a sound to the listener: through what stands between them, round it, and by the rooms between |
| `spoken_sounds.ltx` | The voices the scripts give to people and beasts (add_sound of an object) |

**The HUD and the lessons**

| File | What it decides |
|---|---|
| `attitude_words.ltx` | The colours the words of a relation and of a reputation are written in |
| `binocular_marks.ltx` | The frames binoculars put around those they see |
| `count_down.ltx` | The count of time on the screen that a place of a level sets going |
| `hud_look.ltx` | How the parts of the HUD look, where its layouts (`maingame.xml` and those beside it) do not say |
| `hud_memory.ltx` | What the HUD keeps of what the game tells it |
| `hud_state.ltx` | What the game tells the HUD of the player and of what is before him, and from where on it tells it |
| `lesson_card.ltx` | The card of a lesson that comes at the side of the screen |
| `lesson_facts.ltx` | The facts the lessons of the game are shown by (`ui_lessons.xml` names them): what has to be so about the player |
| `lesson_times.ltx` | When the cards of the lessons come and how long they stay |
| `message_times.ltx` | How long the messages of the scripts stand on the screen |
| `narrator.ltx` | The narrator: what he tells of the windows, and of the surroundings of the player who cannot see them |
| `notice_signs.ltx` | The signs that stand for words of the game said in passing: the id of the words, and the node `answer_<name>` of `configs\ui\ui_custom_msgs.xml` |
| `tutorials.ltx` | The tutorials of `game_tutorials.xml` and the films in them |
| `weapon_wheel.ltx` | The wheel of weapons and devices. Lengths are units of the interface, 768 to the height of the screen |

**The windows**

| File | What it decides |
|---|---|
| `bag_window.ltx` | The windows of the bag, of trade, of loot and of a container |
| `bench_look.ltx` | The workbench: the picture of the thing, the tree of its upgrades and who works at it |
| `carcass_window.ltx` | The window over the carcass of a mutant: what it says and shows, and how a cut is heard |
| `card_game.ltx` | The game of twenty-one at the table of the scripts |
| `carried_weight.ltx` | What somebody carries, a container holds or a deal weighs, as it stands over the goods |
| `control_defaults.ltx` | What a part of a window is where its layout does not say |
| `font_textures.ltx` | The textures of letters that go by a rule of their own, by a part of their names |
| `game_fonts.ltx` | The fonts of the game: the name of a font in the layouts = the section of the configs it is made from |
| `html_page.ltx` | A page of HTML in the interface: the news of the menu and the screens of a module |
| `icon_sheets.ltx` | The sheets the pictures of things are cut from |
| `interface_colours.ltx` | The window where the colours of the interface are chosen |
| `item_cells.ltx` | A thing in a cell: its wear, its number and how it is taken into the hand |
| `item_grid.ltx` | The grids things lie in: the bag, the slots, a container, the trade |
| `item_look.ltx` | How the card of a thing looks where its layout (`actor_menu_item.xml` and the like) does not say it |
| `item_pictures.ltx` | The pictures of things the interface shows, taken of their models: how a thing is turned for its picture, and how long the picture is kept |
| `item_windows.ltx` | The windows of things: the bag, the trade, a container, the workbench, the card of a thing and things side by side |
| `money.ltx` | The sign behind a sum of money where the texts of the game name no currency |
| `mouse_cursor.ltx` | The cursor of the windows. Lengths are in units of the interface |
| `pop_up_hints.ltx` | The hints that come up beside the cursor |
| `sleep_window.ltx` | The window of the sleep: the picture of the sky in it, and the scale of hours under that |
| `talk_look.ltx` | The window of the talk: what is taken where its layout does not say, and how it is scrolled |
| `talk_window.ltx` | The talk with somebody: where he is looked at and heard from, and how the camera turns to him |
| `typing.ltx` | A line the player types in: the cursor and a key that is held |
| `window_controls.ltx` | The parts the windows are made of: buttons, ticks, lists, fields, sliders and bars |
| `window_focus.ltx` | Where the focus goes when a gamepad or the keys step from one thing of a window to the next |
| `window_gamepad.ltx` | The gamepad in the windows: the steps of the focus, the cursor, the scrolling, the keyboard on the screen |
| `window_lists.ltx` | The rows of the lists that the windows of the scripts fill themselves |
| `window_theme.ltx` | The colours of the theme when the player has chosen another colour, and the pictures a screen of a module stands in place of |

**The PDA and its maps**

| File | What it decides |
|---|---|
| `level_map.ltx` | The map of a level in the PDA and on the HUD: its picture, and what the marks on it tell |
| `map_marks.ltx` | The marks of the map and of the minimap: their types (`ui\map_spots.xml`), how they are shown, and the card of the one under the cursor |
| `map_window.ltx` | The map of the PDA: how it is moved and brought near, how its levels are shown, and the pointers to what lies aside of it |
| `pda_buttons.ltx` | Where a button of an interface of the PDA puts its icon and its caption |
| `pda_device.ltx` | The device in the hands: what its own file does not say of its glass |
| `pda_hands.ltx` | The hands that hold the PDA: the pauses of their motions |
| `pda_interference.ltx` | The bands and dashes over the glass of the PDA under interference |
| `pda_jam.ltx` | The PDA where the network is jammed |
| `pda_look.ltx` | How the pages of the PDA look and answer, where their layouts do not say |
| `pda_module_page.ltx` | The pages a module makes for the PDA: what an item that does not say it itself gets |
| `pda_page_scripts.ltx` | The scripts that make pages of the PDA once, for the canvas of that moment |
| `pda_pages.ltx` | The pages of the PDA: how often what they show is asked anew, and what is taken where the scripts of the page do not say |

**The menu, the options and the photo mode**

| File | What it decides |
|---|---|
| `key_page.ltx` | The list of the actions and of the keys they are on |
| `languages.ltx` | The languages of the game, and what one is whose folder says nothing |
| `main_menu.ltx` | The main menu: the count of the saves, its message, and the world a screen of a module shows behind it |
| `menu_lines.ltx` | The lines of the main menu and the links in its corner |
| `mods_window.ltx` | The menu of the modules and the browser of the catalogue |
| `new_game_bars.ltx` | What the scripts put into the window of a new game when its layout has no place for it |
| `new_game_window.ltx` | The window of a new game: the sets a player begins with, and where the game begins |
| `option_defaults.ltx` | The player's answers that the scripts keep in `[mm_options]` of `axr_options.ltx`: what one is while the file does not have it |
| `option_pictures.ltx` | The pictures of the options: what a row under the cursor changes, as it will be |
| `option_rows.ltx` | The rows of the options |
| `options_window.ltx` | The window of the options |
| `pause.ltx` | The game on pause: the step of the flight without walls |
| `photo_camera.ltx` | The camera of the photo mode: how it flies, its lens and its film, and how a picture is taken |
| `photo_mode.ltx` | The photo mode over the game. What it offers stands in `dead_air_x64_photo.ltx`, and how far the camera flies |
| `photo_panel.ltx` | The panel of the photo mode: what its rows offer, in steps from end to end |
| `photo_screen.ltx` | The panel of the photo mode over the picture, and what is taken where its layout (`ui_photo.xml`) does not say |
| `service_windows.ltx` | The windows of the services of the game: the modules, the updates, the files, the report |
| `start_kit.ltx` | The `[start_kit]` of a module, in place of the sets of the window of a new game |

**The gamepad**

| File | What it decides |
|---|---|
| `button_signs.ltx` | The signs of the buttons of a gamepad and of a mouse, and the strip of hints they make |
| `device_change.ltx` | When the mouse takes over from a gamepad, and a gamepad from the mouse |
| `gamepad_feel.ltx` | What the gamepad gives to the hands and to the eye: its motors (0 to 1), its triggers and its light |
| `gamepad_look.ltx` | The look stick of a gamepad: the view turns faster while the stick is held at its edge, unless the player aims |
| `gamepad_reading.ltx` | What the game makes of what a gamepad says, before any of it is an action |

**Loading and saves**

| File | What it decides |
|---|---|
| `level_crossing.ltx` | The way from one level to another |
| `loading_pace.ltx` | How the time of a loading is shared out between the work and the screen in front of it |
| `loading_screen.ltx` | The loading screen: what its layout (`ui_mm_loading_screen.xml`) does not say, how it is drawn and when it goes |
| `save_sign.ltx` | The sign of saving: a gas mask in a ring of ticks |
| `saves.ltx` | The saves: the name one is offered, its picture, and the list of them |
| `taskbar_picture.ltx` | The picture of the minimized game over its button in the taskbar, while the game goes on in the background |

**Modules and quests**

| File | What it decides |
|---|---|
| `module_boosters.ltx` | The boosters a module names in its `mod.ltx`, and the scripts start by their names |
| `module_characters.ltx` | What a character of a module (`*.npcasset`) is where its file is silent |
| `module_graph.ltx` | Levels of modules in the graph of the game |
| `module_places.ltx` | The ways modules draw over a level (`[path:...]`) and the places their scripts name (`xms.patrol_point`) |
| `module_screens.ltx` | What a module's `mod.ltx` leaves unsaid of its screens and of its cursor |
| `module_things.ltx` | What a module adds to a level by its `overlay.things`: what a thing is where its block is silent, and how far what the block says may go |
| `module_updates.ltx` | Updates of the modules by the Mod Browser |
| `quests.ltx` | The quests of modules (`*.nqasset`) and their behaviour graphs (`*.behasset`): how often they and their conditions are looked at, and what the game makes of a word of theirs |
| `screen_layers.ltx` | The layers a module's screen is made of |
| `script_calls.ltx` | What the calls `level.*` of the scripts do beside what they are told |
| `script_camera.ltx` | The camera a script moves, when the script does not say how smoothly: a moving average over frames of 1/60 of a second |

**The tools of the makers**

| File | What it decides |
|---|---|
| `console_window.ltx` | The window of the console. Places and sizes are in lines of a screen of 1080 |
| `debug_menu.ltx` | The debug menu: what its tabs list and how much they give, and what is taken where the script does not say |
| `debug_tools.ltx` | The windows of the engine's own tools: the profiler, the effects that play, the tuning |
| `debug_window.ltx` | The window of debugging: how its list is searched and how its parts lie |
| `demo_camera.ltx` | The camera of `demo_record` and `demo_play` |
| `developer_window.ltx` | The window for developers: what it creates, the object under the sight, the icons |
| `saved_points.ltx` | A window of the makers that writes down where the player stands as a point of a level, with what is to stand there |
| `spawner.ltx` | The window of debugging that makes any thing of the game, and its groups |
| `statistics.ltx` | What is drawn over the picture to tell how the game runs |
