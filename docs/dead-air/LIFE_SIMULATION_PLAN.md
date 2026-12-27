# The life of the Zone: how the new world simulation is to be built

A plan of 27.12.2026. Nothing of it is built. It says what the player gets, what stands under it in the engine, in what
order the work goes and how each step is accepted. When the work is done, a document named LIFE describes the simulation
as it is built and takes the place of this file.

The rules it follows are those of `ENGINE_ARCHITECTURE.md` and `PROJECT_RULES.md`: one owner for every piece of state,
the frame is declared, nothing waits on the primary thread, a new kind of thing is data, old content is untouched, there
is one way of doing a thing, a gain is measured before it is claimed, everything works on Windows and on Linux.

**How the numbers are to be read.** A number of section 1 was read in the sources, counted over the base content or
measured on saves. Every other number is a *starting value* or a *target*: it lies in data or in a test, stage 0 or the
stage that uses it confirms or corrects it. Nothing here is a promise of speed.

## 0. The plan in one page

**What is asked.** The whole world lives its own life within limits: everybody has wishes, a character, aims, a day, a
past, a faction and a home; key people are bound to their role; mutants behave as the world demands; the degradation of
the Zone is improved and its speed can be set down to a full stop. It runs beside the frame, on several threads, as
modules. Mods made by others keep working, and nothing in it is written for any of them.

**What is built.**

1. A pure module `xrLife`: persons, companies, places, beasts, factions, goods, the journal and the clock of the Zone.
   It knows numbers only: no script, no server object, no name of content.
2. A bridge that turns the registries of the game into *facts* for it and its *intents* into ordinary changes of
   ordinary objects. The server object stays the only truth about who exists.
3. Decisions: every decision the scripts take today has one holder. Where the function is that of the base content the
   core decides; where somebody else wrote it, it goes on deciding. It is recognised by what it says, never by whose it
   is.
4. A clock of the Zone's age with a speed from 0 up, which every old condition follows without being edited.

**Six sentences that decide everything else.**

- *The far world is computed by events, not by turns*: whoever walks, sleeps or waits costs nothing until the moment it
  ends.
- *One rule for near and far*: the core says what and until when, the AI near the player says how, and scripts never
  learn which of the two is at work.
- *Everybody comes from somewhere and goes somewhere*: nobody is made in place, nobody disappears without a record.
- *A script's or a quest's word stands above every wish.*
- *Everybody acts as who he is*: faction, squad and rank set the frame first, and no need or draw leads out of it (6.6).
- *What the player cannot notice is not simulated.* A mechanism is admitted only if it is met in one of six ways: he
  sees somebody do it, hears it, finds its trace, is told of it, is changed by it in what he can buy or where he can go,
  or meets its hero again. A mechanism whose removal moves none of the counters of section 24 is deleted before its
  stage is accepted.

## 1. What there is

### 1.1 Findings

| Finding | Where | What follows |
|---|---|---|
| The offline world runs as one burst each 265 ms: median 3.46 ms, highest 3.57 ms; a frame with it takes 20.4 ms instead of 16.7. Spread over the frames it would be 0.2 ms | `CALifeUpdateManager`, `alife_schedule_registry_inline.h` | the burst is what is felt, not the sum; it has to go |
| Free people choose the next place by an even draw among the terrains marked for their community (`simulation_objects_props.ltx`): every weight of need, hour and distance is 0 | `simulation_objects.script:8-17, 170-378` | nobody has a reason; there is nothing to tell the player |
| There is no day: hours of the sleeping job and of the mutants stand in comments; a person leaves his job only for one of a strictly higher priority | `gulag_general.script:161`, `sim_board.script:24-40`, `smart_terrain.script:705` | who got the bed sleeps round the clock |
| Jobs exist on the player's level only; on the other levels a squad is a point | `smart_terrain.script:143, 456, 487, 611, 652` | a person elsewhere has no occupation to be found in |
| Nobody may choose the player's level from another one, and mutants never leave theirs | `simulation_objects.script:297-314` | the player's level only loses people; the timers of births refill it |
| 28 % of the mutant squads of a save at day 21 stand locked for good | `__lock`, `sim_squad_scripted.script:310, 418` | a failed choice must never be final |
| A birth that is late by more than 1.1 periods is dropped | `smart_terrain.script:1710-1716` | the longer the player sleeps, the less the world lives |
| The check of a terrain's room is a comment; the options of population act on no birth: 0 of 1,372 names match their test | `smart_terrain.script:1694-1699, 1725-1738` | the options are to work by the kind of a squad |
| A person who dies far away is *removed*: no body, no goods, no callback, no record. Far fights are off by default | `sim_squad_scripted.script:474-504`, `axr_options.ltx:63` | one way of death for everybody |
| An emission touches only people who are online on the player's level. The making of zombified people from its victims is a comment, so they vanish; the final loop compares with an undefined name and never acts | `surge_manager.script:1170-1206, 1252-1277, 1343` | an event of the whole Zone, with bodies and with the turned |
| An emission due during a sleep is counted, artefacts return, nobody is hurt | `surge_manager.script:184-186, 240-280, 460-466` | the world has to live through the skipped hours |
| A trader's stock is destroyed and made again every 259,200 s of the game, what the player sold to him included | `InventoryOwner.cpp:466-512`, `trade_manager.script:67-80` | nothing people do changes a shelf |
| A person who sells is paid nothing, and only a stock of exactly one is sold | `axr_trade_manager.script:105, 128, 141` | purses are fiction |
| The news invents its senders | `dynamic_news_manager.script:292-330` | a lie the player can check |
| Changed relations between factions are not saved and leak from one game into the next | `relations.cpp:48, 76` | relations by name in the save |
| Coming online begins everything anew: the first point of the way, the motion of entry, forgotten needs | `xr_motivator.script:39, 172-181` | a base sits down at once when the player arrives |
| Satiety of a beast is a constant | `base_monster.h:167-168` | hunger is not real yet |
| The figures beyond the online radius guess the pastime from pieces of job names, and one reader compares with the name of a faction | `far_life_game.cpp:125-140`, `far_reader.cpp:162` | names of content in code: they have to leave |

### 1.2 The world in numbers

| What | Value |
|---|---|
| Objects of the world | 27,709 of 65,535 ids |
| At the start of a game | 217-218 squads with 505-516 people, 231 squads with 580-620 mutants |
| Day 21 of a played save | 294 squads of people, 682 of mutants with 1,895 animals |
| Squads by community at the start | loners 64, bandits 41, Monolith 27, Clear Sky 18, zombified 15 (about 63 persons), Duty 14, mercenaries 11, ecologists 11, army 10, Freedom 6, one more |
| Places | 443 smart terrains on 32 of 34 levels, 375 of them lairs, 26 with service jobs, 134 with shelter, room for 727-731 squads |
| Graph | 5,528 vertices, 13,935 edges, 109 directed pairs of levels |
| Seats by the names of patrol paths | 139 beds in 59 terrains, 968 walkers, 686 guards, 291 patrols, 85 snipers, 1,024 shelters; 344 fires with 2,197 places |
| Quotas of mutant births | 869 squads in week 1, 1,047 in week 9; they are ceilings |
| Time | factor 3.33: a game day is 7.2 real hours, a game week about 50; factor 10 during emissions and storms, and for good in 8 of 64 old saves |
| Far walking | 0.3 m a second of the game, 1.0 m a real second at factor 3.33 |
| Emission, psi storm | 24-48 h and 48-96 h of the game with the default options; an emission lasts 222 real seconds |
| Frame of a save | 18-54 ms against a target of 16 |

Counts change with modules. The code takes them from the registries and never holds one.

### 1.3 The degradation of today

- One function, `xr_conditions.actor_week_in_zone(n)`, answers `clamp(days / 7, 0, 9) + 1 >= n`. It is asked in 435
  places of 169 files: 256 in the birth lines of terrains, 171 in the prices of 19 traders, 8 for squads of the Bar that
  leave in weeks 8 and 9.
- The last step comes on day 56: about 404 waking real hours. Most players never see it. The steps before it are few, so
  the Zone seems to stand still and then to jump.
- It grows unevenly: the marshes +64 %, the Cordon +48 %, Jupiter +2 %, Zaton +1 %, the centre 0.
- The reward formula (`degradation_get_reward`, `xr_effects.script:6321-6343`) is not limited: after day 70 the share
  paid in goods passes 100 %.
- The start of the game is read from the configuration at every load and is not in the save
  (`alife_time_manager.cpp:13-46`).
- Nothing people or the player do changes it, and nothing explains it.

What is good in it stays: the Zone gets harder, everybody can feel it, and it is a mark of this game.

### 1.4 What was not measured

The cost of a birth, of a release and of a squad coming online; the behaviour on processors of four to six cores; a late
save under the profiler; what the present game scores on the counters of section 24. These are the content of stage 0,
and no stage relies on them before.

## 2. What the player gets

### 2.1 A day

Day 23 at the default speed, on the Cordon and on the way north. The section that holds the mechanism stands in
brackets.

- **05:40.** The fire is low. Four sleep, one man keeps the watch (8). At six he wakes the next one and lies down in the
  bed that was just left. The player who slept here yesterday knows two of the faces (4).
- **07:15.** Two eat. A third sells an artefact and says where it was: the field by the tunnel, "nothing left there
  now". It is true: the field is empty when the player comes (9, 13).
- **08:00.** Three men leave the gate with a parcel of medicine for the Bar. Asked where they go, the leader says it,
  because that is where they go. They can be followed all the way (6, 9).
- **08:30.** A guide leads four newcomers in from the southern passage. A week later one of them stands at the fire of
  another camp, another is a body in the bushes with his last note in the PDA (6, 14).
- **10:00.** Shots behind the embankment: bandits ask a toll of two loners. Far away it is heard for three real minutes;
  an hour later there are cartridge cases, one body and a wounded man under a tree who will remember help (9).
- **13:00.** The dogs lie at their lair. A lair the player cleared yesterday is still empty; in the evening a pair walks
  in from the east (10).
- **16:00.** People begin to come home early: the signs of an emission are there. The camp fills up, enemies sit in one
  cellar and do not shoot. Two were too far away. One lies on the road; the other is met two days later, with his name
  and dead eyes (12).
- **20:00-23:00.** The fires are full. A Duty man tells of the assault on the depot as he saw it; at Yanov nobody has
  heard of it yet (7, 14).
- **02:00.** Two on the walls, everybody else asleep. Bloodsuckers are out, and few people travel, each with a reason
  (8, 10).

### 2.2 Weeks

A base loses its outer posts one by one and says so. A road is no longer used. The trader's shelf thins and fills again
when a caravan arrives. A known face is gone: dead, or home with his savings after a last evening at the fire. A region
where lairs are cleared and posts are held stays quieter than its neighbour. With the degradation stopped all of this
goes on, but the Zone does not get worse.

### 2.3 What it does not become

- Not a strategy game on a map: there is no screen of the simulation, no gauge, no list of needs. The game tells, or
  stays silent (`INTERFACE_PLAN.md`, "The rule of the minimum").
- Not a world that ends: no winner of the war, no last stage in which nothing happens, no service that a player loses to
  a dice.
- Not a director: nothing is born near the player to entertain him.

### 2.4 Density decides

At 7.2 real hours a game day, 400 contacts a day in the whole world are only about 1.7 an hour on the player's level.
More dead people cannot fill the silence: the world would be empty in a month. Therefore:

1. The audible layer is made of *cheap* contacts: hunts, shots at beasts, warnings, tolls, quarrels that break off,
   greetings, a shared fire. Most of them end without a death.
2. An occupied camp on the way is a contact too; a level has about 14 places.
3. The turnover of people is 2-3.5 % a game day: 10-18 persons die or leave, 3-5 parties of 2-5 persons enter. The
   player does not notice it as a loss, but knows after a week that people come and go.
4. The limits "a contact each 5-12 real minutes" and "4-15 events of others an hour" are set finally after the present
   game has been counted with the same counters.

## 3. The shape of it

```
 scripts, quests, modes          server objects, registries                 xms.life, NQ
        |  orders, held decisions          |  who exists                        |  questions, orders
        v                                  v                                    v
 run/life_decisions  ------->  alife/life_facts  ->  facts (sorted, by time)
                                                        |
                                                        v
                       xrLife: one background job at a time, a batch each 0.5 s of real time or at a leap
                       people | companies | places | beasts | factions | zone | goods | journal
                       frozen reading -> decisions -> ordered writing
                                                        |
                 +--------------------------------------+-------------------------------+
                 v                                                                      v
        immutable snapshot                                                          intents
   save, far figures, Lua, talk, news, tests                        alife/life_intents, in Phase::Schedule
                                                                    births, legs, jobs, goods, fields, callbacks
```

| Part | Place | Knows |
|---|---|---|
| Core | a module of its own, `xrLife`, beside `xrCrowd`; it links `xrCore` only | numbers and rows |
| Bridge | in `src/xrGame/alife`: `life_facts`, `life_intents`, `life_death`, `life_evidence` | server objects |
| Run | in `src/xrGame/run`: `life_game`, `life_decisions`, `life_rules`, `life_far` | the frame, functions of the scripts that decide something, configuration |
| Text of functions | in `src/xrScriptEngine`: `script_text` | text of a script as it is loaded |
| Interface for scripts | in `src/xrGame/script`: `life_script`, which gives `xms.life` | Lua |
| Facade | `dead_air_x64_life.script` | the tables of the game's scripts |
| Data | `dead_air_x64_life.ltx`, `dead_air_x64_life_decisions.ltx` (generated) | rows |

**Who owns what.** Who exists, who holds which item, health and money of an object: the server object, as today.
Everything new (serials, needs, memory, plans, accounts, age of the Zone): the core. Position of a far company: a
formula in the core, written into the object by one writer, `OfflineLeg`, once for each vertex passed. How a person near
the player moves, aims, speaks: the AI of `NPC_AI.md`, unchanged.

**Order of command**, the same everywhere:

1. an order of a script, a quest, a scene, a companion (`scripted_target`, a held squad, a behaviour graph);
2. a place given by data (`target_smart`), objects of the story;
3. World Rules of a mode;
4. the old limits: `max_population`, `respawn_params`, `sim_avail`, `faction_controlled` are permissions and ceilings,
   never aims; the marks of `simulation_objects_props.ltx` say which community may choose a place and how gladly (6.4);
5. an order of the faction;
6. the person's or the pack's own wish.

## 4. Persons

### 4.1 Identity

- A person gets a serial `u32`, given once and never again. The `u16` id belongs to his present body: the engine hands
  ids out again. Ties, memories, the journal, tasks and quests hold serials.
- A living person remains a registered server object, since scripts walk ids and tables. No inhabitant exists only in
  the core.
- The record is bound to the object by its id, the CRC of its section, his name and his profile. Id and section alone
  would confuse two men of one common section after a save has been played elsewhere.
- The dead and those who left keep a serial, a name and a last line in the journal as long as anybody refers to them.
- The player is the person with serial 1: his deeds are facts with witnesses like anybody's.

### 4.2 The record

Two arrays by index. All fields are whole numbers; nothing in them is a pointer.

