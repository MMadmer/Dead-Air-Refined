# NQ — the node quest graph runtime

Dead Air: Refined interprets quest graphs at runtime. A module ships a
declarative description of a quest; the game reads it, validates it and runs it.
Nothing is compiled, generated or copied into `gamedata` — the authoring tool that
authors these files never emits Lua, XML or LTX for them, and a runtime fix in a
game update fixes every module at once.

This document is the game-side contract: what a module ships, what the format
means, how the runtime executes it, and what freezes when the authoring tool reaches its
first public release.

Related specs: `MODDING.md` (module layout), `XMS_ARCHITECTURE.md` (the module
system NQ rides on), `SAVE_COMPATIBILITY.md` (the save chunk NQ writes into).

---

## 1. What NQ is and what a module ships

One quest is one file:

```
<game root>/modules/<mod.id>/
  quests/wolf_debt.nqasset      ; anywhere inside the module, any folder depth
```

The runtime scans **the whole module root recursively** for `*.nqasset` (quests)
and `*.behasset` (behaviour graphs, section 15) - `xms.list_files(id, "", mask,
true)` once per extension - so the folder layout is the author's business. The
EXTENSION is what says which of the two a document is; nothing inside the file
does, so a rename cannot put a quest among the behaviour graphs. There is no registry, no manifest key, no index file: the
folder is the only source of truth.

A quest gets a **uid** of `<module id>.<quest id>`. Everything a quest creates in
the engine is namespaced under it, so two modules can ship a quest called
`wolf_debt` without ever colliding:

| Thing | Id in the engine |
|---|---|
| dialog | `nq.<module>.<quest>.<topic node>` |
| PDA task | `nq.<module>.<quest>.<task>` |
| story id of a quest-created object | `nq.<module>.<quest>.<ref>` |

A module may also extend the kind catalog (§4) with
`gamedata/configs/nq/kinds/<mod>.ltx` plus implementations registered from its
`scripts/register.script`. That is the only way to add new node kinds; the
`.nqasset` format itself never changes shape.

Quests are gated exactly like everything else a module ships: the scan only
looks at modules that are enabled and pass `xms.module_applies(id)`, so a quest
written for one game mode never runs in another.

---

## 2. The `.nqasset` format

### 2.1 Rules

- UTF-8 without BOM, `\n` line endings, extension `.nqasset`.
- The content is **one `return { … }`** and nothing else. The file is loaded with
  `loadstring` + `setfenv(chunk, {})` — an empty environment with no libraries
  and no globals. Anything that is code (a function call, an operator on a
  global, `require`, `local`, a second return value) fails at load; the quest is
  rejected with `E003` and its neighbours are untouched.
- Custom Lua is allowed in exactly one place: the string parameter `code` of the
  `lua` kind, used as an extra action or as a condition (§9).
- Table keys are written as identifiers (`id = …`). Keys that are Lua reserved
  words must use bracket form: `["else"] = …` (the `else` pin of `flow.branch`)
  and `["not"] = true` (condition inversion). `["repeat"] = …` is only needed
  when a table constructor spells the `trigger.when` parameter out as a key —
  inside `params = { … }` it is written `["repeat"] = true`.
- `pos` on a node is **optional**. The runtime ignores it entirely; it exists so
  the authoring tool can remember canvas coordinates. A hand-written or AI-written quest
  never needs it.
- `comment` on a node is likewise editor-only and ignored by the game.
- the authoring tool rewrites the file canonically on save and prepends a generated
  comment block with the quest outline. The runtime skips comments like any Lua
  chunk does — the header carries no meaning.

### 2.2 Schema

```lua
return {
  nq         = 1,                     -- format version (required, must be 1)
  id         = "wolf_debt",           -- [a-z0-9_], unique inside the module
  title      = "Долг вежливости",     -- text
  activation = "auto",                -- "auto" (default) | "manual"
  vars       = { <name> = <bool|number|string default>, … },
  tasks      = { <task id> = { title = <text>, descr = <text>,
                               type = "additional"|"storyline",
                               target = <target_ref|place>, icon = <string> }, … },
  nodes      = { <node>, <node>, … },
  canvas     = { … },                 -- an authoring tool's own (flow, wires, frames, routes,
                                      -- bookmarks): never read
}

<node> = {
  id       = "meet_wolf",             -- [a-z0-9_], unique inside the quest
  kind     = "dialog.topic",          -- a catalog kind usable as main or trigger
  once     = true,                    -- optional; the catalog gives the default
  params   = { … },                   -- the kind's parameters
  cond     = { <cond>, … },           -- optional AND-list
  on_enter = { <action>, … },         -- optional, run in order before the main action
  on_exit  = { <action>, … },         -- optional, run in order after it
  out      = { <pin> = "<node id>" | { "<id>", "<id>" }, … },
  disabled = true,                    -- optional: the node is passed through (3.7)
  pos      = { 0, 160 },              -- editor only
  collapsed = true,                   -- editor only
  comment  = "…",                     -- editor only
}

<action> = { kind = "item.give", params = { section = "wpn_pm", count = 1 } }
<action> = { kind = "lua",       params = { code = [[ nq.news("Привет") ]] } }
<cond>   = { kind = "var", params = { name = "agreed", op = "eq", value = true } }
<cond>   = { kind = "has_money", params = { amount = 500 }, ["not"] = true }
```

Everything the catalog describes has the same shape: `{ kind, params }`.
Conditions additionally accept `["not"] = true`, which inverts the result after
evaluation (including the "was it this event?" test).

Unknown keys anywhere are ignored; unknown *kinds* are errors.

### 2.3 Value types

The catalog declares a type per parameter. These are the types the loader knows
(`canon_param`); anything else is treated as a plain string.

| Type | Written as | Notes |
|---|---|---|
| `text` | `"строка"` or `{ rus = "…", eng = "…" }` | UTF-8; placeholders `{var:name}`, `{actor}` |
| `string` | `"…"` | also `item_section`, `squad_section`, `level`, `smart`, `story_id`, `profile`, `community`, `info`, `var_name`, `task_id`, `quest_id`, `ref_name`, `signal_name`, `spot_type`, `node_id` |
| `int` | `5` | integer; `min`/`max` from the catalog are enforced |
| `float` | `2.5` | `min`/`max` enforced |
| `bool` | `true` / `false` | must be a real boolean |
| `enum` | `"actor"` | must be one of the catalog's `enum=a\|b\|c` |
| `relation` | `"enemy"` \| `"neutral"` \| `"friend"` | |
| `value` | bool, number or string | for `var.set` / `var` |
| `count_or_all` | integer ≥ 1 or `"all"` | `item.take` |
| `duration` | `{ seconds = N }` real time, `{ game_minutes = N }`, `{ game_hours = N }`, `{ game_seconds = N }` game time, or a plain number (real seconds) | |
| `npc_ref` | `{ story = "esc_2_12_stalker_wolf" }` \| `{ ref = "guard" }` \| `{ profile = "…" }` \| `{ community = "stalker", level = "l01_escape" }` | §7 |
| `target_ref` | any `npc_ref`, or `{ ref = "boars" }` (squad/object), or `{ smart = "…" }`, or a place: `{ restrictor = "…" }`, `{ level = "…", pos = { x, y, z } }` | a restrictor is taken by name (`map.spot` and the task markers point at it); a point is anchored with a `space_restrictor` of the task (`task.set_target`, `task.set_objective_target`) |
| `kill_target` | `{ story = … }` \| `{ ref = … }` \| `{ character = … }` \| `{ spawn = <spawn_spec> }` | only `objective.kill`; a character is resolved when the node starts - the living one, or the body when only that is left |
| `object_ref` | `{ story = … }` \| `{ ref = … }` \| `{ character = … }` \| `{ name = … }` | one concrete object the runtime can pin down to a single id; `profile`/`community`/`smart` name a group and are not accepted. `name` is an object of the level, or of the module's own scene, by the name it was placed under (the module's own is found first: the spawn composes it as `<module>.<name>`) |
| `place` | `{ level = "l01_escape", pos = {x,y,z}, radius = 5 }` \| `{ restrictor = "zone_name" }` \| `{ smart = "…" }` \| `{ ref = "anchor" }` \| `{ actor = true, distance = 2 }` | `radius` defaults to 5; `ref` is where an object this quest created stands; `actor` is that many metres in front of the player, resolved when the action runs and snapped to the navmesh — a spawn point, not a destination |
| `item_list` | `{ { section = "bread", count = 2 }, { item = { ref = "prize" } }, … }` | rows of two kinds: any items of a section (with a count), or one concrete object; a section may appear once |
| `npc_list` | `{ { character = "valera", ref = "valera" }, { section = "sim_default_stalker_1", unique = true } }` | the rows of `spawn.npc`, one NPC each: exactly one of `character` \| `section`, plus optional `ref`, `unique`, `dead`, `yaw`. A key outside that set fails the load - a typo must not become a silent no-op. `character` is the id of a character the module's editor project declares; the section is `<module>_<id>`, the module taken from the graph's definition (a module id may carry dots of its own). `"<other module>.<id>"` reaches a character another module ships |
| `loot_spawn` | exactly one of: `{ place = <place> }` · `{ into = <object_ref> }` · `{ stash = { pick = random\|nearest\|farthest, state = any\|full\|empty, within = R, beyond = R, scatter = bool } }` · `{ npc = <npc_ref> }` · `{ corpse = { pick, within, beyond } }` · `{ new_corpse = { section, place } }` | where `objective.fetch` (its `spawn`) and `item.spawn` (its `where`) put the loot they create. `within`/`beyond` bound the random pick by distance from the actor (both at once make a ring); nothing inside the bound falls back to the **nearest** match anywhere for `within` and to the **farthest** for `beyond`. `state`: `full` = has something inside, `empty` = holds nothing. `scatter` gives every instance its own random stash. `new_corpse` spawns the body alive and puts it down the moment it comes online, far outside the player's sight, with the loot already inside. |
| `spawn_spec` | `{ section = "simulation_boar", smart = "…", place = <place>, restrictor = "…", spread = 1, ref = "boars", hold = true }` | `section` is required, plus a `smart` **or** a `place`. An empty `smart` counts as unset. `place` puts them where the author chose (a restrictor scatters them over its navmesh, `spread` shrinks that area toward the centre), `restrictor` is the zone they may not leave |
| `radio_playlist` | `"my_mod.road_songs"` \| `"road_songs"` \| `"game"` \| `"off"` | a playlist of a module (`RADIO.md`); its id alone is a playlist of the graph's own module; `game` is the game's music, `off` silence |
| `cases_cond` | `{ { name = "yes", cond = { … } }, … }` | case names become pins |
| `cases_weight` | `{ { name = "a", weight = 3 }, … }` | weight defaults to 1, must be > 0 |
| `cond_list` | `{ <cond>, … }` | the `of` parameter of `any` |
| `lua` | `[[ … ]]` | compiled once at load |

A missing parameter takes the catalog default; a missing parameter marked
`required` is `E006`. A wrong type is `E006` and the parameter is dropped.

### 2.4 A complete quest

```lua
return {
  nq = 2,
  id = "wolf_debt",
  title = "Долг вежливости",
  activation = "auto",
  vars = { agreed = false },
  tasks = {
    kill_boars = { title = "Отстрел кабанов",
                   descr = "Волк просил перебить кабанов у деревни новичков.",
                   type = "additional", target = { ref = "boars" } },
  },
  nodes = {
    { id = "start", kind = "trigger.start", out = { next = "meet" } },
    { id = "meet", kind = "dialog.topic", once = true,
      params = { npc = { story = "esc_2_12_stalker_wolf" },
                 text = "Слышал, у тебя проблемы с кабанами." },
      out = { next = "wolf_1" } },
    { id = "wolf_1", kind = "dialog.npc_phrase",
      params = { text = "Лезут из леса. Перебьёшь — не обижу." },
      out = { next = { "accept", "decline" } } },
    { id = "accept", kind = "dialog.actor_phrase", params = { text = "Помогу." },
      on_exit = { { kind = "var.set", params = { name = "agreed", value = true } },
                  { kind = "task.give", params = { task = "kill_boars" } } },
      out = { next = "kill" } },
    { id = "decline", kind = "dialog.actor_phrase", params = { text = "Не моё дело." } },
    { id = "kill", kind = "objective.kill",
      params = { target = { spawn = { section = "simulation_boar",
                                      smart = "esc_smart_terrain_3_16",
                                      ref = "boars", hold = true } } },
      out = { done = "finish" } },
    { id = "finish", kind = "flow.end", params = { status = "completed" } },
  },
}
```

