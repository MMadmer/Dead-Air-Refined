# Dead Air: Refined diagnostic reports

## Purpose

The engine creates the same network-ready report format for:

- an unhandled crash, and an end of the process no code of it is told of;
- a freeze (below, "Hang reports");
- a manually selected running session.

Manual capture is available through the `session_report` console command: the game
goes on while the report is made, and the log says where it lies. Crash
capture is automatic. Reports are written to `$app_data_root$/session_reports`;
a crash before the filesystem is up writes into `session_reports` of the working
folder, or of the fs config's folder when `-fsltx` names one outside the application
folder (a config inside it changes nothing). The directory keeps no more than 10
reports and removes the oldest report only after a newer report is ready.

The main and in-game menus also expose a native bug-report form. It submits a
title, the baked product version and a description to the Refined Report Hub over HTTPS and can optionally
create and attach the same session-report ZIP. Submission runs on a
worker thread, and the report is made by the reporter, so neither a slow or unavailable
network nor a large save stalls the game loop.
The title accepts up to 200 characters and requires at least 5 non-whitespace
characters; the description accepts up to 10,000 and requires at least 20.
Both menus render `Dead Air: Refined v<version>` in the bottom-right corner
from the same native version constant used by uploads and diagnostic manifests.

After an unhandled crash or a freeze, the next startup selects the newest unhandled
`dar-report-crash-*.zip` or `dar-report-hang-*.zip` and first displays a native yes/no confirmation before
other startup dialogs. Choosing yes opens the report form with the `Отправка
crash report` caption. The crash attachment is mandatory and is the exact ZIP
that triggered the prompt. Choosing no, cancelling the form, or completing a
submission records that report as handled; failed submissions remain retryable,
and an already handled crash does not prompt again.

Public builds receive their upload credential through the ignored
`src/xrServices/BugReportSecrets.local.h` build-time header. The repository
fallback deliberately contains no credential, and report contents or
authorization headers must never be written to the engine log.

The server's address is not only the build's own (`BugReportConfig::Host`,
`SubmitPath`): at each start the game takes the services document from the
branch `remote` of the repository (`src/xrServices/RemoteConfig.cpp`, published by
`tools/remote/remote_config.py`) and its `report_host` and `report_path`, when
well formed, override the build's. The document is encrypted on GitHub and in
`appdata\remote`, and the copy the last start kept serves while GitHub is out of
reach, so a server that moves keeps the reports of released builds coming. The
log names the server each availability check asked: `[bug report] <host><path>`.

Of a report that was not sent the window says what to do about it, by the kind of the
failure (`BugReportService::Failure`); the log says in words what happened: `[bug report]
not sent: <reason>`.

## The reporter

What has failed cannot be trusted to tell of it: its heap may be broken, its locks held, its stack spent. The reports are
made by a process of their own, the reporter (`src/xrCore/Debug/Report/`, and what its system does for it in
`src/xrCore/Platform/<system>/Report/`): the game's own program started a second time with `-report_for` and the handles it
inherits. It starts beside the game's other services
(`EngineServices.cpp`, "crash reporter"), has no window, sleeps with its memory given back, and ends with the game.
A failure that finds none running starts one.

- **The shared block** (`Report/Block.h`) is memory both see. The game writes into it while it runs what a report will
  have to say of it: the renderer, the place, the activity, the load and the memory's sums, the folders and files a report
  is made of, the archives mounted and the bundles refused, and the last 256 KB of the log.
  Nothing of it is worked out in a program that has failed. The form is private to one build and may change with any.
- **A question** is a number, the kind and, of a failure, the thread, its registers and the exception. The thread that
  asks allocates nothing and takes no lock on the way, and waits for the answer, 60 seconds at most: the path of the report
  and what the log is to say. Questions are answered one at a time.
- **The reporter looks at the game from outside**: the stacks, the modules, the minidump, the map of the memory and the
  counters are read from the other process, the texts and the save from the disk. The files of a save are opened so that the
  game may replace them meanwhile, and are left out when it did.
