# Lua runtime: collector, JIT and luabind

The scripts of Dead Air and of every mod run on LuaJIT through luabind. None of the changes below alters what a script
sees: the same functions, the same objects, the same `collectgarbage()`. They change how much of a frame the runtime
itself takes, and above all how evenly.

## Where the time went

On the lamp hall of `light_test` at night the game thread spent 19 % of its Lua time in the collector, about 1.3 ms a
frame, and still stalled: one frame of 37 to 47 ms in three seconds out of four. Two things caused it.

- `CLevel::script_gc` forced a step of 100 KB every frame (`lua_gcstep 100`) against roughly 60 KB the scripts
  allocate. A cycle never ended: every live object was marked over and over.
- Each cycle closes with LuaJIT's atomic phase, which cannot be split. Most of it was `lj_gc_separateudata`, a walk over
  every userdata alive to find the ones to finalize, and every object luabind hands to a script is a userdata with a
  finalizer: each `vector()`, each position a function returns, each handle of a game object. A play session drops
  about 300,000 of them in half a minute, and each was walked twice, marked, finalized by a call through the VM and
  freed a cycle later.

## The collector's pace

`CScriptEngine::pace_garbage_collector` replaces the forced step. The `lua_gcstep` console command is still accepted
with its range (user.ltx carries it, a mod may set it), but it forces nothing: the saved default would bring the step
back on every start. The
collector runs on the scripts' allocations alone, as LuaJIT intends, and a cycle starts once the heap has grown by a
headroom past what the last cycle left: the heap's size, 64 MB at least and 256 MB at most, never more than half the
low arena still free (without `LJ_GC64` every state lives in its 1.5 GB). The heap therefore saws between the live
data and about twice that, 40 and 90 MB on the test save, and comes back to the live size after every cycle. A script
that sets its own pause (`collectgarbage("setpause", n)`) keeps it: the engine notices the value changed under it,
puts it back and stops pacing that state.

`lua_gc_method` still switches to the other modes (`gc_disable`, `gc_timeout`, `gc_full`); `gc_step` is the pacing.

## A frame budget

A cycle under way gets a millisecond of a frame, and first of all of the time the frame waits anyway. The primary thread
waits for the card, at the start of a frame, and for the frame limit, at its end: `Device.spare_time`
(`src/xrEngine/Frame/SpareTime.h`) holds half of what the shorter of the last two frames waited, what was done in place of
waiting included. In the End phase, when nothing else runs and no script does, `luaJIT_gcspare(L, usec)` makes the
steps of a cycle that is under way or due for as long; the atomic phase, which is one piece, mostly falls there.

What the spare time lacks of the millisecond is left to the collector's implicit steps, those an allocation triggers:
`luaJIT_gcframe(L, usec)` is told of it once a frame. A frame that waits for nothing leaves them all of it, one that
waits long enough a single step. They stop for the frame once they have taken that long, and the rest of the cycle goes
on in the next frames.
Without it the work landed in whichever frame allocated most: the JIT counts a full step for every allocation of a
trace, and a loop over the NPCs could run a dozen milliseconds of sweep in one frame. Two things are never held back:
`lua_gc()` requests (`collectgarbage("step")`, `"collect"`, the timeout mode), and a heap that has grown past half
the headroom again over the cycle's threshold, so a collector that cannot keep up within the budget catches up at
once instead of letting the heap run away. A budget that is not renewed lapses after a quarter of a second.

## Userdata without finalizers

luabind decides, when it creates an instance, whether destroying it would do anything:

- the holder is a raw pointer the instance does not own (every game object, every `level.object_by_id()`), or a value
  with a trivial destructor (`vector`, `CTime`, flags), and
- it lies inline in the instance (the buffer grew from 32 to 48 bytes, so pointer holders fit and no longer cost a heap
  block of their own), and
- the class is a C++ class, not one a script derived (those may have `__finalize`).

Such an instance leaves LuaJIT's userdata list at birth (`luaJIT_udata_nofinalize`): it is freed by the sweep like a
table, without a finalizer and without the atomic phase ever looking at it. A small trivial value a script constructs
(`vector()`) is built inside the instance instead of on the heap behind an owning pointer: one allocation instead of
three. The objects an instance keeps alive (`dependency`, `return_ref` policies) moved from a registry reference,
which only a finalizer could release, into the instance's own uservalue table, under keys no script can make.

Of the 300,000 finalizers a cycle about 3,000 are left: owned objects such as UI windows, ini files and patrols.

## Marked userdata set aside

