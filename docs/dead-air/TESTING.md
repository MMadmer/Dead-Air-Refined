# Testing

One command proves a change:

```powershell
python tools/check.py                  # the quick checks whose files changed since they passed here: a minute
python tools/check.py --build          # builds first the programs those checks run
python tools/check.py layers quests    # these, whether or not anything changed
python tools/check.py --level full     # those too that take minutes or a build of the game
python tools/check.py --level game     # those too that start the real game
python tools/check.py --list           # what there is, and what stands in its way on this machine
```

A commit takes the quick checks and the suites of what it changed, by name (`GrizzlyTests files ui`), once. All the suites
together are a check of `--level full`: they are for the runners and for a publication.

[`TEST_MATRIX.md`](TEST_MATRIX.md) lists every check with what it holds, the suites of `GrizzlyTests`, the instruments that measure
and show, and the last pass on record. It is written by the command, never by hand.

## A check

A check is a section of `tools/check/checks.ini`: what is true when it passes, the command, what the machine must have, the time it
is given and the files it depends on. The runner

- skips a quick check that passed on the very same files, and says of which commit;
- names a check this machine cannot run with the reason, and does not call that a failure. A check that found nothing to look at
  ends with the exit code 77 and is named the same way: only what was looked at is a pass;
- ends a check past its limit together with everything it started;
- runs the checks beside each other, and those that need the machine for themselves one after another at the end. A check that starts
  the game takes the stand's lock (`tools/qa/stand/StandLocks.ps1`), so two sessions never meet on the graphics card;
- leaves what a check said in `build/check/<name>.log`, and the end of it on the screen when it failed.

A new script named `Test-*`, `Check-*`, `test_*` or `check_*` needs its section, a new suite the comment at its head that says
what it holds: the check `registry` fails without them. A check enters the list once it was seen to fail on a planted fault.

What only this machine knows - the game, the stand, the archives unpacked - is said once, in `tools/local.json` by the names of
`tools/places.json`; `python tools/places.py` lists them.

## Levels

| Level | When | Holds |
| --- | --- | --- |
| `quick` | before every commit | whatever reads the sources and the data, and the suites of `GrizzlyTests` |
| `full` | before a merge, and when the part itself changed | the shaders, AddressSanitizer, the fuzzers, the measured loops, the updater and the installer |
| `game` | before a release, and when the part itself changed | the real game on the hidden desktop: modules, saves, updates |

A check of the updater, of the content or of the saves is not run again for a release that left those files alone: that is what
`reads` of its section says.

`python tools/check.py <names> --record` puts passes on record: the day and the commit go into `tools/check/passed.json` and the
matrix, from a clean working tree.

## The suites

`GrizzlyTests` holds the engine's objects without a window, a renderer or a game. A suite is a test of ctest by standing in
`src/tests/*_tests.cpp`; nothing is configured for it.

```powershell
cmake --build --preset windows-x64-dev --target GrizzlyTests
ctest --preset windows-x64-dev [-L golden] [-R "^xms$"]
```

Some suites read a game when `GRIZZLY_TESTS_GAME` in the environment names its folder - only read it -, and are skipped without
one; `tools/check.py` sets it to the place `game`. On Linux the same suites run under the preset `linux-x64-dev`.

### What must not change

Old saves, modules, scripts and settings read the names and the bytes the engine makes, so they are recorded and compared: a suite
writes down what it makes, and the golden in `src/tests/golden` is what it made in 1.7.0, or what 1.6.8 made where the head of the
suite says so. In the lists of `bindings`, `console` and `entities` new lines are welcome and a line that changed or went is a
failure; everything else is equal to the byte.

`GrizzlyTests --game <a game's folder> --record <suite>` writes the goldens anew. The difference is part of the change that made it
and is read like code.

A goldens' word that begins with `~` is a hash of floating point bits. A sine differs in its last bit from one system's library to the
other's, so such a word, and a test that compares bits (`tests::same_maths`), is held to the record under MSVC alone; everything else is
equal on both systems.

