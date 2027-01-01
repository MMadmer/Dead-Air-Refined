# The life of the world

The simulation of people, beasts, places and the Zone itself, as it is built. It decides who goes where and what for,
who is born, who fights and who falls, what a base has on its shelves and how fast the Zone declines. It runs beside
the frame, over the whole world alike, and the game carries out what it decided.

What a module's author writes is in [`MODDING.md`](MODDING.md), "The life of the world"; what people write to each
other in [`STORIES.md`](STORIES.md); the chunks of a save in [`SAVE_COMPATIBILITY.md`](SAVE_COMPATIBILITY.md); how a
stalker sees, hears and fights near the player in [`NPC_AI.md`](NPC_AI.md); how those beyond the online radius are
drawn in [`EFFECTS.md`](EFFECTS.md).

The values in this document are those of `configs\dead_air_x64_life.ltx` where a key is named, and those of
`configs\engine\life_*.ltx` ([`DATA.md`](DATA.md)) where none is. Data win: a value that differs there is the true one.

## 1. What holds everywhere

1. **One simulation, near and far.** A person has one record, wherever he is. What changes with the player's distance
   is who carries a decision out, never who takes it.
2. **The core decides, the game performs.** The core knows neither an object nor a script. It is told facts and
   answers with intents.
3. **Everything has a reason.** Whoever sets out carries the urgency and the three heaviest factors of his choice;
   whatever happened is an entry of the journal with a time, a place, a cause and those who saw it.
4. **What nobody would do is not unlikely, it is not offered.** The frame of faction, squad and rank stands before
   every weight (section 7).
5. **Nobody of a story is lost by it.** Who is asked for by the content is found by evidence, not by a list of names,
   and is neither killed, moved nor recruited by the life (section 5).
6. **A script goes first.** A squad a script leads is left to it, and a function of the base scripts that somebody has
   replaced goes on deciding (section 4).
7. **The same facts give the same world.** The core has no clock, no chance and no order of threads but its own.
8. **Old content and old saves live.** A save made before it gets its life out of the objects it has.

## 2. Near and far

| | On the player's level, near him | Anywhere else |
|---|---|---|
| A way | the squad walks by itself; its position is told as a fact | a formula of time: no work until the next point |
| An occupation | a job of the terrain, taken from where he would be by now | a row of the record |
| A meeting | the engine's senses and the acts of section 9 | words of the core at the point where two ways meet |
| A fight | the game's own, shot by shot | rounds of two minutes |
| A death | the scripts and the engine as ever; the life is told | the life says it; the object dies by `life_death` |
| Goods | things in bags and on shelves | counts |
| An emission | the scripts of the game, which keep its hour | one event over the levels with a delay for each |

**The border is crossed both ways without a jump.** Whoever becomes an object is put where his occupation has him, in
its pose, in the middle of it. A fight far away that the player comes near to is taken over with the losses it had. A
squad that leaves the online radius goes on from the vertex it is at. What an object has is counted when it leaves and
made again out of the counts when it returns.

**Beyond the online radius nobody is shown as an object.** The far picture (`src/xrGame/alife/far_reader.h`) reads the
published state and never writes; a far fight is heard: `intent::Heard` carries its shots, at their place, to 1100 m.

**A leap of time** - a sleep, a way between levels - is one long step. The core lives through it event by event, the
screen stays dark until it is done, and everybody near the player is put to where he is by then.

## 3. The module, its files and the frame

### The core: `src/xrLife`

It links and includes `xrCore` alone (`ALONE` in `tools/check/layers.py`). Whole numbers only: parts are thousandths,
lengths metres, time seconds of the game since midnight ten years before the start. `Map.h` and `Reading.h` alone hold
floats, for positions that are shown. No string of the sources is a name of content (`tools/check/life_names.py`).

| File | Holds |
|---|---|
| `Numbers.h`, `Ids.h`, `Team.h` | time, thousandths, curves, dice; ids and limits; how work is split over threads |
| `Map.h` | the ground: levels, vertices, edges, places with kinds and seats, regions; built once for a world |
| `Rules.h` | the rows of the data as the core reads them |
| `Measures.h` | the numbers of the systems, a structure for each; `configs/engine/life_measures.ltx` holds them |
| `State.h` | everything that changes and is saved |
| `Facts.h`, `Intents.h` | the two languages between the core and the game |
| `World.h` | the world: `compose`, `resume`, `step`, `take`, `publish`, `check`, `hash` |
| `Systems.h` | what the parts below offer each other |
| `People.cpp` | who somebody is, needs, traits, ties, memories, dreams, wounds, death |
| `Frame.cpp` | what is never offered to whom |
| `Choice.cpp` | where a company goes and what for |
| `Companies.cpp`, `Roads.cpp` | companies, leaders, ways, nights on the road, pauses |
| `Meetings.cpp`, `Fights.cpp`, `Hazards.cpp` | meetings, fights nobody sees, emissions and storms |
| `Day.cpp`, `Places.cpp` | occupations, seats, the rota; owners, garrisons, roles, fear |
| `Beasts.cpp` | the account of the packs, their hours, hunger and migration |
| `Factions.cpp` | arrivals, councils, tension, raids, campaigns, treaties, relations |
| `Goods.cpp` | stores, the index of supply, caravans, purses, fields |
| `Zone.cpp` | the clock of the Zone and the age of regions |
| `Journal.cpp`, `Air.cpp` | what happened and who knows of it, needs the player can meet; what people write |
| `Reading.h` | arithmetic for whoever only looks: where a company is now, how far on its way |
| `Record.h`, `Check.cpp` | the three chunks of a save; the invariants |