| Hot, 64 bytes: all that a step reads | Cold, about 160 bytes |
|---|---|
| serial, object, company, home, place, seat | 8 ties: serial, value, kind, day |
| community, class of freedom, calling, rank, health | 6 memories: entry of the journal, part in it, weight, day |
| four moments at which a need was last met | name, profile, origin, motive |
| five traits | counters: people, beasts, artefacts, outings, wounds, saved, places known |
| occupation patch: what, where, until, by whom | the dream: kind, object, how far it is |
| purse, wounded until, flags, generation, number of draws so far (17.4) | the day he entered the Zone and the way he came |

The arrays are reserved for 4,096 living persons and grow beyond it: a large mod meets no limit but that of the ids.

### 4.3 Needs

Four, each stored as *the moment it was last met*. Nothing is decremented; the value is a division, the same for any
length of a step: `need(t) = clamp((t - met) / period, 0, 1)`.

| Need | Period | Met by | Noticed as |
|---|---|---|---|
| Rest | 16 h | 5-8 h of sleep in a bed, by a fire, on a seat | who sleeps and who watches |
| Food | 10 h | a meal of 20 minutes by a fire, at a bar, on the way | the evening at the fire; hunger in a base without supply |
| Supplies | 6 days, less after a fight or a wound | a trader or the store of the base | he goes to trade; his body carries little |
| Pay | 5 days, less for the greedy | an outing that brought something, wages | the reason why companies leave at all |

An unmet need changes the choice and nothing else. It never kills, never makes a thief or a murderer, and never takes a
guard off his post. Danger is not a need: it is the risk in every choice (6.4). Company is not a need: it is a taste for
the evening.

### 4.4 Character

Five traits from -100 to 100, derived once from the seed of the world and the serial, bent by what the character's
profile already says (rank, reputation, community, panic). Somebody known to the game stays who he is; two men of one
profile differ. A trait that cannot be seen does not exist:

| Trait | Changes | Seen as |
|---|---|---|
| Courage | weight of risk, the moment a fight is broken off; feeds the tempers and `courage` of the AI near the player | who runs, who covers |
| Greed | period of pay, toll, what he takes from a fallen comrade | who robs, who shares |
| Loyalty | whether he stays, searches for the missing, pursues a killer | who comes for his friend |
| Company | the evening: fire, story, guitar, or a quiet corner | who sits together |
| Diligence | readiness in the morning, the post at night, work in the camp | who dozes on duty |

There are no skills beside the rank of the game: a player sees a rank, not a table. Rank grows by the present gains for
what the journal records, at most one class in ten days far away, since rank decides the kit.

### 4.5 Wishes and the dream

- *Now*: a need and the hour.
- *This day*: the purpose of the outing (6.3), within the frame of his faction, squad and rank (6.6).
- *Of a life*: one dream with a finish: savings to go home with, a better rifle or suit, a place in a faction, a sought
  person, a debt, the centre, knowledge of a region. Kinds are rows of data with a condition, a step to take and an end.

A dream bends the choice of outings, can be told by the person, and *ends*: he takes a farewell evening and walks out by
the passage he came by, puts on the new suit, joins, finds the grave. This is also the natural exit that keeps the
people fresh. A dream changes only when it ends, when its object is known to be lost, or once in twenty days by
character.

### 4.6 A past

At a new game and for every newcomer the past is *derived*, not invented as events: how long in the Zone, by which way
he came, which region he knows, ties with his comrades, a motive. The biography of the profile stays as it is. From that
day on the past is the journal: the six heaviest entries he took part in are what he tells at the fire and what his PDA
holds when he is found. A lighter one gives place to a heavier.

Ties arise from entries only: a shared fight +10, a rescue +40, an evening together +1 up to 30, the loot of a friend's
body taken -40. Kinds: friend, debtor, saviour, foe, leader. A friend of the killed hears of it; a friend of the friend
does not.

### 4.7 Calling

Hunter, seeker, guard, courier, guide, trader, mechanic, medic, barman, leader, scientist, novice: taken from the
evidence of the profile and the jobs, else by draw from the row of the community. The calling weights outings and work
in the camp. It is data: a module adds a row.

### 4.8 What he owns

The inventory of the object stays the truth. The core holds a copy of the purse and four counts (meals, dressings,
rounds, valuables) while the person is far away; they become items when he comes online, dies within reach of the player
or trades with him, and go back into counts when he leaves. An item a module protects (`xms_nq.kept_from_npcs`) is never
counted, moved or sold. Endless magazines stay: the balance of fights and of old weapons stands on them; rounds are
charged after a fight, and who is short is careful and trades first.

A better kit is bought, found or issued at a rise of rank, always while the person is not an object of the level and
always from the sections his community and profile already use.

### 4.9 Wounds

A wound has a term: two days, one with a medic. A wounded person goes to the nearest seat of a medic or lies where he
fell and may be found. Coming online writes health into the body, going offline reads it. Wounds lower strength in far
fights and keep him from outings.

### 4.10 One way out of life

Whatever kills (a shot near the player, a far fight, an emission, a script) goes through one function of the bridge,
`life_death`:

1. *May he die?* is asked for causes of the simulation. An order of a script or of the player's hand is always obeyed.
2. The entry is written: when, where, by whom, why, who saw it.
3. The body: near the player as today. Far away a **new** function of the simulator writes health and the time of death
   as `CSE_ALifeCreatureAbstract::on_death` does, takes the person out of his squad and out of the schedule, and leaves
   place and belongings. The present `CALifeSimulator::kill_entity` cannot serve: it asserts that the dead has no
   belongings and moves him to a random point.
4. What follows: his company takes ammunition and medicine if it held the ground; ties hear of it when the news reaches
   them; his seat becomes free; the place is feared; the callback `squad_on_npc_death` and the counters
   `m_data.se_object` get what they get today.
5. Far bodies stay as objects: at most 3 at a place, 24 on a level, two days. The rule of bodies near the player stays;
   a body somebody remembers goes last.
6. A person who leaves the Zone is released through the present safe point, with what he carries; nothing of a quest is
   ever on him (4.8).

## 5. Freedom and key people

### 5.1 Four classes

| Class | May | May not | Who, by evidence |
|---|---|---|---|
| **Fixed** | have a day at his own place, shelter from an emission, remember, talk | leave it; be killed by the simulation | traders and services with an exclusive job, givers of main tasks, those who cannot walk |
| **Tethered** | the same, and walks within his base, inspection of posts, a move data name | choose an aim of his own; be killed by the simulation | leaders, persons of the story |
| **Household** | everything within a base: rota, friends, purchases, outings of a day, a farewell | leave the household below its minimum | garrisons of the places with services |
| **Free** | everything | take the exclusive place of another | everybody else and all who come later |

### 5.2 The class is found by evidence, never by a list of names

One function, `life_evidence`, answers for everybody who asks: `who_is` of the scripts, World Rules, emissions, fights,
tasks. The first that applies wins, and doubt gives the stricter class:

1. an explicit word: the key `life_class` of the character, the squad or the object, or `xms.life.keep`;
2. he cannot walk;
3. a script or a quest holds him now (for as long as it does);
4. he has a service: a trade profile, a repair, a guide's or a medic's dialogue, an exclusive job, a mark on the map;
5. he has a story id, or a condition list, a task or a script asks for him or his squad (an index over the lists built
   at load). The birth lines of terrains do not count: 226 of the 578 uses of `squad_exist` stand there and only limit a
   number;
6. he belongs to a place: `target_smart`, a place in the household of a base;
7. otherwise he is free.

A trader of an unknown module is Fixed *because he trades*. Its author does not have to know that this plan exists.

### 5.3 What protects them

- The simulation never kills, moves, recruits or releases a Fixed or a Tethered person, and never stakes the place he
  lives in.
- The player and explicit orders of scripts may, as today. Zero immunities are evidence of importance, not a protection:
  `kill_npc`, emissions and removal ignore them.
- `on duty for the player`: whoever the player has a task from, a deal with or a talk open to stays reachable until it
  ends. The flag is counted by reason; each holder gives back his own.
- A person of the story with a script order is held by that order; the core only keeps his record.

### 5.4 They live too

A trader sleeps from one to six where his place has a bed or a seat to doze on, else he stays at the counter; he eats,
he talks with those who come in the evening. **The service never closes**: whoever sleeps is woken and serves, so no old
dialogue and no task finds a shut door. A leader walks his posts by day. A medic sits by the wounded. All of it uses
seats and motions the place already has.

### 5.5 Succession

A role (leader, trader, mechanic, medic, barman, chief of the guard, guide, scientist) has a holder. If the holder was
killed by the player or a script and data name a substitute (they do for the marshes and the Bar) or allow one
(`life_succession`), the substitute *walks in* within two days and it is told. Without a word of data the role stays
empty, as today: the core never invents a trader. A leader of a free company or of an ordinary garrison is replaced at
once by the highest rank with loyalty above zero.

## 6. Companies and outings

### 6.1 The company

The squad is the body that travels, the person is the unit of the day inside a place. A company is **stable**: the
player learns three men, not a lottery. Its members change by four events: a death, wherever it happens, and, always at
home and never in view, a farewell, a survivor who joins another company, a novice who is taken in. Squads that a
script, a story, a module or `squad_exist` asks for never merge, split or leave.

A company has a home: the place its people sleep in, keep their goods and return to. A free company without a home takes
the nearest friendly place with a free bed or a fire. If home is lost, they look for the next one, and this is an entry
of the journal.

### 6.2 The household of a base

A place with service jobs is a base (26 in the base content, by the jobs; the property `base` is not reliable). Its
garrison never falls below `max(guard seats / 2, 3)`; only the surplus goes on outings. The leader gives the rota (8.4);
orders of the faction come through him.

### 6.3 The twelve outings

Rows of data; a module adds its own of the same shape. The last column is the stage that brings it (26), together with
everything it needs: no outing is begun before its result exists.

| Outing | Who | Aim | When | What it leaves | Stage |
|---|---|---|---|---|---|
| Trade | who has goods or a need (who may at all: 6.6) | a trader of a friendly base | day | people at the counter, news, from stage 7 goods | 3 |
| Visit | who likes company | the fire of friends | evening | ties, rumours, a story | 3 |
| Search | seekers, scientists | an artefact field, best after an emission | day | a rival at the field, from stage 7 an emptied one | 3 |
| Patrol | factions | a ring of two to four own places | day | less fear, meetings on the road | 3 |
| Guide | guides | from a passage to the first base | day | newcomers | 3 |
| Leaving | who has reached his dream, or is worn out by age and wounds | the passage | morning | a farewell and an empty place | 3 |
| Relief | households | an outpost | 6 and 18 | the guard is changed | 4 |
| Hunt | hunters, Duty, the poor | a lair within reach | dawn, dusk | shots, carcasses, parts sold | 5 |
| Toll | bandits; the army at its checkpoints | a road many use | day | a talk, money or a fight | 5 |
| Search for the missing | friends | the last known place | day | a body found, a man brought home, a pursuit | 5 |
| Caravan | couriers with guards | a base short of goods | day | goods on the shelf, or a robbery | 7 |
| Raid | factions with a campaign | the stake (7.4) | muster in the evening, assault at dawn | a battle, a new owner or a retreat | 8 |

An outing belongs to a **company**: its leader draws for all of them, at home, from the needs and dreams of its members.
Who belongs to a household is sent by the rota, two to four at a time.

### 6.4 The choice

Three steps. What faction, squad and rank do not admit is taken out first (6.6). Then the *urgency*, one of six: order,
danger, story and fixed role, rota, pressing need, wish. In the most urgent class that has an option a weight decides:

`weight = base · mark · need · hour · trait · dream · road · risk · room · fresh`

Every factor comes from a table of whole numbers and lies between 0.05 and 5. `mark` is the number a community has at
the place in `simulation_objects_props.ltx`; without one the place is not offered, so a mod that changes only this file
changes the choice as before. `need = 0.25 + 1.75 n`; `road` falls with the hours of the way; `risk` is what *this*
company has heard of the place and the road, bent by courage; `room` falls with those who are there or on the way;
`fresh` halves a place visited in the last three days. The present choice counts a quarter more.

Candidates come from an index "class of place and region", sixteen at most. Of those with at least 0.6 of the best
weight, four at most, one is drawn in proportion. The three largest factors are kept: they are the *reason*, which the
person can say and `life_why` prints.

A choice that finds nothing is an answer: stay, rest, try again after a pause that grows from one hour to eight. There
is no lock.

### 6.5 Where people come from and go

- **Sources** are places named by data for a community: southern passages for loners, bandits and mercenaries,
  checkpoints and landing places for army and scientists, the north for the Monolith, the outer swamps for Clear Sky. A
  community without a source takes the nearest passage of the level it holds.
- Once a day per community: `missing = start · curve of the age · option - alive`. Within 5 % nobody comes. Below that
  one party of 2-5 newcomers enters, below 85 % two. With this rule and a turnover of 3.5 % a day the number stays
  between 92 and 100 % of the curve; a band of 10 % was calculated too and falls out of the limit of counter 15 in two
  runs of three.
- `start` is the number alive when the world is composed. For an old save it is worked out at its first load (22).
- Whoever is born is made by the scripts' own functions from the lines and sections the terrains name (19.3), is placed
  at the source before anything sees him, and walks to the terrain that asked for him. That is his first order; after it
  he is free.
- **Exits**: death, leaving, the change by an emission, joining another faction. A place that falls empty is filled by
  people who walk there.

### 6.6 The frame: faction, squad and rank

Needs, traits and weights choose among the things a person *could* do. What he would never do is not made unlikely, it
is **not offered**. Four masks are laid over the candidates before any weight is worked out:

`allowed = faction(act, other side, region) & squad(act) & rank(act, region) & place(act)`

- The frame holds for everything the core decides: outings, meetings, toll, help, truces, raids, orders of a council, a
  change of faction, the rota, dreams, what somebody tells at the fire.
- No need, trait, weight or draw leads past it. If it leaves nothing, the company stays at home, and `life_why` names
  the mask that closed the rest.
- Only a script, a story or the player's own hand may ask for more, because that is an author's word.
- It is data (21.1), reviewed row by row by the owner before stage 3, and counted: counter 23 has to be zero.

**What a faction does.** `+` of its own accord, `o` under the condition named below, `-` never.

| | Trade | Visit | Search | Patrol | Guide | Leaving | Relief | Hunt | Toll | Missing | Caravan | Raid | How far from home |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Loners | + | + | + | - | + | + | o | + | - | + | + | - | anywhere their rank allows |
| Clear Sky | + | + | + | + | + | o | + | + | - | + | + | o | home and near; beyond to study a field |
| Bandits | + | + | o | - | - | + | o | - | + | o | - | o | home and near |
| Duty | + | + | - | + | - | o | + | + | - | + | + | + | home and near; beyond with a campaign or after a nest |
| Freedom | + | + | + | + | + | + | + | o | - | + | + | + | home and near; beyond as traders |
| Army | - | - | - | + | - | - | + | o | o | + | - | + | the perimeter and its garrisons; beyond by order only |
| Ecologists | o | - | + | - | - | - | - | - | - | o | - | - | fields within a day's way, back by 17 |
| Mercenaries | + | o | - | o | - | + | + | - | - | + | o | o | wherever the contract is |
| Monolith | - | - | - | + | - | - | + | - | - | - | - | + | home; near only with a raid |
| Zombified | - | - | - | - | - | - | - | - | - | - | - | - | wander on the level they are on |