Nothing turns a userdata white again within a cycle, so one already marked is certain to survive it. Once propagation
has run dry, the collector moves the marked userdata to a list of their own, 40 at a time, and the atomic phase walks
only the rest. The list goes back at the end of the atomic phase, before a full collection that catches a cycle in the
middle, and at `lua_close`, which finalizes every userdata.

## JIT limits

LuaJIT's defaults (1000 traces, 512 KB of machine code) are sized for small programs. The game keeps about 3,100 traces
alive after a minute; with the defaults the cache filled, was flushed whole and recompiled. The engine starts the JIT
with `maxtrace=8000`, `maxmcode=16384` and `sizemcode=256`; on the test save no flush happens and six traces abort in
ten seconds.

## luabind lookups

Every instance luabind returns looked its class up in the registry by name: a string hashed per call. The class maps
are now also stored under keys of their own addresses. `destroy_instance` finds `__finalize` directly while the
metatable's `__index` is luabind's own, instead of going through the VM.

## Instance members without the call

A luabind instance keeps its members in its environment table: the class table at first, a table of its own (whose
metatable is the class table) once a script stores a member on it. Its `__index` and `__newindex` are C functions that
read the environment raw, then the environment's metatable raw, and call a property's getter or setter. Every
`self.x` was therefore a C call with a dozen API calls in it, and in a trace it was worse: a metamethod call into C
cannot be compiled, so the trace ended at the first member of an instance, and the binders and evaluators ran
interpreted.

luabind now names these functions to LuaJIT (`luaJIT_udata_fastindex`), and LuaJIT
does the same lookup itself:

- The interpreter (`lj_meta_tget`, `lj_meta_tset`) reads and stores a member directly. The metamethod still runs for a
  property's setter and for the first member stored on an instance that has no table of its own yet. The getter of a
  property a C++ class registers (`class_::property`, `def_readonly`, `def_readwrite`) is called directly, with the
  instance and the key: luabind makes it a function of one overload, which ignores the arguments past its own, and
  marks the property so (a third upvalue). The `dependency` and `return_reference_to` policies find the result at the
  top of the stack, so a member of a class type (`matrix.c`, `Fbox.min`) still keeps its owner alive. A property a
  script makes with `property()` still goes through `__index`.
- The JIT compiles a member as raw table accesses: the instance's environment (`IRFL_UDATA_ENV`), its metatable and the
  key, guarded so that a changed metamethod, a table of its own appearing, or a property taking the member's place
  leaves the trace. A trace no longer ends at a member. A property's getter is recorded as the call the interpreter
  makes; a call into C from a metamethod still ends the trace there.

Nothing a script can observe changes: the lookups are the functions' own, in the same order, with the same errors.
`tools/qa/water/udfast.lua` holds the members, the methods, the properties and a member stored on an engine object to
the values plain tables give, compiled and interpreted, counts the calls a read costs, and wants every owner of a
`matrix.c` alive after a collection.

## Calls into C++

What a script pays for a call into the engine is luabind's glue around the C++ function, and the glue is cheaper now:

- Every argument of a class type asks whether the value is a luabind instance. That was four API calls (the userdata,
  its metatable, the function at [1], a pop); LuaJIT answers it in one (`luaJIT_udata_instance`).
- A C++ object luabind hands out is found among the classes by its type. The lookup hashed the type's name every time;
  it finds the type by the address of its `type_info` first now.
- `self.object` of an evaluator, an action, a planner and a binder kept the evaluator alive from the game object it
  returned (the `dependency` policy every member of a class type gets): a table of its own for every userdata, made
  on every read. The game object does not belong to them, and the policy is off for these four.
- `ini_file` copied every section of the file it opened (the parse is cached) and indexed the copies, on every
  `ini_file()`. It reads the cached parse itself now, and copies it the first time it writes.
- Every exported function carried a dispatcher of its own: the walk over the overloads, the count of candidates, the
  handler of an exception, the text of the signature. They were four megabytes of the same machine code and kept the
  processor's instruction cache busy. One dispatcher serves them all now, and a function keeps only what differs: how its
  arguments match, how it is called, the types its signature names. What a script sees is the same: the overload chosen,
  the text of a refusal, a single overload that runs whatever its arguments match.