A person is 68 bytes, a company 80, a way 96 with up to 47 points, an entry of the journal 32, an event 12. The bounds
are in `life::Limits`: 16,384 people, 16,384 companies, 8,192 places, 16,384 entries, 64 communities, 48 families.

### The bridge

| File | Does |
|---|---|
| `src/xrGame/alife/life_view.h` | the published state for whoever reads: `LifeView::Now()`, `Moment()`, `Age()` |
| `src/xrGame/alife/life_facts.h` | what the registries see becomes facts; the census of a new or an old world |
| `src/xrGame/alife/life_evidence.h` | what data and scripts say of a person, a squad, a species, a terrain |
| `src/xrGame/alife/life_map.h`, `life_seats.h` | the ground out of the graph, the terrains and their jobs |
| `src/xrGame/alife/life_death.h` | the one way out of life for whoever the player does not see; old bodies |
| `src/xrGame/run/life_game.h` | the seat in the frame: the job, the intents, the save |
| `src/xrGame/run/life_carry.h` | one `Carry` for each intent, in the file whose subject it is |
| `src/xrGame/run/life_squads.cpp`, `life_births.cpp` | goals, members and orders of squads; births, owners, relations |
| `src/xrGame/run/life_day.cpp`, `life_bodies.cpp` | seats and jobs; bodies, kits, rank and the turned |
| `src/xrGame/run/life_acts.cpp`, `life_zone.cpp` | acts near the player and shots far away; the clock and the hazards |
| `src/xrGame/run/life_goods.cpp` | counts and things |
| `src/xrGame/run/life_word.cpp`, `life_air.cpp` | news, tasks, talk and the dead man's PDA; what people write |
| `src/xrGame/run/life_rules.h`, `life_stories.h` | the readers of the data and of the stories |
| `src/xrGame/run/life_measures.h` | the sections of the numbers of the systems: each key and how far it may go |
| `src/xrGame/run/life_decisions.h`, `life_lua.h` | who decides; how a function of the scripts is called and fails |
| `src/xrGame/run/life_commands.h` | the console |
| `src/xrGame/run/life_far.h` | the far picture for the stage of a level |
| `src/xrGame/script/life_script.h` | `xms.life` and its callbacks |
| `src/xrGame/script/life_wishes.h` | what modules wish people would rather do, for a step of the life |

The Lua halves are `dead_air_x64_life.script` for the squads and `dead_air_x64_life_acts.script`, `_births`,
`_bodies`, `_day`, `_goods`, `_word`, `_zone` and `_air` for the rest. They read the state through `life_engine`, a
table for them alone; whoever writes a module reads `xms.life`.

### The step

`LifeGame::Run` is the system "life" of the phase Schedule (`src/xrGame/run/frame_systems.cpp`), after the scheduler;
"life callbacks" follows it. The step itself is a job in the lane for work beside the frame.

1. **Facts.** The hooks of the registries (registered, released, died, moved, went on and off line) and the scripts
   leave facts. They are timed with the clock of the game.
2. **The job.** At most one at a time, at most every 500 ms, and none when no event is due and no fact waits. It lives
   through the events up to the time of each fact, enters the fact, and goes on to the present. Events lie in a heap
   ordered by time, subject and kind, so nothing is looked at that is not due.
3. **Publishing.** The state is copied whole into one of three buffers that are used again, and shown with one
   exchange of a pointer. Whoever reads - the frame, the picture, the scripts, the save - holds a state that does not
   change.
4. **Intents.** The frame carries them out: those about the player's level first, then in their order.

An intent is held against the world before it is carried out: the object, the CRC of its section, the serial of the
person or the key of the company, and the generation of its plan. It *holds*; or it is *outdated*, when the core has
decided anew since; or it is *void*, which is told to the core as `fact::Void`, and the core chooses again. The job drops
what its own step has outdated, so a leap of days hands over the last plans and not those of every day. One that cannot be
done now is tried in later frames and is void after 120 seconds of play. An order that finds an order of a script does not
overwrite it.

**What the game owns.** A purse, a rank, a community and the relation of two communities are the game's. Whoever changes one
there, a script included, changes it through its one owner (`CSE_ALifeTraderAbstract`, `RELATION_REGISTRY`), and that one
tells the life. What both sides change goes by the difference, `fact::Gained` one way, `intent::Purse`, `intent::Rise` and
`intent::Relate` the other, so neither undoes what the other did meanwhile. Who leads a squad and what somebody has done in
his life are the life's: the AI and the scripts ask it (`LifeView::Leader`, `life_engine.word_tally`), and have a rule or a
count of their own for those alone whom it does not know.

| Share | Of |
|---|---|
| 0.25 ms | a frame: 0.17 ms for intents, at least one a frame, and the rest for the turns of the subjects |
| 4 ms | a frame during the 3 seconds after a leap, behind the dark screen |
| 10 ms | a frame behind the loading screen, where the job is also waited for |