- *Loners* have no command: no campaign, no patrol; they relieve a guard only in a camp that is theirs, they defend it,
  and they come when a friend calls.
- *Clear Sky* raids only to win back the swamps; its people leave the Zone only when nothing holds the faction together.
- *Bandits* have no single head: every camp is its own master and raids only weaker neighbours. They search a field when
  it lies on their way, look for a missing man if he carried goods, never attack a base of Duty or the army, and let
  whoever has paid go for a day.
- *Duty* shoots at beasts on sight and hunts without pay; warns once at its gate and then fires; neither takes nor pays
  toll; does not deal with bandits; gives artefacts it finds to the scientists; withdraws its outer posts at dusk. A man
  leaves it only with his leader's word.
- *Freedom* closes no road and feeds any neutral guest; it hunts what threatens a passage.
- *Army* holds checkpoints and garrisons, moves by order, is supplied from the air and sells nothing. It takes money for
  a passage only where no officer stands by. It hunts what comes to the perimeter.
- *Ecologists* never attack first and never go out without a guard; they buy where they are and go to a neighbour's base
  only for a sample.
- *Mercenaries* work under contract: a patrol, an escort or a raid is somebody's order, and nobody learns whose. They
  visit only their own and have no fire for strangers.
- *Monolith* does not trade, talk, flee or shelter from an emission. *Zombified* have no plan at all.

*Home* is a level on which a faction has a household or at least two companies when the world is composed, *near* is one
passage from it. The base scripts already draw such a line for the Monolith (`smart_terrain.script:37-56`); here every
faction has one. A lone garrison elsewhere keeps to its place.

**How two sides deal with each other.** The relations of the data give the first two rows; the kind of a hostile pair is
a row of `[life_pair_*]`.

| Kind | Pairs of the base content | Words | Toll | Surrender | Truce |
|---|---|---|---|---|---|
| Own | one faction | all | - | - | - |
| Neutral | relation 0 | greeting, trade, a guest at the fire, one warning at a gate | - | - | - |
| Prey | bandits with loners, Clear Sky and ecologists; mercenaries with the same when a contract says so | a demand first, a shot when it is refused | yes | yes | an emission |
| War | Duty and Freedom, both with mercenaries; the army with those it hunts; bandits with Duty and the army | few | - | yes | an emission, neutral ground, a treaty of the councils |
| Blood | Monolith and zombified with everybody else | none | - | none | none, not in an emission either |

**A change of faction** needs a second step of rank, a reason in the record and a leader who accepts: a loner may join
Duty, Freedom, Clear Sky, bandits or mercenaries; anybody of these may become a loner again. Never between Duty and
Freedom, and never by the simulation into the army, the ecologists or the Monolith. Scientists hire loners and
mercenaries for a term, who stay what they are.

**What a squad is.** A squad has a kind, given by its section, and is not a heap of men:

| Kind | In the data | Goes on | Never |
|---|---|---|---|
| Lone man or pair of loners | 1-2, one grade | trade, visit, search, small game | what needs three, unless two companies go together |
| Bandits | 1-4 | toll from three on | - |
| Clear Sky, mercenaries / Duty, Freedom | 1-3 / 2-3, mixed grades | patrol, relief, hunt | a lone man of Duty on the road |
| Army | five, a fixed list: one senior, two of the middle, two juniors | patrol, relief, whole | a man sent alone; with fewer than three it returns and is made up to five |
| Army, elite | five masters | the order of a campaign | patrol, relief, checks at a road |
| Snipers of the army and the Monolith | 1-2 | the 85 posts for them, cover of a raid from afar | the first line, a caravan |
| Scientists | one with two guards, or two with two | measurements | a step outside without a guard for each |
| Guards of scientists | 1-2 | the gate, an escort | an outing of their own |
| Monolith | 2-4 | patrol, vigil | - |
| Zombified | 3-4, no leader | wander | split, merge, wait for anybody |
| Of a story, a script or a module | as made | what it is told | 6.1 |

Two companies that go together remain two: the higher leader leads, and at home they part. Factions never mix in one
company. Losses are made up by the same grades the section draws from, so a squad of masters does not fill with
beginners.

**What a rank may do.** The eight ranks of the game, with the limits of `game_relations.ltx`, make four steps. How
*hard* a region is comes out of the data too: it is the share of experienced and veteran squads in its own birth lines
(0 for a novice squad, ½ for an advanced one, 1 for a veteran one). That gives 0.03 to 0.18 for the southern levels, 0.3
to 0.6 for the middle, 0.7 to 0.9 for the north and 1.0 for the plant, without one name of a level. A level without such
lines takes the hardest neighbour's.

| Step | Ranks | Regions up to: with equals / led by a higher step | Does | Never |
|---|---|---|---|---|
| 1 Beginner | novice, trainee (to 1,499) | 0.2 / 0.55 | errands, trade, visits, small beasts, known fields by day; wood, water, the inner watch | leads; raids; stands alone at an outer post; walks at night between places |
| 2 Seasoned | experienced, professional (to 4,999) | 0.6 / 0.9 | patrol, relief, toll, caravan, guiding where he knows the way; large beasts from three men on; a raid as one of many | leads an assault; goes to the centre on his own |
| 3 Veteran | veteran, expert (to 10,499) | 0.9 / 1.0 | leads patrols, raids and searches; snipers' posts; beasts of the deep | errands, wood |
| 4 Master | master, legend | 1.0 | goes alone where others go in fives; the rarest fields, single dangerous beasts, the head of a campaign | hire for small pay, toll |

- *A company's step* is that of its leader, but at most one above its weakest man: a veteran does not drag beginners to
  the plant.
- *Home is always allowed*: a young soldier of a garrison lives where it stands, even at the centre; he does not go out
  alone.
- *Who leads*: the commander the game names, after him the highest rank. Nobody joins a leader below his own step.
- *The rota*: beginners get the fire and the inner watch, seasoned men the gate and the outer posts, veterans the
  inspection and the lookouts. At the fire a beginner asks and a veteran tells.
- *Respect*: nobody robs, threatens or pursues somebody two steps above him unless they are three to one. The player's
  own rank counts in this like anybody's.
- *Dreams* fit too: a beginner wants a suit and money for home, only a veteran thinks of the centre.
- *A past fits the rank*: a beginner comes for the first time, a veteran comes back.
- *Growth*: far away one class in ten days at most. The title of a soldier is a part of his name (private, sergeant,
  lieutenant, captain), so his rank grows within his title only.
- *Beasts* have the same three measures: the family (10.3), the pack, and weak, normal or strong kinds, which stay in
  the regions whose lines name them.

**A faction nobody has described** gets its frame from what is there: relations give the kinds *own*, *neutral* and
*war*, the sections give the sizes, the rank works as for all; everything but toll, caravan and raid is allowed, at home
and near. A module describes more in its own row.

## 7. Factions

### 7.1 What a faction is

Every community of `game_relations.ltx` and of the squads is a faction, one from a module included. A row
`[life_faction_<name>]` tunes it; without a row the default holds: a home, no campaigns, relations of the game.

| Community | Wants | Lives by |
|---|---|---|
| Loners | trade, free roads, peace at the fires; no command | their own earnings, caravans from the south |
| Clear Sky | the swamps, knowledge | the swamps, trade |
| Bandits | busy roads, one camp a region | toll, robbery, trade |
| Duty | lairs destroyed, the road to the north closed | drill, supply through the Cordon |
| Freedom | the passages open, no army | trade, own caravans |
| Army | the perimeter, the scientists' safety | helicopters |
| Ecologists | fields after emissions, measurements with an escort | helicopters, bought goods |
| Mercenaries | contracts: guard, escort, a raid for another | pay |
| Monolith | nobody at the centre | unknown, never short |
| Zombified | nothing | nothing: no needs, no council; arrivals by the birth lines of the terrains, and the turned |

### 7.2 The council

Duty, Freedom, Clear Sky, the army and the Monolith have a council; mercenaries have contracts instead, given by others'
councils and traders; bandits have one for each camp and none above it; loners and zombified have none (`council =
faction, base, contract, none`). Once a day, each at an hour of its own, a council counts its living people, its places
and the need of its bases, and gives at most two orders. Alarms are not a matter for it: an attack, a lost caravan, a
missing patrol act at the moment they are known. An order is a more urgent outing for its households, and a request with
pay for free companies.

All strengths are **ratios** with a least value: Freedom starts with 6 squads and the loners with 64, any absolute
threshold would kill the small ones. A faction with fewer than 8 living members is not attacked and gets doubled
arrivals.

### 7.3 Who holds a place

The owner is who keeps a garrison or an outpost there. An owner whose men are out on patrol does not lose his camp;
today the last hostile squad that happens to stand there takes it. A camp used by whoever comes has no owner. The field
`smart.faction` shows the answer to the scripts and accepts an order from them.

### 7.4 War within bounds

- **Tension** between two hostile factions, 0 to 100, rises by facts: a killed man, a robbed caravan, a lost post, a
  threatened supply; it falls by itself. From 40 on it allows raids on outposts, from 60 a campaign. Each fact counts
  for a faction of fifty and less for a larger one, or the loners, who lose people every day, would be at war with
  everybody. The relations of the data are the permission: only who is hostile there can fight, and only who raids by
  the frame (6.6) can attack a place.
- A **campaign** has one stake and lasts 5-15 days. The stake is chosen by value, by the influence of both sides over
  three steps of the graph and by the danger of the road, from what is *known*.
- Course: muster in the evening, seen in the base; the march; the assault at dawn by two to four companies; neighbours
  of the defender may come, on foot. Two failed attempts, or morale below a third, end it.
- Afterwards **peace has a content**: at least ten days of truce in which patrols pass each other with lowered weapons
  and trade goes on.
- Bounds: one campaign a faction, three in the world, a place taken is not attacked for two days, supply thins with
  distance, the wish to fight falls with the share of places held.
- Never a stake: a place with a Fixed or a Tethered person, a place an active task or a story asks for, the last holding
  of a faction, a place data close (`life_can_fall = false`). A place counts as asked for by a story if a
  `target_smart`, a task or a script names it. Of the 653 uses of `smart_controlled` 642 are birth lines: an owner that
  changes changes who is born there, which is right, and does not protect the place.
- Targets for the balance: 3-20 changes of owner in ten days, no faction above 40 % of the places, none extinct. Two to
  six of the changes come from campaigns, the others from raids on outposts, posts given up and empty camps settled.

### 7.5 Relations

Drift between factions is slow, bounded by the row of the pair and saved **by name**. At the start of every game the
table is set to the data first, which ends the leak of one game into another. Goodwill towards the player keeps the
engine's numbers and amounts. A person who joins another faction, where 6.6 allows it, does it at home, for a reason of
his record, with the suit of the new one.

## 8. Places and the day

### 8.1 Kinds of place

The kind of a terrain is derived when the world comes up, from what lies in it; a key `life_kind` overrides it. A module
that adds terrains to a running game gets them derived the same way.

| Kind | Evidence | Offers |
|---|---|---|
| Base | jobs of services | trade, repair, treatment, beds, rota, store, shelter |
| Camp | fires and seats for people, no services | fire, sleep, shelter if it has one |
| Outpost | near a base or a passage, posts, few beds | watch, relief |
| Shelter | seats of an emission | cover, a night |
| Field | anomalies and artefacts within reach | search |
| Lair | mutants admitted | hunt; home of beasts |
| Road point | a vertex between them | rest, ambush, meeting |
| Source | a passage or a landing place named by data | arrivals and farewells |

A terrain may be several of these. What a place holds is counted, never assumed: beds, fires with their places, posts,
walks, shelters, and the open ground for whoever finds none of them. The seats are read from the names of the patrol
paths, which the registry of the spawn holds for *all* levels (`alife_spawn_registry.cpp:107`); this is the rule the job
scripts already follow, so a level of a module has its seats without a word. A place without such paths gets as much
open ground as `max_population` admits.

### 8.2 Seats

A seat is a spot for one person. It has a kind (bed, fire, post, walk, lookout, counter, bench, shelter, open ground), a
direction, light, a roof. One seat holds one person; a booking is made when he sets out and voided by a generation when
he dies or turns back. Two who want one bed: the nearer gets it, the other takes the next kind (bed, then fire, then a
seat to doze on). With 139 beds in 59 terrains that is the usual night and looks right.

### 8.3 Occupations

A person inside a place always has an occupation. Rows of data, about 24 in the base content; a module adds rows.

| Group | Occupations |
|---|---|
| Rest | sleep, doze on a seat, sit by the fire, lie wounded |
| Meals | cook, eat, drink |
| Company | talk, tell, play an instrument, listen, smoke, joke |
| Duty | watch, walk the posts, check the gate, relieve, order (a leader) |
| Work | tend the weapon, repair, treat, sort goods, write, study a map or a device, carry wood to the fire |
| Trade | stand at the counter, buy, sell |
| Leaving | gather by the exit, take leave, muster |

A row says: kinds of seat, hours, shortest and longest stay, what it gives to each need, which callings and traits like
it, who may, and which pastime of the scripts shows it. Every row is a job scheme or a motion the game has; the motions
no occupation uses today (work at a table with tools, writing, a map in the hands, a cigarette while standing, dozing)
are taken in only after each has been accepted by eye, in place, from three sides. Where no motion exists (washing,
training, a handover with words) there is no occupation.

### 8.4 The table of a day

A day is a table by the hour of the community and calling, with weights: a draw over the table, bent by needs and
traits, then the seat. "Outing" is drawn by the leader for the company (6.3); while the company is at home its members
take the row without it.

| Hours | Free person | Guard | Trader | Leader |
|---|---|---|---|---|
| 06-08 | eat 0.4, trade 0.2, tend 0.4 | watch, eat | counter | walk the posts |
| 08-18 | outing 0.6, watch 0.2, tend 0.2 | patrol, watch, tend | counter | orders, map, talk |
| 18-23 | fire 0.6, trade 0.1, watch 0.2, eat 0.1 | relief, fire | counter, a meal | fire, talk |
| 23-06 | sleep 0.75, watch 0.2, fire 0.05 | watch in two halves, sleep | sleeps or dozes if his place allows it, wakes for a customer | sleep |

- *Hours differ by faction* and are data: Duty and the ecologists return at 17, bandits lie in wait by day and come
  late, the army keeps the evening for vodka, the Monolith prays at night, scientists do not leave their doors after 17.
- *Everybody has his own shift* of up to 75 minutes, derived from the serial, and one in twelve is a night owl: nothing
  happens on the stroke of the hour.
- *Watches* inside a base last four hours of the game; an outpost, which has to be walked to, is relieved at 6 and 18. A
  post is manned by the rota of the household and kept until the next man has arrived. At night the outer posts are
  doubled, or withdrawn where that is the custom (Duty). Who gets which watch follows the rank (6.6).
- *A patch* (an order, an emission, a wound, a visitor, a task of the player) lies over the table with an end; then the
  day goes on *from the present hour*. Nobody replays what he missed.

### 8.5 Occupation and job

On the player's level the seat is a job of the scripts: the tables of `gulag_general` stay, whoever wrote them, and
their logic runs as today. The core chooses *which* job a person takes and *for how long*, by the decision *job* of
19.4; the person's row in `npc_info` and `npc_by_job_section` is written as before.