---

## 3. The execution model

### 3.1 Quest lifecycle

`inactive → active → completed | failed`.

- `activation = "auto"` — activated on the first safe moment of every game and
  every load (`actor_on_first_update`), if the module applies and the persisted
  state holds no record for the quest. This means a quest reaches an **existing
  save** as soon as the module is installed: it simply starts on the next load,
  the same way additive spawn ops do.
- `activation = "manual"` — activated by another quest's `quest.activate` action
  or by the console `nq activate <uid>`.
- Activating creates the state record, copies `vars` from their defaults and
  arms every trigger. `trigger.start` fires immediately.
- The quest ends when a `flow.end` node is entered (status taken from its
  `status` parameter), or **implicitly** when no token is left anywhere and no
  trigger is still armed — that case is recorded as `completed` with a log line.
  A quest whose `trigger.when` has `["repeat"] = true` therefore stays active
  forever until an explicit `flow.end`; that is how a background quest is built.
  A trigger that still owes a falling edge (`trigger.when`'s `off`, §5.1) counts
  as armed for this check: the quest has work left, and it ends on the check
  right after that edge goes out. An explicit `flow.end` disarms everything as
  usual — a pending `off` is dropped, not delivered.
- `flow.end` with `restart = true` finishes the quest, then activates it again:
  tokens, `done`, `fired`, `joins`, `timers` and `trig` state are dropped and
  `vars` go back to their defaults, while `refs` and PDA task states survive.
- `activate` refuses a quest whose record is already `active`, `completed` or
  `failed` (it logs a warning). The console's `nq activate` drops the record
  first, which is why it works on a finished quest.
- `quest_status` of a quest that has no record — never activated, module removed,
  module not applicable — reads `inactive`.

### 3.2 Node lifecycle and tokens

A **token** means "the quest currently stands on this node". A node holds at
most one token.

```
enter(node):
  flow.join only: count this arrival; return until every incoming edge arrived
  token already present            -> ignore
  node.once and node already done  -> ignore
  tokens[node] = { t0 = <game seconds>, r = 0, w = {}, k = <kind> }
  run on_enter actions, in order, each inside pcall
  res = kind.begin(ctx)
    res == "wait"                  -> the token stays; the node is wired for polls/events
    res == { pin = "…" }           -> complete(node, pin)
    res == { finish = { … } }      -> complete(node, nil) then finish the quest
    anything else                  -> complete(node, nil)

complete(node, pin):
  kind.finish(ctx, pin, external)  (waiting kinds only)
  run on_exit actions, in order
  drop the token; if node.once then mark the node done
  for every target of node.out[pin], in file order: enqueue enter(target)
```

- A waiting kind is driven by `poll(ctx)` (every 250 ms) and/or
  `on_event(ctx, evt)`; returning a pin name completes the node. `begin` always
  makes the first check itself, so a node whose condition is already satisfied
  (target already dead, item already carried, actor already at the place)
  completes the moment it is entered.
- A pin with no targets simply ends that branch. A pin with several targets
  activates **all** of them — that is the fork.
- `flow.join` counts arrivals against the number of incoming edges declared in
  the graph and passes the token on only when all of them have arrived, then
  resets its counter. Arrivals are keyed by `<source node>/<pin>`.
- Loops (an edge pointing backwards) are legal. `once` is what stops a node from
  being re-entered.
- `cancel(ctx)` is called instead of `finish` when a token is removed without
  completing (quest finished, reset, `nq jump`) so the kind can clean up map
  spots, anchors and subscriptions.

### 3.3 Ordering, the tick and the deferred queue

- Everything runs on one thread. The tick is `actor_on_update`; events come from
  the game's script callbacks (`actor_on_item_take/drop/use`,
  `actor_on_info_callback`, `npc_on_death_callback`, `monster_on_death_callback`,
  `squad_on_npc_death`, `squad_on_unregister`, `squad_on_register`,
  `actor_on_leave_dialog`, `actor_on_trade`, `on_level_changing`).
- **Every transition goes through a deferred queue.** `enter` is never called
  synchronously — not from a completion, not from a dialog callback, not from an
  event. The queue is drained once per frame; transitions produced during a drain
  are appended to the tail, so the drain never re-enters itself.
  `on_enter`/`on_exit` actions of a node, by contrast, run synchronously and in
  order.
  This is not decoration: changing quest state inside `CPhraseDialog::SayPhrase`
  can filter away every continuation of the phrase the engine is about to offer,
  and the talk ends there (`No available phrase to say` in the log). The queue
  moves that work to the next frame.
- Polls run at most every 250 ms (`poll_every` of `configs\engine\quests.ltx`),
  over the list of waiting tokens and armed triggers that asked for polling.
- Iteration order is deterministic everywhere: quests by uid, nodes by their
  order in the file, event subscribers by (uid, node index).
- The queue is capped at 20000 pending operations; overflow drops the operation
  with an error line rather than growing without bound.

### 3.4 `once`

`once` is per node and its default comes from the catalog (`dialog.topic` and
`trigger.start` default to `true`, everything else to `false`). A node marked
`once` that has already completed is never entered again, and a `once` phrase is
filtered out of a dialog after it has been said.

### 3.5 Error containment

Every boundary is wrapped in `pcall`: asset load, `begin`/`poll`/`on_event`/
`finish`/`cancel`/`save`/`load`, every action, every condition, every dialog
callback.

- An action that throws is logged as
  `! [nq] <uid>/<node>: <slot>#<i> <kind>: <error>` and skipped. The remaining
  actions and the transition still happen.
- `begin` that throws leaves the token in place, records the error in the state
  (`nq state` shows it) and is retried no more often than every 5 seconds.
  A `poll` that throws is retried the same way, and the error is only logged once
  per 5 s window.
- A condition that throws reads as `false`.
- An invalid asset is not loaded at all: the errors are printed, the quest shows
  up as `INVALID` in `nq list`, and every other quest is unaffected.
- A kind that the catalog declares but nobody implemented does **not** invalidate
  the quest. The quest loads, the missing kinds are listed once at scan time, and
  a node of that kind errors when it is entered.
- A game crash caused by the *content* of a `.nqasset` is a runtime bug, not an
  author error.

### 3.6 Zero cost without quests

`on_game_start` registers exactly one callback: `actor_on_first_update` - and the
actual init runs one actor update **after** it. The legacy-save mode heal
(`dead_air_x64_mode_restore.script`) rides the same first-update callback in
whatever order the scripts happened to register, and quests judge every module
against the active mode set: initializing before the heal briefly handed an
ordinary-game module's tasks to a Revolution II playthrough. One tick later the
set is final on every load path; the heal also calls `xms_nq.reload()` after
publishing the healed set, which covers the other order (not initialized yet =
just initializes) and rescans if quests somehow got there first. If the scan
finds no quest in any applicable module, none of the other callbacks are
registered at all and the log says so. No quests means no polls, no event
dispatch and no save blob.

With **no module at all** the engine builds no `xms` table, so the runtime cannot
even read its own blob. It then does nothing and stays completely silent: a game
without modules must not gain a single `[nq]` line. A warning is printed only when
`xms` exists but has no `list_files`/`read_file`, because that means the scripts
and the engine disagree about the API.

---

### 3.7 Disabled nodes

`disabled = true` keeps a node in the graph and takes it out of play. It is read
by the loader (`xms_nq_load`: anything but a boolean is `E006`) and acted on by
the core (`xms_nq`):

- Entering a disabled node runs no action - neither `on_enter` nor `on_exit` -
  and no wait or main action, and holds no token. It leaves at once by its
  **way on**: the kind's first output pin in catalog order that is not a failure
  (`timeout`, `fail`, `failed`, `aborted`, `abort`, `error`); a kind's cases
  stand where its `pins` line names them, so a disabled `flow.branch` takes its
  first case with its conditions unread. A disabled `wait.when` leaves by `done`.
- A node with no way on (a `flow.end`, a node whose way on is not wired) ends its
  branch there: the quest goes on wherever else it has tokens, and completes as
  usual when nothing is left.
- A disabled trigger never fires: it is not armed, not polled, and does not keep
  its quest active.
- A node passed through is not done (`node_done` stays false, `once` is not
  spent). Saves are unaffected: a node id is still a node id, and enabling the
  node again later needs no migration.

## 4. The catalog and how a module extends it

### 4.1 Format

The catalog is `configs\nq\catalog.ltx` plus every `configs\nq\kinds\*.ltx`
(read in sorted order). LTX was chosen because both sides read it natively — the
game through `ini_file`, the authoring tool through `CInifile` — and because a module can
drop a file into the mounted VFS to extend it.

One kind is one section named `nq.<kind>`:

```ini
[nq.catalog]                       ; only in the core catalog.ltx
version = 2                        ; catalog version
api     = 1                        ; version of the kind implementation contract

[nq.item.give]                     ; section = "nq." .. kind
group   = items                    ; group in the authoring tool dropdown
title   = Kill the boars           ; what the author sees
desc    = What the main node does
use     = extra                    ; comma list of: trigger, main, extra, cond
params  = section, count           ; ordered parameter names
section = item_section, required   ; <type>[, required][, default=v][, min=v][, max=v][, enum=a|b|c]
count   = int, default=1, min=1
pins    =                          ; main/trigger: pin list; "cases" = pins come from params.cases
wait    = false                    ; main: is this a waiting kind?
once    = false                    ; main/trigger: default of node.once
event   = false                    ; cond: true for edge-triggered event.* conditions
impl    = core                     ; core | <module id> — who registers the implementation
since   = 1                        ; catalog version the kind appeared in
alias   = old.kind                 ; optional, comma list of retired names still accepted
summary = section, count           ; optional: the parameters that tell it apart at a glance
pin.<name> = …                     ; optional, one per pin of a main or trigger kind: its meaning
```

`summary` and `pin.<name>` are for an authoring tool (what it prints on a node,
a pin's hover text); the runtime does not read them.

The file is **cp1251**, like every other game config. `title` and `desc` are the
only human-language fields; everything else is ASCII.

A kind whose section is defined twice wins from the file read later, and the
duplicate is logged.

### 4.2 Extending it from a module

```
<module>/gamedata/configs/nq/kinds/mymod.ltx     ; new [nq.*] sections
<module>/scripts/register.script                 ; the implementations
```

```lua
-- register.script of the module
local reg = xms.registry.get("nq.kinds")
reg:add("mymod.brew_tea", {
    begin = function(ctx) … end,
    poll  = function(ctx) … end,
})
```

Module registrars run at bootstrap, before the NQ runtime initialises, so an
entry a module installed is **kept**: extensions win over the core, and the core
logs a warning instead of overwriting. The core registers its own kinds through
the same registry from `xms_nq_kinds`, `xms_nq_dialog`, `xms_nq_task` and
`xms_nq_world`.

### 4.3 The kind implementation contract

An implementation is a plain table. Every field is optional except the one the
kind's position requires (`begin` for main, `arm`/`poll`/`on_event` for a
trigger, `run` for extra, `test` for cond).