`LifeTurns` give each subject its work of every frame in small pieces: squads, births, the day, bodies, acts, the
Zone, goods, the word, the air. The callbacks of modules have half a millisecond of their own.

**Threads.** Within a step the core splits what reads only the frozen state: choices, the pass of a hazard, the days
of a base. The results are entered in the order of the subjects, so one thread and sixteen come to the same world.

**Chance.** Every draw is a function of the seed of the world, the serial of who draws and how often he has drawn. The
seed comes out of the start of the game and the player's first vertex and lies in the save.

### Facts and intents

Facts are what is: who is there and what is known of him (`PersonHere`, `SquadHere`, `Gone`, `Died`, `Fell`, `Pack`), where
somebody is and what he does (`At`, `Arrived`, `Cannot`, `Chose`, `Seated`, `Body`, `Carries`), whose he is (`Held`,
`Member`, `Community`, `Keep`), what places say (`Lines`, `Owner`, `PlaceMark`), what happened between people (`Shot`,
`Helped`, `Found`, `Traded`, `Paid`, `Relations`), the Zone (`Emission`, `Speed`, `Ceiling`, `AddAge`, `Options`), the
player and the scripts (`PlayerAt`, `Offered`, `Answer`, `Happened`, `Told`, `Order`, `Bring`), and what came of an
intent (`Void`, `Done`).

A death far from the player is a `Died`: his company and whoever stands at that place know of it. On the level of the player
it is a `Fell`, and the game says who had the fallen in his sight at that moment (`LifeBodies::WhoSaw`): those who saw the
hand as well, or were fighting it, and those who saw the fall alone. They remember it as seen, their companies as told,
and nobody else at that place knows. The player's hand that nobody saw is not named to anybody: the entry says that a
person did it and not who, and what is unknown is neither told in the air nor avenged.

Intents are what the game is to do: a company's goal (`Go`, `Stand`, `Arrive`, `Ask`, `Leave`, `Merge`), a person's
occupation (`Do`), his body (`Die`, `Hurt`, `Move`, `Turn`, `Join`, `Rise`, `Purse`, `Thin`), births and owners
(`Bear`, `AskLines`, `Own`, `Relate`), goods (`Supply`, `Stocked`), acts near the player (`Perform`), words (`Say`,
`OfferMade`, `OfferOver`, `Heard`) and the Zone (`Wave`, `AgeShown`).

## 4. Who decides

The life takes the place of functions of the base scripts, each through a facade under the same name. Whether it may
is found by the text of the function that stands there: `src/xrScriptEngine/script_text.hpp` makes a digest of what it
says, whatever its line ends, blanks and comments. The digests of the base texts are the section `[texts]` of
`configs\dead_air_x64_life_decisions.ltx`; the rows beside them name the functions, the script that installs the
facade and what stays with whom.

| Decision | Functions of the base | With the life |
|---|---|---|
| `squad_turn` | the turn of a squad | only the steps that are due; one a script leads walks as ever |
| `squad_goal` | the choice of a goal | the core's choice; where a script chooses, it is asked when a goal is due |
| `may_go`, `how_good` | conditions and weight of a place | a terrain still refuses; for whom it is the state says |
| `place_turn` | the turn of a terrain | births and respawn are the life's; one terrain a frame |
| `place_owner` | the faction of a terrain | the owner by the state |
| `job` | the job of a person | the seat of his occupation; written jobs and those a script names stay |
| `road` | the way to it | no facade is needed |
| `online_border` | who comes on and goes off line | the engine's radius; companions stay on line |
| `far_fight` | fights of squads far away | two squads the life leads fight in its rounds (section 9) |
| `emission` | its beginning and who falls | the pause by the age; nobody falls who may not be lost |
| `news` | news made up by chance | entries of the journal |
| `sale_of_people` | the trade of people | goods of section 13 |
| `task_target` | whom a task is about | whom the state knows of, the nearest first |

**A decision whose function is not the base text stays with the script that brought it.** One line in the log names
the decision and the function; the life then follows what the script does, as facts. A function that is replaced later
in the game is seen within a second. `life_decisions` in the console names the holder of each.

- A module's wrapper that calls the function it found keeps working: it wraps the facade.
- A question about a squad or a place the life does not know goes to the function of the base.
- `[repairs]` lists faults of the base functions that would stand in the way. They are put right under the same rule:
  only where the text is the base one.
- The digests are made of the scripts of an edition by the test program. A new edition of the base scripts needs this
  once more; without digests every decision is the scripts'.

```
GrizzlyTests --as life_digests <data file> <folder of scripts> [<folder of scripts>]
```

**Fields are orders.** `scripted_target`, `assigned_target_id` and the like are written by the life as the base
function would write them, so whoever reads them finds what they say. A value somebody else wrote is an order of a
script: the squad is `Held` until it is gone.

**A foreign function that fails** is one line in the log, counts as a refusal, and the core chooses again.

**World Rules and modes.** What a rule closes for a terrain or a kind of squad comes in as an answer of its lines. A
game mode is a row of `configs\dead_air_x64_life_modes.ltx`: the function that tells whether it goes, and what it asks
of squads and packs. Modes that go together add up.

## 5. Who is free