- A virtual function of a server object (`STATE_Write`, `on_spawn`, `can_switch_online` and the rest of the wrappers of
  `ScriptExportMacros.hpp`) went through the virtual machine whenever the object was of a script class, though most of the
  game's classes leave the function alone or hand its arguments on with one line (`cse_alife_item.STATE_Write(self,
  packet)`). A call that ends in the C++ class's own function goes there directly now (`script_method.hpp`). Whether it
  does is read from the tables of the virtual machine on every call: the function the object, its class and each class it
  is handed on to have at that moment, and the instructions of a function that hands on. So a mod that replaces the
  function at any time - in the object, in a class of its own or in the C++ class - is called as before, and so is every
  function that does anything else than hand its arguments on. The question may be asked on any thread while the virtual
  machine rests, which is how a save writes the world on all of them (`SAVE_COMPATIBILITY.md`, "Capture and commit").
  What it has learned of a machine - the names as that machine keeps them, its classes, the ones a script has written
  into - lives in the registry of the machine and ends with it: the renderer runs a machine of its own beside the game's.
  (The suite `script_method` of `src/tests` holds the cases.)

## Calls into the scripts

- **What the scripts listen to on an object** (`set_callback`, `ObjectCallbacks`) is told only to a listener, and what it
  is told is made only for one: `if (const auto& listener = object.callback(type)) listener(...)`. Most hits, items and
  steps have none, and a question for a type nobody has set is one test of a bit. A callback keeps its place for the life
  of the object, so a handler may set and clear others, its own among them, while it runs. (The suite `object_callbacks`
  holds the cases.)
- **A function a script class overrides** (`call_script_method<"update">(*this, delta)`, `script_call.hpp`) is found by
  the tables themselves: the object by its number, the function by a name that is interned once for the life of the
  machine, in the object's own table and then in its class's. luabind's `call_member` interned the name twice for a
  call and went through the metamethod of the instance and the registry four times. The function found is the one a
  script would find at that moment. The wrappers of the engine's classes use it; the edges of a planner's search
  (`weight`), planners inside planners and script windows, which hardly any script overrides, end in the C++ function
  without the virtual machine.
- **A protected call** gets its error handler from a fixed place of the machine's registry. The renderer's shader scripts
  run in a machine of their own, and every callback of a machine finds its engine in the place beside it.
- **A function named by a string** (`functor("bind_stalker.actor_init", f)`) is one lookup in its script's table; it was
  a walk over the table that compared the names, thousands of them in `_G`. What is called every frame is a
  `CScriptFunction`, which keeps the names interned as well.

## Global misses

Reading a global that does not exist asks `_G`'s `__index`, which looks for a script of that name. The engine
remembered only the last name that had none, so two optional globals checked in turn searched the file system every
time. It remembers every such name now (4,096 at most) while the file system knows no new file
(`CLocatorAPI::files_added`): a script that appears later, from a rescan or a mounted module, is found.

## LuaJIT update

LuaJIT is upstream v2.1 `b82d612f` (2026-11-28) with the Dead Air changes merged on top (`DEPENDENCIES.md`). The CMake
wrapper now rebuilds `buildvm` whenever a LuaJIT header changes: the VM's assembly bakes in the offsets of `lj_obj.h`,
and a stale `buildvm` left a VM reading the old layout.

## Measurements

`light_test` at night, 2560x1440, paired runs against the previous build.

| | Before | Pacing only | Now |
| --- | --- | --- | --- |
| Collector, game thread | 1.3 ms a frame | 0.35-0.7 ms | 0.0-0.4 ms |
| Atomic phase | 14 ms every 1.3 s | 16-47 ms every 15 s | 3 ms every 25 s |
| Finalizers a cycle | - | 300,000 | 3,000 |
| R6: frames over 30 ms | in 32 of 44 s | - | in 0 of 44 s |
| R6: worst frame | 45.6 ms | - | 27.5 ms |
| R6: frame rate | 61.4 | - | 65.8 |

DX12 (R5) went from 64.4 to 67.7 and DX11 (R4) from 76.8 to 80.6 with the pacing alone. A save and a load (the state
closed with every finalizer, a new one opened) run without a script error.

Instance members without the call, Escape from a save, R6, 20 s profiles of the game thread
(`tools/qa/optimization/Run-Profile.ps1`), and the reads of `udfast.lua`:

| | Before | Members | Members and getters |
| --- | --- | --- | --- |
| Frame rate | 96.5 | 103.8 | 107.9-108.4 |
| Lua in the game thread | - | 14.7 % | 13.3-14.0 % |
| A member read, interpreted / compiled | 38 / 29 ns | 13 / 2 ns | 13 / 2 ns |
| A property read (`vector.x`), interpreted / compiled | 79 / 70 ns | 79 / 70 ns | 44 / 38 ns |
| Calls a property read costs | 3 | 3 | 2 |

`get_instance_value` fell from three quarters of the table lookups' time to 0.8 % of the thread. A save and a load
with the new lookups run without a script error.

Calls into C++, the same save in clear weather held by the profile (`Run-Profile.ps1 -Weather`; a save loads in a
random weather, and the sun alone moves the frame rate more than any of this):

| | Before | After (two runs) |
| --- | --- | --- |
| Lua in the game thread, a frame | 1.48 ms | 1.30-1.32 ms |
| `ini_file()` construction | 0.8 % of the thread | below 0.1 % |
| `add_dependency` | 0.7 % | - |
| Frame rate | 77.9 | 76.4-78.6 |

The frame rate in this scene is bound by the GPU and moves by two frames between runs of one build: the game
thread's saving is the Lua line.

## What a mod may notice

- `lua_gcstep` takes and reports its value as before, but no longer forces a step and is not saved.
- In protected mode, `ini_file:set_readonly(false)` on a file the script may not write keeps the edits in memory and
  does not save them when the object is collected (the refusal is logged, as `save_as` and `save_at_end` are).
- `system_ini()`, `game_ini()` and `grizzly_ini()` made writable keep the engine's config as it is instead of reading
  it again unpatched under the engine; `save_as` on one of them writes the file as written, without what modules
  patch of it. What a script writes into `system_ini()` holds for whoever asks the engine for that section next: an
  object made afterwards, the ammunition and the attachments of a weapon in use. The numbers a weapon shoots by are taken
  when it is loaded or upgraded.
- `collectgarbage("count")` reports a heap that grows and falls back in a saw instead of a flat line; the live part
  (the heap right after a cycle) is what it was.
- Userdata die in a slightly different order within a cycle once some were set aside. Finalizers of luabind objects do
  not depend on each other's order.
- A metatable with `__gc` set on a luabind object of a trivial class through `debug.setmetatable` is not honoured.
- The engine alone holds the relations of factions and people. The copy of them which `game_relations` kept in the save of the
  player (`rel_<faction>_to_<faction>`) and put back every half a minute is taken over once at the load of an older save and
  erased; `save_actor_relations` and `load_actor_relations` stay callable. `relation_registry.reset()` returns to the relations
  of the config with nothing that has happened since, `first_community_relation(from, to)` is the config's number for two
  communities, `relation_type(attitude)` is what the engine makes of an attitude (`game_object.friend`, `neutral` or
  `enemy`), `rank_name(rank)` and `reputation_name(reputation)` are the names of the steps they stand on, and
  `forget_people(community)` drops what its people think of others and others of them.
  `dead_air_x64_relations.reset()` and `reset_faction(name)` return to what the game began with, which its save remembers
  from the end of the first update of the player (a save without it: `dead_air_x64_relations.ltx`); the tab "Relations" of
  the debug menu is made of them.
- `game_relations.FRIENDS`, `NEUTRALS` and `ENEMIES` are `goodwill_friend`, `goodwill_neutal` and `goodwill_enemy` of
  `[game_relations]`, and the words `"friend"`, `"neutral"`, `"enemy"` given to `set_npcs_relation` or
  `squad:set_squad_relation` mean the same numbers.
- What a squad is to the player (`get_squad_goodwill_to_actor`, `is_squad_enemy_to_actor`) is what the first of its people
  alive takes him for; `squad.relationship` is what its people begin with. Its sympathy is `squad.sympathy`, and whoever of
  it comes online takes it from there; a number a script puts into `db.goodwill.sympathy[id]` goes before it until that
  person is removed.
- The simulation board lists a squad at the terrain of its `smart_id` and nowhere else, as soon as the squad sets out
  (`dead_air_x64_squad_lists`). `SIMBOARD.smarts[id].population` is counted from the list when it is asked: a number written
  there is not kept.
- `squad.player_id` follows the people of the squad when a script gives them another faction (`set_character_community`), and
  is that of its section again when they are back.
- A squad of `axr_companions.companion_squads` is one of companions with all of its people, online or not:
  `add_task_companion` and `remove_task_companion` mark those who are away as well, and people of a task take none of the
  places of `max_actor_squad_size`.
- `relation_registry.community_relation`, `community_goodwill`, `set_community_relation`, `set_community_goodwill`
  and `change_community_goodwill` asked about a community the game has not (a name a script made from somebody
  else's data, an empty one, `nil`) no longer stop the game: the name is said once in the log, a question is
  answered as neutral (0) and a change is not made. A script that reacts to a death by asking the relation of
  everyone around used to end the game on the first character with such a community.