| Field | Position | Signature and meaning |
|---|---|---|
| `begin(ctx)` | main | Entry point. Return `{ pin = "next" }` to complete at once, `"wait"` to keep the token, or `{ finish = { status = "completed"\|"failed", restart = <bool> } }` to end the quest. Anything else completes the node with no pin (the branch stops). |
| `poll(ctx)` | main, trigger | Called at most every 250 ms while the token waits / the trigger is armed. Return a pin name to complete (or, for a trigger, to fire); `nil` to keep waiting. `ctx.dt` is the seconds since the previous poll. A trigger may return a second value, `pin, true`: the pin is routed **without** firing the trigger (no `fired`, no `once`) — that is how `trigger.when` delivers `off`. |
| `on_event(ctx, evt)` | main, trigger | Called for every event the node is subscribed to. Same return contract as `poll`. |
| `finish(ctx, pin, external)` | main | Called on **every** completion, before `on_exit` runs. `external` is true when the completion was queued from outside the kind — a console `nq fire`, or a `once` `dialog.topic` passed by its leaf phrase. Only called if `begin` returned `"wait"`. |
| `cancel(ctx)` | main | Called when the token is removed without completing (quest finished/reset, `nq jump`). Only called if `begin` returned `"wait"`. |
| `save(ctx)` | main | Return a plain-data table to persist alongside the token. Called for every waiting token when a save is taken (11.2), and at no other time. |
| `load(ctx, w)` | main | Called after a load for every waiting token, with the table `save` returned. Re-create anything the engine does not persist (map spots, subscriptions). |
| `events` | main, trigger | Array of event names to subscribe to unconditionally, e.g. `{ "npc_killed", "squad_dead" }`. |
| `subscribe(ctx)` | main, trigger | Return an array of extra event names, computed from the node's parameters. |
| `wants_poll(ctx)` | main, trigger | Return `false` to stay out of the poll list (pure event-driven node). When absent, the node polls exactly when `poll` exists. |
| `arm(ctx, existed)` | trigger | Called whenever the trigger is (re)armed. `existed` is true when the trigger already had persisted state. Return a pin name to fire immediately, `nil` to wait. |
| `run(ctx, params)` | extra | Instant operation. Throw to report failure. |
| `test(ctx, params[, evt])` | cond | Return a boolean. Event conditions receive the matching `evt` and are only called when `evt.name` matches. |

`ctx` carries:

| Field | Meaning |
|---|---|
| `ctx.quest`, `ctx.uid` | quest uid |
| `ctx.def`, `ctx.quest_def` | the canonical quest definition |
| `ctx.qs` | the persisted quest record |
| `ctx.node` | the node table; `ctx.node_id` its id |
| `ctx.params` | canonical parameters of the node |
| `ctx.tok` | the token; `ctx.w` its persisted sub-state (write plain data only) |
| `ctx.trig` | a trigger's persisted sub-state (triggers only) |
| `ctx.vars` | proxy over the quest variables (assignment writes through) |
| `ctx.refs` | the quest's ref table |
| `ctx.npc` | the dialog partner, or `nil` |
| `ctx.actor` | `db.actor` |
| `ctx.now` | `{ g = <game seconds>, r = <real ms> }` |
| `ctx.dt` | seconds since the previous poll (poll only) |
| `ctx.log(fmt, …)` | logs `* [nq] <uid>/<node>: …` |
| `ctx.emit(evt)` | queues an event for every subscriber |

Anything a kind puts into `ctx.w` or `ctx.trig` must be plain data
(booleans, numbers, strings, nested tables of those): it is serialized into the
save blob. One key of `ctx.trig` belongs to the core: `ctx.trig.owe` holds the
name of a pin the trigger still owes. While it is set, the trigger keeps being
polled and counts as armed for implicit completion even though it has spent its
firings; the kind clears it when it finally returns that pin as a soft one.

---

## 5. Catalog v2

Generated from `configs\nq\catalog.ltx` (version 2, api 1). Parameter notation:
`name: type` — required parameters are in **bold**, defaults follow `=`.

### 5.1 Triggers (`use = trigger`)

A trigger is a root node: it has no input, and it is armed as long as the quest
is active. An edge may never point at a trigger (`E007`).

| Kind | Params | Pins | `once` default | What it does |
|---|---|---|---|---|
| `trigger.start` | — | `next` | `true` | Fires once, the moment the quest is activated. |
| `trigger.when` | `repeat: bool = false`, `cooldown: duration` | `next`, `off` | `false` | `next` fires on the rising edge of the node's `cond` list. Arming counts as "false", so conditions that are already true fire it on the first poll. Without `repeat` it fires once per activation; with `repeat` it re-arms after the conditions go false again, no more often than `cooldown`. `off` fires on the **falling** edge — see below. |

`off` is the edge the other way: the conditions were true, and they are not any
more. It is the pin for undoing what `next` did (clearing a task target, taking
a map spot back down), and it obeys four rules:

- **At most one `off` per `next`.** An edge is owed only once the rising edge has
  actually gone out, so a condition that was never true produces no `off` — not
  at activation, not ever.
- **It is not a second firing.** The pin routes its edge without counting in
  `fired`, without marking a `once` node done and without running the trigger's
  own `on_enter`/`on_exit` actions again, so a trigger without `repeat` still
  delivers its `off` after its single firing. `cooldown` does not apply — put
  what the falling edge should do on the node wired to the pin.
- **A wired `off` keeps the trigger alive.** A spent one-shot trigger normally
  stops being polled, and with nothing else left the quest completes implicitly
  (§3.1). While an `off` is owed the trigger stays polled and the quest stays
  active — it ends on the check right after the falling edge goes out. An `off`
  pin with nothing wired to it costs nothing and changes nothing.
- **With an event condition it lands on the next poll.** An `event.*` condition
  is true only for the instant of its event, so the composite is false again
  immediately. Wire `off` to state conditions.

The owed edge is part of the trigger's persisted state: it survives a save, and
a save written before this pin existed simply owes nothing.

Conditions live in the node's `cond`, not in `params`. When the list contains an
event condition (`event.*`) the trigger stops polling and is evaluated purely on
that event: the event condition is true exactly at the moment the event arrives
and the rest of the list is checked right then.

### 5.2 Main actions (`use = main`)

`wait = true` marks a kind that keeps its token until something happens.