| Class | May | May not |
|---|---|---|
| Free | everything his frame offers | |
| Household | everything within his place, and outings that leave it its least garrison | move away for good |
| Tethered | has a day, remembers, goes where data move him | choose a goal; be killed or recruited by the life |
| Fixed | has a day at his place, takes shelter, remembers | leave it; be killed or recruited by the life |

`life_evidence` answers for everybody who asks. An explicit word goes first, in the custom data of the object
(`[life]`, then `[logic]`), then in his section, then in that of his squad. Without one the strictest that applies
wins:

1. **Fixed**: he cannot walk, or he serves: his own logic, or the job that is written for him, has a trade or a mark on
   the map, or his character is a mechanic's.
2. **Tethered**: the content speaks of him - a condition list of the game or of a module asks for him, he or his squad
   has a story id, a dialogue is his that ten people or fewer have; or he leads by calling.
3. **Household**: his squad has a `target_smart`, or it is the company of a base.
4. **Free**: anybody else.

**A squad is of a story when something asks for its story id**: a condition list, a task, a script. An id nobody asks
for binds nobody, and modules give one to every squad they place.

**A garrison** is a squad whose `target_smart` names one terrain without a condition. That terrain is its home and not
an order: the life leads it as the household of that place. With conditions in that line, or with a story behind it,
the scripts lead it as before.

- He may not die by the life when data say so (`life_may_die`), when he is Fixed or Tethered, or when his section
  makes him immune to everything.
- `Held`: a script leads him or his squad now. `Asked`: a module or a task has asked for him. `Protected`: his squad
  is invulnerable. Each closes what would take him away from where he is looked for.
- `on_duty`: the player has a matter with him. It is counted by reason, and each holder gives back his own.
- The player and the orders of scripts may do what they always could.

**A role is filled again.** When a leader, a trader or another service of a place is killed, the character that data
name (`life_succession`) sets out for it within 6 to 30 hours from a passage of the Zone and has four days for the
way; after eight days it is given up. Without a word of data a service stays empty. The leader of a free company or of
an ordinary garrison is followed at once by the best of those left.

## 6. A person

**Identity.** A serial, given once; ties, memories, the journal, tasks and quests hold it. The object is his present
body: id, CRC of the section, name. The player is serial 1. The dead keep name and last entry while anything speaks of
them.

**Derived, not invented.** Whoever the life meets for the first time gets his record out of the seed, his serial and
what the game says of him: calling, traits, days in the Zone by rank (1-30, 10-90, 60-200, 120-300), origin, dream,
counts that fit them. Nothing of it is told as an event that happened.

**Needs** are the moments they were last met: `need = clamp((now - met) / period, 0, 1)`.

| Need | Whole after | Met by |
|---|---|---|
| Rest | 16 h | sleep |
| Food | 10 h | a meal; it takes one of the place's or his own |
| Supplies | 6 days, half of it for the wounded | a trader, a store, a caravan |
| Pay | 5 days, sooner for the greedy | outings that brought something, wages |

A need bends the choice, and a whole one makes a pressing one of it. It never kills and takes nobody off his post.

**Character** is five traits from -100 to 100: courage, greed, loyalty, company, diligence. Each is two draws with the
bends of his rank, his community, his origin and what data say. One in twelve is a night owl and lives three hours
later; everybody else is up to 75 minutes before or behind the hours of his day.

**What he lives for** is a row `[life_dream_*]` with an aim: savings, a kit, a faction, a person, a debt, the centre,
a region. It bends his choices, may change by character after 20 days, and ends: some turn home with it. So does
whoever was wounded six times, or three times and is longer than a year in the Zone.

**Ties and memories.** Eight ties from -100 to 100, a friend from 20 on; evenings together alone make 30 at most. Six
memories, the heaviest entries of the journal he knows of: seen, they weigh 700, heard 400, and more when a friend or
a foe is in them. Fighting side by side is worth 10, being saved 40; being robbed takes 30, being cheated 25.

**A killed friend** (a tie of 30, a loyalty above 20) makes a foe of the killer. With a chance that grows with loyalty
and courage his friends set out after him for up to ten days.

**Wounds** last two days, one when treated. A wounded man is worth 0.4 of himself in a fight, walks slower and stays
out of errands; beside a medic or a company with dressings he is treated.

**Rank** rises by one step at a time, far from the player at most once in ten days, by what the journal counts for
him.

**Death.** `life_death` lets an object die as an online one does: health, time of death, squad, schedule, callbacks of
the scripts. The body stays where he fell with what he had: 3 at a place, 24 on a level, two days (`bodies_at_place`,
`bodies_on_level`, `body_lies`); one of a story or of a task stays. Companions who held the ground take rounds and
dressings, a greedy one takes the rest. His PDA tells what he remembered and where he was going.

## 7. The frame of faction, squad and rank

`Frame.cpp` answers which outings and which places are open to a company, before anything is weighed.

- **The faction** (`acts`): each outing is `never`, `asked` or `always`; `asked` is a condition of its own, below. Its
  `reach` says how far: its home's level, near ones, anywhere, and which outings lead one degree farther.
- **The kind of squad** (`[life_squad_*]`): sentries, snipers, scientists with guards, elites go only where their kind
  goes, by order alone where data say so, and in no smaller number than it has.