- The class of a job is found by its scheme, its cover, the states of its way and the actions allowed in it, not by a
  piece of its name. Optional keys `life_activity`, `life_hours`, `life_seats` in the logic of a job state it outright.
- Obligations keep their force: exclusive jobs, services, scenes of a story and shelters come first, always.
- A job that demands an item, a rank or a condition is asked by its own precondition on the primary thread, as today.
- Two men of one patrol get two jobs; today the second takes the same section and walks alone
  (`gulag_general.script:501-516`).

### 8.6 Arrival in the middle

Whoever becomes an object is already doing what he did as a record: at the place of his seat, on the side of it where he
belongs, in the pose of the occupation, at the point of the way he has reached, with the part of the stay that is left.
The motion of entry is played only when he really arrives. `state_mgr` has the fast change for it;
`xr_motivator.script:39, 172-181` gets one general entrance that uses it. The same holds on the way back: what he did as
an object is what the record goes on with.

### 8.7 What is repaired with this stage

`need_sleep` that is never cleared (`xr_animpoint_predicates.script:360`), the lists of model names that may eat
(`:13-262`), the undefined `st` (`smart_terrain.script:687`), `precond_collector` which does not exist, the timer of
poses at the fire (`xr_campfire_point.script:203-215`), the table that `sit_tech` misses, the fires of all terrains that
are online, which go out together every 12,000 s (`smart_terrain.script:1355-1373`: a fire burns while somebody keeps
it).

How a repair gets into a base script is one rule for the whole plan: the shared compatibility layer puts a corrected
function in the place of the old one, and only if the text there is that of the base content (19.2). A mod's own version
is never overwritten. Where a fault sits in a table that is local to a file, the functions that read the table are
replaced. A fault in the middle of a long method that has no such function stays: `npc_on_update` is sent twice
(`xr_motivator.script:474, 520`), and callbacks of others may count on it.

## 9. Roads, meetings, fights

### 9.1 A way is a formula

A company on the way holds a route, a start and a pace. Where it is at any time follows from them: `place(t) =
along(route, (t - start) · pace)`. The same line answers the map, the far figures, the save, an arrival and a script;
nothing steps along it. `OfflineLeg` is the one writer into the object, once for each vertex.

- *Routes* run over the real graph and the 109 real pairs of levels. `target_maps` narrows who goes where and cannot
  create an edge: 22 pairs it lists have none, 34 edges are not listed.
- *The price of an edge* is its length times `1 + 4 · danger`, danger being what this company knows. Fear of a place
  halves in about 36 hours, danger of a road in two days.
- *Pace* stays 0.3 m a second of the game on the march. At factor 3.33 that is 1.0 m a real second, the speed of a
  person who walks before the player. Wounded and loaded companies are slower.
- *Night*: companies camp at the nearest fire or road point; whoever walks at night has a reason (search, flight, raid).
- *Player's level*: anybody may choose it, which the present rules forbid from another level. He enters on foot by a
  passage or from out of sight, more than 150 m away. A cap (three parties, two packs an hour as starting values) keeps
  the number of objects even.

### 9.2 Meetings

Two companies meet when their intervals overlap on an edge or at a vertex, those that go head-on on one edge included;
the pair is found when an edge is entered, from the list of those on it. No pairs are searched for. Notice depends on
hour, weather and number. Then each side chooses among what its frame and the kind of the pair admit (6.6): pass, greet,
share the fire, trade, warn, demand, attack, avoid, flee. The choice follows relations, strength, wounds, courage, what
one carries, and memory (a debtor does not rob his saviour). What each of these looks like near the player is the table
of 16.5. Most meetings between people who are not at war end in words; hostile companies avoid each other unless one is
clearly stronger or has an order.

### 9.3 Fights nobody sees

- A fight has *rounds* of two minutes of the game, with real strengths: number, rank, grade of kit, wounds, ground,
  surprise, night. The names of sections play no part.
- Per round and side the losses are a draw around `0.10 · strength of the other / own staying power`; of those hit 40 %
  are wounded, not dead.
- A side breaks off at 35 % losses, more or less by faction (bandits early, the army and Duty late, Monolith and
  zombified never), by courage and by whether it defends its home; whoever breaks off flees by the way he came. Pursuit
  is short.
- The formula is calibrated against the arena of the AI near the player: the winner within 10 points of 100, the losses
  within 20 %. Where that cannot be reached for a pair (a large beast against people), the pair gets a wider band in
  which both sides avoid each other.
- What is left behind is ordinary: bodies, spent goods, fear, memories, an entry.

### 9.4 A fight comes into view, and goes

If the player comes near a running fight, its companies come online where the round has them, with the wounds and losses
so far, facing each other, and the AI near the player goes on with it. When he leaves, the state of the object becomes
the state of the round. A fight on the player's level beyond the online radius is *heard*: shots with distance and
direction by the sound system, light at night, from the rounds that really take place. Today the far life is silent
(`EFFECTS.md`, "Life beyond the online radius"); this is the new ability of stage 5.

### 9.5 Help

A place that is attacked calls (stage 5). Friends who hear it and are within two hours of the way decide like on any
outing, and walk; beginners do not run into a fight of veterans, and nobody helps a side his faction is at war with.
What the player hears on the radio is a call that happened, from a living sender, and only if he could still arrive in
time.

## 10. Beasts

### 10.1 What the player is to learn

Four rules, each noticeable without a word: every pack has a **home**; it has **hours**; what is cleared **stays clear**
for a while; **shots draw or drive off**.

### 10.2 The account

Numbers live in rows of (region, family): about 150 of them, held in whole fractions of an animal. Packs are real squads
with the present sections; they belong to a nest and *live until they die*. Nothing is retracted into a number and
nothing is born to replace a pack that is merely out of sight.

```
quota(r, f)   sum over the terrains of the region of their open birth lines for the family, by the last answers (17.5)
K(r, f)       c(f, D) * quota(r, f)      the number this region feeds at the age D
c0(f)         number at the start / quota at the start, over the world
c(f, D)       a curve from c0 upwards, at most 1, never below c0
growth        one closed form a day towards K, never above it:  prey 0.10-0.12 a day, predators 0.04-0.05
```

- *Quotas are ceilings, not aims.* Taken as aims they would put 1,000 packs into a world that has 230 at its start.
- *The curve keeps the balance the players know.* It is laid through the number of free packs the present game has on
  days 7, 21, 42 and 63, without those that stand locked for good: about 490 on day 21, about 0.27 of the quotas at the
  start and 0.55 on that day. Stage 0 counts it on saves and long runs.
- *Room is a matter of the place*: a terrain takes no more packs to rest than its `max_population` admits. Whoever finds
  none lies out at a road point of his ground, as beasts do.
- *A game that starts with more than its quotas* (some modes do) has `c0` above 1: nothing is removed, and nothing is
  born until deaths have made room.
- *A family dies out in a region, never in the world*: the last nest of a family is neither hunted by people nor eaten.
- *Cleared lairs*: after at least 6 hours, in the median about a day, the hungriest neighbours whose habitat allows it
  settle there, on foot, and are seen coming. No timer makes them on the spot.
- *Shares of the kinds* stay those of the old files; the rare ones come at most once a week and announce themselves by a
  trace first.
- *Which sections* live in a terrain is decided by its old lines (`respawn_params`, `spawn_num`), with every condition
  in them.
- A story mutant (278 of 319 squads outside the lists have a story id) stands outside every account.

### 10.3 A pack's day

| Family | Out | Eats |
|---|---|---|
| Dogs, pseudodogs | dusk and dawn, by day when hungry | carrion, flesh, boar, the wounded |
| Boar, flesh | 5-20 | roots, carrion |
| Cats, fractures | 19-5 | prey, a man alone |
| Bloodsuckers, burers | 20-5 | a man alone, prey |
| Chimera | 21-3 | large prey |
| Snorks | any, more by night | whoever comes near |
| Giants, controllers, poltergeists | any, on their own ground | whoever comes near |
| Walking dead | any | nothing |

Outside its hours a pack lies at its lair. Hunger is one moment for the pack; it feeds `GetSatiety`, which is a constant
today, so the beast near the player and the far one hunger alike. Hunger widens the range and the hours, carrion draws
from some hundred metres, fire and losses frighten for two days, a crowd is avoided. Radii of home come from data
(`mob_home.script:22-24` has them fixed).

### 10.4 Beasts and people

Hunters lower a nest, each kind of beast by those whose rank and number suffice (6.6), Duty also without pay; the
account shows it; the neighbourhood is quieter for days. Predators take whoever travels alone at night. The walls of
bases: within 100 m of an entrance a pack comes only when hunted, starving or driven, which keeps the doors free.

### 10.5 Levels

Mutants change levels only after an emission or when a nest is overfull, one level outwards, over edges their family
allows, never into a level a module or a story closed. Seasons and weather change behaviour (rain, frost, light) and
never births: the season follows the computer's calendar and would make births depend on it.

## 11. The Zone and its degradation

This is the second half of the task: the decline of the Zone has to become better in itself, and it has to obey a speed,
down to a full stop.

### 11.1 A clock of its own

Two times are told apart. **The calendar** `T` is the time since the start of the game; the PDA, quests, logs and trade
periods read it, and it is never bent. **The age** `D` is how far the Zone has declined.

```
D(T) = D0 + s · (T - T0)        s in thousandths; a change of s first sets D0 = D(T), T0 = T
```

- `s = 1000`: `D = T`, byte for byte what the old conditions answer today. `s = 0`: `D` stands. Any value between and
  above is legal.
- All in whole milliseconds of 64 bits. No accumulation, no error over a year, no difference between waking, sleeping,
  travelling and a leap: skipped time counts in full, at the chosen speed.
- `time_factor` plays no part: a save with factor 10 ages by its calendar.
- *A ceiling* ("no worse than day 30") is part of the clock and not a cut of its answer: when `D` reaches it, the clock
  is rebased as if the speed were 0; when it is lifted, it is rebased again and goes on from there. So lifting it never
  makes the age jump.
- State in the save: the start of the game, `T0`, `D0`, `s`, the ceiling. The start is saved because the engine reads it
  from the configuration at every load, so an edited file would shift the age of every game.

### 11.2 The speed belongs to the player

| Option | Speed | The old last step (day 56) comes after |
|---|---|---|
| Stopped | 0 | never |
| Very slow | ¼ | day 224 |
| Slow | ½ | day 112 |
| As intended | 1 | day 56 |
| Fast | 2 | day 28 |
| Very fast | 4 | day 14 |

The option can be changed in the middle of a game, in both directions, and nothing jumps: the age goes on from where it
is. It is a property of the save; a new game asks with the same words. A game mode may fix it or forbid it
(`xms.life.set_speed` with an owner). The API takes any speed from 0, an age, and a ceiling ("no worse than day 30").

### 11.3 What *stopped* means

At speed 0 the Zone does not get worse in any respect: `D` stands, no region is ever older than it (11.5), every curve
of 11.6 stands, every old condition answers the same week for ever.

Life goes on: people live, trade, die and come, beasts breed up to their present room, factions fight, emissions happen,
and what is done *against* the decline still counts. It is a mode with tests of its own: a hundred days from the real
files of the start, drift of people and beasts within 10 %, and with every outpost lost not one birth line that answers
a later week than on the first day.

### 11.4 The old conditions follow without being edited

435 conditions in 169 files ask `actor_week_in_zone` and its kin, and modules bring more. They compute the age from
`level.get_start_time()`. While one of the *functions of the base content that state the age of the Zone* is running
(`utils.get_day_in_zone`, `utils.get_week_in_zone`, `xr_conditions.actor_day_in_zone`, `actor_week_in_zone`), that call
answers `now - D`.

- Recognised by the function object that stands under these names at the moment of the call, up to four frames up the
  stack: a module that replaced the body under the same name, with a week of another length, is followed too.
- The list of names is data (`[life_zone] age_functions`), so a module can add a function of its own. Everybody else
  gets the true start: the calendar of the PDA, `get_start_time_elapsed_ge` and the log do not lie.
- A copy under another name that is not listed keeps the calendar. So does a listed function that hands the work to
  another by `return other(n)`: such a call leaves no trace of the first on the stack, and the other one has to be
  listed. Both are documented, with the one line that does it, and stand in the tests.
- At speed 1 the answer is the start itself, bit for bit.

### 11.5 Regions

What people do counts. A region is a level, or a group of places named by data.

```
D_r = clamp(D + P(r), 0, ceiling)
```

`P` is the mark that deeds leave on a region, in days. It is counted **against the state of the region at the start** of
the game (for an old save: at its first load), so a world in which nothing changes has a mark of zero.

| Deed | Moves `P` by |
|---|---|
| A nest destroyed, by whomever | -0.5 |
| Each outpost more than at the start | -0.2 a day |
| Each outpost fewer than at the start | +0.2 a day |
| A base lost, won back | +3, -3 |

- `P` stays within ±14 days and falls by half in ten days of the calendar.
- Every step is multiplied by the speed, at most by 1. **At speed 0 a positive `P` counts as zero**: the region can be
  better than the world, never worse.
- Only the lines of *births* are asked with the age of the region; prices, rewards and everything else are asked with
  the age of the world. A callback that runs inside a birth reads the age of the region too; that is documented.
- So the effort of the player is real and local: a level that is cleared and held stays days behind its neighbours for
  as long as somebody keeps it so. Posts that are given up let it slip.

### 11.6 What declines

Curves of the age, straight between their points, in data. They act from the first day, because day 21 is about 150
waking hours away.

| What | Day 0 | 30 | 63 and later | The player meets it as | Applied by | Stage |
|---|---|---|---|---|---|---|
| People the Zone feeds | 1.00 | 0.90 | 0.70 | empty places at fires that were full | the daily count of 6.5 | 2 |
| Beasts a region feeds, share `c` of its quotas | 0.27 | 0.57 | 0.62 | nights | the account of 10.2 | 2 |
| Interval of emissions, of the chosen one | 1.00 | 0.90 | 0.75 | less time on the road | the field `_delta` of the manager, once after it has been drawn | 5 |
| Strength of anomalies | 1.00 | 1.12 | 1.25 | fields that were safe with an old suit | the engine, where a zone works out its hit | 6 |
| Packs in the wave after an emission | +0 | +1 | +2 | doors shut | the row of the hazard (12) | 6 |
| Boldness of beasts: hours out, way from home | 1.0 | 1.2 | 1.5 | dogs by day | the draw for a pack (10.3) | 6 |
| Supply from outside | 1.00 | 0.85 | 0.65 | shelves, prices | the intended store of a base (13.2) | 7 |
| Yield of fields | 1.00 | 1.07 | 1.15 | the reason to stay | the stock a field gets from an emission (13.4) | 7 |
| Outposts a faction keeps | 1.00 | 0.85 | 0.65 | "we gave up the post at the bridge" | the council (7.2) | 8 |

A curve belongs to the stage that has something to apply it; until then the thing stands at its value of day 0, which is
that of today.

The steps of the old files stay where they are (births by week, prices of traders, the departures from the Bar) and
simply follow `D`. Nothing is counted twice: for beasts the old files say how many a terrain *may* bear in a week, the
curve says how much of that is used, and their product is the number of the present game. There is no curve for the rank
of people, since the birth lines already bring harder people from week to week.