### What other programs rely on

A program that makes modules is released on its own, and a module lives longer than both. What such a program goes by - the
abilities the engine states, the C interface of `xrVoxel.dll`, the versions of the formats, the options and the lines of the log -
is listed in `tools/check/contracts.ini`, and the check `contracts` holds the sources and the built programs to it. A contract is
added to and never changed.

A rule both sides implement for themselves (which links a module may have, the order of its files, how a patch reaches the sections
that inherit a key, the exact cut of a triangle) is a file of cases under `src/tests/data/rules`: JSON, or Lua for a quest. The
suites `rules` and `services` and the quests' tests hold this side to them, and the other program reads the same files. A rule that
changes changes its cases first.

### Files from anywhere

```powershell
python tools/check.py --build suites_asan fuzz fuzz_game
python tools/qa/fuzz.py [target ...] [--seconds 60] [--program GrizzlyFuzzGame]
```

The preset `windows-x64-asan` builds with AddressSanitizer into a tree of its own, `build/asan`. The fuzzer gives a reader millions
of broken files and tells which of them made it leave its memory, ask for gigabytes or never end: `GrizzlyFuzz` holds the readers
whose modules link without the engine, `GrizzlyFuzzGame` those that need all of it, and `--list` names them. What it finds is left
in `build/fuzz/<target>/broken`; once the reader is mended the file moves to `src/tests/corpus/<target>`, and the suite `corpus`
reads it in every build from then on. The readers without a target are those that need a graphics device or a loaded level: models
and skeletons, a level's geometry and details, the entities of `all.spawn`, `.scop`.

## A run of the game

The runs a machine judges are checks of the level `game`. Those a person judges - a picture, a feel, a sound - stand in
[`TEST_RECORD.md`](TEST_RECORD.md) with what passes them and what they showed: a feature that is proven only so adds its row there.

A run passes only when the state it was made for is reached, the process answers after the load, and the log holds no new fatal
error, assertion, reader overflow or Lua failure. A fault of the content that the original x86 game has as well is written down apart
and is no regression.

Every run needs the complete content: `CLevel::StartServer` refuses a load through `ContentService::PlayBlocked()`, which lets through
`Complete` and `Verifying` alone. A run that never reaches a level because content is missing failed for that reason, not for the
engine's.

The game runs on a desktop of its own (`tools/qa/Start-HiddenDesktopProcess.ps1`), never on the author's, and with
`GRIZZLY_UNATTENDED=1`: an error is a line and an exit code, not a window. One start is one scenario.

## The runners

`.github/workflows/check.yml` runs the same command on machines whose equipment is known, so that nothing is passed over there:
`--has <needs>` takes the checks that need no more than this (`tools/check/needs.py`), and one that did not run is a failure.

| Job | When | Runs |
| --- | --- | --- |
| Sources | every push and pull request | whether a clone gets every submodule, and the quick checks that need no build, on Linux |
| Windows | every push and pull request | the Dev build of the tests and of the tools, and every quick check |
| Linux | every push and pull request | the same suites, built by clang |
| Sanitizer | every night | the suites and the fuzzers under AddressSanitizer |
| Debug | every week | the suites with every assertion of the engine |
| Release | a tag, or by hand | the game in Release without a profile, and the suites again. Nothing is published |

A runner builds from a clone, and a clone takes the submodules from the servers: a pinned revision that is on no server, or a file
left in `patches/`, stops every job that builds. The check `submodules` (DEPENDENCIES.md) names both. Until it passes and one run of
the workflow has passed after it, the runners prove nothing.

A rule of the branch `main` on GitHub that asks for the first three makes them binding. No runner has the game: what reads one is
skipped there and proven on the author's machine. What a runner says is had here by the same line of the workflow, before anything
is pushed.

Both compilers are pinned: `tools/build/toolset.txt` names the one of MSVC for every script that starts it, the preset `linux-x64`
the one of clang.