- **The step of rank** (`[life_rank]`, from the ranks novice, experienced, veteran and master of `[game_relations]`):
  which acts he may lead, whether alone and at night, and how hard a level may be. A company goes by the step of who
  leads it, and no farther than one step above its weakest.
- **The place**: open to his faction by its lines, not claimed, not held by enemies unless the outing is about that;
  no way into a hazard that rages; no more guests than there is room for.

| Asked | Is open |
|---|---|
| Trade, Missing | by day, no farther than a level beside their own |
| Study | by day |
| Answer | no farther than a level beside their own |
| Visit | to their own |
| Search | on the level they are on, or live on |
| Relief | of their own places on the level they live on |
| Hunt | on the levels their faction lives on |
| Toll | when nobody of the rank of a veteran or above leads |
| Leaving | when the faction falls apart, or pays wages and the household can spare him |
| Raid | see below |
| Go, Guide, Patrol, Caravan | for the hired only where somebody pays who is no enemy |

By day is from 5 to 22 h. A raid is open to the hired in a campaign of whoever pays them; to a faction with a council
where the place was theirs first; to the people of a base against a place that is no base and has fewer people than
they are.

**Hostile** is a pair whose relation is below the game's own border of an enemy (`attitude_neutal_threshold`) from
either side. `[life_pair_*]` says what that means: neutral, prey, war or blood. `enmity` is the tension that never
leaves such a pair while they are hostile: an old war cools down to it and not to nothing. On neutral ground, under one
roof in a hazard and during a treaty nobody attacks anybody. Neutral ground is the place and the point of the road that leads through it; it is closed to communities that
do not speak and to whoever is hostile to those who hold it, no pack that looks for a lair settles there, and no
campaign musters there.

**Who goes for others** - a guide for newcomers, whoever answers a call - is held to the rank and the reach of the
outing he goes for, like everybody.

**What may be a stake of a war** has nobody of a story living in it, is not neutral, closed or claimed, did not change
hands in the last two days, and is not the last place of a faction. A faction below eight people is left alone.

## 8. The choice

The numbers of this chapter and of those after it are the defaults. The rows have theirs in their sections, and the
systems in `configs/engine/life_measures.ltx`, where a module sets them under the names `[life_choice]`, `[life_companies]`, `[life_meetings]`, `[life_fights]`, `[life_places]`, `[life_shifts]`,
`[life_beasts]`, `[life_hazards]`, `[life_factions]`, `[life_people]`, `[life_stores]`, `[life_journal]`, `[life_air]`
and `[life_roads]`. They are read once with the rows, before a world is made or resumed, and no thread sees them change.

A company at a place chooses when its stay is over. The classes go in their order, and a class is asked only when the
one before had nothing:

1. **Order**: of a script, a council, a task.
2. **Danger**: a hazard is on its way: the nearest shelter that can be reached in time, and there until half an hour
   after its end.
3. **Rota**: a post of another place of theirs is due to be relieved.
4. **Need**: half of its people have a whole need: whatever meets it best.
5. **Wish**: with the chance the hour of the leader's day gives (`outing` of `[life_day_*]`), anything the frame
   offers.

The weight is a product, each factor kept between 0.05 and 5:

| Factor | Is |
|---|---|
| Base | `weight` of the outing, the taste of the calling, the lure of the place: a full field, a lair |
| Need | 0.25 + 1.75 of the need it meets |
| Character | 1 + trait / 200 |
| Dream | the kinds of outings and places of what he lives for |
| Road | 2 h / (2 h + way) |
| Risk | 1 - (danger of the way + fear of the place / 4) by courage: 0.3 for the brave, 0.95 for the timid |
| Hour | 0.5 when it would arrive in the dark, 0.2 for a beginner |
| Mark | what the terrain's own properties give the community; without one only an owner's errands lead there |
| Room | seats that are left |
| Fresh | 0.5 for the place it comes from |
| Habit | 1.25 for the outing it did last |
| Wish | what modules asked for with `xms.life.prefer`, 0.05 to 5; 1 when nobody did |

A wish is data: the book of them is told to the core before a step (`World::prefer`), a script is never asked within a
choice, and the frame, the marks and the room stand before it. Of several wishes for one thing the strongest for it and
the strongest against it count. A wish is no reason that is told, and no part of the three chunks: the scripts keep the
book in their own table of the save. It is no fact either: what `life_facts` has recorded while one held gives the same
world only with the same wish.

Up to 128 places are asked of the frame and 16 kept. Of the four best that weigh at least 0.6 of the best one is drawn
in proportion. The three largest factors are the reasons, and the leader has a sentence for it. Without a goal it
stays, and the pause before it asks again doubles from one hour to eight.

**Outings** (`[life_outing_*]`): go, trade, visit, search, patrol, guide, leaving, relief, hunt, toll, missing,
caravan, raid, answer, study. A module's row is one more, of one of these kinds.

## 9. Ways, meetings, fights

**A way** is the cheapest over the graph for what the company knows: a stretch costs its length times 1 + 4 danger,
and danger is the entries it has heard of, by weight, half after two days. Between two points it needs no work:
`Reading.h` gives the place from the time. The pace is 0.3 metres in a second of the game; a wounded or loaded company
is slower. Without a reason to go on (rank, order, danger, less than 1100 m left) it camps from 22 to 5 h where fear
is small.