### 11.7 The end of the curve

After day 63 the Zone is as bad as it gets: a hard, *steady* state, not an end. Least values hold: services, eight
persons a faction, half of the people with every setting, half of the supply. There is no clock of defeat, no tide that
turns by itself, no hidden help. A module, a mode or a story may set the age, lower the ceiling or bring the Zone back;
deeds move their region.

### 11.8 Repairs that go with it

The reward for tasks is limited (the share in goods never exceeds one). This is the one function
`degradation_get_reward`, replaced by the rule of 8.7. The start of the game comes from the save. Callers that skip
hours all go through one entrance (16.3). The calendar of 32 bits in `CALifeTimeManager`'s skip wraps at 49.7 days: the
entrance takes 64 bits.

### 11.9 How the player learns of it

No gauge and no number on the HUD. People say what they saw change ("the dogs come by day now"); the option says in one
sentence what it does; the shelf, the fire and the road show the rest. Quests get a condition and a trigger of the age
with stage 1.

## 12. The emission and the storms

- **One event, the whole Zone, at one hour.** `surge_manager` keeps the sky, the sounds and the rule of the player's
  level. The core takes the time from it (`last_surge_time`, `_delta`; if a module replaced the manager,
  `surge_started()` of the world) and lets the event happen on every level. The hour of the manager is that of the
  player's level; the centre is reached up to 20 minutes of the game earlier, the outer levels up to 20 minutes later,
  by their distance from it.
- **Before it**: signs half an hour ahead. Every plan whose outing would end too late turns towards the nearest shelter
  with room; companies arrive at shelters, not at "the point". Enemies in one cellar hold a truce until it is over.
- **Who is caught** is decided by exposure, distance to shelter, health and suit: 1-4 dead among 500 people an emission,
  most of them on the road and a few turned.
- **The turned**: at most two an emission, and none while the zombified are more than 20 above their number at the start
  (about 63). A person becomes one of the zombified with his own name, suit and record; his friends learn it when
  somebody sees him. The commented code (`surge_manager.script:1252-1277`) makes a nameless stranger instead. An object
  cannot change its section, so a new one of the community's own sections is made, takes over look, name and belongings
  of the old one (`set_visual`, `m_character_name`, the children), and the *serial* goes to it: for the world he is the
  same person. Whether each look stands the other motions is seen by eye before the stage ends.
- **After it**: fields are filled again, companies form for them first, seekers of rival factions meet there; beasts are
  driven from their lairs for some hours and a wave goes through at most two levels; one or two mutants migrate
  outwards.
- **Fixed and Tethered** persons are in shelter by their class. No protected person dies in a million trials of the
  test.
- **During a leap**: the emission happens at its true hour, once, with its consequences. The player is protected while
  he sleeps, as today. The rule that moves the event three hours when a sleep ends close before it stays; it is told to
  the core as a fact.
- **Storms** (48-96 h; the same stage) run the same way with their own row: warning, reach, harm, whom they spare. Whom
  a hazard spares is a property of the community, not a list in the script (`:1175-1186`). A module adds a hazard as a
  row.
- During an emission the clock of the game runs at factor 10: the steps of the core are by time, not by frames, and its
  budget is tested at this factor with everybody deciding at once. That is the one usual moment at which more than 64
  decide together (17.3).

## 13. Goods and money

### 13.1 Counts where nobody looks, things where somebody does

Six kinds: food, medicine, cartridges, arms, equipment, artefacts. A base holds each as *days of need*. Use a day:
people × (one meal, 0.08 dressings plus the wounded, 0.15 of a load of cartridges plus the rounds fired).

| Source | Sink |
|---|---|
| caravans and landings from outside, by the curve of 11.6 | meals, dressings, rounds |
| fields, hunts, loot, trade of companies | wear, losses, robbery |
| pay from outside for artefacts | savings taken home, tolls |

Both ends are open and named; the account "outside" may be anything. Nothing falls below zero, and nothing people live
by can run dry: a base of a living faction never holds less than a minimum of food, medicine and common cartridges.

### 13.2 The shelf

- An index of supply for each kind and base, 0.5 to 1.2, multiplies the numbers of the present trade files. *At index 1
  the shelf is byte for byte the one of today*, so an unchanged world trades as it does now.
- Prices rise by at most 15 % from scarcity. The factors of the trade files, with their weeks, apply first.
- When a kind falls below 40 % of its intended level a caravan is ordered (6.3). It walks, can be robbed, guarded,
  followed, and what it brings appears on the shelf when it has come in, never in an open trade window.
- The stock is no longer thrown away every three days: the delivery adds what is missing. What the player and others
  sold stays for a limit by kind. A stock an author asks to be reset is reset.

### 13.3 People trade

A person sells what he brought, *is paid* (today he is not), buys what he lacks: food, dressings, cartridges, then the
next piece of kit. Traders keep the endless purse of the files. What the player sold can so be met on somebody's back.

### 13.4 Loot and fields

- A body holds what the person had: the tables of `death_manager` stay as filter and ceiling, the counts decide within
  them.
- Fields hold a stock filled by emissions and emptied by whoever is there first, the player included.
- The stashes of the game stay as they are.
- Items of quests, unique things and whatever a module marks (`life_fixed`, `kept_from_npcs`) are outside all of this.

## 14. The word

### 14.1 The journal

Every change of life is one entry of 32 bytes: time, kind, place, who, with whom, cause, weight, who saw it. It is the
*only* way out of the simulation: stories, ties, news, tasks, statistics and counters read it. The last 4,096 entries
are kept, and beside them those a living person still refers to, six memories each at most; the reserve is 16,384. Once
a day the others are dropped. If the reserve were ever full, the lightest memories go first.

### 14.2 Knowledge travels

