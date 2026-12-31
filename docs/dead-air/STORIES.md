# Stories: what people write over the air

People of the Zone write to each other over their PDAs. Whoever writes exists, is alive and awake, has a PDA, and knows
what he writes of: he did it, suffered it, saw it or was told of it. Whoever reads it is a person too: he may answer
the call, set out to buy, avoid a road, join, or lie in wait. The player reads the same lines, and whoever wrote can be
found and dealt with.

**One story is one file.** A file holds everything of it: who takes part, when it fits, what is said in every language,
what each line changes, and what others may do because of it. Nothing is compiled: the files are read when a game
begins.

## 1. Where the files lie

| Place | What it is |
|---|---|
| `gamedata\stories\<any folders>\<name>.storyasset` | the stories of the game; the story is called `<name>` |
| `<module>\<any folders>\<name>.storyasset` | the stories of a module; the story is called `<module>/<name>` |

The game itself has only the **situations** of the original: who died and of what, shots and beasts, a cry for help,
trade, work. Everything beyond that is the official module "Living Zone" (`addons\dead_air_refined_stories\`, a project
of Grizzly Editor): under `situations\` a file for each situation of the game with what others answer to it, and under `stories\`
the talks, the quarrels, the deals, the long stories and the news of the Zone that are its own. A file is opened,
corrected or deleted there like any other asset: as text, or as a graph with a card for every line, which is a second
view of the same text. The module is switched off in the Mods window, from the next start of the game: the situations of
the game stay with the words of the original.

The stories of a module are told in the games it is made for (`target`, `mode` of its `mod.ltx`, MODDING.md): the
official one has no `mode`, so it speaks in the ordinary game alone, and a game with a mode has the situations of the
original until a module made for that mode brings more.

A module may also

- **add** stories: a file of its own, under any name;
- **change** one that is there: `edit = "<name of the story>"` and the fields that differ. A field that is given replaces
  the whole field, the others stay;
- **remove** one: `edit = "<name>"`, `off = true`.

**A game that is going on.** A save knows a story by its name. When a module is switched off, the talks of its stories
end, and what the save remembers of them - the ones already told among it - sleeps until the module is back; a situation that a module had changed goes on
with the words it has now. So a module may be switched on and off in the middle of a game.

A file is data in Lua's own notation: `return` and one table of texts, numbers, `true`, `false` and tables, with
comments. Nothing in it is executed. The encoding is UTF-8. A file with an error is left out whole; the log names the
file, the place in it and the error, and the console command `life_stories` reads all of them again and repeats what is
wrong.

## 2. An example

```lua
return {
    story = 1,                          -- the version of the format
    on = "killed",                      -- told of something that happened
    when = { by = {"person"} },         -- and only of this
    loud = 50,                          -- how much it is worth the player's eye, 0..100
    rest = "10h",                       -- not again sooner

    cast = {
        witness = { part = {"saw"} },   -- whoever saw it writes
        victim = {},                    -- whom it was done to is known
        friend = { later = true, tie = { victim = 30 } },
    },

    parts = {                           -- pieces that change with who writes and with what it was done
        wounds = {
            rus = "Кровопотеря.", eng = "Blood loss.",
            rifle = { rus = "Пулевые ранения.", eng = "Gunshot wounds." },
            knife = { rus = "Ножевое ранение.", eng = "A knife wound." },
        },
    },

    lines = {
        {
            rus = "Погиб $victim, $place. $wounds",
            eng = "$victim is dead, $place. $wounds",
            tells = true,               -- the readers know of it from now on
            stirs = { { "avoid", chance = 30, most = 4 } },
        },
        {   -- a friend of the dead has read it, if there is one
            who = "friend", to = "witness", after = {"4m", "12m"},
            rus = "$doer.last... Запомню.",
            eng = "$doer.last... I will remember that.",
            does = { {"tie", "friend", "doer", -40} },
        },
    },
}
```

One such file serves every killing in the Zone: who, where, by whom and by what is put in from what really happened.

## 3. The fields of a story

| Field | Says |
|---|---|
| `story = 1` | the version; every file has it |
| `cast` | who takes part, section 4 |
| `when` | when the story fits, section 5 |
| `lines` | a list of lines, section 6 |
| `on = "<what happened>"` | it is told of something in the journal of the world: one of the entries of section 8 |
| `call = "<call>"` | somebody asks for something, section 7 |
| `offer = "<need>"` | a need of a base is told over the air: one or a list of `goods`, `nest`, `missing`, `killer`, `escort`, `captive` |
| `event = "<name>"` | a script says that it has just happened, section 9 |
| `parts` | pieces of the texts that change with who writes, section 6 |
| `good` | for `goods`: `meals`, `dressings`, `rounds`; without it whatever he lacks. For `sale` also `artefacts`, and these without it |
| `pay` | what he promises, in hundredths of his purse; without it nothing |
| `long = true` | a story that goes on for days: few run at once, and one ends before the next begins |
| `urgent = true` | does not wait for its turn, and is written by whoever cannot sleep; a `call` with it is a cry of despair, section 7 |
| `own_net = true` | in the net of the faction alone |
| `to_player = true` | to the player alone; whoever writes knows him |
| `weight` | how often, 1..1000 percent; 100 without it |
| `loud` | what it is worth to the player's eye, 0..100: the quiet ones are read in the PDA alone |
| `rest` | the same story not again sooner: `"12h"`, `"30d"`, `"never"` for once in a game. Without it a story `on` something, of an `event`, an `offer` or a call may come again after 12 hours; one that nothing caused, and every long one, is told once in a game |
| `reach` | from how far a call is answered: hours of walk |
| `face`, `thanks` | what whoever wrote says when the player comes to him, and when the player has helped |

A story has one beginning: `on`, `event` or `offer`. An `offer` is a call already and has no `call` beside it. Without
any of the four a story begins because people are what they are.

Spans of time are written `"30m"`, `"6h"`, `"2d"`, `"1d12h"`, in the time of the game.
A range is a number (at least so much) or `{ from, to }`.

## 4. The cast

`cast = { asker = { ... }, friend = { ... } }`: names are yours, conditions are in the table, `{}` asks nothing. **The
first one writes the first line.** They are found in this order, and one may be asked about those before him. Four at
most. `later = true` looks for him only when his line is due, and the line is left out when there is nobody: use it for
whoever only answers. Everybody else has to be there, or the story does not begin. Names that are there of themselves:

- `doer` and `victim` of a story `on` something: who did it and to whom it was done;
- `helper` of a call: who answered it;
- `wanted` of `offer = "killer"`: on whose head the money is;
- `other` of an `event`: whom the script named.

Named in the cast too (`victim = {}`), such a person has to be known, and may be asked something.

The first of the cast of an `offer` is who gives the work. The first line may be written by another one: `who =
"teller"`.

Conditions of a person:

| Condition | Asks |
|---|---|
| `rank = "veteran"` or `{"novice", "experienced"}` | `novice`, `experienced`, `veteran`, `master`: one, or from and to |
| `faction = {"stalker", "csky"}` | the communities by the names of the game |
| `calling = {"hunter"}` | what he lives by, section 8 |
| `dream = {"home"}` | what he wants of his life, section 8 |
| `place = {"camp"}` | the kind of place he is at: `base`, `camp`, `outpost`, `shelter`, `field`, `lair`, `source`, `neutral`, `underground` |
| `courage`, `greed`, `loyalty`, `company`, `diligence` | his character, -100..100: `greed = 30` is at least 30, `courage = {-100, -20}` a timid one |
| `purse`, `days`, `people` | his money, his days in the Zone, how many go with him, himself included |
| `needs = { rest = 60 }` | how much he lacks, percent: `rest`, `food`, `supplies`, `pay` |
| `has = { valuables = 200 }` | what he carries: `valuables` (tens of roubles), `dressings`, `meals`, `rounds` |
| `counts = { beasts = 20 }` | what he has done: `people`, `beasts`, `artefacts`, `outings`, `wounds`, `saved`, `places` |
| `home`, `travels`, `wounded`, `leads`, `dead`, `hunted` | he is at home; on his way; hurt; the first of his people; dead; somebody is after him |
| `war = true` | his faction is at war |
| `part = {"saw"}` | his part in what the story is `on`: `did`, `suffered`, `saw`, `heard` it from near by, was `told` of it by others |
| `after = { found = "2d" }` | he did such a thing, or it was done to him, within so long. Of `killed`, `lost` and `found_dead`: somebody he liked died so |
| `with = "asker"`, `fellow = "asker"` | is at one place with him; is of his faction |
| `tie = { asker = 20 }` | what he thinks of him, -100..100; `{-100, -20}` an enemy |
| `bond = { asker = "debtor" }` | what binds him: `friend`, `debtor`, `saviour`, `foe`, `leader` |
| `within = { asker = "6h" }` | so far away on foot; who is on his way counts as being where he goes |
| `more = { count = "beasts", than = "asker" }` | has more of it than the other |
| `player = true`, `player_near`, `knows_player = 20` | is the player; is on the player's level; what he thinks of the player, or what binds him to the player: `knows_player = "saviour"` |
| `no = { ... }` | none of these |

`true` may be `false`. Every condition of the table must hold.

## 5. When

`when = { ... }` of a story, of a line, or of what readers do:

| Condition | Asks |
|---|---|
| `hour = {20, 4}` | the hour, over midnight too |
| `after_emission = "6h"` or `{"1h", "12h"}` | how long ago the last emission was |
| `age = 60` or `{0, 30}` | the day of the Zone's decay |
| `chance = 30` | percent, drawn once |
| `amount = 5` | how much of it, for a story `on` something and for an `event` |
| `ago = "10m"` or `{"1h", "8h"}` | how long ago it happened, for a story `on` something |
| `by = {"beast"}` | what did it, for a story `on` something: `person`, `beast`, `hazard` (an emission, a storm), `field` (an anomaly), `wound`, `player`. Of a call `attacked` and of an `event`: `person`, `beast` |
| `foes = {1, 1}` | how many attack, for a call `attacked` |
| `why = {"pay"}` | why the helper came: `pay`, `friend`, `kindness`, `duty` |
| `asker = { ... }` | any condition of section 4 about somebody of the cast |

## 6. Lines

A line is a table. A **list** of lines in the place of one is a choice: the first whose `when` holds is said, so the
last of them usually has none.

| Field | Says |
|---|---|
| `rus`, `eng`, ... | the text by the folder of the language (two or three letters): one, or a list of up to 32 of which one is drawn. A language that is missing falls back to its base ([`LOCALIZATION.md`](LOCALIZATION.md)) |
| `who` | who says it; without it the first of the cast |
| `to` | whom he answers |
| `after = "10m"` or `{"5m", "2h"}` | how long after the line before; in a long story days and weeks |
| `wait = "3d"` | how long the line may wait until its `when` holds; then the story ends |
| `when` | section 5 |
| `does` | what it changes, below |
| `stirs` | what readers may do, below |
| `tells = true` | whoever reads it knows of what the story is `on`, as if told at a fire: he avoids the place, mourns, remembers |
| `ends = true` | the story ends here |
| `voices = { ... }` | other words of the line for whoever is such a one, below |
| `lines = { ... }` | what is said once this line has been; the lines after it are then left out. Not with `ends`, nor of a line beside `lines` (section 7) |

**A story that parts.** A choice whose lines have `lines` of their own is where a story goes different ways: each way
runs by itself to its own end, and may part again. All of them count together, a hundred steps and 255 lines at most.

```lua
lines = {
    { rus = "...", eng = "..." },
    {
        { who = "debtor", when = { debtor = { loyalty = 20 } }, rus = "...", eng = "...",   -- he pays
          does = { "pay", "debtor", "lender", 40 },
          lines = { { rus = "...", eng = "..." } } },                                     -- and is thanked
        { who = "debtor", rus = "...", eng = "...",                                       -- he does not
          lines = { { after = "2d", rus = "...", eng = "...", does = { "bond", "lender", "debtor", "foe" } } } },
    },
},
```

**Voices.** Where the cast does not fix who speaks, a bandit, a scientist and a novice would not say a thing alike. `voices`
is a list of up to 32 other wordings of the line; what the line changes is the same in all of them:

```lua
{
    rus = "Кто не спит? У меня тут чай.", eng = "Anybody awake? I have tea here.",
    voices = {
        { as = { faction = {"bandit"}, rank = "novice" }, rus = "...", eng = "..." },
        { as = { faction = {"army"} }, when = { hour = {22, 6} }, rus = { "...", "..." }, eng = { "...", "..." } },
        { as = { tie = { host = 25 } }, rus = "...", eng = "..." },
    },
},
```

`as` holds conditions of section 4 of whoever says the line, `when` is section 5 and may ask of the others too; at least one of
the two is there. The first voice whose conditions all hold speaks, so the narrow ones stand first; when none does, the
line's own words are said.

`does = { {"tie", "asker", "friend", -20}, ... }`:

| Deed | Changes |
|---|---|
| `{"tie", a, b, 15}` | what a thinks of b, by so much; b half as much of a |
| `{"bond", a, b, "foe"}` | what binds a to b |
| `{"pay", a, b, 500}` | money; as much as he has |
| `{"give", a, b, "meals", 3}` | what he carries |
| `{"visit", a, b}` | a sets out to b |
| `{"pursue", a, b}` | a and his people go after b |
| `{"join", a, b}`, `{"leave", a}` | a goes with b from now on; a goes his own way |
| `{"mark", "beasts"}` | notes how many everybody of the cast has by now: `more` then compares what was done **since** |
| `{"dream", a, "home"}` | a wants something else of his life |
| `{"remember", "helped", a, b}` | an entry of the journal: `evening`, `helped`, `answered`, `cheated`, `dealt`, `threat` |

`stirs = { {"hunt", chance = 25, most = 2, reach = "8h", when = { reader = { calling = "hunter" } }} }`. The two people
here are called `reader` and `writer`.

| Move | What the reader does |
|---|---|
| `trade` | goes to deal at the base the story is about, or at the writer's home |
| `search` | goes to the place to look for artefacts |
| `hunt` | goes to the place after beasts |
| `waylay` | goes to the place to lie in wait |
| `avoid` | keeps away from the place |
| `join` | goes with the writer from now on: they meet at the writer's home |
| `pursue` | goes after the one who did what the story is `on` |
| `guard` | those who live with the writer man the posts of his home that stand empty; only `chance` is asked |
| `home` | goes home |

**Whatever is written must matter.** A story in which no line does anything, stirs anybody or tells anything, and
nobody is called, is an error; only what is written to the player himself needs none of it. Whoever insults somebody
has one enemy more; a joke makes a friend.

**Words in a text.** What is put in, and in which form:

| Word | Is |
|---|---|
| `$witness` and any other name of the cast, `$player` | a name; `.first`, `.last`: a part of it |
| `$witness.faction` | "bandits" |
| `$place` | "at the Garbage, near the old depot": it is said as the game says places, with its preposition |
| `$beasts`, `$faction`, `$good` | what attacked, what it is about: "snorks", "bandits", "food" |
| `$thing` | the best thing of that kind the writer has with him, by its own name; an artefact where no kind is meant |
| `$money`, `$count`, `$hours` | a number |

`$beasts`, `$faction` and `.faction` of a person take a form, for the languages that decline; `$good` takes `.whom`
alone:

| Form | Russian | English |
|---|---|---|
| none | "снорки" | "snorks" |
| `.whom` | "снорков" | "snorks" |
| `.by` | "снорками" | "snorks" |
| `.whom_one` | "снорка" | "a snork" |
| `.by_one` | "снорком" | "a snork" |

So "Напоролись на $beasts.whom_one", "Ведём бой с $doer.faction.by". A sentence begins with a capital letter by itself.

**Parts.** `parts = { cry = { rus = {...}, eng = {...}, bandit = { rus = {...}, eng = {...} } } }`: `$cry` in a text is
one of its texts. A case is chosen by who writes, by the name of his faction, then by what the `doer` of a story `on`
something shoots with: `pistol`, `rifle`, `sniper`, `shotgun`, `launcher`, `grenade`, `knife`. What stands beside the
cases is for everybody else. A part may hold `$words`, no other parts.

A text is what a tired person types with one thumb. A name in Russian stays in the nominative: write so that no other
case is needed.

## 7. Calls

A call stays open until somebody comes, until its time is out, or until whoever wrote it is dead or has managed without.
Those who read it weigh it by their own character, pay, ties, faction, rank, gear, road and what they are at; one sets
out, walks the way there, and what was asked for is done when he arrives. Some do not pay.

| Call | Needs | Is met by |
|---|---|---|
| `wounded` | he is hurt and not at home | dressings; the player too gives them |
| `goods` | he has almost none of `good` | things of the kind |
| `sale` | he has more of `good` than he needs | whoever buys it |
| `nest` | a lair near him | the lair is cleared |
| `missing` | `on = "missing"` or an `offer` | those who are missed are found |
| `escort` | he is far from home | he is seen home |
| `comrades` | he is alone or there are two of them | somebody joins; the player may take him along |
| `attacked` | a fight is going on | whoever stands by him in it |
| `visit` | he sits at a camp or a base | somebody comes to sit with him |

**How often.** Two calls are cries of despair: `attacked`, and `wounded` with `urgent = true`. They go out the moment
somebody is in it, and nothing holds them back, their own `rest` neither: when he is hurt away from home and nobody of
his company can dress him, when the others are twice as strong. Whoever has called in vain does not call again for ten
hours. Stories `on` something, offers and other calls are told as things happen, one in about three hours of the game;
an `event` is told at once, but by nobody who has written within ten hours, unless it is `urgent`. What has happened is
worth a line for fourteen hours, and not before ten minutes have passed: whoever has seen it comes to himself first, and
whoever has seen nothing writes nothing. Stories that nothing caused begin once or twice a day all together, the steps of the long
ones included. The paces are `air_pause`, `air_story`, `air_stories`, `air_talks`, `air_person`, `air_least`
and `air_news` of `[life]` in `configs\dead_air_x64_life.ltx`.

**Who is read.** The player reads the common net and that of his own faction. What his enemies write in the common net reaches him
only when they call for help; `air_enemies = yes` of `[life]` lets him read all of it. The lines of a talk he is already
reading follow each other whatever they are worth; of the rest the louder is shown, and what has waited too long goes to the
log of the PDA.

A module with much to tell sets a pace of its own by a section `[life_module_<id>]`, `<id>` being its own: the keys of
`[life]` it gives there hold in the games the module is made for and in no other. The official module lets a story begin
every three hours: `patch\dead_air_refined_stories.ltxp`.

Lines a call may have beside `lines`, each a line or a choice of lines:

| Field | Is said | By |
|---|---|---|
| `coming` | when somebody sets out | the helper |
| `met` | when it is done | the first of the cast |
| `cheated` | when he was not paid | the helper |
| `nobody` | when nobody came | the first |
| `late` | when whoever had promised does not come | the first |
| `stranger` | when it was the player who helped | the first |
| `dead` | when somebody of the cast is dead; any story may have it | whoever of the others has heard of the death: the second of the cast, or whom `who` names |
| `silence` | when somebody of the cast is no more and nobody knows what became of him; any story may have it | the second of the cast, or whom `who` names |

**When somebody dies.** The people of a story are the same who live, walk and are killed in the world, so any story may
lose one of them between two lines. No line is said by the dead or to them from then on. Whoever has heard of the death
says `dead`. Whoever has not waits - three days, one in a short story - and asks around: when anybody alive remembers how
it ended, word of it reaches him, and he says `dead` after all; when nobody does, he writes `silence` and never learns
more. Where neither fits, the story breaks off without a word, and so it does when nobody is left. Give a long story
both, with a choice for each of the cast:

```lua
dead = {
    { who = "lender", rus = "...", eng = "..." },   -- the debtor has died
    { who = "debtor", rus = "...", eng = "..." },   -- the lender has
},
```

A death may also be a turn of the story and not its end: `when = { debtor = { dead = true } }` of somebody the lines do
not need any more, such as whom an entry is about.

## 8. Names

**What happened** (`on`, `after`). `doer` did it, `victim` is whom it was done to.

| Entry | `doer`, `victim` |
|---|---|
| `killed` | the killer, if anybody saw him or it was a person; who died |
| `lost` | nobody; who died of an anomaly, a field or his wounds |
| `wounded` | who hurt him; who was hurt |
| `saved` | who saved; whom |
| `fought` | the leader of those who held the ground; the leader of the others. Beasts have no name |
| `fled` | the leader of those whom beasts drove off; nobody. `$beasts` |
| `robbed` | the robber; the robbed |
| `paid_toll` | who paid; who took it |
| `came_in`, `left`, `rose`, `dream_reached` | who came into the Zone, left it alive, rose in rank, got what he wanted |
| `joined`, `turned` | who joined a faction or a company, and whom he followed; who lost his mind to the Zone (the victim) |
| `place_taken`, `place_lost`, `place_given`, `place_settled` | the leader of those who hold it now, lost it, left it, settled there |
| `nest_cleared`, `nest_settled`, `hunted` | who cleared a lair; nobody; who hunted. `$beasts` |
| `found` | who found artefacts; `$count` |
| `delivered`, `caravan_lost`, `ordered` | the leader of a caravan or a raid; `$good` |
| `campaign_began`, `campaign_over`, `truce_made` | the heads of the two factions |
| `emission`, `storm` | nobody; everybody has seen it. `amount`: how many it took |
| `missing`, `found_dead` | nobody; who did not come home, who was found |
| `succeeded` | who holds the role now; who held it |
| `evening` | the guest; the host at whose fire it was |
| `helped`, `answered` | who helped; whom |
| `unanswered` | nobody; who had called |
| `cheated` | who did not pay; who was not paid |
| `dealt` | who bought or sold; the other |
| `studied` | who measured a field; `$hours` to the next emission |
| `threat` | who looks for him; whom he looks for |

**Callings** (what somebody lives by, `[life_calling_<name>]` of `configs\dead_air_x64_life.ltx`): `hunter`, `seeker`
(of artefacts), `guard`, `courier`, `guide`, `novice`, `craft`, `scientist`, `trader`, `mechanic`, `medic`, `barman`,
`leader`.

**Dreams** (`[life_dream_<name>]`): `home` (savings to go home with), `family` (money to send home), `kit` (a better
rifle or suit), `faction` (a place in one), `person` (somebody he looks for), `debt` (to pay it), `centre` (to see the
heart of the Zone), `region` (to see all of it).

**Factions**: the communities of the game by their names: `stalker`, `csky`, `bandit`, `dolg`, `freedom`, `killer`,
`army`, `ecolog`, `monolith`. Monolith writes to its own and only when it calls for help; the zombified have no word
for anybody.

The names a text puts in for `$beasts`, `$faction` and `$good` are the rows `st_dead_air_x64_life_word_family_*`,
`_faction_*` and `_good_*` of the string tables; their forms are `_family_of_*`, `_family_by_*`, `_family_of_one_*` and
`_family_by_one_*`, and the same of factions.

## 9. Events of the scripts

A script says that something has just happened to somebody, and the stories of this `event` may be told of it:

```lua
dead_air_x64_life_air.happened("found_medicine", npc, nil, item:section())
```

`happened(event, who, whom, thing, amount)`: the name of the event; who writes of it, or nil for anybody who fits the
cast; the `other` of the story; a section, of which `$good` and `$thing` speak; a number for `amount`. `who` and `whom`
are objects of the game or of the server. Names of a module's own events begin with the name of the module.

The game itself says:

| Event | Who writes | `other` | `amount` |
|---|---|---|---|
| `found_medicine`, `found_food` | who picked it up | | |
| `bought` | who bought | the seller | what the seller has of it, percent of his usual stock |
| `finishes`, `hostage` | the leader of a squad that found one of the others alive | the wounded one | |
| `air_support` | who calls a helicopter | whom he fights | |
| `work` | anybody | who has work for the player again | |
| `bounty` | anybody | whom the player is paid to find | |