**A meeting** is where two companies are at one point, or pass each other on a stretch, at one time. They see each
other with 0.9 by day and 0.45 at night, more by a lamp and by each head. Then, by relation and pair:

- friends and neutral people share news, sell each other what is needed, treat wounded, or go on together;
- whoever stands for a toll asks it: a fifth of the purse. The other pays by the odds, his courage and what he has;
- enemies keep off when neither is clearly stronger (1.4), demand, or attack: 0.04 for a war and 0.25 for blood, more
  with tension, strength and courage; 600 thousandths more for who was ordered to, 400 for a personal matter;
- a side that is 2.5 times weaker and can speak lays down what is asked. Who has paid goes in peace for a day.

**A fight nobody sees** goes in rounds of two minutes, 30 at most. In each round everybody of a side is hit with the
chance

`losses · strength of the others / own strength`, from 0.01 to 0.8, `losses` = 0.1, for people at night 0.7 of it.

A man counts 1, 1.4, 1.9 or 2.5 by step, 0.4 when wounded; a side 1.25 at home and 1.3 when it surprised the other.
Four of ten who are hit are wounded, the others fall; Fixed and Tethered are never among them. A side breaks off at
its bound of losses (`breaks_at` of its community, by courage, 0.1 later at home; packs at 0.35 and courage). Three
times stronger, and whoever can speak gives up. A side with less than half the strength of the other calls over the
air, and friends within two hours of way may come: 500 thousandths and more by courage and loyalty.

What follows is entered at once: wounds, bodies, fear of the place, tension, ties, news.

**A captive.** One man alone who gives up to robbers is let go without his purse, or, three times of ten (`captive`),
taken to where they live, when somebody at a base would miss him. He has no radio, no occupation and no part in
anybody's fight there. His base learns where he is and asks for him (`OfferKind::Captive`). He is free when the player
frees him, when whoever holds him is no more, when his own people take the place, or after five days.

**When one of them is an object** the game performs what was decided: `intent::Perform` with greeting, toll, guest,
treat, hand over, assault, release, truce. `dead_air_x64_life_acts.script` plays it: one walks up to whom he sees, a
danger or a wound goes first, the sides hold their fire for its length, the first hit ends it. The player answers a
demand by a talk of the game's own kind. A toll paid there takes the money by hand and the load of a caravan with it.
The sides of a fight far away that becomes real stand 15 m from its middle, facing each other.

## 10. Places and the day

**A place** has kinds (base, camp, outpost, shelter, field, lair, source, neutral, underground), seats (bed, fire,
post, walk, lookout, counter, bench, shelter, field, ground), lines for births, room, an owner, fear and guests. They
come out of the jobs, ways and lines of the terrain (`life_seats`, `life_map`); a key of the terrain states them
outright.

**The owner** keeps a place while anybody of his lives there, also when all of them are out. When nobody does, it goes
to those who live there in the number of its least garrison, two at least, with somebody of them present. The least
garrison of a base is half of its posts and lookouts and no less than three, of an outpost two. A place without an
owner waits three days for its own lines to name one. Fear halves in 36 hours.

**The day** of a person is the table of his calling, his service or his community. Its hours give each occupation a
weight (`[life_day_*]`); it is multiplied by his needs, his character, his calling and whether a seat is free. An
occupation has a length of its own, and the next is chosen when it ends or when something interrupts it.

**The rota** goes first: half of the inner posts, half of the outer by day and all of them at night, more in an alarm,
but no more than a quarter of the garrison by day, a third at night and half in an outpost. A post is kept until the
next man is five minutes near, for at most half an hour longer. Who has slept four hours may be woken for it.

**Near the player** an occupation is a job of the scripts, chosen by the state from the tables of the terrain
(`dead_air_x64_life_day.script`). Written jobs, shelters and sales are obligations and stay first. **A service never
closes**: a trader or a medic may sleep, and serves when he is spoken to. Whoever arrives on the level is found in the
middle of what he does; the player never sees somebody being put to his place.

## 11. Beasts

**The account.** For each region and family there is a number of packs it feeds:

`ceiling = quota · share(age) · option · hardness`

The quota is the sum of the birth lines, the share grows from what the family starts with along `[life_curve_beasts]`,
the option is the player's. Between two looks the number follows a logistic curve in closed form, with the `growth` of
the family for a day. When it is a whole pack above what lives, a pack is born in the nearest lair, two a day in a
region at most; of rare families one in three days in the whole Zone. A lair takes one pack more than it has room for:
some of them are always out.

**A cleared lair stays clear.** A pack that was killed is out of the number that grows. A destroyed lair costs the
family half a day of growth, and the last lair of a family in the world is hunted by nobody.

**A pack's day** is its hours, its hunger and its fear. At its hours it hunts where people pass and prey stands.
Hungry it goes twice as far, starving - at three times its hunger - three times, and only then into a base. It comes
for a lonely man rather than for four, for nobody unless it is 1.3 times stronger, and keeps away for two days from
where it lost one of its own. The age of the Zone widens its hours and its courage (`[life_curve_boldness]`).

**Held bases are gone round.** Within 150 metres of a base people hold no pack rests or hunts unless it starves, and
its ways lead past where the walls would see it. Outposts and camps have no such peace.