| Kind | Params | Pins | wait | `once` | What it does |
|---|---|---|---|---|---|
| `dialog.topic` | **`npc: npc_ref`**, **`text: text`**, `initiator: enum(actor\|npc) = actor` | `next`, `done` | ✔ | `true` | A conversation topic on an NPC. While the token sits here and the node's `cond` holds, the topic is in the talk list. `next` leads to the phrases; `done` fires when a leaf phrase has been said. |
| `dialog.npc_phrase` | **`text: text`** | `next` | | `false` | A line the NPC says. The node's `cond` is its display condition; the first declared line whose condition holds is the one spoken. |
| `dialog.actor_phrase` | **`text: text`** | `next` | | `false` | A reply the player can pick. The node's `cond` is its display condition. |
| `objective.kill` | **`target: kill_target`**, `by_actor: bool = false`, `spot_task: task_id`, `spot_objective: objective_id`, `spot_done: bool = true` | `done` | ✔ | `false` | Waits for the target to die: an NPC by story id, an object remembered under a `ref`, a character of the module, or a squad from `spawn` (created on entry and remembered under its `ref`). `by_actor` additionally demands that the player landed the kill. With `spot_task` the node re-points the bound task's own PDA marker (or the marker of the step named by `spot_objective`) at the target - the task's colour, no separate additive spot. Nothing is removed when the node ends: completing the task/step takes the marker off the map, exactly like after a manual `task.set_target`. For a squad the quest just spawned this is the only way the player can find it. With `spot_done` (default **on**) the node also **closes what it borrowed** when it completes: the step named by `spot_objective`, or the whole task when no step is named. Turn it off (`spot_done = false`) when several nodes feed one step and only the last one should end it. It fires before the node's own `on_exit`, only on the `done` pin and never on a cancel, and it never closes a step somebody already closed. |
| `objective.kill_count` | `count: int = 1`, `by_actor: bool = true`, `community: community`, `squad: object_ref`, `section: string` | `done` | ✔ | `false` | Counts kills until there are `count` of them. Counting starts when the node is entered, and the counter lives in the token, so it survives a save. `by_actor` (on by default) only counts what the player killed. At most one filter is allowed (`E022`): `community` is the victim's faction, `squad` a squad the quest spawned (the deaths of its members), `section` the victim's spawn section. With no filter every NPC death counts. A death nobody witnessed is only noticed for the `squad` filter and only with `by_actor = false`. |
| `objective.fetch` | `section: item_section`, `count: int = 1`, `items: item_list`, `from: object_ref`, `spawn: loot_spawn`, `keep_from_npcs: bool = true`, `spot_task: task_id`, `spot_objective: objective_id`, `spot_done: bool = true` | `done` | ✔ | `false` | Waits for items to reach the player. What to bring is the `items` list; **a row is either a section with a count, or one concrete object** (`{ item = { ref/story } }`) — the two mix freely, so “bring THE flash drive and three medkits” is one node. `section`+`count` is the one-line spelling of a one-row list. With `from` only items that came **out of that container** count (section rows; an identical item picked up elsewhere never moves the counter). With `spawn` the node **creates the loot itself on entry** and credits exactly those instances - kept from every NPC while the quest runs unless `keep_from_npcs = false` (see `item.spawn`) — a destroyed instance is recreated (in its host, or at the player's feet when the host is gone) so the quest cannot dead-end; concrete-object rows cannot be combined with `spawn`. `spot_task` re-points the bound task's/step's marker at the **nearest pending** source — the host container/corpse/NPC, a loose spawned item, or whatever carries a concrete-object row right now; collected targets drop out and the marker walks on by itself. `count` is whole items — for ammo that means boxes. With `spot_done` (default **on**) the node also **closes what it borrowed** when it completes: the step named by `spot_objective`, or the whole task when no step is named. Turn it off (`spot_done = false`) when several nodes feed one step and only the last one should end it. It fires before the node's own `on_exit`, only on the `done` pin and never on a cancel, and it never closes a step somebody already closed. |
| `objective.reach` | **`place: place`**, `spot_task: task_id`, `spot_objective: objective_id`, `spot_done: bool = true` | `done` | ✔ | `false` | Waits until the player is inside the place. With `spot_task` the bound task's/step's marker is pointed at it (at an anchor restrictor for a bare position); when the node releases its own anchor, that one marker is cleared rather than left on a dead id. With `spot_done` (default **on**) the node also **closes what it borrowed** when it completes: the step named by `spot_objective`, or the whole task when no step is named. Turn it off (`spot_done = false`) when several nodes feed one step and only the last one should end it. It fires before the node's own `on_exit`, only on the `done` pin and never on a cancel, and it never closes a step somebody already closed. |
| `wait.timer` | **`duration: duration`** | `done` | ✔ | `false` | Waits for the given time — game time for `game_*`, real time for `seconds`. |
| `wait.when` | `timeout: duration` | `done`, `timeout` | ✔ | `false` | Waits until the node's `cond` list becomes true; `timeout` gives up through the other pin. |
| `wait.any` | **`cases: cases_cond`** | one per case | ✔ | `false` | Several named condition sets; the first one that becomes true (in declared order) wins and its case name is the pin. |
| `flow.branch` | **`cases: cases_cond`** | one per case, `else` | | `false` | Instant: the first case whose conditions hold, otherwise `else`. Event conditions are not allowed here (`E020`). |
| `flow.random` | **`cases: cases_weight`** | one per case | | `false` | Instant weighted random pick. |
| `flow.join` | — | `next` | ✔ | `false` | Waits until a token has arrived along every incoming edge, then passes one on and resets. |
| `flow.step` | — | `next` | | `false` | An empty main action: a stage that exists only for its `on_enter`/`on_exit`. |
| `flow.end` | `status: enum(completed\|failed) = completed`, `restart: bool = false` | — | | `false` | Terminal. Cancels every token, disarms the triggers and records the status. `restart` resets and activates the quest again. |

Instant world operations — spawning, giving, rewarding — are deliberately **not**
main actions. A node is a meaningful stage of the quest; the rest is the
`on_enter`/`on_exit` wrapping around it. Use `flow.step` when you want a stage
that does not wait.

#### `objective.fetch` with `from`: what "out of that container" means

The runtime does not trust the inventory count for this form, because an
identical item can come from anywhere. Instead it watches object identities. On
entry, and on every poll and pickup afterwards, it lists the container's
contents through `alife():get_children(<container>)` — which answers for an
offline container too, the normal state of a stash nobody is standing next to —
and remembers the ids of the matching section. An item is credited only once it
has been seen **inside** the container and is then found on the actor, which the
item's own `parent_id` reports online and offline alike. Items that were already
gone when the node started are not in that set and never count; neither are
items looted from a different container, bought, or spawned by another quest.
The credited count and the watch set live in the token (`w.n`, `w.seen`,
`w.got`), so looting half a stash, saving and coming back keeps the progress.

#### `objective.kill_count` and deaths nobody saw

Kills arrive through `npc_on_death_callback` / `monster_on_death_callback` and
`squad_on_npc_death`; a victim reported by both is counted once (`w.seen`).
A death simulated offline fires no callback at all, and the only victims the
node can name in advance are the members of a watched squad — so that is the
one case it polls the server objects for, exactly like `objective.kill` does.
That poll cannot say who landed the blow, so it only runs with
`by_actor = false`; a kill the player made is by definition an online one and
always brings its callback. With `community`, `section` or no filter there is no
candidate list to poll, and an offline death goes unnoticed.

### 5.3 Extra actions (`use = extra`, all instant)

| Kind | Params | What it does |
|---|---|---|
| `item.give` | `section: item_section`, `count: int = 1`, or `items: item_list` | Gives items to the player: one section with a count, or a list of `{ section, count }` rows (the row schema is `rows`/`row.*` in the catalog). Inside a dialog the transfer goes through the NPC so the talk window shows it; outside, `alife():create` on the actor with a relocate news line. The two spellings are exclusive - the loader refuses both at once and neither (`E022`). |
| `item.take` | `section: item_section`, `count: count_or_all = 1`, or `items: item_list` | Takes items away: one section, or a list of rows; a row's `count` may be `"all"`. Inside a dialog it goes through the NPC. The two spellings are exclusive (`E022`). |
| `item.spawn` | `section`, `count`, `items: item_list`, **`where: loot_spawn`**, `keep_from_npcs: bool = true`, and per row: `condition`, `ammo`, `ammo_kind`, `upgrades`, `ref` | Creates items. What: `section`+`count`, or an `items` list of section rows - and **every row carries its own state**, so two rifles and a medkit in one list do not share a condition. The one-line spelling is one row, so the same keys are legal beside `section`; beside `items` they belong to no row and are refused. Where: one `loot_spawn` form - `place` (several instances spread over its radius), `into`, `stash`, `npc`, `corpse`, `new_corpse` - exactly what `objective.fetch` resolves. **Unset means full**: an unwritten `condition` is a new item (the engine's own default) and an unwritten `ammo` fills the magazine, because a server entity starts at zero rounds and a quest reward that comes out empty reads as a bug. `ammo` on an ammo section is the box content (`create_ammo`, clamped to `box_size`); `ammo_kind` is the cartridge, resolved to its index in the weapon's `ammo_class`. Everything is written on the server entity, so a stash nobody opens still holds it. An upgrade id the section cannot install is skipped and a duplicate is dropped before `add_upgrade` - the engine `FATAL`s on one and no `pcall` catches that. A field that means nothing for its section is skipped with a log line. `ref` names one object, so it needs a row with count 1. **What it lays out is the player's**: with `keep_from_npcs` (on unless the node says `false`) no NPC picks an instance up - off the ground (`xr_gather_items`), out of a stash (`axr_npc_steal_box`) or off a body (`xr_corpse_detection`) - while the quest that made it is active. The quest state keeps each instance by id and section (`qs.kept`), so an id the simulator hands to another object later is no quest item; `xms_nq.kept_from_npcs(id)` is the one question the looting scripts ask; a quest started again keeps what its new run spawned only. An item put into the player's own pockets is his and is not kept. The default holds for a graph of every format version: a quest made before the key existed had its items taken by NPCs, which only ever broke it. |
| `money.give` | **`amount: int ≥ 1`** | Gives money (through the NPC inside a dialog). |
| `money.take` | **`amount: int ≥ 1`** | Takes money. |
| `info.give` | **`info: info`** | Gives an info portion — the interop channel with vanilla logic. An unknown id does not assert. |
| `info.disable` | **`info: info`** | Removes an info portion. |
| `var.set` | **`name: var_name`**, **`value: value`** | Assigns a quest variable. |
| `var.add` | **`name: var_name`**, **`delta: float`** | Adds to a numeric quest variable (a non-number reads as 0). |
| `signal.send` | **`name: signal_name`** | Emits a signal for `event.signal` conditions, including those of other quests. The signal carries its module: another module hears it as `<module>.<name>` or `*.<name>`. |
| `quest.activate` | **`quest: quest_id`** | Activates another quest (`"<module>.<quest>"` or a bare `"<quest>"` meaning this module). Errors if there is no such quest. |
| `task.give` | **`task: task_id`** | Creates the PDA task from the quest's `tasks` declaration. |
| `task.complete` | **`task: task_id`** | Marks it completed. |
| `task.fail` | **`task: task_id`** | Marks it failed. |
| `task.remove` | **`task: task_id`** | Closes it quietly and forgets it (`task_status` goes back to `none`). |
| `task.set_target` | **`task: task_id`**, **`target: target_ref`** | Moves the task's map marker onto another object. |
| `task.set_text` | **`task: task_id`**, `new_title: text`, `new_descr: text` | Rewrites the task's title and/or description. |
| `task.set_objective_visible` | **`task: task_id`**, **`objective: objective_id`**, `visible: bool = true` | Shows or hides one step of a task in the PDA. A hidden step keeps running and can still be completed, it just takes no row. |
| `spawn.squad` | **`section: squad_section`**, `smart: smart`, `place: place`, `restrictor: restrictor`, `spread: float = 1`, `ref: ref_name`, `hold: bool = true` | Creates a squad. A squad always belongs to a smart terrain - that is what gives it something to do - so with only a `place` the nearest smart to it is borrowed. `hold` means "stay where the quest put you": it ties the squad's `scripted_target` to the smart the AUTHOR named, and to nothing at all when they named a place instead, because a smart nobody chose is a leash pointing out of the very restrictor they were confined to. `restrictor` adds the zone to every member's in-restrictions. |
| `spawn.object` | **`section: spawn_section`**, **`place: place`**, `yaw: float = 0`, `dead: bool = false`, `radius: float`, `ref: ref_name` | Creates an arbitrary object at a place. `radius` makes a restrictor section (`space_restrictor`) a sphere of that many metres around the place, given to the server entity before it first goes online (the engine's `cse_alife_space_restrictor:clear_shapes()` / `add_sphere(offset, radius)`): a zone `actor_in_place { place = { ref = … } }` asks, a place `item.spawn` puts things at, taken away again by `object.remove`. Without it a spawned restrictor has no shape and nothing is ever inside it. `yaw` (degrees) is written into the server entity's angle, so a prop faces where the author said. `dead` is for a creature section: it is created alive and put down by an online job the moment a client object shows up — a corpse where the story needs one, the same mechanism as fetch's `new_corpse`. |
| `spawn.npc` | **`npcs: npc_list`**, **`place: place`**, `spread: float = 1.5` | Creates one NPC per row. With several rows each gets a point on a ring of `spread` metres around the place, snapped to the navmesh (on the player's level only - elsewhere there is no navmesh to ask and the simulation places offline objects itself). `unique` removes every NPC of the row's section first: one `alife_scan`, every victim through `prepare_removal` and the safe release, a squad it was alone in removed with it, and every ref in EVERY graph that named it cleared. Its default follows the row - **on for a `character`** (one person: a second Valera is a bug), **off for a `section`** (a kind half the zone may share; default-on would wipe `sim_default_stalker_1` off the map). The kind is cleared once per node run, so two rows of one character are two on purpose. `yaw` / `dead` as in `spawn.object`; the row's `ref` is set to `{ id, kind = "object", section }`. Nothing created = an error that names the section, because the usual cause is a character that was never built into the module. |
| `squad.move` | **`target: target_ref`**, `smart: smart`, `follow_actor: bool = false` | Sends a squad to a smart terrain, or after the player. One of the two is required. The quest leads the squad by `scripted_target` until it says otherwise, and the life of the world leaves it alone: `squad.order` is for a squad that should go on living. |
| `squad.order` | **`target: target_ref`**, **`smart: smart`**, `duration: duration`, `hold: bool = false` | Asks the life of the world for it (`xms.life.order`, `MODDING.md`): the squad leaves what it does, walks to the terrain by the ways, may be held up on the road, and goes back to its own day when the order is over. The order is over when the squad has come; with `hold` it stays there until the `duration` runs out or the quest ends. The owner is the uid of the quest: an order goes when its quest is reset or its module is gone. Any level will do. |
| `squad.release` | **`target: target_ref`** | Gives the squad back: the order of this quest ends, and so does what it leads by itself (`squad.move`, a held `spawn.squad`). |
| `squad.remove` | **`target: target_ref`** | Removes a squad from the world. |
| `npc.remove` | **`npc: npc_ref`** | Removes an NPC from the world. |
| `npc.kill` | **`npc: npc_ref`** | Kills an NPC (online), releases it otherwise. |
| `relation.set` | **`who: npc_ref`**, **`value: relation`** | Makes an NPC, a squad or a whole faction an enemy, a neutral or a friend of the player. A `{ community = … }` ref goes the faction route. |
| `relation.goodwill` | **`who: npc_ref`**, **`delta: int`** | Adds to (or subtracts from) goodwill towards the player. |
| `news.tip` | **`text: text`**, `sender: npc_ref`, `icon: string`, `duration: float = 5` | A PDA news message; `sender` picks whose portrait shows. |
| `map.spot` | **`target: target_ref`**, `text: text`, `spot: spot_type = secondary_task_location` | Puts a marker on the map. |
| `map.unspot` | **`target: target_ref`**, `spot: spot_type = secondary_task_location` | Removes it. The marker of a task over the same object stays: `task.set_target` without a target clears that one. |
| `dialog.force` | **`npc: npc_ref`**, `allow_break: bool = true` | Forces the talk window open with an NPC (who must be online and near). |
| `dialog.break` | — | Closes the current conversation. |
| `actor.teleport` | **`place: place`** | Moves the player inside the current level. A place on another level is `E031` in the authoring tool and a runtime error in game — there is no scripted cross-level teleport in Dead Air, level changers are the way. |
| `sound.play` | **`theme: string`** | Plays a sound theme on the player. |
| `radio.play` | **`radio: object_ref`**, **`playlist: radio_playlist`**, `next_track: bool = false` | Makes one radio of the world play a playlist, the game's music alone or nothing, whatever station the player chose (`RADIO.md`). A level's own radio is named by its object name in `story`. The track playing is cut unless `next_track`. The radio keeps it through saves; a playlist whose module is away waits for it. |
| `radio.reset` | **`radio: object_ref`**, `next_track: bool = false` | Takes away what a quest told the radio: it plays what its own data says, else the player's station. |
| `lua` | **`code: lua`** | Custom Lua (§9). |

### 5.4 Conditions (`use = cond`)

Usable anywhere a `cond` list is: node conditions, phrase display conditions,
`flow.branch` / `wait.any` cases.

| Kind | Params | True when |
|---|---|---|
| `has_info` | **`info: info`** | the player holds the info portion (works offline) |
| `has_item` | **`section: item_section`**, `count: int = 1` | the player carries at least `count` of them — whole items, so boxes rather than rounds for an ammo section |
| `has_money` | **`amount: int`** | the player has at least that much money |
| `var` | **`name: var_name`**, `op: enum(eq\|ne\|lt\|le\|gt\|ge) = eq`, **`value: value`** | the quest variable compares that way (ordering comparisons need numbers) |
| `node_done` | **`node: node_id`** | that `once` node has already completed |
| `quest_status` | **`quest: quest_id`**, **`is: enum(inactive\|active\|completed\|failed)`** | another quest is in that state |
| `task_status` | **`task: task_id`**, **`is: enum(none\|active\|completed\|failed)`** | this quest's PDA task is in that state |
| `actor_on_level` | **`level: level`** | the player is on that level |
| `actor_in_place` | **`place: place`** | the player is inside the place |
| `npc_alive` | **`npc: npc_ref`** | the NPC exists and is alive |
| `npc_dead` | **`npc: npc_ref`** | the NPC is dead or gone |
| `squad_alive` | **`target: target_ref`** | the squad still exists |
| `actor_community` | **`community: community`** | the player belongs to that faction |
| `relation` | **`who: npc_ref`**, **`is: relation`** | that NPC/faction is enemy, neutral or friend of the player |
| `time_of_day` | **`from: int 0..23`**, **`to: int 0..23`** | the game hour is in the range (a range crossing midnight works) |
| `elapsed` | `from: enum(quest\|node) = quest`, `node: node_id`, **`duration: duration`** | at least that much time passed since the quest was activated / the node was entered |
| `chance` | **`percent: int 0..100`** | a random roll succeeds — for a phrase, rolled on every show |
| `incident_happened` | `what: enum`, `told: string`, `who: npc_ref`, `smart: smart`, `community: community`, `seen: bool = false`, **`within: duration`** | the journal of the life of the world holds an incident no older than `within` that fits all that is filled in, as in `event.incident`. `within` is time of the game; real seconds are turned into it |
| `person_is` | **`npc: npc_ref`**, `community: community`, `calling: string`, `class: enum(free\|household\|tethered\|fixed)`, `step: enum(novice\|experienced\|veteran\|master)`, `outing: string`, `activity: string`, `smart: smart` | the person is all that is filled in, wherever in the Zone he is. `calling`, `outing` and `activity` are the names of the rows `[life_calling_*]`, `[life_outing_*]`, `[life_activity_*]` without their prefix |
| `place_held_by` | **`smart: smart`**, **`community: community`** | the community owns the terrain now |
| `zone_age` | `from: float = 0`, `to: float`, `region: string` | the Zone, or the region, is from `from` to `to` days old, `to` not included |
| `any` | **`of: cond_list`** | at least one nested condition is true |
| `lua` | **`code: lua`** | the code returns a truthy value (§9) |

### 5.5 Event conditions (`use = cond`, `event = true`)

These are edge-triggered: they are true only in the instant the event arrives.
They are legal **only** inside `trigger.when`, `wait.when` and `wait.any`
(`E020` everywhere else, including phrase conditions and `flow.branch` cases).

| Kind | Params | Fires on |
|---|---|---|
| `event.item_taken` | `section: item_section` | the player picked an item up (empty section = any) |
| `event.item_dropped` | `section: item_section` | the player dropped one |
| `event.item_used` | `section: item_section` | the player used one |
| `event.npc_killed` | `who: npc_ref`, `by_actor: bool = false` | an NPC died (empty `who` = any); `by_actor` restricts it to the player's kills |
| `event.squad_dead` | **`target: target_ref`** | a squad (by `ref` or `story`) stopped existing |
| `event.info_given` | **`info: info`** | the player received an info portion |
| `event.level_entered` | **`level: level`** | the player arrived on that level (also on the very first update of a new game) |
| `event.talk_started` | `npc: npc_ref` | the talk window opened with that NPC |
| `event.talk_ended` | `npc: npc_ref` | it closed |
| `event.incident` | `what: enum`, `told: string`, `who: npc_ref`, `smart: smart`, `community: community`, `seen: bool = false` | the life of the world wrote an incident into its journal, near the player or a level away: a kind of the life (`what`, the kinds of `xms.life.incidents`) or one a module tells itself (`told`), at that terrain, with that person on either side of it or that community in it; `seen` leaves only what the player was a witness of. Nothing filled in = any incident |
| `event.signal` | **`name: signal_name`** | `signal.send` emitted that signal. From format version 2 a plain name is a signal of the graph's own module (or of a script, which names none), `<module>.<name>` that module's (the module is everything before the last dot) and `*.<name>` every module's; a dotted listener also hears a signal sent under that very name (a script's `nq.signal("a.b")`, or a graph of version 1, whose names were free); a version 1 graph is lifted by `ASSET_MIGRATE[1]`, which turns its plain listener names into `*.<name>` - it hears every module as it always did |
| `event.trade_done` | `npc: npc_ref` | the player traded |

### 5.6 Rules for extending the catalog

- A kind that has shipped never changes meaning. New kinds and new **optional**
  parameters may be added freely with `since = <version>`.
- Removing a kind is forbidden; the implementation stays and the authoring tool marks it
  deprecated.
- Renaming is forbidden; add `alias = old.kind` instead and the runtime resolves
  the old name.
- A parameter cannot become required after the fact.

---

## 6. Dialogs

### 6.1 How the graph maps onto the engine

A `dialog.topic` node is **one engine dialog** with the id
`nq.<module>.<quest>.<node>`. Its root phrase (`"0"`) is the topic caption. Every
`dialog.*_phrase` node reachable from it through `next` edges is a phrase of that
dialog, keyed by the node id, and the `next` edges between phrases are the
dialog's edges.

The graph is built once per dialog id per process, through the engine's
`init_func` path for virtual dialogs (§8). `nq reload` and a re-init drop the
cached graph so the next conversation rebuilds it from the current assets.

**Alternation.** The engine flips the speaker on every edge: even depth from the
root is the initiator, odd depth is the partner. So with `initiator = actor` the
first phrase level must be `dialog.npc_phrase`, the second `dialog.actor_phrase`,
and so on. The validator enforces this along **every** path (`E010`). Two lines
in a row from the same side are written as two nodes with a filler line of the
other side between them.

**Deterministic NPC choice.** Phrase goodwill is `-10000 - <index among the
phrase children>`, so the engine's "highest goodwill first" ordering degrades to
"first declared wins". For the NPC that means the first declared line whose
condition holds is the one spoken; for the player it is the order the replies
appear in.

**The automatic fallback leaf.** When every child of a non-leaf phrase is
filtered away, the engine ends the talk after that phrase, whoever's turn it is,
and says so in the log (`No available phrase to say`). The player would be left
without a farewell, so the runtime appends a hidden unconditional
leaf — the string `st_nq_goodbye` when it is the player's turn, `...` when it is the NPC's — with the
lowest goodwill so it is picked last. It is added whenever **any** child carries a
condition, not only when they all do: an unconditional sibling is not proof the
group survives, because the engine refuses to re-add a phrase id it already knows
and a revisited line can therefore be missing from the group. A phrase counts as
unconditional only when it has no `cond` **and** is not `once`; a `once` phrase
carries a precondition so it disappears after it has been said. The leaf carries
no quest logic, so reaching it closes the talk window without the topic counting
as passed: no topic `on_exit`, no `done` pin, and the token stays on the topic.
Among NPC replies that never happens — the lowest goodwill puts the leaf behind
any unconditional sibling — but in the player's option list every survivor is
shown, so the leaf is a real selectable line and whatever hangs off `done` is
silently skipped. The authoring tool's `W011` follows that split: for player options it
fires on exactly the runtime condition (not all of them unconditional), for NPC
replies only when none of them is.

**What the engine promises** (`CAI_PhraseDialogManager::ReceivePhrase`,
`CPhraseDialog::SayPhrase`):

* the NPC says the phrase with the highest goodwill that his attitude to the
  player allows, or the one with the lowest when it allows none; among phrases of
  equal goodwill, which is what every stock dialog has (`-10000`), he picks by
  chance. Distinct goodwill levels, which NQ builds, make the choice deterministic;
* a phrase after which nothing can be said ends the talk, it never stops the game.
  A function of a phrase that is missing or fails is reported, and the talk goes
  on: a failed precondition keeps its phrase closed.

**Once.** `dialog.topic` defaults to `once = true`: after a leaf phrase is said,
the topic is gone. `once = false` makes it repeatable — and repeatable topics run
`on_exit` and the `done` pin on every pass while keeping their token.

**`initiator = npc`.** Such a topic is not offered in the topic list; it is
installed as the NPC's start dialog (`set_start_dialog`) while the token is
there, the NPC is alive and the node's `cond` holds. Because `xr_meet` rewrites
the start dialog from its own condlist, the runtime re-applies the value on every
poll and restores the default when the topic ends.

**World exits.** An edge from a phrase to a non-phrase node means "when this
phrase has been said, activate that node" — it goes through the deferred queue
like any transition. A phrase with no phrase children is a leaf: the conversation
ends there and the topic counts as passed, which runs the topic's `on_exit`,
drops the token (when `once`) and fires the `done` pin. Closing the talk window
mid-branch finishes nothing: the topic is still there and starts from the top.

**Availability.** A topic is offered when the quest is active, the token is on
the topic node, the node's `npc` reference matches this partner and the node's
`cond` holds. That query *is* the availability filter; there is no dialog-level
precondition. One NPC can carry any number of topics from any number of quests
and modules — the list is the union over all active tokens, ordered by quest uid
and node order.

**When the NPC is dead, missing or offline** the topic is simply not offered and
the token keeps waiting. Model "what if he dies" as a parallel branch — a
`wait.any` with an `npc_dead` case, or a `trigger.when`.

**Action ordering inside a phrase.** `on_enter` runs first, then the `once` mark,
then `on_exit`, all synchronously inside the engine's phrase action. Because the
engine filters the continuations *after* the action, a `var.set` in the
`on_exit` of a player's line is already visible to the `cond` of the NPC's next
line.

### 6.2 Texts and placeholders

Phrase texts are handed to the engine as the game writes them (§10; the engine's `translate()`
returns an unknown key unchanged, so no string table is generated — see §10).

A text containing `{` is registered with the engine's script-text hook and
formatted on every show, so `{var:name}` and `{actor}` reflect the current state.
**The topic caption is the exception**: the engine reads it with no speakers
attached, so it must be static — placeholders in a topic's `text` are substituted
once, when the dialog graph is built, and only change after an invalidate.

### 6.3 The per-dialog init function

`CPhraseDialog` gives Lua no way to ask which dialog is being initialised, so the
runtime binds the id through the *function name*. For each topic it creates a
function named `init_<fnv1a8 of the dialog id>` inside the `xms_nq_dialog`
namespace (with a `_2`, `_3`… suffix if two ids ever hashed the same) and
registers `xms.dialog_register(<dialog id>, "xms_nq_dialog.init_<hash>")`. The
name is content-addressed, so it is stable across Lua states and across saves.

The fixed entry points the engine calls are `xms_nq_dialog.pre`, `.act`, `.text`
and `xms.dialogs_for`; all of them demultiplex on the dialog id and are
`pcall`-protected inside. A precondition that fails reads as `false`.

---

## 7. References and places

- **`story`** — a CoC-style string story id (`[story_object] story_id = …` in the
  spawn's `custom_data`, registered in `story_objects`). This is how you point at
  a vanilla NPC or at an NPC your own module placed.
- **`ref`** — a name the quest gave to something it created itself
  (`spawn.squad`, `spawn.object`, every row of `spawn.npc`, `item.spawn`, `objective.kill { spawn = … }`,
  the anchor of `objective.reach`). Refs are stored as
  `refs[name] = { id, kind, section, smart, hold, scripted }` and survive saves.
  The runtime additionally registers the story id
  `nq.<module>.<quest>.<ref>` for every ref (re-registered after every load), so
  custom Lua and vanilla condlists can address the object by name.
- **`character`** — a character of the module by the `id` of its `.npcasset`
  (`"<module>.<id>"` names one another module ships). Its spawn section and its
  profile are named `<module>_<id>`, so the NPC `spawn.npc` created
  (the section) and a stalker placed in a level with that profile both answer.
  Resolved online first, otherwise from one walk of the server registry that indexes
  every character at once and is kept for ten seconds (`spawn.npc` drops it, so a
  character it has just made is found at once); the living one is preferred to a
  body. `order.follow` registers the character's key as a story id when the stock
  companion scheme needs one. Allowed wherever an `npc_ref`, `target_ref`,
  `object_ref`, `kill_target`, `destination`, `role_or_actor`, `attack_target` or a
  role binding is.
- **`profile`** — any NPC with that `character_profile`.
- **`community`** (optionally plus `level`) — any NPC of that faction.

Resolution order for an `npc_ref` is `ref` → `story` → `character` → the first
online NPC matching `profile` / `community`. For dialogs the question is asked from
the other side — "does this partner match the ref?" — which is what lets a
`community` reference put a topic on any stalker.

A `place` is one of:

| Form | Meaning |
|---|---|
| `{ level, pos = {x,y,z}, radius }` | a sphere; `radius` defaults to 5; on another level it never contains the actor |
| `{ restrictor = "zone_name" }` | the restrictor zone's own shape |
| `{ smart = "…" }` | the smart terrain's position with `radius` (or its arrive distance, or 25) |
| `{ ref = "anchor" }` | where an object this quest created stands (its zone when it has one, a `radius` around it otherwise) |
| `{ actor = true, distance = 2 }` | that many metres in front of the player, resolved when the action runs and snapped to the navmesh; `0` = at their feet. A spawn point, not a destination: reach, `actor_in_place` and teleport refuse it |

Positions are turned into vertices with `level.vertex_id` on the current level
and `xms.graph_vertex(level, x, y, z)` for anywhere else.

---

## 8. PDA tasks

`task_manager` reads its LTX once when the script loads and offers no
registration API, so NQ drives `CGameTask` directly. A quest declares its tasks
in `tasks`, and the extra actions operate on them.

- `task.give` creates or refreshes the task with the id
  `nq.<module>.<quest>.<task>`, sets type (`additional` / `storyline`), title,
  description, icon (default `ui_pda2_mtask_overlay`), and — when the
  declaration has a `target` — the map location and a blinking spot
  (`secondary_task_location` / `ui_secondary_task_blink`, or the storyline pair).
  A task that is already live only gets its fields refreshed; the engine refuses
  a second `give_task`. What `task.set_target`, `task.set_text` and the nodes with
  `spot_task` said of it stands over the declaration until the task is over.
- `task.complete` sets the engine task state; the native actor callback sends
  the completion news. `task.fail` also sends failure news explicitly because
  the binder intentionally has no failure notification for dynamic NQ tasks.
- `task.remove` is best effort: the engine cannot delete a task, so the map
  locations are dropped, the task is closed silently and the runtime forgets it
  (`task_status` reads `none` again).
- `task.set_target` re-points the marker; `task.set_text` rewrites title and
  description. Both require the task to be live.
- A `target` of `{ pos = … }` gets an anchor `space_restrictor`, created once and
  kept as a ref, so the marker has an object to hang on.
- The tasks themselves live in the actor's engine registry, which is vanilla
  behaviour, and the PDA says how they stand: a task a script of the game completed or
  failed is over for the quest as well (since 1.7.1; before, a load gave it again). The
  blob keeps `active` / `completed` / `failed` for what the PDA has lost: a task that was
  active is given again on init, with the steps that had ended and a log line.
- `task_manager.task_callback` ignores ids it does not know, so there is no
  conflict with the base game's tasks.

---

## 9. Custom Lua and the `nq` API

Custom Lua exists in exactly two places: an extra action
`{ kind = "lua", params = { code = [[ … ]] } }` and a condition of the same kind,
whose code must `return` a boolean. Main actions are never custom.

The code is compiled **once**, when the quest loads, with the chunk name
`<uid>/<node>/<slot>`. A syntax error is `E050` and the quest does not load at
all. Its environment is `setmetatable({}, { __index = _G })` — full read access
to the game's API, with global writes landing in the sandbox instead of `_G`.
A runtime error behaves like any other action error (§3.5); a condition that
throws reads as `false`.

The environment gains one extra global, `nq`, rebuilt for every call:

| Member | Meaning |
|---|---|
| `nq.quest` | quest uid |
| `nq.node` | the current node id |
| `nq.actor` | `db.actor` |
| `nq.npc` | the dialog partner, or `nil` |
| `nq.vars` | proxy over the quest variables — reading and assigning both work |
| `nq.var(name)` | read one variable |
| `nq.set_var(name, value)` | write one variable (bool/number/string) |
| `nq.global(name)` | read a global variable of the module (`"<module>.<name>"` for another module's) |
| `nq.set_global(name, value)` | write one |
| `nq.ref(name)` | server object behind a ref, or `nil` |
| `nq.ref_go(name)` | game object behind a ref, or `nil` |
| `nq.signal(name)` | emit a signal for `event.signal` |
| `nq.news(text[, sender[, duration]])` | PDA tip; `text` is UTF-8 and converted for you |
| `nq.tr(text)` | UTF-8 → the code page of the game's texts |
| `nq.log(fmt, …)` | log line prefixed with the quest and node |
| `nq.give_item(section[, n])` | like `item.give` |
| `nq.take_item(section[, n])` | like `item.take` |
| `nq.has_item(section[, n])` | inventory count ≥ n |
| `nq.money([delta])` | adds `delta` when given, returns the balance |
| `nq.time()` | game time in seconds |
| `nq.done(node_id)` | has that `once` node completed? |

Write UTF-8 in your source and pass it through `nq.tr` / `nq.news`; do not paste
cp1251 bytes into a `.nqasset`.

---

## 10. Texts and localisation

- Assets are UTF-8. A `text` parameter is either a plain string (for every
  language) or a table keyed by language: `{ rus = "…", eng = "…" }`.
- At load the runtime takes the string of the language in use, then of those that
  stand in for it (`game.language_order()`, `LOCALIZATION.md`), then any string
  present, and converts it to the code page of the language with
  `game.text_from_utf8`. A character the page lacks becomes the nearest sign or `?`;
  the latter raises `W040` with the count.
- Converted strings go into the engine raw — `AddPhrase`, `set_title`,
  `send_tip`. `translate()` returns an unknown key unchanged, so no string table
  is generated for a module and nothing has to be registered.
- Placeholders are `{var:name}` (a quest variable, empty when unset),
  `{global:name}` (a global variable of the module, `{global:<module>.<name>}` another
  module's) and `{actor}` (the player's character name). They are substituted at display time
  for phrases, task text and news; topic captions substitute them once at graph
  build time (§6.2).
- **Byte values are built with `string.char`, never written as decimal escapes.**
  The engine's script loader hands the Lua state `"\208"` as the three characters
  `2`, `0`, `8` (symbolic escapes — `\n`, `\t`, `\\` — behave normally), so a byte
  class written as `"[\128-\255]"` would compile to a class of digits and every
  Cyrillic text would slip through unconverted. The rule holds for anything in the
  runtime that talks about raw bytes; `tools\qa\nq` prints what the engine actually
  does with escapes in its `*.encoding` step on every run.

---

## 11. Persistence

### 11.1 The channel

The runtime keeps everything in one blob:

```lua
xms.save_data("xms.nq", <encoded state>)
xms.load_data("xms.nq")
```

`xms.nq` is a **core pseudo-namespace** (`0xFF01`) on the XMS per-module data
channel, so NQ never competes for a module author's own blob. It lands in the
save's `.scov` sidecar as chunk `0x584DFF01`; the range `0xFF00`–`0xFFFF` is
reserved for engine-owned blobs and is never handed to a module.
`.scop` and `.scoc` are not touched in any way — see `SAVE_COMPATIBILITY.md`.

The payload is tagged: `"M"` followed by a `marshal` blob when the engine has the
`marshal` library, `"L"` followed by Lua source when it does not. An `"L"` blob
decodes on any build; an `"M"` blob needs `marshal` present, and a build without
it reports the blob as unreadable and starts from empty state. An untagged blob
from an older revision is tried both ways.

### 11.2 The state is encoded when a save is taken

The engine asks for it: every save it takes — by the player, by a script, at a
level change — calls `xms_nq.on_save()` once, after the scripts' own
`save_state` handlers and before the world is taken, on the game's thread. Only
then is the state encoded and handed to `xms.save_data`, whole and as it is at
that moment, real-time accumulators included. A change during play only marks
the state (`core.mark_dirty()`); a save the mark is not set for carries what was
encoded for the one before it.

- `init` and `reload` mark the state, so the first save after a load carries it
  whether or not anything has changed since.
- A save taken before `init` — it runs one update after the first — leaves the
  chunk of the loaded save as it is.
- `on_level_changing` only records the level in the state: the save of the level
  change is taken after it.
- `core.save_now()` encodes and hands over at once. Nothing in the runtime needs
  it; it is there for a script that wants to look at the encoded state.
- The quests are encoded all together every time, the finished and the untouched
  ones too. The blob is one table to every build that reads it, and `marshal`
  counts the tables of the whole blob to say where one is met again: what was
  encoded of a quest for one save cannot be put into the next. The cost grows
  with the number of records, and the log of every save says what it was: `quests
  of modules` in the line `* Game ... is taken in ...`.

### 11.3 Schema

```lua
state = {
  v = 1,
  debug = false,            -- `nq debug 1`
  pending_level = "l01_escape",  -- set by on_level_changing, drives level_entered
  first_done = true,
  quests = {
    ["madmer.cordon_tales.wolf_debt"] = {
      uid    = "madmer.cordon_tales.wolf_debt",
      mod    = "madmer.cordon_tales",  -- the module (older records: the uid before its last dot)
      status = "active",    -- inactive | active | completed | failed
      hash   = 305419896,   -- FNV-1a of the asset text of the last run
      t0     = <game seconds at activation>,
      r      = <real seconds the quest has been active>,
      tokens = { kill = { t0 = <game secs>, r = <real secs>, k = "objective.kill",
                          b = true,          -- begin() succeeded and returned "wait"
                          w = { … } } },     -- the kind's own sub-state
      vars   = { agreed = true },
      refs   = { boars = { id = 5123, kind = "squad", section = "simulation_boar",
                           smart = "esc_smart_terrain_3_16", hold = true } },
      done   = { meet = true },              -- `once` nodes that have completed
      fired  = { t_item = 2 },               -- trigger fire counters
      joins  = { j1 = { ["a/next"] = true } },
      trig   = { t_item = { last = false, cd_g = … } },
      tasks  = { kill_boars = "active" },
      errors = { kill = "…" },
      timers = { wait_1 = { real_left = 12.5 } },
      life_orders = { [5123] = true },  -- squads `squad.order` sent; true = held until the quest ends
      jobs   = { [5124] = { kill = true } },  -- online jobs: applied by the poll once the client object exists
    },
  },
}
```

A state written by a newer runtime is logged and preserved byte-for-byte. The
NQ state remains read-only for that session: the runtime starts from empty
state, does not auto-activate quests, and re-stages the original blob on save.

### 11.4 Reconciliation

- **The graph changed between sessions** (the module was updated): the stored
  `hash` no longer matches the asset, so the record is reconciled. A token on a
  node that no longer exists, changed its kind, or became a trigger is dropped
  with a log line; `joins`, `timers`, `errors` and `trig` entries for vanished
  nodes are dropped; new `vars` take their defaults; `refs`, `done` and `tasks`
  survive; triggers are re-armed against the new graph. Everything else keeps
  running.
- **The module is away** - switched off, removed, or not for this game's mode: its
  records are *kept*. Quests, behaviour instances (and an instance a kept quest
  started), its global variables and the standing orders its quests gave stay in the
  blob as they were, written back unchanged at every save; nothing of them runs,
  is reconciled or answers a query (`quest_status` reads `inactive`, its globals read
  as unset). What would point into a kept quest from the live game is withdrawn: its
  PDA tasks are closed silently, an NPC of the game a kept step or order drove gets its
  own logic back, no ref story id is registered. `nq list` names the module and the
  count. When the module is back, the records are restored by the ordinary path (a
  changed asset is reconciled as above, a ref whose object has another section now is
  dropped) and the quest carries on where it was. When the *last* module goes, XMS
  itself goes inactive and stages nothing, so the chunk is carried into the new save
  untouched. `docs/dead-air/SAVE_SCRIPTS.md` has the whole of it.
- **The module is here but no longer has the quest** (the author removed it): the
  record is dropped with one line, its PDA tasks are closed and its anchors released.
  A record whose asset did not load (invalid, unreadable) is kept and listed as
  "asset not loaded, record kept".
- **`nq forget <module>`** (the quest runtime's part of the engine's `xms_forget`,
  which calls `xms_saves.forget`) drops everything kept for a module that is away.
- **A vanilla save, or original Dead Air**: no `.scov`, no chunk, nothing to do.
- **A save that predates NQ**: no blob, so every `auto` quest of every installed
  module activates on the first update, exactly as if the module had just been
  installed.

---

## 12. Engine additions

Everything NQ needed from the engine is additive. No existing contract — saves,
XMS, the Lua API, vanilla dialog behaviour — changed, and with zero modules
mounted none of it runs.

### 12.1 Lua natives and the `xms` bootstrap

`xms.nq_api = 1` is the feature test; check it before using anything below.

| API | Signature | Notes |
|---|---|---|
| `xms.list_files` | `(id, subdir, mask, recursive) → { relpath, … }` | Lists files of an **enabled** module. `subdir = ""` is the module root. Paths are relative to the module root. A bad `subdir` yields `nil`, a missing one an empty list. |
| `xms.read_file` | `(id, relpath) → string \| nil` | Reads a file of an enabled module. Refuses absolute paths, `..`, drive/UNC and control/glob characters, and files above 8 MiB, each with a log line. |
| `xms.module_applies` | `(id) → bool` | The engine's own `mode=` gate, so Lua and C++ agree on which modules apply. |
| `xms.dialog_register` | `(dialog_id, init_func) → bool` | Registers a virtual dialog: an id the engine builds through the named Lua function instead of an XML file. |
| `xms.dialog_unregister` | `(dialog_id)` | Removes it. |
| `xms.dialog_invalidate` | `(dialog_id) → bool` | Drops the cached phrase graph so the next conversation rebuilds it: of a registered dialog and of one of the game's XML files that has an `init_func`; a dialog with a `phrase_list` has nothing to rebuild. **Returns false while a talk window is open** (the open dialog holds pointers into that graph); the runtime retries on `actor_on_leave_dialog`. |
| `xms.save_data` / `xms.load_data` | `("xms.nq", blob)` | The core pseudo-namespace, resolved before any module id. |
| `xms.own_object` | `(id, module_id)` | Called for every NPC, squad (and each of its members), world object, anchor and laid-out item a quest or behaviour graph creates - not for what `item.give` hands the player - so it is saved with the module's data (SAVE_SCRIPTS.md). Feature-tested; absent, nothing is declared. |
| `xms.patrol_point` | `(name, x, y, z) → bool` | **Grizzly.** Registers the one-point runtime patrol path `name` at the navmesh cell nearest to the position, or moves it there when it exists already. `name` must start with `xms_rt_`; a path the level shipped is never touched. `false` without a level graph, or when no walkable cell lies within 15 m. See section 15.4. |

### 12.2 The `dialogs_for` hook

At the end of `CActor::UpdateAvailableDialogs`, after the partner's own actor
dialogs have been added, the engine calls Lua `xms.dialogs_for(partner, actor)`
and adds every dialog id the returned array holds. The lookup is raw (no
autoload, no logging), it is skipped entirely when XMS is inactive or the
function does not exist, and a Lua failure is reported exactly once per session.

On the Lua side that same call is the source of the `talk_started` event.

### 12.3 The `nq` console command

`nq <args>` forwards the argument string to `xms_nq_console.exec("<args>")`.
Without the runtime loaded it answers `! NQ runtime is not loaded`.

| Subcommand | What it does |
|---|---|
| `nq list` | Every quest: uid, status, title, token count, warning count, runtime errors. Then invalid assets, then records whose module is gone. |
| `nq state <uid>` | One quest: hash and file, tokens (with their sub-state), vars, refs, done, fired, joins, timers, tasks, errors, and the full text outline of the graph. |
| `nq activate <uid>` | Activates it, dropping a finished record first. |
| `nq reset <uid>` | Drops the record entirely (cancelling tokens and closing its PDA tasks); an `auto` quest activates again at once. |
| `nq jump <uid> <node>` | Cancels every token and puts one on that node — activating the quest if needed. |
| `nq fire <uid> <node> [pin]` | Completes a waiting node through `pin`, or through the kind's first declared pin. |
| `nq reload` | Re-reads the catalog and every asset, invalidates the dialog graphs and reconciles the state exactly like a graph change between sessions. |
| `nq debug 0\|1` | Mirrors every transition into PDA news as well as the log. |
| `nq validate` | Re-scans and prints every problem of every asset with its code. Works before the runtime is initialised. |
| `nq dump` | Writes a full JSON report to `$app_data_root$\nq_report.json`. |
| `nq forget <module>` | Drops what is kept for a module that is away (§11.4); refused for a module that is here. |
| `nq help` | The subcommand list (also the answer to a bare `nq`). |

`<uid>` accepts a bare quest id when it is unambiguous across modules; otherwise
say `<module>.<quest>`.

### 12.4 Log prefixes

Every runtime line is prefixed so the log can be filtered:

```
* [nq] …    information
~ [nq] …    warning
! [nq] …    error
[nq] …      console command output
```

---

## 13. Validation codes

The same rule list runs in the authoring tool (as a build gate) and in the game (at
load). `E` blocks — the build refuses, and the game does not load the quest.
`W` is advisory.

| Code | Rule |
|---|---|
| `E001` | `nq` is missing, or the version is not supported by this runtime |
| `E002` | quest `id` is not `[a-z0-9_]`, or is already used by another quest of the module/project |
| `E003` | the file is not one declarative table (code outside strings, syntax error, nothing returned) |
| `E004` | node `id` is not `[a-z0-9_]`, is missing, or is duplicated |
| `E005` | unknown `kind`, or a kind used in a position it does not declare (`main`/`trigger`/`extra`/`cond`) |
| `E006` | a required parameter is missing, has the wrong type, is out of range or outside its enum — also bad `activation`, `vars`, `tasks`, `once` |
| `E007` | a pin is not declared by the kind; an edge points at a node that does not exist; an edge points into a trigger |
| `E008` | the quest has no trigger, or no `nodes` list at all |
| `E009` | `flow.join` with no incoming edges |
| `E010` | speaker alternation broken (a phrase at the wrong depth parity on some path), or a phrase unreachable from any topic |
| `E011` | a phrase is entered from a non-dialog node |
| `E020` | an event condition outside `trigger.when` / `wait.when` / `wait.any` |
| `E021` | `cases` empty, a case name missing or not `[a-z0-9_]`, duplicate case names, `weight ≤ 0` |
| `E022` | parameters of a kind combined in a way the kind does not allow: `objective.fetch` with `item` next to `section`/`count`/`from`, or with neither `item` nor `section`; `objective.kill_count` with more than one filter |
| `E030` | a `var` / `task` / `node` / `quest` reference points at something that is not declared, or a `ref` is never created by any node in the quest |
| `E031` | `actor.teleport` to a place on another level *(editor only — in game this is a runtime error prefixed `E031:`)* |
| `E050` | syntax error in custom Lua |
| `W011` | continuations of a non-leaf phrase: not all of the player's options are unconditional (a hidden way out past `done` will be added), or none of the NPC's replies is (an automatic reply will be added). Unconditional means no `cond` and no `once` |
| `W012` | a `dialog.topic` with no phrase continuation |
| `W013` | a topic with `once = false` and no conditions: it is offered forever |
| `W020` | a node unreachable from any trigger |
| `W021` | a waiting node with no outgoing edges — the quest will stop there |
| `W022` | the same target is listed twice on one pin; the duplicate edge is ignored |
| `W030` | a `ref` has a creator but may be used before it is created on at least one path *(editor only)* |
| `W031` | `spawn.squad` with `hold = false`: the squad may wander off into the simulation |
| `W040` | a character the language of the game cannot write in a text (replaced by `?`) |
| `W050` | custom Lua could not be syntax-checked *(editor only)* |
| `W060` | a value was not found in the linked game's index — story id, section, level, smart, profile, info portion *(editor only)* |
| `W061` | the file name does not match the quest `id` *(editor only)* |
| `W070` | the quest has no `flow.end` and will complete implicitly |

A problem is printed as `<code> <node>[<slot>]: <message>`, where the slot is
`param:<name>`, `cond:<i>`, `enter:<i>`, `exit:<i>`, `out:<pin>` or
`cond:<i>/case:<j>`.

Beyond these, the runtime reports at load — without invalidating the quest —
every kind that the catalog declares but nobody implemented.

---

## 14. Compatibility guarantees

**Classic mods are untouched.** NQ adds engine entry points, it does not change
existing behaviour. `character_dialogs.xml`, `dialogs.xml`, `game_tasks.xml`,
`task_manager.ltx`, info portions, JSGME layers, loose `gamedata`, `xtra_*.xdb0`
and content addons all work exactly as before, with one qualification that
predates NQ and is enforced below it: an `xtra_*.xdb0` whose name matches the
reserved content-bundle shape is refused by `ContentPin::ShouldMount` unless the
installed manifest declares it, so every other archive name — including every
third-party `xtra_*` — mounts exactly as it always did. See *Content bundles* in
`docs/dead-air/MODDING.md` for the grammar. With no module mounted the dialog
hook returns immediately, the virtual dialog registry is empty and the NQ
callbacks are never registered.

**The save contract is untouched.** `.scop` stays byte-compatible with original
Dead Air 0.98b and `.scoc` is not written to. NQ's entire footprint is one
optional chunk in the `.scov` sidecar (`0x584DFF01`). An original-Dead-Air save
loads with no NQ state; a Refined save loads in original Dead Air with the
sidecar ignored. Removing a module never bricks a save.

**Quest ids never collide.** Everything is namespaced by module: dialog ids, task
ids, ref story ids and the quest uid itself.

**What freezes at the first public release.** Until then the whole contract may be rebuilt without migration paths. From that
release on, the following are frozen and only ever extended additively:

1. The `.nqasset` format (§2) behind the `nq` version field. The game supports
   every released version; migrations live on the game side.
2. Catalog semantics (§4, §5): a released kind never changes meaning, kinds and
   optional parameters are only added, nothing is removed or renamed.
3. The execution model (§3): lifecycle, ordering, `once`, `flow.end` behaviour,
   and the rule that a pin activates all of its targets.
4. The persisted schema (§11.3), migrated through its `v` field.

The game's own obligation is stronger and independent of all of this: a module
built by any released version of the authoring tool keeps working, and old-style modding
keeps working forever.

## 15. Behaviour graphs

The contract is the authoring tool repository's `docs/NQ_ARCHITECTURE.md` section 19;
this section is what the runtime does about it.

### 15.1 A second kind of document on the same interpreter

A **behaviour graph** (`.behasset`, header `beh = 2`) drives NPCs and never
touches the player's screen. It is loaded by the same loader, walked by the
same interpreter and saved in the same state blob as a quest, and differs in
three things only:

- it lands in its own registry (`xms_nq.behaviours()` / `behaviour_def(uid)`),
  never among the quests, and never starts itself - `activation` is an error;
- it declares `roles` instead of `tasks`, and its `npc.*` steps address roles;
- the catalog's `docs` key decides which kinds it may carry (`E007`): the role
  vocabulary is behaviour-only, everything the player sees - tasks, objectives,
  dialogs, money, news, map spots, `item.give` / `item.take`, `actor.teleport`,
  the quest/task/objective status conditions - is quest-only, and the graph
  plumbing (`flow.*`, `wait.*`, `var.*`, the world conditions, `spawn.*`,
  `squad.*`, `relation.*`, `npc.remove` / `kill` / `set_name`) is shared.

`type = ...` inside a document is an error (`E006`) and so is the other kind's
header key (`E001`): the extension is the only thing that says what a file is.

### 15.2 Instances, and the three exits of `behaviour.run`

`behaviour.run` starts an **instance**: an ordinary graph instance
(`core.instance_start`) with the uid `<module>.<asset>#<n>` - the `#` is what no
asset id can contain. The instance state records who started it
(`owner = { uid, node, ref }`).

The node has three pins and no mode flag - the wiring is the mode:

| pin | fires | how |
|---|---|---|
| `started` | at once | walked as a SIDE BRANCH (`core.enqueue_enter`) - the node itself keeps waiting |
| `finished` | the graph reached `flow.end` by itself, with `status = completed` and somebody of its cast still alive | `core.complete_external(owner, "finished")` |
| `aborted` | `behaviour.stop`, every role dead, `flow.end` with `status = failed`, or the asset gone after an update | `core.complete_external(owner, "aborted")` |

Exactly one of `finished` / `aborted` fires, exactly once; a pin nobody wired is
not an error. A behaviour graph may run another one with the same node.

An instance sees the refs of whoever started it: `util.ref_record` looks a ref
up in the instance first and then walks the `owner` chain. That is why a
behaviour graph may name a ref it never creates (the loader's `E030` does not
apply to it) - "the case the quest dropped" is the quest's ref.

### 15.3 Steps hand logic to the stock schemes

No step moves, aims or shoots anything. A step writes a logic section
(`walker`, `camper`, `remark`, `companion`, ...), turns it into an ini with
`create_ini_file` and hands it to `xr_logic.configure_schemes` /
`activate_by_section` - what a smart terrain does for its jobs. Combat, cover,
danger, wounded and death keep working because the same schemes keep running
them. On end every NPC the instance touched is released to its smart terrain or
its own logic.

The instance remembers every step IN ITS STATE, so a save keeps it:

| key | holds |
|---|---|
| `qs.steps[tag]` | `{ text, dest, path, at, lvl }` - the logic, and for a drawn-nowhere destination the runtime path slot and where it stands |
| `qs.applied[id]` | the tag an NPC is running |
| `qs.pending[id]` | the tag an NPC will run once it - or its destination - is in the world |

### 15.4 Destinations, and the engine addition behind them

`npc.goto`, `npc.hold` and `npc_at_place` take a **`destination`**: a waypoint
path (`{ path = }`), a ref (`{ ref = }`), an object (`{ story = }`), a role
(`{ role = }`), or any `place` - a smart, a restrictor, a position, the player.

X-Ray walks patrol paths and nothing else. A drawn path is handed to the walker
as it is. For every other destination the runtime asks the ENGINE for a path:
`xms.patrol_point("xms_rt_<n>", x, y, z)` registers a one-point runtime patrol
path at the navmesh cell nearest to the place (`CPatrolPathStorage::
set_runtime_point`), and the same stock walker / camper walks to it. There is no
movement code in the scripts.

- **Pooled.** A name is a slot; a step keeps its slot in the instance state and
  the slot returns to the pool when the instance ends.
- **Never freed.** `CPatrolPathManager` keeps a raw `CPatrolPath*` plus point
  indices, so the engine MOVES the single point of a runtime path in place and
  frees the object only with the storage itself. A stale NPC can hold nothing
  dangling.
- **Not there yet** - a ref nobody spawned, a place on another level, no cell
  within 15 m: the step PARKS (`qs.pending`) and is applied the moment the
  destination resolves.
- **Moved** - the poll re-reads the destination; past `max(2 m, radius)` the
  point is moved, at most once every two seconds (`configs\engine\npc_orders.ltx`).
  A walker is given the step again with it; a driver sees himself where the point
  is now (15.6).
- **Gone** - a destination that resolved once and no longer does ends the step:
  the node leaves by `done` and the graph moves on.
- **Arrival** is measured against the path's own point - where the engine put
  it - so a case on a table is reached at the foot of the table.

Nothing of this reaches a save file: the patrol storage is level data
(`all.spawn`), never part of `.scop` / `.scoc` / `.scov`, and a script that never
calls `xms.patrol_point` sees no difference. The original game, its mods and its
saves are untouched.

### 15.5 A save in the middle of a step

The game saves an NPC's logic as a file NAME plus the active section
(`xr_logic.save_obj`) and restores both when the NPC spawns
(`initialize_obj`). A generated file is named `*<tag>` and the game looks such a
name up in `db.dynamic_ltx` - the table its smart terrains keep their generated
job files in. Two things follow, and both happen in `xms_nq_behaviour`:

1. `apply_now` stores the step's ini in `db.dynamic_ltx[tag]`;
2. on **`on_game_load`** - sent from the actor's `net_spawn`, i.e. before any
   NPC spawns and long before the interpreter initialises - `restore_early`
   reads the saved state as it is (`core.peek_state`), puts every running
   step's ini back into `db.dynamic_ltx` and re-registers every runtime path
   that belongs to the current level.

So an NPC saved mid-step comes back into the very section it was in, walking
the very path it was walking. Without this it would load into a nil logic file.

`core.instance_restore` re-wires the instance's waiting tokens itself: instances
come back from the owner module's `on_init`, which runs after the core's own
`restore_quests`, and a waiting node that is never re-wired is never polled
again.

As a last line of defence `heal_applied` runs with the tick: an NPC whose
`ini_filename` is no longer the instance's - a smart terrain handed it a job, a
script reset its logic - is given its step again.

### 15.6 Vehicles

The steps of a driver hand their logic to the scheme `vehicle` (MODDING.md, "The scheme of a driver"), which walks to a seat,
gets in and drives with the functions of the engine:

| Kind | Section it writes | Leaves by |
|---|---|---|
| `npc.board` (`vehicle: object_ref`, `seat = any\|driver\|gunner\|passenger`, `move = walk\|run`) | `vehicle_id`, `seat` | `done`: everybody of the role sits in that vehicle, in a seat of that kind; `failed`: the scheme's signal `no_vehicle` |
| `npc.drive` (`place: destination`, `speed` in km/h, `crew`, `arrive: bool = true`) | `path_drive` of a drawn path; for any other destination `path_goal` of a runtime path (15.4) | `done`: the way has ended, or the destination is gone; `failed`: `no_vehicle` or `no_way` |
| `npc.convoy` (`target: role_or_actor`, `gap`, `speed`) | `follow` or `follow_id` | at once, like `npc.follow` |

- `npc.drive` and `npc.convoy` name no vehicle: it is the one the role sits in, so `npc.board` comes first. A role of
  several people may ride together: who is driven arrives with who drives.
- A destination of `npc.drive` that moves leads the driver along with it: he is told nothing again, and the vehicle does not
  stop for it.
- A vehicle that is not in the world yet leaves `npc.board` waiting; one whose ref resolves is found by its id from then on.
- There is no step to get out. The next step that says something else - `npc.goto`, `npc.hold`, `npc.anim`, the end of the
  graph - stops the vehicle and gets the role out of it, because its logic is of another scheme now.
- The condition `npc_in_vehicle` (`vehicle` optional) is true while every living member of the role sits in one.

## 16. The mode's world and standing orders

### 16.1 The world kinds

`world.transition` (`changer: level_changer` or `level: level`, `open: bool`)
opens or closes one level changer or every changer on a level; an explicit open
beats every lock, the area included, and a changer it opens also makes its
destination reachable for scripted jumps. `world.area` (`level`, `include`)
grows or shrinks the playable area. `world.rule` (`rule`, `value =
keep|remove|default`) overrides one rule of the mode's world for the rest of
the game. `transition_open` (`changer`) is true while the changer lets the
player through. All of them go through `xms.world.*`; an engine without it
(`xms.world_api` absent) fails the action with a clear line instead of
pretending. The state is the engine's world blob, so it is saved with the game.
What `[world]` means and how it is enforced: MODDING.md, "World rules".

### 16.2 Standing orders

An order is what an NPC does until told otherwise: `order.guard` (a post at a
destination, or where it stands; `look` makes it a camper), `order.patrol` (a
route walked over and over, or an area wandered with rests at every stop),
`order.follow` (the player, a ref or a story id, as a companion),
`order.attack` (hostile to the player, an NPC, a squad or a community) and
`order.clear`.

- **It belongs to the NPC**, not to the quest: kept in the runtime state as
  `orders[<id>] = { kind, tag, text, path, dest, at, lvl, wander, by, applied }`,
  it outlives the quest that gave it, survives saves, and a new order replaces
  the old one. `order.clear` hands the NPC back to its own logic.
- **It is applied like a behaviour step** - a logic section handed to a stock
  scheme (walker, camper, companion) through `configure_schemes` - so combat,
  cover and danger stay the game's own. The generated file is stored in
  `db.dynamic_ltx` under `xms_ord_<id>` at once, so an NPC offline now comes
  back with the NEW order, never the one it had.
- **A behaviour graph outranks it.** While a graph holds the NPC the order
  waits (`applied = false`) and resumes the moment the graph lets go.
- **Offline, dead, not there yet:** an order to an NPC that is offline parks
  and is applied when it comes online; a dead NPC's order is forgotten;
  hostility to an NPC that is offline is set the moment it spawns.
- **After a load** `restore_early` puts the order files and their runtime paths
  back before any NPC spawns, the same way as for a step (15.5).
- **A placed NPC's own order**: `[xms_order]` in its custom data (MODDING.md)
  is adopted once per NPC - the id is remembered in the state, so a quest that
  dismissed the order is not undone by the next load. NPCs spawn before this
  runtime is up, so the world script queues them (`xms_world.on_npc_spawn` ->
  `xms_nq_behaviour.adopt_npc`).
- **No cost when unused:** the orders tick runs only while there are orders,
  instances or pending hostility.

`npc.patrol` is the behaviour-graph step of the same walk (a role instead of an
NPC reference); `order.patrol` is what a quest gives.

## Task objectives

A PDA task can hold several steps. `CGameTask` keeps a vector of `SGameTaskObjective`;
index 0 is the task itself and the steps are numbered from 1 in declaration order. Each
step carries its own title, description and map spot, so one task can cover "collect X,
collect Y, report" with a marker per step instead of needing a quest apiece.

A quest declares them under its task: `objectives = { { id = ..., title = ..., target = ..., visible = ... }, ... }`.
`task.objective_complete` / `task.objective_fail` mark one step through
`actor:set_task_state(state, task_id, index)` and leave the task itself in progress.

**`auto_complete` (task declaration, default on).** A task of steps is done when its
steps are: the step that leaves every declared objective `completed` closes the task
itself, so nothing hand-writes `task.complete` after the last one. Declare
`auto_complete = false` on the task for one that ends on something its steps do not
cover. Three things make it safe rather than surprising:

- It is hooked on `task.objective_complete` and nowhere else. `restore_objectives`
  re-applies stored step states after a load by calling `set_task_state` directly, so
  a save can never re-close the task or announce it a second time.
- The closing step sends no `updated` news of its own - the task's own **completed**
  notification is already on the way, and two toasts with the same title back to back
  read as a bug.
- It runs AFTER the node that closed the step has unwound. `impl.finish` is called
  before the node's `on_exit` (see `complete_impl`), so closing the task inline would
  point every `task.*` action in that `on_exit` at a task that is already closed; the
  rule is appended to the queue as a `call` op instead.

A **failed** step never satisfies it: the task stays open and the author decides what a
failure means. When every step is terminal and one of them failed, the runtime says so
once in the log rather than leaving a task nothing will ever close. Completing an
already completed task or step is a no-op, so a hand-written `task.complete` left in an
older graph costs nothing. `task.set_objective_target` moves one step's
marker (no target clears just that one) and `task.set_objective_text` rewrites its text.
Both stand until the task is over, a load included. How a step stands is read by
the `objective_status` condition, so a graph can branch on one step without splitting the
task into separate quests: the PDA answers, and a task that is completed or failed takes
the steps along that were still running. What the save needs of it is kept in
`qs.objectives[<task>][<objective>]`.

The PDA draws the steps itself: the task list puts one row per step under the task that
owns it (state dot, title, and the centre-on-map icon when that step has a spot of its
own), clicking a row makes it the current step and points the map at it, and hovering it
shows its description. Each step gets its own map spot when it names a target -
`CGameTask::OnArrived` creates the objectives' locations along with the task's.

**Hidden steps.** `visible = false` in the declaration hides a step
(`SGameTaskObjective::m_hidden`, `set_visible` from script): it still runs, can still be
completed and is still read by `objective_status`, it simply takes no row in the PDA and
the rows below it move up. `task.set_objective_visible` flips it at run time. What the
quest set by hand is remembered in `qs.ovis[<task>][<objective>]`.

**A step is not the task, and the callbacks say so.** The actor's `task_state` callback
carries `(task, state)`, and every script written for it - the game's own
`bind_stalker_ext.actor_on_task_callback` included - reads the second argument as the
state. Sending an objective on that same callback made a finished task announce itself as
a *new* task and left the game's own task bookkeeping never told it closed. Steps now
report on `callback.task_objective_state` (`eTaskObjectiveStateChange`, id 125) as
`(task, objective, state)`; `callback.task_state` keeps its two-argument contract whether
the task has steps or not.

**Steps do not survive a save on their own.** `CGameTask::save` writes only the task, not
its objectives vector, so a task restored from a save comes back with no steps at all
(this is the original format and stays that way - see `SAVE_COMPATIBILITY.md`). The
runtime adds them again on init (`xms_nq_task.script`, `restore_objectives`) with the
texts, the markers, the visibility and the states they had, and points the task at the
first one still running.
