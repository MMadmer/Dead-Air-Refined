# Dead Air: Refined automatic updates

## Release contract

Each published version uses one GitHub Release whose tag is a strict Semantic
Version in `MAJOR.MINOR.PATCH` form. The release contains these assets:

- `Dead-Air-Refined-MAJOR.MINOR.PATCH-Setup.exe` for the recommended guided
  installation;
- `Dead-Air-Refined-MAJOR.MINOR.PATCH-Update.zip` — the complete runtime
  payload, for manual extraction and as the source of every update: a client
  from 1.6.0 on reads only the files it lacks out of it by HTTP range (see
  *Delta updates* below), whatever version it is on. It deliberately carries no
  content bundles. The name is fixed for the whole 1.x line: it is the one
  asset every client since 1.0 looks for, and a release without it is
  invisible to every installation in the field (a rename to `Setup_Manual.zip`
  was tried and reverted for exactly that reason);
- `Dead-Air-Refined-MAJOR.MINOR.PATCH-Update.pack` — from 1.7.0 on: the same
  files compressed for an update - patches from the releases before, chunks,
  files packed whole (*The update pack* below). An addition: a client before
  1.7.0 does not know the name, a release without the pack is updated to out of
  its archive, and a release may lose it without breaking anybody;
- `Dead-Air-Refined-MAJOR.MINOR.PATCH-Update_Patch.zip` — **1.6.0 only**. The
  files that differ from the previous release, for the clients 1.4.0-1.5.0:
  they cannot read the full archive by range and take a patch only when it was
  cut against the version they run. From 1.6.1 on no patch is published - the
  clients that would need one no longer exist on the 1.6 line, and every newer
  client builds its own;
- `Dead-Air-Refined-MAJOR.MINOR.PATCH-Linux.tar.gz` — from 1.7.0 on: the package
  for Linux ([`LINUX.md`](LINUX.md)), for the installation;
- `Dead-Air-Refined-MAJOR.MINOR.PATCH-Linux-Update.zip` and `-Linux-Update.pack` —
  from 1.7.0 on: for Linux what `Update.zip` and `Update.pack` are for Windows, of
  the same forms. The game there looks for these names, and a release without the
  first is not offered to it. What follows holds for both systems; where they
  differ it says so (*On Linux* below);
- `Dead-Air-Refined-MAJOR.MINOR.PATCH-content-manifest.txt` — the content
  manifest of that version: the same file the payload installs as
  `.dead-air-x64\content-manifest.txt`. It is published on its own so a player
  or a tool can read which content bundles a version pins without installing
  it. The game downloads it for one purpose only: once the update archive is in
  hand, `prefetch_content` (UpdateService.cpp) reads the target version's
  manifest (GitHub digest checked, content-id recomputed), plans what the
  installed content lacks - deltas included - and stages it into
  `content-cache\` before the update is armed, so the restart is one rename and
  not another download. Nothing is installed from it: the commit after the
  restart works from the manifest the payload put under `.dead-air-x64\`, and
  no manifest path is ever accepted from outside the installation.

The game reads the public release list for
`MMadmer/Dead-Air-Refined`. Drafts, prereleases, malformed tags and releases
without a usable full archive are ignored. No separate release is required
for the installer: GitHub Releases support multiple assets under one tag.

A game release is publishable only once the content release its manifest names
is already published. That is a publishing obligation, not something the client
can check: the client trusts the installed manifest and, if the assets are not
there yet, simply fails to fetch them. See the release runbook below.

Every archive must have a non-zero size and a GitHub-provided SHA-256 digest.
The full archive contains the same installed runtime payload as the setup
program, including the updater, maintenance program and uninstaller launcher.
Neither of them contains content bundles.

The release description follows the bilingual template in `PROJECT_RULES.md`:
a block for each language under a heading with its code in capitals (`## EN`,
`## RU`, `## PT-BR`), and in it the list under `## Changes` or `## Изменения`.
Only bullet items of that list are shown by the client; installation
instructions and the other languages are never included in the update dialog.

Each language block may also carry an optional `## Theme` / `## Тема` section
holding one short line — the headline of the release. The dialogs print it in
bold above the change list; a release without the section simply has no such
line. Only the first non-empty line is read, a bullet list there is ignored,
and anything longer than 256 bytes is dropped. The section is a 1.4.0 feature
and is off limits while 1.3.x clients are still updating: their parser treats
any `## ` heading between the language heading and `## Changes` as the end of
the block and shows no changes at all. The 1.4.0 release body had its theme
sections removed by hand for exactly that reason. If a theme is ever published
in the 1.x line, it must follow the change list, which both parsers accept.

References:

- [GitHub REST API for releases](https://docs.github.com/en/rest/releases/releases)
- [GitHub REST API for release assets](https://docs.github.com/en/rest/releases/assets)
- [About GitHub Releases](https://docs.github.com/en/repositories/releasing-projects-on-github/about-releases)

## Client behavior

The check starts once per game process after the main menu has initialized. An
empty release list, a network error or the absence of a valid newer release does
not open a dialog and does not block the menu. Updates inside the installed
major line are always checked — those are the ones a player is expected to take,
so there is no switch that turns them off.

The ordinary offer is confined to that major line: a build on 1.9.0 is offered
1.9.1 and 1.12.0, never 2.x. Crossing a major is not an update — saves and mods
do not carry over — so a release from a higher major line is announced by its own
dialog, which links to the release page and asks the player to install it into a
separate folder, leaving the current build in place. That notice is decided
independently of the ordinary offer and both can be pending at once: the notice
comes first, the update dialog behind it, and it reappears on every launch whose
check succeeds.

Only that notice can be switched off, by the checkbox inside it or by
`Уведомлять о крупных версиях` in the Game options — one setting, backed by the
`dar_major_update_notice` console command and persisted in `user.ltx` like any
other. With it off the check still runs and still offers updates within the
installed major line.

The client fetches what differs (below) whenever it can: the changes of the
files this installation does not hold as the release wants them. It takes the
whole archive instead when the archive cannot be read by range, when the delta
would be most of it anyway (90 % or more), or when the applier refused a patch
for this version before. The applier verifies the result either way; a patch
that does not fit is refused without touching the installation, and the refusal
is recorded in `.dead-air-x64/patch-rejected.txt` so the client falls back to
the full archive rather than offering the same patch again.

When a newer version is available, the native C++ dialog displays the installed
version, available version, download size and the release changes in a scroll
view. The size is the whole wait: the update - the delta, when there is one -
plus the content the new version adds, which is fetched before the update is
armed (see *Content and the update*). The changes are those of the block with the
code of the language in use (`code` of its `language.ltx`, [`LOCALIZATION.md`](LOCALIZATION.md)),
then of the languages that stand in for it. Declining the offer dismisses it until the next game launch.
During download, the dialog displays transferred and total mebibytes together
with a progress bar that the update and its content fill together. Installation
remains unavailable until everything downloaded has passed its verification:
the full archive its size and SHA-256 digest, a delta every file it carries.

## Delta updates

The distance between the installed version and the released one does not matter:
one version behind or ten, a download is what really differs, inside the files
and not whole files. `EngineUpdate` (`src/xrContentSync/EngineUpdate.h`) does it
over `UpdateFiles`, which chooses, fetches and makes the files of a module's update too
([MOD_UPDATES.md](MOD_UPDATES.md) 3.2), in two steps, and everything it is told on the way is checked against one thing,
the manifest inside the release's archive.

**Prepare**, during the update check. The end of `Update.zip` - the end of
central directory record, then the central directory, ZIP64 included - is read
with HTTP `Range` requests; so is the record of `update-manifest.txt`, which is
unpacked and checked against its archive CRC. Every row of that manifest is
compared with the installation by size and SHA-256 - nothing installed is taken
on trust - and what differs or is missing is to be made. An installed file of
another size is read only when the release has an update pack: then a patch may
start from it. The archive has to
describe itself the way the applier needs it to: every manifest row present in
the directory at its declared size, no encrypted entry, nothing packed other than
stored or deflated, nothing past 4 GiB. Anything else, and the client takes the
whole archive. Then the index of the update pack is read, and for each file the
cheapest way is taken:

| Way | Taken from | When |
| --- | --- | --- |
| A copy | the installation | the same content is installed under another path |
| A patch, or a chain of them | the pack, and the packs of older releases it names | the installed file is a revision some release shipped |
| Chunks | the pack | a large file nobody published in this state: a damaged or changed one |
| The file packed whole | the pack | anything else; Zstandard at its strongest |
| The archive's record | `Update.zip` | no pack, or a pack without the file |

A way costs its bytes and 16 KiB for every request of its own, so a file in one
piece wins over a chain of crumbs. Bytes that are in the cache already cost
nothing. The total is the size the dialog shows.

**Build**, when the player accepts. The ranges are fetched, several connections at
a time, those less than 16 KiB apart in one request, and each file is made and
checked against the manifest's SHA-256. A file that does not come out of the pack
is taken from the archive's record. A pack that is not to be had - it is gone,
refused (403, 5xx) or of another size - has its files planned again without it;
only what the release itself does not give ends the download. The files are written into a patch archive of schema
`/2` (see *Archive manifest*) with `base=` the installed version, whose SHA-256 is
handed to the updater as its `--digest`. The installed updater applies it exactly
as it would a published patch, which is the point: the applier, its verification,
its rollback and its refusal marker are the ones every release since 1.4.0 has
exercised.

**Nothing is fetched twice.** Every byte that arrives is kept in
`.dead-air-x64\update-cache\<version>\` (`RangeStore`): beside each asset's
`.data`, a `.ranges` list says which bytes of it these are, written down once a
megabyte. A dropped connection goes on at the byte it stopped at; a game that was
closed, killed or lost its power goes on from there at the next check, whose
dialog then shows what is left. The storage URL a request was redirected to is
reused for the next ones and dropped when it refuses. Five attempts in a row that
bring nothing end the download and keep what is there. The whole archive resumes
the same way; what was fetched of it is removed as soon as the archive is written
and checked. Before the download the free space is compared with what the bytes
still to come and the patch archive - or the whole archive twice - will take, and
again before a delta that failed gives way to the whole archive: without the room
nothing is fetched, and the window says how much is needed and how much is free.
Content of the new version that has no room beside the update is left to the start
after it. The check that finds another version, or none, empties the folder.

### The update pack

A binary file read by range (`src/xrContentSync/UpdatePack.h` holds the exact
layout): a head, an index of lines packed with Zstandard, and records.

- `file <sha256> <size>` names a file by its content, and the lines after it say
  how it is made: `whole` (a frame unpacked as it is read, of a window of 128 MB at
  most), `image` (a patch between two builds of a program),
  `bytes` (a frame made with the older file as its dictionary) and `chunks` (a
  table in the terms of `CONTENT_BUNDLES.md`, *Packs and chunk maps*, with a frame per
  chunk).
- `source <tag> <asset> <size>` says that the lines after it lie in the pack of
  another release of the same repository. That is how a pack stays small and any
  version still finds its way: it holds patches from the last few releases
  (`-PackBases`, 3) and names what older packs hold.
- A line that starts with any other word is skipped, so a later pack may know more
  ways. The first line is `pack 1`; the number rises only for a pack that a client
  of today must not read, and that client then takes the archive.

**A patch between programs** (`ImagePatch.h`) is made of what a linker does. The
new build's machine code is compared with the old one's with the addresses taken
out of both, instruction by instruction; what is sent is the instructions that
changed, and of the addresses only those that a table of moved places does not
foretell. The relocation table is not sent at all: it follows from the rest. A
rebuilt library whose every address moved costs a few per cent of its size, where
a general patch costs a fifth.

The pack is never trusted. It is not signed and needs no signature: what comes out
of it is the file the release's own manifest names, or it is thrown away. It is
checked before it is published: `GrizzlyDelta --check-pack` makes every file with
the client's own code.

What an update fetches, measured on 24.12.2026 with builds of the game (the
archives of 1.6.7, 1.6.8, 1.7.0 are 247 to 256 MB; *before* is what a client of
1.6 fetches):

| Update | Before | Now |
| --- | --- | --- |
| A small fix: the rebuilt `xrEngine.exe` of 1.7.0, 26 692 096 bytes | 11 706 776 | 256 952 |
| The same in 1.6: one rebuilt `xrGame.dll` (*) | 6 563 342 | 141 464 |
| A release's worth of changes in it (*) | 6 562 854 | 2 648 666 |
| Both at once, by a chain of two patches (*) | 6 563 342 | 2 790 130 |
| 1.6.x to 1.7.0: the engine as one program, new graphics libraries, 15 of 54 files | about 69 300 000 | 18 860 033 |

(*) Measured with the library the game's code was before 1.7.0. Since then the whole
engine is one `xrEngine.exe`, so a fix is a patch of that file: the first row, two builds
of one day that differ by a changed rule of the particles and its place in the program.

The check itself reads some 33 KB more: the ends of the two files. The packs were
7.6, 5.1 and 63.9 MB.

Two other dialogs outrank the update offer, in this order. The main menu tries
the content repair dialog first, the unhandled-crash report prompt second, and
reaches the update dialog only when neither is showing: an installation that
cannot load a level has nothing useful to say about updates or crash reports,
and a crash that has not been reported yet is worth more than an offer that
will still be there next launch. The update check itself keeps running to
completion in the background; only its dialog waits.

The version comparison uses the product version compiled into the engine. The
updater does not modify or infer that version independently.

## Mod opt-out

Mods can take the installation out of the update flow entirely by declaring themselves in
`[auto_update_opt_out]` (in `configs/dead_air_x64_mod_opt_out.ltx` or in `system.ltx` via an
XMS `.ltxp` patch), or by calling `main_menu.disable_auto_update("<name>")` from Lua. The
check then never starts, the bug report menu entry disappears, and the menu shows
`Автообновление отключено модами:` followed by the declared names. See
`docs/dead-air/MODDING.md` for the full contract.

An engine started on another fs config (`-fsltx` naming a file outside its folder,
`CONTENT_BUNDLES.md`, "A game on another fs config") only reads the installation, so
it does not start the check either ("Update check skipped: the game runs on another
fs config"); the installation updates when it is started on its own.

The opt-out covers the update check and the bug report, and nothing else.
Content verification, the content latch and the repair path are outside it —
`ContentService::StartVerify()` runs beside `UpdateService::StartCheck()`
unconditionally. A modded installation is the one most likely to be missing
content, and a mod must not be able to grant itself a content opt-out.

## Update application

The game takes the name every updater of the installation holds (`Local\DeadAirRefined.Update`),
copies the external updater into the version-specific cache, starts it with that name in its hands
(`UpdaterProgram`) and exits. Two programs therefore never prepare one updater. The updater then:

1. waits for the game process to finish, and puts back what an update before
   this one left half done (*One step or none* below);
2. validates the downloaded archive and every entry in `update-manifest.txt`;
3. rejects absolute paths, parent traversal, duplicate paths, more than 1024
   files and more than 1 GiB of expanded size;
4. takes a `refined-version` snapshot of the managed file set - hard links, as
   files are only ever replaced by a rename; copies on a volume without them and
   for the service folder, whose files the maintenance program writes in place.
   Copies and lists go through to the disk, and `complete.txt`, written last, says
   how many names the lists hold; then it writes the journal that names the snapshot;
5. applies the payload with atomic file replacement, then deletes the files in
   the snapshot scope that the incoming manifest does not name, and the folders
   they were the last ones in;
6. refreshes the installed maintenance program and uninstaller metadata;
7. deletes the journal: the update is done; commits content, when the command
   line carried `--content-commit`;
8. deletes the snapshot;
9. starts a cleanup instance, removes the downloaded cache and restarts the
   original game command line. The cache holds programs that ran a moment
   earlier, and a real-time scanner still reading one is the usual reason it
   will not go at once: removal is tried for five seconds, and a cache that
   still will not go is left behind rather than costing the player the restart;
   the next update check sweeps it.

A patch the applier refuses - unreadable, not matching its manifest, or cut
against files this installation does not hold - is recorded in
`patch-rejected.txt` whether it was published or written by the client, and the
next check takes the full archive for that version.

If payload application, the maintenance pass or the consistency check after it
fails, the saved snapshot is restored. On success the snapshot is deleted. It
is the transaction rollback for this one update — not a retained version and
not a rollback target. Nothing read it afterwards and nothing pruned it, so
`backups\` used to grow by the whole managed set on every single update.

The steps 2 to 5 and 7, the snapshot and the recovery are one code for both systems
(`src/xrContentSync/UpdateApply.h`, `UpdateArchive.h`).

### On Linux

The updater is `dead-air-setup` of the installation, copied into the cache as `apply-update`. It takes the same command line. Its
list of the managed files is `.dead-air-x64/linux-files.txt`, a file of the payload. It has no maintenance program to run: in
place of step 6 it asks the system's loader whether the new program finds all its libraries, and takes the update back
when one is missing. It removes the cache itself, as a running program may be removed there, and starts the game with the
words it had been started with. It waits until every game of the installation has ended, not the one alone that started it. What
it has to tell the player it shows in a window, as on Windows.

### One step or none

An installation is of one version at any moment a program may start from it, a
crash and a power cut included. Before the first file changes, the updater writes
`.dead-air-x64\update-journal.txt` through to the disk: the name of the snapshot
under `backups\`. It removes the journal when the last file is in place. The game
looks for it before it reads anything else (`UpdateJournal`, called first in
`entry_point`): a journal means the files are of two versions, so it starts
the updater out of `update-cache\recovery` with `--recover` and leaves. The updater
puts the snapshot back, one rename a file, removes the files the new version had
added, deletes the journal and starts the game again; a recovery that is cut off
as well is simply done again. The game never starts over a journal. While somebody else holds
the updater's name it leaves without a word; when the updater does not start, it says so and
where Setup is.

A recovery has an end. The updater holds the snapshot against its `complete.txt` first: when a
list, a file or the mark itself is missing, no later start could put the installation back, so it
changes nothing, keeps the journal and tells the player to install the game over its files. When a
file only cannot be written now - another program holds it - the player is told to close such
programs and start the game again. `Setup.exe` puts every managed file in place itself and deletes
the journal with its snapshot.

An update applied by the updater of an older version has no journal and behaves as
that version did.

Content bundles are never inside that snapshot. `create_backup` strips every
bundle-shaped name out of the managed list before it copies anything, because
the two halves of the snapshot would otherwise work against each other: the
backup cannot restore a bundle, since the update manifest never declares one,
while step 5 deletes everything in scope the incoming manifest does not name.
One bundle name in `managed-files.txt` would therefore be silent, permanent
data loss. The snapshot restores the runtime and never the content, which is
safe because the content commit only ever adds — obsolete bundles are demoted
to the content cache rather than deleted, so a failed update cannot destroy
content the snapshot could not have restored.

The original x86 snapshot remains reserved for complete removal and is not used
as an update rollback target.

## Content and the update

Content is not carried in the update archive, and that is a property of the
applier rather than a preference. It refuses an archive with more than 1024
entries or more than 1 GiB of expanded payload, and its second stage waits at
most five minutes on the process it hands off to. A multi-gigabyte content set
survives none of the three. Bundles therefore travel as release assets of the
assets repository, pinned per game version by
`.dead-air-x64\content-manifest.txt`, and are obtained by the installer or by
the game's repair path.

`.dead-air-x64\content-manifest.txt` is a managed file: two kilobytes, and the
only record of what the installation should contain. Being managed, it must
also be carried in the payload and listed in the update manifest, like every
other managed file — step 5 above deletes managed files the incoming manifest
does not name, and an installation left without a manifest cannot say what it
should contain. It latches in recovery, refuses to start a level, and has to be
reinstalled rather than repaired, because fetching the manifest itself is a
reinstall and not a repair. Content bundles are the exact opposite on every
count: never payload, never managed, never in the snapshot.

Acquisition happens before an update is armed - the installer's own fetch, a
repair the player already ran, or the update's prefetch, which stages the new
version's content in the cache right after the update itself and fills the same
progress bar - or after it, through the download dialog on the next launch. A
bundle whose slot the installation holds in another revision is rebuilt from it
rather than downloaded whole (`CONTENT_BUNDLES.md`, *Packs and chunk maps*), so a release
that touched a few files of a large bundle costs those files. (The prefetch of
the 1.4.x-1.5.0 clients never ran: it asked for the manifest with a declared size
of zero and refused the first byte. On those clients the new content arrives
through the download dialog after the restart.) What the update does do with
content is commit it: `RestartAndApply`
always appends `--content-commit` to the updater's command line. An updater
from before the content system ignores the unknown token, which is what lets an
installation still on an older build apply a content-bearing payload; a newer
one runs the commit at step 7, when the payload is in place and the manifest
under `.dead-air-x64` is already the target version's. A commit failure there
is not an update failure: the runtime is complete and correct, the latch is
still set, and the next launch reports the installation incomplete and repairs
it. Rolling the whole update back would turn a self-healing state into a lost
one.

The updater's three content modes are `--content-plan` (report what would have
to happen and whether there is room for it, writing nothing), `--content-fetch`
(acquire into the cache) and `--content-commit` (move what is verified into
`database\` and clear the latch when nothing is left). Each takes `--game-dir`
and nothing else; a fetch also accepts `--cancel-flag`. None of them accepts a
manifest path — the trust root is the installed manifest at its pinned
location, and a path on a command line would let anything nominate what
"complete" means. They run standalone, without `--wait-pid`, without a dialog
and without the five-minute wait, because a fetch legitimately takes an hour.
Everything they know reaches the caller through the exit code and
`content-cache\content-fetch-result.txt`: 0 done, 26 the work could not be
completed, 27 the installation cannot be worked on at all.

What a hand-extracted `Update.zip` produces therefore depends on what it
is extracted over. The archive carries `.dead-air-x64\content-manifest.txt` and
no bundles, so extracting it over an existing installation replaces the manifest
and leaves the bundles alone: everything the new manifest still pins is already
in `database\`, and only the bundles the release actually changed are missing.
That is the ordinary case, and it is indistinguishable from any other update —
the installation comes up `Incomplete` only if something changed, and the repair
fetches the difference rather than the set. Extracted into a folder Refined was
never installed into, the same archive gives the installation a manifest and not
one byte of the content it names. On first launch the content service parses the
manifest, finds every declared bundle missing, writes
`.dead-air-x64\content-incomplete.txt`, settles in `Incomplete`, refuses to
start a level and opens the repair dialog, which fetches the full set and ends
in a mandatory relaunch. Neither outcome is a failure mode: shipping the
manifest without the bundles keeps the archive inside the applier's limits while
the content set is measured in gigabytes, and it is also what keeps the manual
path repairable at all. An installation that arrived without a manifest would
land in `Recovery` instead, and `Recovery` has no repair — there is nothing to
repair against. `Setup.exe` does the same fetch on its own progress
page, first in `PrepareToInstall` and before anything in the installation is
changed, so a failed fetch aborts the install with the installation untouched.
A silent Setup fetches exactly like an interactive one — there is no page to
skip, so content cannot become optional by accident. The wizard tells a
working fetcher from a dead one by opening the mutex
`ContentPaths::FetchMutexName`; the build script reads that name out of the
header and hands it to the installer as `/DContentMutexName`, because the
Setup first published for 1.4.0 retyped it, never found the mutex, and
reported every real download as interrupted ten seconds in. `CONTENT_BUNDLES.md` has the full
account, including how a retry then collided with the orphaned fetcher.

## Archive manifest

A full archive uses schema `dead-air-refined.update/1`:

```text
schema=dead-air-refined.update/1
version=MAJOR.MINOR.PATCH
<sha256><TAB><size><TAB><relative-path>
```

The manifest must list every regular payload file exactly once, and the payload
must include `.dead-air-x64/content-manifest.txt`, so that an update installs
the content manifest of the version it delivers rather than deleting the one
already there. The ZIP may contain only those files, directory entries and the
manifest itself — never a content bundle. Every
archive also contains empty `appdata/` and `appdata/savedgames/` directory
entries. The updater and installer create this user-data path when absent and
never include, replace or remove existing save files.

A patch uses schema `dead-air-refined.update/2`:

```text
schema=dead-air-refined.update/2
version=MAJOR.MINOR.PATCH
kind=patch
base=MAJOR.MINOR.PATCH
<sha256><TAB><size><TAB><relative-path>
```

The manifest still lists **every** file of the target version — that is what
lets the applier reach exactly the state a full install would reach, and what
tells it which files the new version dropped. Only the payload is trimmed: a
file the manifest declares and the ZIP omits must already exist in the
installation with that exact hash, which is checked before anything is written.
So a patch is not a blind overlay; it either reconstructs the full version or
refuses.

Both schemas are frozen. The updater that applies an archive is the one already
installed, so an older updater must keep working on the full archive it
downloads; only patches use `/2`, and only a client new enough to choose a
patch - or, from 1.6.0, to write one out of the full archive - will ever hand
one to an updater new enough to read it. The content
system changes neither of them: content has its own manifest under its own
schema, and its entire footprint in the update format is one more payload file
and one more command-line flag.

## Build and QA tooling

`tools/package/build_dead_air_x64_installer.ps1` builds every asset a release
carries, out of the programs `tools/build/build_x64.ps1` built; it compiles nothing.
The version is the one of `src/xrCore/ProductVersion.h`. `-ContentManifest`
points at the manifest produced for this release; it is mandatory and has no
default at all, and a manifest that is missing or declares no bundles is a hard
failure rather than a Setup that installs no content. The declared bundle sizes
plus a tenth become the installer's disk-space requirement, so the wizard cannot
ask for 200 MB and then die an hour into a multi-gigabyte fetch.

`-PreviousReleases` names a folder with the `Update.zip` files of the releases
before this one and the `Update.pack` files published beside them; from the newest
`-PackBases` of them (3) the update pack gets its patches, and it names what the
older packs hold. Without the switch the pack holds whole files alone. The pack is
made by `tools/package/update_pack.py engine`, which needs Python with the
`zstandard` package and takes some minutes, and can be run again on its own over
an archive that exists.

`-ArtifactDirectory` sends the installer, the archives and the payload
trees somewhere other than `artifacts\`, which is how a QA build against a
synthetic manifest avoids overwriting a release build of the same version.

The updater and the uninstaller's launcher are CMake targets, `DeadAirUpdater` and
`DeadAirLauncher` (`packaging/dead-air-x64/installer/CMakeLists.txt`), of the Release
preset. They run where the app-local runtime is not present — the fetcher out of
Setup's temporary directory — so they carry the C runtime in themselves and link a
second build of the content system's shared core, `xrNet`, zlib and the Zstandard
decoder made for it (`cmake/XRay.Alone.cmake`). The packaging refuses either of them
when it imports a library of the compiler or states another version.

### Repeatable releases

One commit gives one release, whenever it is packaged:

- the installation is laid out once, in `artifacts\Dead-Air-Refined-<version>-update-files`;
  Setup, `Update.zip` and `Update.pack` are made from that folder, so they cannot hold
  different files;
- every file of it has the time of the commit, and `Update.zip` is written in the order of
  its names (`tools/package/release.py`). A release has a time of its own, because an
  installation tells a changed file by its size and time first. With changes that are no
  commit the time is the present one, and the build says that it is not a release;
- the Release programs are linked with `/Brepro`: the time in their header is a hash of what
  they hold, not the hour of the build, and the path of their symbols is only a name. The day
  the log and a report give is the commit's. Two builds of one commit are not promised to be
  the same byte for byte: the texts of the engine's checks carry the folder it was built in.
  Which programs went out is said by the two files below.

Two files stay with the author, in `artifacts`:

- `Dead-Air-Refined-<version>-release.json` says what the release was made from - the commit,
  what differed from it, the submodules, the compiler, the profile - and the SHA-256 of every
  asset, of every file of the installation and of the symbols;
- `symbols` keeps the programs and their `.pdb` of every release, each under its identity, the
  way a symbol server lays them out. `tools/qa/name_report_stack.py` finds the ones a crash
  report was made with there; a debugger takes the folder as a symbol path.

`tools/package/dead_air_x64_content_bundles.ps1` builds the bundles and the
content manifest. `-SourceRoot`, `-BundleCache`, `-OutputManifest`,
`-PortVersion` and `-ReleaseTag` are mandatory; `-GroupsFile` defaults to
`packaging/dead-air-x64/content/groups.ltx`, and `-DisjointFrom` takes the
compatibility archive so the build fails if any virtual path exists in both.
`-PreviousManifest` takes the manifest of the last published release, and every
bundle that one names keeps its tag: it is not uploaded again.
`-AllowRepack` forces a repack over a cache hit and is diagnostic only. There
is no switch that skips content. `-BundleCache` is what makes an unchanged
bundle free across releases — it is not build output and must never be deleted.

The same script cuts every bundle's chunk map, `<bundle>.chunks`, and keeps it
in the cache beside the bundle; that map is what a client rebuilds a bundle
from (`CONTENT_BUNDLES.md`, *Packs and chunk maps*), so there is no switch that skips it,
and nothing is cut per pair of releases. `update_pack.py bundle` then makes the
bundle's pack, `<bundle>.pack`, the same chunks compressed. It shells out to `GrizzlyDelta.exe`, which
it expects at
`bin\x64\Release\GrizzlyDelta.exe` and which `-DeltaTool` points elsewhere for any
other configuration. `GrizzlyDelta` is a CMake target at `src/utils/GrizzlyDelta`, so
the ordinary engine build (`tools\build\build_x64.ps1`) produces it under
`bin\x64\<configuration>\`. `GrizzlyPack.exe`, which writes the bundles
and the compatibility archive, comes from the same build (`src/utils/GrizzlyPack`).

`tools/package/publish_dead_air_x64_content.ps1` uploads what that manifest
names. `-Manifest` and `-BundleCache` are mandatory; `-AssetsRepo` defaults to
`MMadmer/Dead-Air-Refined_Assets`, `-AssetsClone` to the clone this machine
keeps (`tools/places.py`, `assets`), and `-DryRun` reports what would be uploaded
and touches nothing. Every bundle goes up with its chunk map and its pack under the same tag; the
manifest names neither, so the script checks before anything is uploaded that a
map describes its bundle - hash and size in its header - and that a pack makes it. Every check
it makes exists because a published content asset can never be taken back: it
recomputes the content-id from the bundle rows and refuses a manifest whose id
does not match, hashes every named asset in the cache against the manifest
before it opens a connection, and refuses outright to replace a name already
published at a different size. It writes the release
ledger into `index\` in the assets clone but does not commit it, and it never
touches the game release.

QA scripts, all under `tools/qa`; those that are checks run by `python tools/check.py` under the names `update_*` and `content_*`
(`TEST_MATRIX.md`):

- `Test-UpdatePatchFlow.ps1` exercises the applier end to end on a synthetic
  installation;
- `release-mock` (Go, stdlib) serves the release list, the release downloads
  through a storage redirect the way github.com does, and the content assets,
  all ranged, with `-norange`, `-drop-after`, `-throttle`, `-expire-after` and
  `-refuse` (an asset whose bytes are never given) for the failures a
  healthy connection never reaches; every request is logged with its range and
  the bytes sent, which is how a test measures a delta. The tests build it from
  source;
- `test_update_pack.py` takes made-up releases with their packs, of the game and of a
  module (`MOD_UPDATES.md` 5), through the client's own code (`GrizzlyDelta --update`), the release mock and the real
  updater, without the game: a patch, a chain, chunks, a pack that is missing,
  damaged, refused, of another size or gone, a line that drops, an address that
  expires, a server without ranges, a client killed in the middle; then the update
  applied, cut off and recovered - not from a snapshot that lacks a part -, and
  rolled back over a file in use. It measures the bytes the mock sent, holds the
  requests of one asset to its first redirect and runs in two minutes;
- `GrizzlyTests updates` (`src/tests/updates_tests.cpp`) holds what the update is
  made of without a server and without the updater: the bytes kept between two
  starts against a map of them, a torn list, the pack's index and its cheapest way
  against every way there is, chunks out of their frames, the patch of a program,
  and the journal's one snapshot;
- `Test-UpdateDelta.ps1` takes the real game and the real updater through an
  update delta on a rig built from the worktree: a release whose full archive
  differs from the rig by three files, found with `-qa_update`, taken with
  `-qa_update_auto` (the window's buttons with nobody to press them), applied,
  and the game back up - and checks that only the missing records were fetched;
- `Start-UpdateApiMock.ps1` serves a fake release list on loopback for the
  in-game dialogs (`-qa_update` plus `DAR_QA_UPDATE_API`);
- `Start-ContentAssetMock.ps1` serves bundle downloads on loopback for the
  installer fetch test, with `-NoRange`, `-DropAfter` and `-Throttle`;
- `Test-ContentFlow.ps1` drives the shipped updater's content modes against the
  release mock on a scratch installation: a clean fetch and commit, a complete
  installation that plans no work, a repeatedly dropped transfer that still
  completes, proof that it resumed rather than restarted (the mock saw `Range`
  requests from a non-zero offset), a clean restart when the server answers a
  ranged request with `200`, a commit that refuses a tampered cache file, and
  the rebuilds from chunks: from the revision in `database\`, from one
  retired into the cache, through dropped connections, against a server that
  ignores ranges, by the map alone, out of a damaged pack, and with neither;
- `Test-ContentGate.ps1` boots the real engine on the QA rig once per case and
  checks that the mount gate, the verifier, the latch and the play gate agree:
  a healthy install, a second launch served from the state cache, a missing
  bundle, a truncated one, a corrupt index at the correct size, a single
  flipped data byte, stale and unrecognised leftovers that must not block play,
  a missing manifest that must land in recovery rather than silence, and a
  leftover latch on an intact install that has to clear itself;
- `Run-ContentProbe.ps1` is the single-boot probe those cases are built on. It
  appends console commands to `user.ltx`, which is also the path the play gate
  has to survive;
- `New-SyntheticContent.ps1` builds the small synthetic content set (four
  bundles, about 21 MB) the flow and installer tests run against, through the
  shipping bundle builder;
- `Test-InstallerContentFetch.ps1` runs the real Setup silently over a skeleton
  of an original installation against the mock throttled until the fetch
  outlasts the wizard's ten-second start grace, then again with a fetcher left
  running by an earlier attempt, and finally starts a second fetcher beside a
  running one — the three ways the first 1.4.0 Setup failed in the field. It builds
  its own Setup against the synthetic manifest into its work root.

## Release runbook

The order below is the release procedure, and steps 5 and 6 are ordered on
purpose.

1. Clean build (`tools\build\build_x64.ps1 -Clean`) of the commit that is released, with
   `src/xrCore/ProductVersion.h` bumped and the profile `tools/build/profile.txt` names in
   `build/profile`. The same build produces the updater, the launcher and
   `bin\x64\Release\GrizzlyPack.exe`, `GrizzlyDelta.exe` and `GrizzlyShaders.exe`, which the next steps need.
   Then `build_shader_pack.ps1`: the compiled shaders and the journal of pipelines the release brings
   (`vulkan-native/SHADERS.md`, section 6). The installer of step 3 refuses a pack that is not of the
   release's shaders.
2. `dead_air_x64_content_bundles.ps1` with `-PreviousManifest` — new bundles, their chunk maps, their
   packs and the new `content-manifest.txt`. `python tools/package/content_audit.py` before it says
   whether the authored tree holds anything the game never reads
   ([`CONTENT_BUNDLES.md`](CONTENT_BUNDLES.md), *What nothing reads*). Review the `groups.ltx` diff before anything else:
   the builder appends an `[assign]` line for every new content directory, and
   such a line is a permanent commitment. Editing one later moves files between
   bundles, changes both bundles' bytes, changes both filenames, and makes
   every installed player re-download both. A client rebuilds a changed bundle
   from whatever revision of its slot it holds, so nothing is cut per pair of
   releases.
3. `build_dead_air_x64_installer.ps1`, with `-ContentManifest` from step 2 and
   `-PreviousReleases`. This produces Setup, `Update.zip`, `Update.pack` and
   `SHA256SUMS.txt`. `release.py linux` makes the package for Linux out of the same
   files ([`LINUX.md`](LINUX.md), "Building the package"). Keep every `Update.zip` and `Update.pack` that was published:
   the next release's pack is made from them.
   `SHA256SUMS.txt` covers the distribution files only —
   bundles are covered by the per-bundle SHA-256 in the content manifest and by
   the hash check step 5 runs before it uploads anything, and structurally
   cannot be in it.
4. QA: `python tools/check.py --level game --build` - what did not change since it passed is not run again -, a probe
   against the real host if the downloader changed, and - for every release -
   a silent `Setup.exe` over a pristine copy of the original game against the
   real host, followed by a boot to a level. The Setup first published for
   1.4.0 passed every mock-driven test and failed on the first real install: the synthetic set
   downloads inside the wizard's start grace, and nothing else had ever crossed
   the wizard's own poll loop.
5. Ask for permission, then publish the **content** release first, with
   `publish_dead_air_x64_content.ps1 -Manifest <the manifest from step 2>
   -BundleCache <the cache step 2 packed into>`. It creates the
   `content-MAJOR.MINOR.PATCH` tag in the assets repository when it is missing
   and uploads one asset per bundle, per chunk map and per pack, so there is nothing
   to do by hand. A pack made for a bundle of an earlier release goes to that
   release's tag: it is a new name there and changes nothing that is. Before it
   opens a connection it recomputes the content-id from the
   bundle rows and refuses a manifest whose id does not match — a manifest every
   client would reject as tampered is better caught here than after its assets
   exist — and it hashes every named asset in the cache against the manifest.
   An asset already published under the same name and size is skipped rather
   than re-uploaded; one published at a different size stops the run, because a
   published asset is never clobbered and never replaced (`PROJECT_RULES.md`
   §11), and the name carries the hash of the bytes, so the two disagreeing
   means something upstream produced a different file under a name that
   promised otherwise. Republish under a new tag instead. `-DryRun` prints the
   upload list and changes nothing, which is worth running first. What the
   script does not do is commit: it writes the ledger into `index\` in the
   assets clone and leaves the commit to you. To see what GitHub itself holds,
   `gh api repos/<assets-repo>/releases/tags/<tag> --jq '.assets[] |
   [.name,.digest] | @tsv'`, because `gh release view --json assets` does not
   expose `digest`.
6. Ask for permission, then publish the game release, `Update.pack` among its
   assets, and verify it per
   `PROJECT_RULES.md` §11, including
   `repos/MMadmer/Dead-Air-Refined/releases?per_page=30` — that page, not the
   "Latest" badge, is what the client actually reads.

The manifest inside a game release names, for every bundle, the content release
tag that holds it. Publish the game release first and every installation made
or updated in the window between the two resolves its bundles to a tag that
does not exist yet — and the window is real, not theoretical: it spans the
uploads and a permission prompt. Those installations do not degrade into a
playable state with missing assets. They latch, refuse to start a level, and
offer a repair that cannot succeed until the content release they were pointed
at exists. The correct order costs nothing extra: a content release published
without a game release behind it is an orphan tag that no manifest names —
harmless, never deleted, and either picked up by the next release or left
alone.

Publication and verification rules are defined in
[`PROJECT_RULES.md`](../../PROJECT_RULES.md).