**An emission** drives packs over the ways of the graph; some of them do not go back. The wave goes for places where
people live, and a driven pack attacks whoever is there, whatever the odds: this is how bases are lost to beasts as
the Zone grows older, and what is lost to them stays theirs until somebody clears it. On the player's level the wave
(`intent::Wave`) leads past him, and nobody of it hunts until it is there.

## 12. The Zone

**The clock.** `State.h` holds a start, a time `T0`, an age `D0`, a speed and a ceiling, in milliseconds of the
calendar:

`age = D0 + speed · (now - T0)`

At every change of the speed the clock is set to the present first, so nothing ever jumps. Speeds of the option are 0,
0.25, 0.5, 1, 2 and 4; a script may set any. At speed 1 the age is the day of the calendar, exactly as the game
counted it; the calendar itself is never touched. Whatever reads the age - condition lists, lines of terrains, drops,
news - is given it by the functions of `[life_zone]` in `configs\dead_air_x64_life.ltx`.

**At speed 0 the Zone holds its age and lives on**: births, deaths, war and goods go on around the present state.

**A region** has a mark of up to 14 days beside the age of the world, half of it gone in ten days: deeds, lost and
held outposts move it. What makes it worse counts by the speed, nothing at speed 0 and whole from 1 on; what makes it
better always counts whole. It is never worse than the ceiling and never better than the first day.

| Curve | Falls or grows with the age |
|---|---|
| `people` | how many come: 1 until day 21, 0.65 at 63, 0.1 at 150 |
| `outposts` | the share of its first camps and outposts a faction holds: 1 to 0.05 |
| `beasts` | the share of its packs a region feeds, 0.27 to 0.75, by family from its own first share |
| `interval` | the pause between emissions: 1 to 0.6 |
| `anomalies`, `yield` | the strength of anomalies, 1 to 1.25; the artefacts a field bears, 1 to 1.15 |
| `wave`, `boldness` | packs an emission drives, 0 to 4; the courage of beasts, 1 to 2 |
| `supply` | what comes from outside: 1 to 0.35 |

`ceiling_days`, 150, is the end of every curve. A Zone that old has few people, lost outposts and empty shelves, and
stays playable.

**Hazards** (`[life_hazard_*]`) are one event over all levels, each a little later the farther from the centre. The
scripts keep the hour and the sky, and the life is told of both; the pause a script has drawn is shortened by the age
(`[life_curve_interval]`). With the warning fights are broken off and everybody goes for a shelter. When it comes,
somebody is harmed with the chance

`harm · exposure · suit · health`, exposure 0 in a shelter, 0.4 in a camp or with a shelter within reach, 1 in the
open;

suit is 1.3, 1, 0.75, 0.5 by step. Half of those are hurt; of the others some die and two at most are turned. Whoever
is an object is left to the scripts, which see who stands under a roof. Fields bear artefacts again afterwards.

## 13. Factions, arrivals, goods

**A council** meets once a day for each faction and gives two orders at most: treaties, relief of outposts, a raid, a
campaign.

**Tension** between two factions is made of facts: 0.04 for a killed one, 0.08 for a robbed one, 0.15 for a taken
place, measured by a faction of fifty people, less 0.03 a day. From 0.4 a raid is possible, from 0.45 a campaign, three
of them in the world at once, and none for who holds 0.4 of all places. The best eight stakes are looked at, weighed by
their value, influence over the neighbourhood, tension, distance and danger, by the terrains' own lines. In the evening
a raid whose people are no longer there is given to another place within reach, or to nobody.

**A campaign**: muster in the evening with 1.3 of what is expected there, march, assault at half past five, rest. Two
tries and fifteen days at most; a truce of ten days follows it.

**Relations** drift with what happens between people by 200 at most in ten days, within the bounds of the pair, never
over the border of hostility unless its row allows it (`may_cross`), and go back by 5 a day.

**Arrivals.** A faction wants its first number times the curve of people times the option, and no less than eight.
Below 0.95 of it parties of two to five come by their own passages, three people a day, more when few are left. They
look for a home among the places whose lines admit them and those their own faction holds, and a guide may fetch them.
Squads that scripts bring count in this number.

**Goods** are six counts for each base in days of its own use: meals, dressings, rounds, arms, kit, artefacts. They
come from outside by the curve of supply, by caravans, by what people sell, and are used by those who live there.
Below 0.4 of what is intended a base orders a caravan of another that has enough. The index of supply, from 0.5 to
1.2, is what the shelf of a trader is filled by and moves its prices from 15 percent more to 5 percent less. At 1 the
shelf is what the trade files say.

**A person** has a purse and counts of meals, dressings and rounds. Near the player they are things in his bag; what
he sells there is paid out of the trader's shelf and money. The food and the dressings in it are those the tables of
the base game (`death_items_by_communities.ltx`) gave him: the life counts them and makes none, so a body bears as much
of them as in the original game. Whoever needs nothing (`needs = no`: the zombified, the
Monolith) gets no things of the life: he has and leaves what the base game gives him.

## 14. The word

**The journal** holds 4096 entries (`entries_kept`), the lightest and oldest go first; those a tie, a task or a tale
holds stay. News goes with people: who was there knows it, who meets him hears of it, over the air it reaches the
frequency of his friends. Nobody tells what he cannot know.