- **The end of the game is a question too.** The system ends a process past every handler in it when a check of the
  compiler or the system finds the memory overwritten (`__fastfail`), or when a thread fails without room for a handler. The
  reporter then finds a failure's code in the exit code and nobody who had asked, and makes a crash report of what the
  block and the disk hold: the code and its name (`fast_fail`, `heap_corruption`, ...), the log to its last line, no
  stack, no `session.dmp`, `dump` and `thread_id` null. An end by the player, the console or the system's shutdown is no
  failure, nor is one with a code of the program's own.
- A heap the system finds broken is told of in the process first: a handler before all others compares every exception with
  that one code and lets the rest pass.

A program that does not call `CrashReporter::Serve` first (the tools) has no reporter: its log gets the stack and no report
is made.

### On Linux

The reporter, the block, the questions and the files of a report are the same. What differs is what the system gives:

- The two processes share memory without a name and wait for each other by descriptors that only they have.
- The kernel lets no program look into the memory of the one that started it, so the game tells of its threads itself, in the
  block: of the one that failed the registers and the addresses of its stack; of a game that hangs the same of every
  thread, each of which answers a signal without allocating or taking a lock. One that does not answer is told of by the
  call of the kernel it is held in, and by the thread whose lock it waits for.
- `session.dmp` is a minidump the reporter writes itself, of the same streams: the system, the modules, the threads with their
  registers, the failure. Debuggers for Windows and Breakpad's tools read it.
- A module has no `timestamp` but a `build_id`, and `os.distribution` names the distribution.
- The end past every handler is told of by the kernel from 6.15 on. An older one does not say how a process ended that is no
  child, and such an end makes no report there.
- A stack is named by the `.debug` files of the build, which the release keeps in `artifacts/symbols/.build-id`.

## Container

Each report is a standard Deflate ZIP named:

```text
dar-report-session-<UTC>-<random>.zip
dar-report-crash-<UTC>-<random>.zip
dar-report-hang-<UTC>-<random>.zip
```

The ZIP contains:

| Entry | Required | Contents |
| --- | --- | --- |
| `report.json` | yes | Stable machine-readable manifest |
| `session.dmp` | but for a process that ended by itself | Compact minidump without raw stack memory or data segments |
| `session.log` | when available | Last 4 MiB of the sanitized engine log |
| `user.ltx` | when available | Sanitized user configuration |
| `fsgame.ltx` | when available | Sanitized filesystem configuration |
| `save.scop` | when a save is active | Verbatim main save payload |
| `save.scoc` | when present | Verbatim script/custom save payload |
| `save.scov` | when present | Verbatim versioned project-extension payload |

`report.json` uses schema `dead-air-refined.session-report/1`. Metadata consumers
should interpret only fields they understand; the upload service preserves
unknown schemas and exposes unsupported or missing fields as absent. The optional
`save.files` array records the exact size and SHA-256 of every included save
component. The collector reads the complete save group and compares the times of its files
before and after, so a concurrent atomic save cannot mix components from two revisions.

## Hang reports

The engine's watchdog (`src/xrEngine/da_watchdog.cpp`, 1.6.2) wakes twice a second. When no frame has been started
by the main loop, drawn by the loading screen's own presenter or no shader compiled for 15 s, it has the reporter look at
the game (`CrashReporter::WriteHang`) and make a `dar-report-hang-*.zip` of type `hang`, whose `stack` is the main
thread's. A hang is offered at the next start like a crash: the player had to kill the game. One report per freeze; a
debugger or an error being reported keep it quiet; `dar_watchdog 0` turns it off. QA: `tools/qa/water/watchdog_hang.lua`.

The log explains the freeze (`! [watchdog] ...`). The threads stand still together while their registers and stacks are
copied and go on before anything is read of them, so the picture is of one moment. The main thread comes first, then
every other one by its number and name; threads that stand at the same places are told of once, with all their names.
Of each it says what it is at: that it runs, sleeps, waits for an event, for a file, for work. **A thread that waits for a
lock of the engine is said to wait for the thread that holds it**: `Lock` notes in a table who waits for which lock once
the first try failed (`lock_waits`, `src/xrCore/Threading/Lock.hpp`), and a lock knows its owner. A stack that leads
through code of no module, the scripts' machine code, is taken up again at the first address above that a call returns
to.