Whoever saw it knows it. A place has a board: companies that arrive leave what they know and take what is new. A faction
with a radio tells its own bases at once. So a fight in the north is known in the Bar the same evening and at Yanov the
day after, and a company avoids a road only if it heard of it. Boards and the knowledge of a place come with stage 3,
because danger and price of a road stand on them; radio, news and talk come with stage 9. No decision of a person reads
the world itself, only what his place knows; the same rule the AI near the player follows (`NPC_AI.md`, "Fairness
rules").

### 14.3 What the player hears

- *News* on the PDA are entries of the journal with a living witness who has a radio: real names, real places, at most
  six an hour of real time, none twice. The invented senders go.
- *Talk*: a person can say where he is going and why, what happened on the road, whom he lost, whom he looks for; what
  has changed since they last met. It is built from templates in Russian and English that ship with the stage that
  brings their subject, in the way the game speaks. Old dialogues stay and stand first.
- *The fire*: the stories told there are the heaviest entries of those who sit there.
- *The PDA of a dead man* holds his last entries: what he did, with whom, where he was going.
- Contacts in the PDA show who somebody is, not what he needs. No arrows, no numbers (`INTERFACE_PLAN.md`).

## 15. The player in this world

The player is a person of it: with a serial, ties, a name, witnesses. He is never the centre.

| Deed | Answer |
|---|---|
| saved a wounded man | the man is a debtor for good: a warning, a discount, help in a fight, a word for him in his faction |
| killed, seen | friends of the dead know the name; relations as today; a friend may pursue him as he would pursue anybody (6.3): on foot, announced by a rumour, one company at a time, until a death, a payment or ten days end it |
| killed, unseen | the dead is missed, searched for, found; nobody knows the player |
| cleared a nest | days of quiet there, the hunters say who it was, people use the road again |
| brought or robbed a caravan | the shelf shows it |
| helped to hold a place | the household knows him; he sleeps there |

- **Tasks out of needs**: six kinds: goods a base lacks, a nest on a road that is used, a missing company, a known
  killer, an escort of a real caravan or guide, a hostage. Each is offered by a person who has that need. **A task the
  player has taken is his**: companies leave its object alone, and nobody else ends it. The only exception is a term he
  was told when he took it. An offer he has not taken may be gone when he comes back, and the giver says why. The
  givers, forms and rewards of the present tasks stay; the target is chosen by the decision *target of a task* of 19.4.
- **Companions** are held by their script and keep a record: what they went through with the player is in it.
- **No director.** The one courtesy: among several equal companies the one that knows the player is a little more likely
  to take the road he is on.

## 16. Near and far

### 16.1 One contract

| | Far | On the level, not an object | Object |
|---|---|---|---|
| Where | formula | the same formula, over the ground of the level | the engine |
| What | occupation, place | occupation, a seat of the place | the job of that seat |
| Fight | rounds | rounds, heard and seen as light | the combat AI |
| Next | core | core | core; the AI says when it is done or impossible |

No rule of the core and no script can ask how near the player is. An object gets an order (what, seat, from, until, why)
and answers with facts (arrived, cannot, saw, hurt, died). An order that cannot be carried out is an answer, not an
error, and the core chooses again.

### 16.2 The far picture

`FarReport` gets its places, paces, pastimes and torches from the snapshot of the core, in one place. This happens in
the order of the stages: the word in `far_reader.cpp:162` and the pieces of job names in `far_life_game.cpp` go in stage
1 (whether a community carries lamps is a property in its row, the pastime comes from the class of the job), the ways
come from the core in stage 3, the occupations in stage 4, and with them `far_life_game.cpp` is deleted. A figure that
becomes an object is at the same place in the same occupation, which is what makes the change invisible.

### 16.3 A leap of time

Sleep, a paid guide, a scripted skip: all pass `level.change_game_time` (`level_script.cpp:218-228`), whoever calls it.
The entrance tells the core "from, to, why".

1. The events in between run at their own times, one after another, on a background thread. A night is some thousand of
   them; the target is 150 ms, less than the darkening of the screen takes. More threads would not help here: people are
   spread over the minutes on purpose, so hardly ever do many decide at the same moment.
2. The primary thread never waits. Intents are carried out as the budget allows, the player's surroundings first; behind
   a dark screen the budget is 10 ms a frame.
3. From a leap of 30 minutes on, whoever is online and neither held by a script nor in a fight is put where he would be
   by now, the sleeper at the counter, the guard asleep, **but only while nobody can see him**. If there was no dark
   screen, or the answer comes late, whoever is in view or nearer than 150 m *walks* to his new occupation instead.
   Nobody is ever moved in sight, and nothing waits for it.
4. Condition lists cannot be asked inside a leap, since they are scripts. A leap works with the answers it began with;
   when it ends they are asked anew, the player's level first. Births that fell due inside it are carried out after it,
   but enter the core with their true time: the newcomers are as far on their way as they would have been.
5. The caller's result stands: hours asleep, hunger of the player, tasks and their timers as today.
6. Infinite, negative and absurd lengths are stopped at the entrance (`fast_travel.script:45` divides by zero).

One leap of eight hours and eight hours in frames give the same bytes in the core for the same facts. In the game the
two differ by what the AI near the player did meanwhile, and that is right.

### 16.4 A new level

Levels change by a load. The core goes on across it: its state is in the snapshot, not in the level. The first seats on
the new level are taken before the loading screen ends, so nobody is seen settling down.

### 16.5 Who performs an act near the player

The core decides acts between companies; something has to *perform* them when the player looks. **An act without a
performer is resolved far away only and is never begun where he can see it.** What exists and what has to be made:

| Act | There is | To be made | Stage |
|---|---|---|---|
| March, rest on the way | movement of a squad to its task, seats at a fire | the route goes on beyond the border of online; rest at a road point | 3 |
| Truce between two companies | nothing: relations decide | a pair of companies with an end, asked in `enemy_manager` before the callback of the scripts; weapons lowered; a shot at one of them ends it for both | 3 |
| Greeting, guests at a fire | poses and themes of the fire, words of meeting | seats of the place for guests | 4 |
| Relief | - | the new man comes, the old one leaves the post when he stands there; no words, as there are none | 4 |
| Leading newcomers | - | the first company waits when the second falls behind | 3 |
| Toll | the states `threat_na` and `hands_up`, words of the bandits | a scheme for two companies: stand, demand, hand over or fight, part; from the player as a talk | 5 |
| Wounded, treatment | `xr_wounded`, `xr_help_wounded` | a wounded man comes online lying; a medic walks to him | 5 |
| Taking from a body | `xr_corpse_detection`, `xr_gather_items` | what is taken enters the counts | 5 |
| Shelter in an emission | the shelter jobs | seats for guests of other companies, with the truce above | 5 |
| Beasts driven through | the movement of a pack | a goal beyond the player's surroundings, no hunt on the way | 6 |
| Goods handed over | the pose of trade | the caravan stands at the counter while its load is counted in | 7 |
| Assault and defence | the combat AI, posts of the place | the companies come online at the edge of the place, with the place as their aim | 8 |
| Walking with the player, captive | the companions, the state `prisoner` | the company waits for the player when he falls behind; a captive follows whoever freed him | 9 |

Each new scheme is a script of the project's own that a mod can replace, and each is accepted by eye.

## 17. The machine

### 17.1 The technique for each task

| Task | Technique | Reason |
|---|---|---|
| Next occupation, next outing | urgency, then a weighted draw | few candidates, one line of explanation, a new row takes part at once |
| Several steps to one aim | stages of an outing, in data | an outing has four stages; there is nothing to search |
| Faction | the same draw once a day over its orders | the war is a rhythm, not a game of chess |
| Beasts | a closed form for numbers, the draw for packs | no drift at any length of a step |
| Fights far away | rounds with real strengths | can be interrupted by the arriving player and calibrated |
| How a person moves, fights, talks | the present AI and scripts | they are good and stay |

### 17.2 Time

An ordered heap of dated events `{time, serial, kind, generation}`, 16 bytes each. An event ends something: a leg, a
stay, a watch, a round, a day of a region. A changed plan raises the generation and the old entry is void. The estimate
for the present world is about 12,000 events a game day, one in two real seconds; so the heap is small and a wheel or
vector code would be work without a gain. If a world of five times the size shows a profile that says otherwise, that is
the moment.

The order of events is `(time, serial, kind)`; the time of a tie is never left to chance.

### 17.3 A batch

Twice a second the bridge looks whether an event or a fact is due; if so, or at once for a leap, one job runs in the
background (`JobPriority::Normal`). In play most looks find nothing and no job is started. The precedent of the whole
form is the ground water (`GroundWater.cpp:505-575`): own copy, one job, polled, a long gap replayed.

| Phase | Does | Parallel |
|---|---|---|
| 1 Facts | enters what the game reported, in the order of its time and, at one time, of its report | no |
| 2 Due | takes the events of the earliest time | no |
| 3 Decide | each decider reads the frozen state and writes his choice into his own slot | from 64 deciders on |
| 4 Apply | in the order of the serials: seats, meetings, deaths, goods, entries | no |
| 5 Repeat | until the end of the batch | - |
| 6 Publish | an immutable snapshot, the list of intents | - |

Conflicts are settled in phase 4: who comes second chooses again, twice at most, then takes the open ground.

**Where several threads help, and where not.** In play the gain is that nothing of this stands on the primary thread. A
usual batch holds a handful of events and a leap has them one after another: both run on one background thread. Several
threads work where many decide at one moment: the composition of a new world and of an old save (every person, every
place, all distances), the warning of an emission (everybody decides at once), and worlds many times the size. They take
what the background gives, `max(threads / 4, 2)` places in play and nearly all behind a loading screen.

### 17.4 Chance

No generator is kept. A draw is a function of `(seed of the world, serial, number of this person's draws so far)`
through `Pcg32`; the number is one field of the record and is saved. The same save plays the same way on one thread and
on sixteen, on both compilers, after a load. All lasting values are whole numbers; curves and exponentials are tables.

### 17.5 In the frame

One line more in the table of the frame, in `Phase::Schedule` after "scheduler", in `src/xrGame/run/frame_systems.cpp`.
In its share it does, in this order: takes a finished snapshot by its pointer; carries out intents (the player's
surroundings first, then by time); calls what scripts decide (19.4); asks condition lists; gathers facts; starts the
next job if one is due. What does not fit into the share stays in the queue.

- *Births* are Lua calls that make a whole company: one a frame. *Releases* go through the present safe point
  (`alife_update_manager.cpp:157`), one a frame. What then comes online is ordered by `SpawnQueue` as today.
- *Condition lists.* The 1,372 birth lines, `sim_avail` and `faction_controlled` are scripts and can be asked on the
  primary thread only. The bridge asks those of one terrain at a time: each terrain once a game day (one a minute of
  play), at a change of its owner, at a change of a story flag it names, and after a leap. The answers are facts and
  stay valid until the next.
- *An intent can be out of date.* It names serial, object, CRC of the section and generation. Before it is carried out
  all four are compared, as are the fields a script may have changed (19.5) and whether the player sees the object now.
  If one differs nothing is done and the fact *void* goes back; the core chooses again.
- *A load, a new game or the end of the program during a job*: the job finishes into nothing. Its result carries the
  generation of the world and is dropped.

The line writes scripts and the offline world, so it stands on the primary thread; there is one Lua machine, and it is
never entered from another thread.

### 17.6 Budgets

Targets on the reference machine; stage 0 confirms them or says what is right, on 16 and on 4 threads.

| Account | Target | Today |
|---|---|---|
| Primary thread, mean a frame | 0.10 ms | 0.2 ms, in bursts of 3.46 |
| 99 of 100 frames, worst | 0.30, 0.50 ms | 3.5 ms, four times a second |
| Functions of scripts that decide something | their own cost, reported by file and line, spread over frames | inside the burst |
| A usual batch | 0.3 ms on a background thread | - |
| `squad_on_update` for all squads, if somebody listens | part of the 0.10 ms: about 11 calls a frame at 980 squads | inside the burst |
| Leap of 8 hours | 150 ms on one background thread, nothing waits | nothing happens |
| Memory of the core with two snapshots | 8 MB | - |
| The simulation's part of a save, on the frame | 0.02 ms: a pointer | inside a frame of 18-54 ms |
| World of five times the size | primary thread unchanged | grows in proportion |

What is measured as `life.facts`, `life.apply`, `life.scripts`, `life.step` in the profiler counts, not the sum of
guesses here.

### 17.7 Memory and the low level

- *Layout.* A record that a step reads is one cache line (64 bytes: person, company); a place is two. What is read
  rarely (ties, memories, names) lies in an array of its own with the same index. The size of each record is a
  `static_assert`.
- *No pointers in the state.* An index of 16 or 32 bits and a generation; so a copy is a copy of memory, a snapshot
  needs no fixing, a record can be written to a save as it lies.
- *Snapshot by pages.* State lies in pages of 64 records. A batch copies the pages it writes, the rest is shared with
  the last snapshot by a counted pointer. A usual batch so copies some kilobytes, not the world.
- *No allocation in a usual batch.* The heap, the slots of decisions and the lists of an edge live in reserved arrays;
  what lives for one batch comes from `ScratchVector`.
- *No sharing between workers.* Each worker writes only slots of its own, a cache line apart; there is no atomic counter
  and no lock in the phase of decisions. Phase 4 has one writer.
- *Tables instead of functions.* `exp`, square roots of strengths and curves are tables of 17 or 65 points in whole
  numbers, with a straight line between; a choice has no branch per kind of activity, it multiplies rows.
- *Bits.* Permissions (community to place, activity to seat, hazard to community) are bit sets; the candidates of a
  choice are an AND of three words before a single weight is computed.
- *Distances between places* of one level are worked out once when the world comes up, on the background threads, and
  kept as `u16`: about 6,000 pairs, 12 KB. A change of the graph by a module is there before.
- *On the primary thread* the bridge touches only objects whose facts or intents are due. There is no loop over all
  squads, all terrains or all ids in a frame.
- Wider registers are used where the compiler finds them; written vector code needs a profile that shows full registers,
  and then has the plain way beside it as everywhere in the project.

| State | Count reserved | Size |
|---|---|---|
| Persons, hot and cold | 4,096 | 0.9 MB |
| Companies and packs | 2,048 | 0.13 MB |
| Places | 1,024 | 0.13 MB |
| Accounts, regions, factions, goods | - | 0.1 MB |
| Journal | 16,384 entries | 0.5 MB |
| Distances | 6,000 pairs | 0.01 MB |

## 18. Modules and files

| File | Holds |
|---|---|
| In `xrLife`: `Time.h`, `Ids.h`, `Numbers.h` | moments, serials, fixed-point values, curves, draws |
| `Rules.h` | typed tables of everything data says; no name in them, only rows |
| `World.{h,cpp}` | the state, `Step(facts, until)`, publishing |
| `People`, `Companies`, `Places`, `Roads`, `Beasts`, `Factions`, `Zone`, `Hazards`, `Goods`, `Journal` | one file pair for each, its state and its rules |
| `Frame`, `Choice`, `Meetings`, `Fights` | what faction, squad and rank admit; the draw; contacts; rounds |
| `Queue.h`, `Facts.h`, `Intents.h`, `Snapshot.h` | the edges of the module |
| `Record.{h,cpp}` | reading and writing the chunks, every version |
| In `src/xrGame/alife`: `life_facts` | registries and events of objects to facts |
| `life_intents` | intents to legs, births, jobs, goods, fields, callbacks |
| `life_death` | the one way out of life |
| `life_evidence` | class of freedom, kind of place, class of a job, community rows |
| In `src/xrGame/run`: `life_game` | the line of the frame, the share, the job, leaps |
| `life_rules` | configuration to `Rules` |
| `life_decisions` | who holds which decision |
| `life_far` | the source of the far picture |
| In `src/xrScriptEngine`: `script_text` | digest of a function by its text |
| In `src/xrGame/script`: `life_script` | `xms.life` |

A new module is entered in its own `CMakeLists.txt`, `src/CMakeLists.txt`, `cmake/XRay.Program.cmake`,
`cmake/XRay.Warnings.cmake`, both lists of `tools/check/layers.py` and the base modules of the fuzzers. `layers.py` gets
rules for `xrLife`: no `Random`, no engine header beyond `xrCore`, no float in a record, no string literal except
formats of the log.

**What leaves the engine**: the offline movement and choice of tasks in `CALifeMonsterBrain`, `CALifeHumanBrain` and
`CALifeOnlineOfflineGroupBrain` for squads (the classes and their Lua methods stay: the base scripts call
`can_choose_alife_tasks`, `update` and `movement`); the pass of the schedule over squads and terrains; the over-read of
`alife_monster_patrol_path_manager.cpp:128-187` with its caller; `far_life_game.cpp`; the constant satiety. The schedule
and the path manager stay for single objects of foreign classes that override their update. `update_switch` stays with
its safe point.

## 19. The scripts of the game and of mods

### 19.1 What holds

The 24-48 script files of the base content and any number of others read and write the world through tables. This is the
interface and it stays:

- `SIMBOARD.smarts`, `.smarts_by_names`, `.squads`, `npc_info`, `npc_by_job_section` and the fields of squads and
  terrains are **plain values in plain tables**, walkable by `pairs`, in the order they have today (the order is part of
  saves). No proxies, no metatables.
- Every public name, callback, order of callbacks and argument stays. No old binding gets a new overload; no new class
  id is made.
- `create_squad`, `remove_squad`, `assign_squad_to_smart`, `setup_squad_and_group` are functions of the scripts, called
  by the core too.
- The conditions and effects of the configuration (`smart_controlled` 653 uses, `target_squad_name` 607, `squad_exist`
  583, `smart_under_faction` 554, `create_squad` 379) are not touched. They meet true fields.

### 19.2 Who decides

A *decision* is one thing that a function of the scripts settles today: where a squad goes, who takes which job, who
owns a place. Who decides is found by one question: **does the function that stands there say what the base content
says?** If yes, the core decides. If not, somebody wrote it on purpose, and his function is asked, at the core's
cadence.

**The base content** is what `PROJECT_RULES.md` names in section 1: the released files of both editions. Their texts
differ in `se_smart_terrain:update`, `try_respawn`, `simulation_board:fill_start_position` and in functions of the
managers of emissions and news. For each distinct text there is one digest, and either is the base. In an unmodified
installation of either edition no decision is held by a script; a test fails otherwise.

How the question is answered:

- As a script is loaded the engine has its text. The digest is made over the *tokens* of the function and of
  **everything it reaches by name**, local or global, in its own file and in other files of the base content,
  transitively, down to the bindings of the engine. `evaluate_prior` alone reaches `is_on_the_linked_level`,
  `is_on_the_same_level` and the `general_` preconditions of `sim_board`, which are what authors change most: whoever
  changes one of them changes the decision. Comments, spaces, line ends and the rest of the file do not matter.
- The digests are data, generated by a tool from the released base files (`dead_air_x64_life_decisions.ltx`). No path,
  no file date, no name of a mod is read anywhere.
- Undecidable is foreign: a function defined twice, made inside a condition or by `loadstring`, one that shares a
  changed local with another.
- Whatever replaces or wraps a function later (assignment, `xms.hook`, a wrapper at start) is noticed, because the
  values under *all* the names of the digest are compared with those of the load, not only the first. A wrapper calls
  the function it wrapped, which is the facade, and so reaches the core; recursion is guarded.
- One line in the log for each decision a script holds: which, by which file and line, because of which name, and its
  cost.

The unit is a function and not a file, since the files of the two editions differ although most of their functions do
not.

**What a base function decides beside its mechanism must not be lost.** `IsSurvivalMode()` stands in the choice of a
goal and in both borders of online (`sim_squad_scripted.script:241-247, 1069, 1096`): in that mode the zombified and the
beasts within 300 m go for the player. Underground levels are always online, companions and `force_online` too, and the
Monolith has bounds of its own (`smart_terrain.script:37-56`). For every decision such a list is made in stage 0 from
the text of the function. Each item becomes a row of data, a rule of the mode (19.7), or a call of a function that
remains. An item without a place keeps that decision with the script until it has one.

### 19.3 Births, in detail

Births go through the function that stands in the table *always*, whoever wrote it, because most of what authors change
is there. The account decides *when*, *where* and *of which kind*; the function decides *what*.

`try_respawn` draws one line at random among all open lines of a terrain, people and beasts together
(`smart_terrain.script:1750`). To ask it for a kind the bridge sets three things for the length of the call and puts
them back afterwards:

1. `last_respawn_update`: exactly one period back. The rule of 1.1 periods is so met by every copy of the function.
2. `respawn_params`: a table with only those lines of the terrain that belong to the wanted kind and that World Rules
   allow. Every copy walks the table it is given.
3. `respawn_radius` and the like stay untouched: a terrain that refuses near the player refuses, and another one is
   asked.

And beside the call:

- After it, and for every other terrain once a day, `last_respawn_update` is set to the present time. The terrain's own
  turn calls `try_respawn` too (`smart_terrain.script:1347-1349`), whether the core or a script holds that turn, and so
  finds no birth due.
- Special lists *inside* such a function, of a mode or of a story, act as before. The core does not know that modes
  exist. An empty list means no birth, silently. If a party of Duty was asked for and a mode answers with the walking
  dead, they are entered as what they are.
- The new squad is moved to its origin (a source, a nest) before anything sees it, and gets the terrain that asked as
  its first order. Callbacks that run *inside* `create_squad` still find it at the terrain, as today; this is
  documented.
- `respawn_point_id`, `respawn_point_prop_section` and `already_spawned` are kept true as today, since a save that goes
  back to the original game counts by them.
- What came of the call is entered in the account; a function that creates twice as much uses the room twice as fast.
- If no terrain has an open line for a community, nobody comes. The last holding of a faction is never a stake (7.4), so
  a line of its own always stays open.

The first people of a new game are created by `fill_start_position`, whoever wrote it, with the filter of World Rules
round it as today; the core derives everything else from who is there.

### 19.4 The decisions

| Decision | Function | The core's own answer | If a script holds it |
|---|---|---|---|
| Turn of a squad | `sim_squad_scripted:update` | the event | called at the old period, a few a frame; what it writes are orders |
| Goal of a squad | `get_squad_target`, `generic_update` | the choice of 6.4 | asked when a goal is due; the answer holds until it is reached or is 12 hours old |
| May it go there | `target_precondition`, `general_*_precondition` | the old permissions and marks | asked about **all** registered places, a few a frame; the choice is made when the last has answered |
| How good is it | `evaluate_prior` | the weight | the same: all places, so that a place the core would not offer can win |
| Turn of a terrain | `se_smart_terrain:update` | the event | called at the old period |
| Job | `select_npc_job`, `update_jobs`, `switch_to_desired_job` | occupation and seat | the jobs are its own; the core reads the class of the job and lives with it |
| Road | `get_current_task` | the route | followed as today |
| Border of online | `can_switch_online`, `can_switch_offline` | distance, orders | asked, the answer is kept for a second |
| Owner of a place | `check_smart_faction` | who holds it | the field is an order |
| Far fight | `CheckFight`, `InitFight` | nobody fights far away until stage 5, then rounds | asked once for each two hostile squads that come to be at one place; such pairs get no rounds of the core |
| Emission | `CSurgeManager:start`, `get_objects_to_kill` | the hour from the manager, the victims from 12 | the hour is followed, by `surge_started()` if its fields are gone; the victims on the player's level are its own |
| News | the functions of `dynamic_news_manager` that make up a sender | the journal | its own |
| Sale of people | `npc_trade_buy_sell` | counts | its own |
| Target of a task | target functions of `task_status_functor` | reservation and freshness | called as today |

Births and the first population have no answer of the core beside the function (19.3). `STATE_Write` and `STATE_Read`
are never a decision: whoever wrote the packet reads it.

**What the core's own answer has to do besides.** The turn of a terrain sends `smart_terrain_on_update`, keeps
`dist_to_actor`, `nearest_to_actor_smart` and the mark of a visited terrain (`smart_terrain.script:1335-1366`). The turn
of a squad sends `squad_on_update` for every squad at about its present period. Both only cost when somebody listens or
the player's level is concerned.

A decision held by a script costs only itself. A mod that holds all of them has the world it wrote, on the same engine,
with the clock, the journal and the far picture still working.

### 19.5 Fields are orders

The core publishes the fields and remembers what it published. A different value found there was written by a script and
is an **order** of the first urgency until it is cleared: `scripted_target`, `smart_id`, `faction`, `player_id`,
`current_action = nil`, `force_online`, `locked`, `m_smart_terrain_id`, `respawn_idle`, `disabled`. They are compared
before an intent touches the object and in a sweep of eight squads a frame. A module that only writes `scripted_target`,
the commonest kind, needs to hold no decision at all. Registration and release of objects are the only truth about who
exists: a birth the core did not order is a fact like any other.

### 19.6 A foreign function fails

An error is logged once with file and line and counts as "no answer": no birth, the squad stays, the job is kept. There
is no second native answer behind it, or two worlds would mix in one place.

### 19.7 World Rules and modes

`original_npcs`, `random_stalkers`, `mutants`, quests, areas and locks of a mode become one rule *above* the account: a
kind that is off has no account, and its lines are not in the table given to a birth. The wrapper round `try_respawn` in
`xms_world.script` goes with stage 2; the filters round `fill_start_position` and round effects of a story stay, since
those calls are not the core's.

What the modes of the game do inside base functions (19.2) becomes rules that any mode can state: *hunts the player
within so many metres*, *always online*, *no births*. The modes of the game state them in their own data. Objects a
module owns (`xms_native_object_owner`) are never released, recruited or renamed.

### 19.8 Script by script

| Script | Becomes |
|---|---|
| `sim_board`, `sim_squad_scripted`, `smart_terrain`, `simulation_objects`, `sim_squad_fighting` | tables, records, callbacks stay; the decisions are made as in 19.4 |
| `gulag_general` | the job tables of the player's level as today; its names of paths are the rule of the seats |
| `xr_conditions`, `xr_effects` | untouched but for the limit of the reward and `kill_npc` through `life_death`, both by the rule of 8.7 |
| `xr_motivator`, `xr_campfire_point`, `xr_animpoint*` | the repairs of 8.7, the entrance in the middle |
| `se_stalker`, `se_monster`, `axr_companions`, tasks, dialogues, `coc_treasure_manager` | untouched |
| `surge_manager`, `psi_storm_manager` | the player's level; the world's hour and the far victims come from the core |
| `dynamic_news_manager` | its form; the content from the journal |
| `release_body_manager` | goes on; bodies somebody remembers go last |
| `axr_trade_manager`, `trade_manager`, trade files | the sale repaired; the index of supply enters in the engine |
| `xms_world.script`, `xms_nq_world.script`, `dead_air_x64_ai_social.script`, `dead_air_x64_report_fixes.script` | their wrappers and private classifiers of the replaced functions go; quests hold a squad by an order with an owner |

The scripts of the base content are not shipped as changed copies: the first mod with a copy of its own would take
everything away again. A repair inside one follows the rule of 8.7.

### 19.9 Defects that end with the replaced text

The final lock of a squad; births lost while the player sleeps; population factors that match no name; distance measured
across levels (`sim_squad_scripted.script:208`, `smart_terrain.script:1345`); links between levels that do not exist;
the ban on the player's level; the rule "home for the night" with an undeclared name
(`simulation_objects.script:340-363`); relief of patrols of one. Two misspelt squads of the start file
(`simulation.ltx:191, 331`) and a terrain that does not exist (`:672`) are named at load with file and line.

## 20. No name of a mod, no name of content

The rule of the project (`PROJECT_RULES.md`, section 1) taken to its end: the engine knows neither a third-party mod
nor, in the simulation, any content.

1. **In `xrLife` there is no string literal** except formats of the log. No section, community, species, level, terrain
   or story id can stand there.
2. **In the bridge** the names of base functions and fields stand in one file, `life_decisions`, because they are the
   public interface of the scripts. No name of content stands beside them.
3. **Names of content live in data** (`dead_air_x64_life.ltx`), and every one of them must exist in the base content. A
   check does that on both sides, so a foreign name cannot slip in.
4. **No list of mods, files, paths, packages or changes** exists in code, data or tools: not to help one, not to shut
   one out. A decision never asks who wrote something, only what it says.
5. **Whatever is unknown gets a full life by its properties**: a community without a row takes `default`, a species
   takes its family by class, size and food, a place by its paths, a person by the evidence of 5.2, a job by its scheme.
6. **Tests use invented content only**: synthetic packages with made-up names for every shape of a change (a copy, a
   copy with other line ends, a copy with two changed lines, a changed helper in the same file, a helper assigned while
   the game runs, a replacement, a wrapper, a function that fails, a changed table of marks, a new community, a new
   species, a new level). A real third-party package is never a gate and never in the repository.
7. **What is there today and breaks the rule goes**: the pieces of job names in `far_life_game.cpp:125-140`, the
   community in `far_reader.cpp:162`, and in the replaced scripts the tests by a piece of a name (`sim_default_`,
   `simulation_monolith`, `cocoon`, the lists of models) and the closed lists of communities
   (`smart_terrain.script:23-35`, `_g.script:1319, 1328`), which are filled from data at run time.

The check is `life_names` in `tools/check`, run by `tools/check.py`: it fails on 1 and 3, and on a word of a job name or
a community in the bridge.

## 21. Data and interface for authors

### 21.1 Data

`gamedata/configs/dead_air_x64_life.ltx` is laid over the settings before the modules, beside the present ones
(`GameConfig.cpp:80-107`), so `.ltxp` and overlays of a module change any key. The order of these files is a contract
with the module editor (`tools/check/contracts.ini`, `[config_overlays]`), so the change is a paired one. It is read
once into typed tables; a bad value is one line with file, section and key, and the default stands.

| Section | Holds |
|---|---|
| `[life]` | seed, caps, lengths, shares |
| `[life_faction_<name>]` | purpose, homes, sources, supply, recruits, hours, council, carries lamps, needs; the frame: acts, reach, changes of faction, customs |
| `[life_pair_<a>_<b>]` | the kind of the pair (6.6), bounds of the drift |
| `[life_squad_<kind>]`, `[life_rank]` | kinds of squad with their sections, sizes and acts; steps of rank, hardness, duties |
| `[life_calling_<name>]`, `[life_day_<name>]` | callings and tables of the day |
| `[life_activity_<name>]` | occupations: seats, hours, stay, needs, schemes |
| `[life_outing_<name>]` | outings: who, aim, hours, stages, result, words |
| `[life_dream_<name>]`, `[life_origin_<name>]` | dreams, motives, ways into the Zone |
| `[life_family_<name>]` | species, hours, food, growth, range, fear, may leave the level |
| `[life_hazard_<name>]` | phases, reach, harm, whom it spares, what it leaves |
| `[life_zone]`, `[life_curve_<name>]`, `[life_region_<name>]` | the clock, curves, regions, names of the age functions |
| `[life_goods_<name>]` | kinds of goods, use, bounds |
| `[life_news]` | what is told, how often, in which words |

Optional keys on what exists: of a character, a squad or an object `life_class`, `life_may_die`, `life_calling`,
`life_traits`, `life_home`, `life_day`, `life_succession`; of a terrain `life_kind`, `life_garrison`, `life_can_fall`,
`life_neutral`, `life_source`, `life_region`; of a job `life_activity`, `life_hours`, `life_seats`; of an item
`life_fixed`. All are optional, inherited and patchable. **A mod made before this work lives in the world without a
changed line.**

An example of a new outing and a new faction, in invented names:

```ini
[life_outing_mushrooms]
who    = default 1.0
goal   = kind:field
hours  = 6-11
stay   = 90-180
result = need:pay 0.5
say    = st_example_mushrooms

[life_faction_example]
source     = kind:source
campaigns  = false
hours_home = 18-6
```

### 21.2 Lua

A namespace `xms.life`, new names only. Answers come from the snapshot and never wait.

| Call | Does |
|---|---|
| `person(id or serial)`, `people{...}`, `group(squad)`, `place(name)`, `faction(name)`, `nest(place)` | tables of copies |
| `incidents{since, place, kind, about, limit}` | the journal |
| `why(id)` | the last choice with its three factors, in words |
| `age([region])`, `set_speed(s, owner)`, `add_days(n)`, `set_ceiling(days)` | the clock of 11 |
| `order(squad, {to, purpose, until, hold, owner})`, `release(squad, owner)` | an order with an end; goes with its owner |
| `keep(id, class, reason)`, `free(id, reason)` | the class of a person, on duty |
| `tell{kind, place, about, weight, text}` | an entry of the module's own |
| `bring{section, source, home}` | somebody enters by a source |
| `claim(place, reason)` | nobody else takes this place or target |

Callbacks, entered into the table of `axr_main` before modules start, because unknown names are dropped silently there:
`life_on_incident`, `life_on_outing`, `life_on_owner`, `life_on_seat`, `life_on_leave`, `life_on_age`, `life_on_leap`.

An ability word is added to `DAR_ENGINE_ABILITIES`. Quests and behaviour graphs get, through the present catalogue,
triggers and conditions *an incident*, *a person is*, *a place is held by*, *the age of the Zone*, and orders with an
owner.

### 21.3 The module editor

Optional additions, no new version of a format: the `life_*` keys in the assets of characters and items and on the
terrains of a scene, checks of the rows against the linked game, and one command that says what the game derives from a
place. The game never names the editor. The change is made in both repositories at once.

## 22. Saves

- **`.scop` and `.scoc` keep every byte of their layout.** A new save opens in the original game and in older builds; an
  old save opens here.
- New state lies in three chunks of `.scov`, entered in `save_extension_chunk_ids.h`:

| Chunk | Holds |
|---|---|
| `LFZ1` | the clock, the start of the game, regions, relations by name, the seed |
| `LFW1` | persons, companies, places, beasts, goods, bookings, hazards, facts not yet entered (those a running job has taken included), **intents not yet carried out** |
| `LFJ1` | the journal and what refers to it |

- **Capture is a pointer.** The snapshot is immutable; the writer thread makes the bytes (`ChunkMutation::write`,
  precedent `ground_water_game.cpp:81-104`). The snapshot carries its own time and the load advances it to the time of
  the save. This also takes the simulation's part out of the frame of a save.
- **Names, not indices**: communities, sections, places and rows are written once in a table of strings.
- **An old save, a new game and a lost chunk are one case**: everything is derived from the objects, their squads and
  terrains, with a seed taken from the save's own data, so the same save gives the same people. The age is `D = T`, the
  speed 1. An old save does not hold how many there were at its start, and which file was used depends on the mode; so
  whoever is alive now *is* the start: `start = alive / (curve(D) · option)` for each community, `c0` from the beasts
  alive now, the outposts of now for the marks of the regions. Whoever was killed before is not brought back in one
  wave. Beasts above the room of the account are not removed; they are simply not replaced.
- **Played meanwhile by the original or an older build**: records are held against the objects by id, section, name and
  profile; who is missing has gone, who is new is derived.
- **A module that is gone**: its rows sleep by name, at most 512, and wake if it comes back. The present rules for
  objects of absent modules are not touched.
- **Bounds**: 16 MB a chunk, every index checked, a chunk that fails is as if absent, a newer version is refused by name
  and kept byte for byte. A fuzzer holds the reader.
- This is no migration of a format: nothing of the old files is changed, only optional chunks are added. The rule of
  `PROJECT_RULES.md`, section 5, is met.

## 23. Settings

Three, on the page of the game, in Russian and English, each with a test that shows its effect:

1. **Degradation of the Zone**: stopped, ¼, ½, 1, 2, 4. New. Belongs to the save.
2. **People of the Zone**: 0.5, 0.75, 1, 1.25. The key exists and acts on nothing after the start; now it multiplies the
   intended number, and people come or leave on foot within days.
3. **Mutants**: 0.5, 0.75, 1, 1.5. The same, for the room of the nests.

The interval of emissions stays. The option of far fights leaves the page, because there is one simulation; its key
stays readable. Nothing else is offered: speed of the war, a "realism" page or a view of the numbers could not be judged
by their effect within an evening. There is no switch between the old and the new simulation (`ENGINE_ARCHITECTURE.md`:
one way of doing a thing); whoever wants another world holds the decisions.

## 24. What "alive" means, in numbers

Counted by the engine itself: a camera walks fixed routes and sits in a base; the world runs 120 days with 20 seeds
without a player. **The present game is counted first, with the same counters**; the limits are proposals until then,
and the new world has to be better than the present one, not only inside them.

| # | Counter | Limit |
|---|---|---|
| 1 | Creatures that appear in a free line of sight or nearer than 150 m | 0 |
| 2 | People met who have a source, a goal and earlier places | 100 % |
| 3 | The same second loaded 20 times: who, where, why, health | the same, within 2 m |
| 4 | Time until a cleared place is held again; on foot | median ≥ 1 day, at least 6 h; 100 % |
| 5 | Real minutes between contacts; share of the way in combat; longest silence | 5-12; 10-25 %; 10 min |
| 6 | Fights, hunts and talks of others an hour | 4-15 |
| 7 | Far fights that left a trace found within a day | ≥ 80 % |
| 8 | A known person met again; of these changed since | 1 in 3 h; ≥ 30 % |
| 9 | Days without a service at a base that had one | 0 protected; ≤ 2 if data name a substitute; a role without one is counted apart |
| 10 | Tasks the player had taken ended by others; offers gone, with a stated cause | 0; 100 % |
| 11 | Factions alive; largest share of places; changes of owner in 10 days | all; ≤ 40 %; 3-20 |
| 12 | A place back with its last owner in 2 days | ≤ 5 % |
| 13 | Time with more than six mutants at the entrance of a base | ≤ 2 % |
| 14 | Births outside an account; counters below zero | 0; 0 |
| 15 | People and mutants against the curve; drift in 100 days at speed 0 | ±15 %; ≤ 10 % |
| 16 | Day D at speed 1 against day 2D at speed ½ | ±5 % |
| 17 | Objects of the world after day 30 | level |
| 18 | Occupations seen in a base in 30 min; day against night; the most common act among those awake | ≥ 12; ≥ 30 %; ≤ 40 % |
| 19 | Journeys without a reason | 0 |
| 20 | News that are true; an hour; repeated | 100 %; ≤ 6; 0 |
| 21 | Attacks on a player nobody saw, heard or reported | 0 |
| 22 | Primary thread, 99 of 100 frames; arrival at the fullest base against the median frame | ≤ 0.3 ms; ≤ 1.5 times |
| 23 | Acts, routes, meetings and changes of faction outside the frame of faction, squad and rank | 0 |

And beyond numbers, by the players: after an evening, what do you remember, whom did you meet twice, what was unfair.

## 25. Proof and tools

### 25.1 Without the game

| Suite | Proves |
|---|---|
| `life_core` | one step equals many, byte for byte, cut at random; the same hash on 1, 2, 5 and all threads; void events; draws |
| `life_clock` | speed 1 equals the old formula over 10,000 times and leaps; speed 0 holds a year; 1,000 changes of the speed and of the ceiling never jump; a foreign length of the week; a listed function that hands on its work |
| `life_world` | 120 days on the real graph, one seed for each of speeds 0, 1, 2 and people 0.5, 1, 1.25: counters 11-17. The whole table with 20 seeds is a command (180 runs, some hours of one thread at the target speed) and is run once in stages 2, 6 and 8 |
| `life_facade` | the base scripts over a small world: every name and field read, written, walked; the order of callbacks |
| `life_shapes` | the synthetic packages of 20: who holds each decision, no double turn, no lost squad, the cost reported; nobody in an unmodified installation of either edition |
| `life_frame` | every act of the runs of `life_world` against the reviewed table of 6.6; each mask alone; an order of a script passes, a draw never; an unknown faction gets the default |
| `life_people` | the evidence of 5.2 over the whole population of the base content, against a reviewed table; a trader of an invented module |
| `life_saves` | absent, stale, cut, newer chunk; saves of 0.98b and of every release; save, load, go on equals go on |
| `life_names` | 20, by the check |
| fuzzers | the reader of the chunks, the reader of the digests |
| `life_bench` | step, choice, publish, leap at 1, 5 and 20 times the world |

Special cases that have tests of their own: a save during a leap; two companies head-on on one edge; a mode with empty
lists; an emission due inside a sleep, within an hour of its end, and with a replaced manager; time factor 10 for good;
a module that adds terrains to a running game; a leap of infinite, negative and 60-day length at the door; a world with
no free people; a world where every decision is held by a script; **a neutral-numbers test for each mechanism**: with
its numbers neutral the state is that of a world without it.

### 25.2 With the game

Only what a stage touched, on the hidden stand with the player's own settings: the frozen modules and their quests, old
saves in and out, one round trip with the original game in a separate profile, one base run at the end of a stage.
Linux: build and the touched suites, and the same hash as on Windows.

### 25.3 Tools

| Command | Answers |
|---|---|
| `life_who`, `life_why`, `life_place`, `life_faction` | who somebody is, why he goes there and what his frame closed, what a place holds |
| `life_decisions` | who holds which decision, by file and line, with its cost |
| `life_map` | companies, ways, owners, danger, regions over the map |
| `life_days <n>` | lets days pass in a developer build |
| `life_check` | invariants: seats, counts, ids, purses |
| `life_facts <file>` | records the facts; the test program replays save plus facts to the same state, so a report becomes a test |

`AiTrace` gets the new events at its end; `tools/qa/ai` gets the reader that prints the table of section 24. A frame
that ends in an assert writes the last 256 facts.

## 26. The order

Each stage is a whole: code, data, interface, texts in both languages, documents, tests, its part of the save. **What a
stage replaces is deleted by it**; there is no reserve path and no switch. All code of a stage is written first, then
one build, then the touched tests; iterations on a Dev build, the player's copy only from a full Release at the end. A
release may follow after any stage, by the owner's word alone.

The save parts of the stages count as one version until the first of them is published.

| # | Stage | The player gets | Deleted by it | Accepted when |
|---|---|---|---|---|
| **0** | **The ground.** The 23 counters on the present game. Cost of a birth, a release, a squad online on 16 and 4 threads. A late save. The harnesses `life_facade` and `life_shapes` over the scripts of both editions. The tool of the digests; for each decision the list of what its base function settles besides (19.2). The rows of the frame (6.6) for the owner's review. Documents put right: `PROJECT_RULES.md:226-234`, `OPTIMIZATION_PLAN.md:655-656`, `NPC_AI.md:1038`, `SAVE_COMPATIBILITY.md:336`, `alife_tests.cpp:69` | - | outdated passages | every number of 17.6 and 24 is confirmed or restated here; harness green on stock |
| **1** | **Clock, persons, journal, one death.** `xrLife` with records, evidence, journal, `Record`; the clock of 11.1-11.4 with its option, its condition and trigger for quests; saved relations; `life_death`, bodies far away with their limits; `xms.life` for reading; the far picture without names of jobs | the speed of the degradation; true news of deaths; bodies with a story | invented news of deaths, silent removal of the dead, private classifiers, pieces of names in the far picture | speed 1 equals the old formula; 0 holds; every death has a cause and a place; old saves in and out |
| **2** | **Births and the account.** Sources, nests, regions, curves of population, options of population, condition lists as facts, World Rules above it; squads born as the kinds they are | newcomers on foot, cleared lairs that stay clear, options that work | the timers of births, factors by name | 100 days at speed 0 within 10 %; a day asleep equals a day awake; modes give their own lists; no birth in view |
| **3** | **Will and road.** Heap, batch, line of the frame, decisions of squad and terrain; **the frame of faction, squad and rank**; callings, traits, the least household; ways, meetings in words, truces, boards; the outings Trade, Visit, Search, Patrol, Guide, Leaving | companies with purposes, met on the way, each acting as who it is; no bursts | the pass of 265 ms for squads, the even draw, the locks | 0.30 ms at 99 of 100 frames; no journey without a reason; counter 23; `life_shapes` and frozen modules hold |
| **4** | **The day.** Occupations, seats, rota by rank, households, Relief, arrival in the middle, leaps, services at night | bases with hours, watches and sleepers | choice of jobs by priority alone, lists of models, the first point of the way, `far_life_game.cpp` | counter 18; 50 arrivals without a visible jump; eight hours asleep with a save inside |
| **5** | **Danger.** Far fights and their sound, wounds, Hunt, Toll, Search for the missing, help, the emission and the storms of the whole Zone with their interval, the turned, succession | fights heard and found; an emission that matters; known faces turned; a place filled again | offline fights of the scripts, victims by a list | calibration of 9.3; counter 7; a shot of a far round heard at its place and time; a role filled within two days; 1-4 dead an emission; no protected person in 10⁶ trials |
| **6** | **Beasts' behaviour.** Hours, hunger, fear, waves, migration, boldness, strength of anomalies | nights and days that differ; a wave | constant satiety, fixed radii | counter 13; accounts on the curve at speeds 0, 1, 2 |
| **7** | **Goods.** Counts, index, Caravan, purses, stocks and yield of fields, supply | a shelf that answers, caravans to guard or rob | the stock thrown away, unpaid sales | index 1 equals today byte for byte; 120 days without a kind running dry |
| **8** | **Factions.** Councils, tension, Raid and campaigns, treaties, the curve of outposts, changes of faction, drift of relations | a war with a course, places lost and won | the owner by chance presence | counters 11 and 12 over 20 seeds; counter 23 again |
| **9** | **Word and trace.** Radio, talk, tasks from needs, consequences, the player's escort and captives, dreams told and ended | he is remembered; people tell what happened | random targets of the replaced kinds | counters 8, 10, 20, 21; the questionnaire; all 23 better than in stage 0 |

**Why this order.** Persons and the journal come first, since everything reports into it. Births come before will and
war: without them every fight empties the map, and a lost place today bears mutants only. Will and road is the riskiest
stage, since every squad and most mods meet there; it stands alone and after the harness. The day needs roads. Danger
needs births, least values and the day. Goods need caravans, war needs goods. The word tells what all the others do.

**What each stage leaves complete.** After stage 1 the degradation answers its option although the world still moves the
old way. After stage 3 people have purposes although a base still has no hours: the outings bring them to the present
jobs. No stage shows the player a half of something: what a later stage brings is not announced, not visible and not in
the options before.

### Work inside a stage

| Part | Files that nobody else touches at the time |
|---|---|
| Core with its tests | the folder of `xrLife`, the `life_` suites in `src/tests` |
| Bridge and frame | the `life_` files of `src/xrGame/alife` and `src/xrGame/run` |
| Scripts, data, texts | `packaging/dead-air-x64/compatibility/gamedata` |
| Documents and the editor's half | `docs/dead-air`, the editor's repository |

The first three share only the headers `Facts.h`, `Intents.h`, `Snapshot.h` and `Rules.h`, which are written first.

### Documents

| Document | Gets |
|---|---|
| LIFE, new with stage 1 | the simulation as built: the contract of 16, the decisions, the formulas, the measured numbers. With stage 9 it takes the place of this plan |
| `MODDING.md` | the rows, keys, calls and callbacks of 21, stage by stage, with examples in invented names |
| `SAVE_COMPATIBILITY.md` | the three chunks |
| `NPC_AI.md`, `EFFECTS.md` | what passes to the core: orders, arrival in the middle, hunger, the source of the far picture |
| `ENGINE_ARCHITECTURE.md` | the module, its place in the order, its line in the frame |
| `TEST_RECORD.md` | the counters of the present game and of each stage |
| Release notes 1.7.0 | in general words: what the player gets, which old defects of the balance ended |

## 27. What was refused

| Refused | Why |
|---|---|
| Lua, or a second Lua machine, for the simulation | it is the cost of today; the boundary is the bridge |
| A switch between old and new, a "classic" mode | two worlds to prove and two in every save |
| Changed copies of the base scripts | the first mod with its own copy would take all of it away |
| Recognising mods by name, path, package or a table of changes | forbidden, and useless for the next one |
| Metatables and proxies round the script tables | half of the content walks them with `pairs` and writes them to saves |
| A planner, a behaviour tree, a language model for the far world | nothing to search; no repeatability; no budget |
| Positions and needs stepped hour by hour | a formula gives the same picture for nothing |
| The whole level online | cost, and the far picture shows it for less |
| A director who places enemies near the player | the first complaint about such games: "it did not walk here" |
| A closed economy, prices of every item in every base, trade between traders | runs dry or piles up; is noticed as noise |
| Hunger that kills, or makes a criminal | empties the world for a reason nobody sees |
| Pure equations of hunter and prey | die out or explode at small numbers; nests and least values do not |
| A winner of the war, a last day of the Zone | the player would lose a world for reasons he did not see |
| Degradation by slowing or shifting the time of the game | quests, weather, logs and tasks read it |
| A smaller share of the age for slept time, a hidden recovery | a second multiplier the player did not choose |
| Births by the season | the season follows the computer's calendar |
| Skills, religion, family trees, washing, burials | no channel by which it is noticed, or no motion for it |
| The end of endless magazines | changes every fight and every weapon that exists |
| Reading ahead on speculation, the primary thread waiting for a leap | complexity for a wait that does not exist behind a dark screen |
| Vector code and a timing wheel now | half an event a second; a profile has to ask for it |

## 28. Risks and what is not known

| Risk | Held by | Settled in |
|---|---|---|
| The cost of births, releases and squads coming online is unknown; walking companies change levels more often than today | one a frame, a cap on arrivals; the numbers of stage 0 may lower both | 0 |
| Four to six cores: one background place may be busy with the save or a load | late facts, never a wait; a leap measured there | 0, 4 |
| The first derivation of a late save with 700 squads | behind the loading screen, in parallel, with a stage of the bar | 1 |
| The emission: factor 10, everybody decides, people near the player run | batches by time; the intents of the player's surroundings first | 5 |
| Every squad and most mods meet the decisions of stage 3 | harness first, stage alone, log lines that name the holder | 3 |
| The number of mutants. A played save has 682 squads on day 21, a quarter of them locked for good at one spot; how many of them a player really meets is not known | the curve of 10.2 is laid through the present game without the locked ones, about 490 on day 21; the option for mutants; named in the release notes | 0, 2 |
| A place that changes its owner opens conditions of 653 lists | places of the story are never a stake; counter 12 | 8 |
| Far fights do not match near ones for large beasts | a wider band of avoidance | 5 |
| A body with goods that comes online may collide with the rules of loot | test with each kind of belongings | 5 |
| A leap inside a scene of a script | whoever is held by a script is not moved; the caller's own places stand | 4 |
| Unused motions look wrong outside their first place | each accepted by eye, or not used | 4 |
| The same person met twice is not recognised as such | a line of talk that refers to the first meeting | 9 |
| Density: too quiet or too loud | counters 5 and 6 of the present game first; cheap contacts are data | 0, 3, 9 |
| Repairs of births change old balances | each named in the notes; the ceilings of the files hold | 2 |

**Size, honestly.** This is the largest single change of the game's logic so far: a new module, the decisions of some
twenty functions, nine stages of data and texts. The heart is stages 1 to 4; nothing of 5 to 9 is begun before their
counters hold.

## 29. Starting values

The numbers a stage begins with. They are rows of data, set by reason and by the model, and are moved by the counters of
24, never by a change of code.

**Outings.** The number of people is what the act needs; a smaller company goes with another or not at all (6.6).

| Outing | Weight | People | Leaves at | Stay | Meets |
|---|---|---|---|---|---|
| Trade | 0.9 | 1-4 | 07-20 | 0.5-2 h | supplies 1.0, pay 0.2 |
| Visit | 0.5 | 1-4 | 15-21 | until morning | rest, food |
| Search | 1.0 | 1-4, scientists with a guard each | 07-18 | 2-6 h | pay 1.0 |
| Patrol | 0.8 | 2-5 | 07-19 | 10-20 min a place | pay 0.3 (wages) |
| Guide | order | 1 and the party | 06-15 | the way | pay 0.5 |
| Leaving | 1.5 | those who go, a comrade to the passage | 06-12 | - | - |
| Relief | rota | 2-5 | 06, 18 | 12 h | - |
| Hunt | 0.8 | 2-5, three for large beasts | 05-09, 18-22 | 1-3 h | pay 0.6 |
| Toll | 0.6 | 3-6 | 07-20 | 3-8 h | pay 0.7 |
| Search for the missing | 1.2 | 2-4 | 06-20 | up to a day | - |
| Caravan | order | 3-6 | 06-16 | 1 h | pay 0.5 |
| Raid | order | 2-4 companies | 19-22, assault 05-07 | - | - |

**War.** Tension: a killed man +4 (faction of fifty), a robbed caravan +8, a lost place +15, -3 a day. Raids on outposts
from 40, a campaign from 60, a truce offered at 20 and below. Losses at which a side breaks off: bandits 25 %, loners,
Clear Sky and ecologists 30 %, Freedom and mercenaries 35 %, Duty and the army 45 %, Monolith and zombified never; 10
points more in defence of the home.

**Callings**, shares of a hundred among free people and households:

| | Hunter | Seeker | Guard | Courier | Guide | Novice | Craft and service |
|---|---|---|---|---|---|---|---|
| Loners | 20 | 35 | 10 | 10 | 5 | 15 | 5 |
| Clear Sky | 15 | 30 | 30 | 5 | 10 | 5 | 5 |
| Bandits | 0 | 10 | 65 | 5 | 0 | 15 | 5 |
| Duty | 30 | 0 | 55 | 5 | 0 | 5 | 5 |
| Freedom | 15 | 25 | 35 | 10 | 5 | 5 | 5 |
| Army, Monolith | 0 | 0 | 95 | 0 | 0 | 0 | 5 |
| Mercenaries | 5 | 0 | 80 | 5 | 0 | 0 | 10 |
| Ecologists | 0 | scientists 40 | 55 | 0 | 0 | 0 | 5 |

Novice is only who is of the first step of rank; guide and hunter begin with the second.

**Rank** grows by the amounts of the game: a sale 20-30, an artefact 15-25, a beast 5-15, help 10-20, a person 1-4.

**Relations** drift by at most 200 in ten days within the bounds of the pair and never over the border of hostility,
unless the row of the pair allows it. Pairs of the kind *blood* do not drift.

**Goods.** A caravan carries three days of need of at most two kinds for 25 people; robbers get a third of it, the rest
is spoilt or carried off by the survivors.

**Dreams.** Savings of 15,000 for a beginner and up to 120,000 for a master, tuned until 0.5-1 % of the free people
leave in a day.

**Occupations** and the schemes of the scripts that perform them:

| Scheme | Occupations |
|---|---|
| `sleeper` | sleep in a bed, sleep by the fire |
| `campfire_point` | sit, eat, drink, tell, listen, play |
| `animpoint` | counter, bench, table, bar, repair, map, prayer, dozing on a seat |
| `walker`, `patrol` | walk the camp, patrol, inspection, carry wood |
| `camper`, `sniper` | post, lookout, cover |
| `collector` | search of a field |
| `remark` | wait, guard a prisoner, lie wounded |