**What the player hears** are entries and offers: news over the radio by who was there, a talk about what somebody
saw, does and lives for, needs that become tasks (`fact::Offered`, `intent::OfferMade`, `intent::OfferOver`), a price
on who has killed. When somebody else saw to it meanwhile, the giver says so. No task is announced that nobody has.
What a task is about is asked of its need. A life that was made anew (section 15) ends the tasks of the one before it.

**The air** is what people write over their PDAs, in stories out of files: [`STORIES.md`](STORIES.md). The game has the
situations of the original and tells one or two stories a day; the official module `dead_air_refined_stories` has
everything beyond them and a livelier pace, in the ordinary game alone.

## 15. The save

Three chunks, written by the save's own thread out of the published state, the facts that wait and the intents not
carried out: `LFZ1` the Zone, `LFW1` everybody in it, `LFJ1` the journal
([`SAVE_COMPATIBILITY.md`](SAVE_COMPATIBILITY.md)). Relations of the communities are the game's, saved by name in
`REL1`; at every start the life is told all of them and writes none back. What they have drifted by and the game has not
been given yet is the life's, and is saved with it.

- Everything is written by name, so a changed list of rows or modules moves nothing. Records of rows that are gone
  sleep, 512 at most, and wake when their data are back.
- What was on its way at the save is not lost: a body that was asked for and not made yet is asked for again, and
  whoever the life has let go while the game still had him is let go at the load.
- An object is known again by its id and the CRC of its section. Whose object is missing at a load is dropped without
  an entry, and whoever is new gets a record.
- A save without the chunks, or with damaged ones, gets a life derived from its objects, squads and terrains; a line
  in the log says why. An older build of the game that knows them not plays on by the scripts and keeps them byte for
  byte; back in this one they are held against who is there.
- Speed and ceiling belong to the game: they lie in the save, and the settings offer the speed of the game that runs.
  The numbers of people and mutants are of the settings and are told at every start.

## 16. The console

| Command | Says |
|---|---|
| `life_who [id, #serial or name]` | who somebody is: class, calling, needs, traits, ties, memories, dream, occupation |
| `life_why [the same, or a squad]` | where he goes, the urgency, the reasons, what the frame opens and closes |
| `life_place [terrain]` | owner, garrison, room, who is there and who comes, fear, claims |
| `life_faction [community]` | people, squads, places, its campaign, relations, tension, treaties |
| `life_decisions` | who holds each decision; what the life costs a frame |
| `life_map` | ways, places, companies with their goals and recent deaths over the map of the PDA, on and off |
| `life_check` | holds the state against its invariants (`Check.cpp`); a birth that still waits for its turn is no fault |
| `life_facts <file>`, `life_facts off` | records what the core is told, beside the log, and the whole world of that moment as `<file>.world` |
| `life_stories` | reads the stories again and names what is wrong |
| `life_days <n>` | lets up to 365 days pass; with `-dbg` alone |

Without an argument the first four are about whom the player looks at, where he is, or everybody.

## 17. How it is tested

Everything but the hands of the scripts is proved without the game ([`TESTING.md`](TESTING.md)):

| Suite | Proves |
|---|---|
| `life_core` | the same facts give the same world, however long the steps and however many the threads; invariants |
| `life_world` | the balance over 120 days at each speed and several seeds |
| `life_clock` | speed 1 is the calendar; changes of speed, ceiling, regions |
| `life_frame` | what is never offered, against the table `src/tests/golden/life/frame.txt` |
| `life_people`, `life_people_installed` | classes by evidence; the installed content |
| `life_rules` | the rows that ship, faults in a row, rows of modules |
| `mod_scripts` | the numbers of section 8 in the file, in the code and within their bounds; what modules wish |
| `life_shapes`, `life_shapes_installed`, `life_shapes_original` | the digests of the scripts and who decides |
| `life_facade`, `life_facade_installed`, `life_facade_original` | the Lua halves in the game's own script machine |
| `life_saves`, `life_saves_installed` | what is written is read; other data; damaged chunks |
| `life_stories` | the reader and the text of the stories |
| `life_bench` | the cost of a step, a choice and a published state at one, five and twenty worlds; run alone |

The fuzzers `src/tests/fuzz/base/life_record_fuzz.cpp`, `src/tests/fuzz/base/life_digest_fuzz.cpp` and
`src/tests/fuzz/game/stories.cpp` take what comes from files. `GrizzlyTests --as life_table <days> <seeds> [<file>]`
prints the numbers of a world by which its balance is judged: of a made one, or of the one `life_facts` recorded. The
curve of beasts is judged over a recorded one alone. The checks `layers` and `life_names` hold the sources of
`src/xrLife` to section 3.

**When something is changed**

- A number of the balance: the data, then `life_world` and `life_table`.
- A new outing, occupation or dream: a row; the core only for a new *kind*. The six goods are fixed.
- A new fact or intent: its struct in `Facts.h` or `Intents.h`, its place in `World.cpp` and `Record.cpp`, one
  `Carry`, and a step of the version of the record once this one was published.
- What a person never does: `Frame.cpp` and the golden table.

## Measured

The numbers of the finished simulation, and those of the game before it, are in [`TEST_RECORD.md`](TEST_RECORD.md).