When no reporter runs or it does not answer, there is no report, and the watchdog tells the log itself
(`! [watchdog] no frame for 15 s: the game has stopped. No diagnostic report ...`): how long no frame has come, and what
the main thread is at with its stack, read in the game's own process (`LogStackTrace`).

A graphics card that keeps the game waiting for ten seconds, or is lost, leaves an account of its own in the log
(`! the passes the card began and did not finish`, `! the driver's account of the fault`; `vulkan-native/ARCHITECTURE.md`
section 5.5), written before the game ends. It names passes and buffers of the engine, addresses of the card's memory and
the driver's codes: nothing of the player, and no attachment the hub does not know.

## The log

A message costs the thread that says it the formatting, a lock held for a copy and that copy (`src/xrCore/log.cpp`): no
file, no memory of the heap, no console. The suite `log_bench` of the unit tests measures it, alone and among others.

- **The ring** is the last 256 KB of the log in the block the reporter sees (`CrashReporter::LogMemory`). Every byte lies
  at its number since the start of the program modulo the size, and the file is the same stream from `file_start` on. So
  the reporter adds exactly what the file lacks: no end of the program costs a line. Whoever finds the ring full of text
  nobody has taken yet takes it into the memory the console and the file are fed from, and goes on.
- **The file** is written by a thread of the log's own, at once after a rest and every 20 ms while there is something to
  say. It works before the scheduler starts, after it has stopped and while every other thread hangs. What it has written
  belongs to the system and outlives the program; `FlushLog` writes the rest on the calling thread and waits for no disk.
  `-force_flushlog` does so for every message, for tools that read the log while the game runs.
- **The console** shows the last 40000 lines, taken from the ring when it asks.
- **A line begins with its own text**: `!` and `~` are marks people and tools look for. When it was said and by whom stands
  in a line of its own before it, `[time] 83.214 s, Primary thread 5312`: the seconds since the start, the name of the
  thread and its number. The line comes when a tenth of a second has passed since the last one or another thread speaks, so
  what follows is of that thread and at most a tenth of a second later. A mark in every line would cost each of them the
  same and hide the text people and tools look for.
- `<name>.log` is the log of this run, `.bkp` that of the last one, `.bkp2` to `.bkp5` those before it. `-unique_logs`
  gives every run a name of its own, `-nolog` writes no file.

## Slow frames

A frame in play that takes more than `dar_hitch_ms` (25) and twice the usual one leaves a line in the log, and so in
every report: `* [hitch] frame N took ... ms`, then what the main thread did in it, the longest first and by name (a
model, a set of motions, a texture, a sound, a particle effect, a pipeline by its shaders, a script, a spawn, what was
destroyed, a save being taken, a file read outside all of these), what the other threads did meanwhile, how long it
waited for tasks, for the loaders and for the graphics, and how much of it nothing here names. `dar_hitches` writes the
sums per kind and the last slow frames, `dar_hitches reset` starts the account anew.

The account is `src/xrCore/Hitches.h`. Work that can hold a frame up belongs in it: `Hitches::Scope` around what is
made or read, with the name of the thing, `Hitches::Wait` around a wait. A scope costs a tenth of a microsecond, so it
goes around a load and never into a loop over triangles. Time within a nested scope counts for the nested one alone.
The Vulkan layer knows nothing of the engine and tells it through `gvk::HoldUps`.

## What a frame is made of

**The profiler** is a window of the debug mode's editor (Tools, Profiler). While it is open and records, every thread
writes the begin and the end of its zones into a ring of its own (`src/xrCore/Prof.h`), and the card's timers tell its
passes. The strip shows the times of the last 600 frames; a click on one stops the recording and opens that frame, and
"Stop at a Frame Above" does the same by itself, four frames later, when the card's passes of the slow one are known. The
view of the threads is moved by dragging, brought nearer by the wheel and set to a zone by a double click on it. The card
has a lane of its own that counts from the program's start of the frame: its clock is another one, so only lengths and
order within the lane are exact, not its place against the threads. Totals are the time of every name, with what lies
within it (whole) and without (own).

**`dar_trace [frames]`** (30, at most 120) records the next frames without the window and writes `trace_<time>.json` among
the logs; Save Trace in the window writes the frames around the open one. The file is Chrome's trace format, which
`chrome://tracing`, Perfetto and Speedscope open.

**A zone** is `const Prof::Zone zone("name");` in the scope it names; a task, a job and a loop of the scheduler are
zones by the names they are given. While nothing records it costs a load and a branch, so it may stand in the shipped program, but not in a loop over
triangles: a thread keeps 131072 events, which is what the window can look back at. The systems of the frame, the turns of
the scheduler and the updates of the objects by their classes, the hitches' scopes and waits, the brackets of
`GpuTimers` and the work of the Vulkan layer's threads (`gvk::Zones`) are zones already.

**Tuning** is the window beside it: the console's variables with their ranges, and, in the debug mode, the sections of the
composed `system.ltx`. A changed line of a section is there for whoever reads it next; an object that has read it keeps
what it read. Nothing is written to a file: the changes are copied as console commands or as a module's `.ltxp`.

Neither window holds the world: the pause, the time and the weather stay the game's while they are open
(`ide_tool::holds_world`). ImGui has a frame only while a window of it is up (`Device.imgui_frame()`).

## Stack overflows

A stack overflow is reported like any other crash. Every thread of the engine holds back 128 KB of its stack for the
handler (`xrDebug::OnThreadSpawn`). The report itself needs a few of them, as another process makes it; what follows it, the
log and the message to the player, needs the rest. A thread that has no room left even for the handler ends the process,
and the reporter tells of that. The program reserves 2 MB of address space a thread, so what is held back is not missed by
the engine's own code.

## Diagnostic coverage

The manifest records:

- product version, build commit, build ID, architecture and executable SHA-256;
- exception code, faulting module, module RVA and thread ID for crash reports;
- anonymous `module + RVA` stack frames;
- loaded module names, image sizes, timestamps and selected binary hashes;
- Windows version, CPU model, topology and supported instruction sets;
- GPU, driver version, D3D feature level and memory capacities;
- the keyboard, the mouse, the gamepads and the outputs of sound (`devices`): the kind of each, what is known of it, which is
  used, how often it is read and how old its events were when the game heard them;
- physical RAM, commit, disk space and system/session uptime;
- process memory, virtual-address layout, I/O totals, handles and thread count;
- current and aggregate CPU, I/O, FPS, frame-time and render-time load;
- current local and non-local GPU memory budget and usage;
- texture, model, sound-cache and Lua memory;
- ALife, online and pending-release object counts;
- XDB archives and loose content with safe relative names, sizes, timestamps and
  hashes for diagnostically important files (scripts and configs first, for a second
  and a half at most: the player waits meanwhile);
- the state of the installed content set.

Everything `process` and `memory` say is of the game's process, never of the reporter's.

The developer must retain the matching PDB files for public builds. The report
contains enough `build + module + RVA` information to symbolize a stack without
shipping PDB files to players.

## Content fields

Content bundles are ordinary archives, so a mounted bundle already appears as a
row in `content.archives` like any other. What that row cannot say is which
content set the installation was supposed to have and whether it actually had it,
so the `content` object of `report.json` carries four more values:

| Field | Type | Value |
| --- | --- | --- |
| `content_id` | string | The `content-id=` line of `.dead-air-x64\content-manifest.txt`. Empty when no manifest could be read. |
| `content_manifest` | boolean | Whether the mount gate found and parsed a manifest. False means the installation cannot state what content it should have. |
| `content_incomplete` | boolean | Whether `.dead-air-x64\content-incomplete.txt` exists. This is the latch that refuses to start a level. |
| `skipped_bundles` | array of strings | File names of bundle-shaped archives the mount gate refused. Empty on a healthy installation. |

`content_id` is read by a short line scan rather than the manifest parser:
a manifest the parser refuses may still name its set. The scan stops at
the first `content-id=` line or at `[bundles]`, whichever comes first. It is
therefore possible for `content_id` to be non-empty while `content_manifest` is
false, and that combination is itself diagnostic: the manifest is present but
malformed, so every bundle was refused.

The reason each bundle was refused is not in the manifest. The mount gate writes
it to the engine log, which arrives with the report as `session.log`.

The schema string `dead-air-refined.session-report/1` is unchanged. The object
gained fields, and consumers already interpret only the fields they understand.

## Privacy contract

The sender-facing report excludes:

- user and computer names;
- the names and the serial numbers of devices: a gamepad or a headset may be named after its owner;
- user profile, installation and application-data paths;
- command-line and environment contents;
- player identity outside the verbatim save payload;
- raw stack memory and module data segments;
- e-mail addresses, network addresses and credential-like configuration values.

Save attachments are included unchanged and can contain player-created data;
they are therefore not anonymous. Other text attachments preserve structure while replacing sensitive values with
markers. Module, PDB and content paths retain only safe file names or relative
content paths. The minidump keeps thread contexts and module metadata but not
raw stack pages.

The four content fields carry nothing specific to the installation that sent
them:

- `content_id` is a SHA-256 over the manifest's bundle names and hashes in
  ordinal order. Every installation on the same content set reports the same
  value, which is what makes it useful for triage and harmless for privacy. It
  is the one field copied out of a file verbatim rather than composed by the
  collector, so it is exactly as safe as the manifest: a manifest the build
  produced holds a digest, and a hand-edited one holds whatever was typed there.
- `content_manifest` and `content_incomplete` are booleans and carry nothing.
- `skipped_bundles` holds bare archive file names. The mount gate is given the
  file name with every directory component already stripped, and each name is
  then run through the same sanitizer as every other name in the report, so no
  path can reach it even when the bundle was found through an aliased root.

The archive rows the bundles add to `content.archives` follow the existing rule
for archives: file name, size and timestamp, no path.

## Go receiver contract

The receiver treats every ZIP as untrusted input without restricting its payload:

1. Limit the compressed upload to 5 MiB and the expanded total to 16 MiB.
2. Accept arbitrary entry names, nested paths, duplicates and payload types; the
   server never extracts entries to the filesystem.
3. Stream every entry once and reject invalid ZIP structure, unsupported
   compression, size mismatches or checksum failures.
4. Scan a root `report.json` on a best-effort basis when present. Missing,
   malformed, partial and unknown-schema manifests remain valid uploads.
5. Bound every scanned metadata value before storing or displaying it.
6. Derive a crash category only from a recognized `type: crash`; otherwise use
   the backward-compatible manual category.
7. Store the original ZIP unchanged so future inspection and symbolization can
   be repeated.

The current validated manual and crash reports are approximately 58-61 KiB. That
range was measured on an installation without content bundles. Every mounted
bundle adds one `content.archives` row of roughly 110 bytes before Deflate, and
the rows differ only in their hash, size and timestamp, so they compress well: a
content set in the tens of bundles moves the packed report by well under a
kilobyte, and the range above still describes it. Re-measure on a content-bearing
installation before quoting a figure, rather than adjusting this one by
arithmetic.

The upper limits leave room for a much larger real-world log while remaining
small enough for Discord transport.

## Validation

`src/tests/crash_tests.cpp` starts its own program to die in every way named above (a write to nowhere, a spent stack of the
first thread and of a worker, an abort, a fast fail, a broken heap), to freeze over a lock and to report on itself while it
runs, and reads the reports the reporter made: the kind, the exception's name, the stack, the dump, the end of the log.

The release implementation passed:

- a hidden manual report from a loaded Dead Air save;
- a real unhandled access violation in a release build;
- ZIP and JSON parsing;
- `MDMP` signature and dump SHA-256 validation;
- ASCII and UTF-16 privacy scans of every non-save ZIP entry;
- 13-to-10 report rotation while retaining the newest report;
- a CMake x64 `Release` build with warnings treated as errors.

Every entry above was recorded before the content fields existed. The privacy
scan and the size measurement have not been re-run against a content-bearing
installation. The run that matters is one with a refused bundle, so that
`skipped_bundles` is not empty: an empty array proves nothing about how a name
is sanitized.
