# Dead Air: Refined content bundles

How game content gets from an authoring tree to a running installation: the bundle format,
the manifest that pins a version to an exact set of bundles, the gate that decides what may
be mounted, and the resolve/fetch/commit pipeline that makes an installation match its
manifest.

Publication rules — which release is cut first, what is never deleted — are in
[`PROJECT_RULES.md`](../../PROJECT_RULES.md) §4 and §11 and are not restated here.

## Why content lives outside the engine repository

The engine repository holds sources. Textures, meshes, sounds and animations are published
separately, as versioned hashed bundles, and a game version pins the exact set it needs. Two
constraints force that shape:

- Content is never optional (`PROJECT_RULES.md` §4). An installation either has the complete
  set for its version, or it is reported as incomplete and play is refused until it is
  repaired. There is no opt-in download and no reduced edition, so nothing in this system has
  a switch that skips content.
- Content cannot travel inside the update archive. The applier is bounded at 1 GiB expanded
  and 1024 files (`DeadAirUpdater.cpp`, `MaximumExpandedBytes` / `MaximumFiles`), and its
  second stage has a five-minute wall — none of which survive a multi-gigabyte payload. So
  content is fetched on its own, verified on its own, and an update is armed only after every
  bundle it needs is verified on disk.

The consequence to keep in mind while reading the rest: the download host is a replaceable
detail. Integrity comes from hashes the installation already has, never from trusting where
the bytes came from.

## The pieces

| Path | What it is |
| --- | --- |
| `{app}\.dead-air-x64\content-manifest.txt` | The trust root. Ships inside the hash-verified Setup payload; names every bundle this version requires. |
| `{app}\.dead-air-x64\content-state.txt` | Advisory cache of "this file, this size, this mtime, was this hash". Deleting it costs a rescan, never correctness. A start on another fs config keeps its own under `$app_data_root$\content\` (below). |
| `{app}\.dead-air-x64\content-incomplete.txt` | The latch. Present means the installation must not be trusted. |
| `{app}\.dead-air-x64\content-cache\` | Downloads land here; bundles enter `database\` only from here, by rename. |
| `{app}\database\xtra_dead_air_x64_content_*.xdb0` | The mounted bundles. |
| `{app}\.dead-air-x64\game-files.txt` | The files of the game itself, in an installation that downloaded them ([The game itself](#the-game-itself)). |
| `packaging\dead-air-x64\content\groups.ltx` | The append-only directory-to-shard table. Single source of truth, engine repo only. |

Code, one implementation per job:

| Component | Role |
| --- | --- |
| `src/xrContentSync/*` | The shared core: manifest parser, state files, resolver, downloader, commit, chunk maps, packs. A static library with no xrCore dependency, linked into the game and, built a second time for a program that runs alone (`cmake/XRay.Alone.cmake`), into `DeadAirUpdater.exe`. |
| `src/xrNet/*` | What the core asks the network and the system for: requests, ranges, hashes. Compiled into the same places. |
| `src/xrCore/Content/ContentPin.{h,cpp}` | The mount gate. Lives in xrCore because it runs inside `CLocatorAPI::_initialize`, before the game DLL exists. |
| `src/xrServices/ContentService.{h,cpp}` | Verification, repair, the play gate's answer, the console commands. |
| `src/xrInterface/Views/Services/UIContentWnd.{h,cpp}` | The download dialog. |
| `packaging/dead-air-x64/installer/DeadAirUpdater.cpp` | `--content-plan`, `--content-fetch`, `--content-commit`. The same binary is shipped as `DeadAirContent.exe` to the installer. |
| `tools/package/dead_air_x64_content_bundles.ps1` | The bundle builder and manifest writer. |
| `tools/package/content_audit.py` | What of the authored tree and of the overlay the game never reads. |
| `tools/package/game_files.py` | The list, the assets and the publishing of the game's own files. |

Every path above is derived in exactly one place, `ContentPaths::Layout`
(`src/xrContentSync/ContentPaths.h`), relative to the installation root. Three processes need
these paths and only one of them has an engine FS to ask; deriving them by hand in each is how
the game ends up reading a latch the updater wrote somewhere else. `Database()` is fixed at
`{app}\database` rather than read from `fsgame.ltx`, because the installer and uninstaller
write there by absolute path — a content system that resolved it from data could fetch into a
directory the game never mounts and re-download forever. `ContentService` checks the two agree
and reports a redirected `$arch_dir$` instead of entering that loop.

### A game on another fs config

An engine started with `-fsltx <file>` whose folder is not the application folder (the folder of
`xrEngine.exe`; `CLocatorAPI::fs_config_elsewhere`) runs that config against the installation and
writes nothing into the installation. A start without `-fsltx`, or with one naming a file in the
application folder, is the installation's own and keeps every rule above.

| What | The installation's own start | A start on another fs config |
| --- | --- | --- |
| The manifest, the trust root | `{app}\.dead-air-x64\content-manifest.txt` | the same file, read only |
| The bundles verified and mounted | `{app}\database` | the folder its `$arch_dir$` names (`Layout::archives`) |
| `content-state.txt`, `content-incomplete.txt` | `{app}\.dead-air-x64` | `$app_data_root$\content\` (`Layout::session`); the first start copies the installation's state file there, so it hashes nothing the installation already vouched for |
| The installation's latch | written and cleared | read: present, it keeps the gate shut until this run's own hash pass is clean, and stays for the installation to clear |
| Repair | offered | refused ("start the installation itself to repair it"); the dialog offers none |
| The update check | runs | skipped ("the game runs on another fs config") |
| A plain relative root in the config (`appdata\`) | the working folder's | the config's folder |
| Early crash reports, before the filesystem is up | `<working folder>\session_reports` | `<config folder>\session_reports`; afterwards both use `$app_data_root$\session_reports` |

The engine says it can in its version resource: the string `EngineAbilities` of `xrEngine.exe` lists
`fsltx-in-place` (this table), `long-paths` (below) and `level-pieces` (`XMS_ARCHITECTURE.md`
8.3), space-separated
(`src/xrCore/ProductVersion.h`, `DAR_ENGINE_ABILITIES`). A tool reads them without starting the
game. Before 1.7.0 the engine was several files, and `xrEngine.dll`, `xrCore.dll` and `xrGame.dll`
stated the words too: a tool takes a word as present only when the program and each of these that
lies beside it state it. A word is added, never changed or removed.

The path limit: the engine is long-path aware (`longPathAware` in its manifest), and a path
below the config's roots may be as long as the file system's buffers, `string_path`: 519
characters where Windows long paths are enabled (`LongPathsEnabled`), `MAX_PATH` (259) where they
are not. On the way a path takes, nothing shorter is left: `CLocatorAPI::Register` keeps it in a
`string_path` (it was a `string256`, which stopped the game before its log opened once a root was
deeper than about 66 characters), and the folder of a path - every folder `Register` indexes, the
folder an ini file's `#include` is read from (`CInifile::Load`) - is split by `xr_split_folder`
(`FileSystem.h`), not by `_splitpath`, which gives a folder
over 256 characters back empty; the protected mode resolves its paths with `_fullpath`, not
`GetFullPathNameA`, which stops at `MAX_PATH` even in a long-path aware program. Proven to the
limit (`TEST_RECORD.md`): a root of 330 characters with a space in its path, the config named
quoted, every folder indexed in it over 256 characters, its longest path 519. Where a path of the
file system becomes a wide name, the buffer is a `string_path` too: the console's cloud map and tree dumps name their files by their whole paths - a path
that does not convert is a failed dump with its log line, never a file saved under another name.

## The two hashes

Confusing these is the classic way to break the system, so they are named apart everywhere.

**Content digest** — SHA-256 over a bundle's members *before* packing:
`epoch=1\n` followed by `<lowercase vpath>\n<member sha256>\n` for every member sorted by
path (`dead_air_x64_content_bundles.ps1`, the canonical-string block), with a `lzo\n` after the
hash of a member whose kind is compressed (*Compressed kinds* below). It is the **build cache
key and nothing else**: it answers "do I already have a packed bundle for exactly these
files", so unchanged content is never repacked. It never appears in a filename. It is written
into the generated archive header as `level_ver`, which makes a bundle self-describing.

**File hash** — SHA-256 of the finished `.xdb0`. It appears in the **filename** (first 16 hex)
and in the **manifest** (all 64). Name and bytes are 1:1 forever.

That 1:1 property is what the whole design rests on. A client can decide it already has a
bundle by looking at a filename; unchanged content keeps its name across releases and is
neither re-uploaded nor re-downloaded; and replacing the bytes behind a published name is
unrecoverable in the field, which is why `PROJECT_RULES.md` §11 forbids it.

## Bundle names

```text
xtra_dead_air_x64_content_<group>_<NN>_<16 hex>.xdb0
```

`group` is `[a-z0-9_]+`, `NN` is exactly two digits, and the hash is exactly 16 lowercase hex
characters. `ContentManifest::SplitBundleName` (`ContentManifest.cpp`) is the one accepting
parser; the uninstaller carries a hand-written twin, `ContentBundleNameValid` in
`DeadAir-x64.iss`, because Pascal Script cannot call it.

**This shape is the delete authority for `database\`.** The uninstaller sweeps by it, and the
resolver lists everything matching it that the manifest does not declare as obsolete, which the
commit then demotes into the cache. Anything the pattern accepts is something those two may
move or remove, which is why it is a strict shape and not a prefix match: a looser pattern
would eat a third-party archive. (The cache collector works in the same directory but keys on
64-hex file names, not on this shape.)

The corollary for modders: the *shape* is reserved, not the prefix. A file merely starting
with `xtra_dead_air_x64_content_` but failing the shape mounts like any other archive and is
never touched — but do not go near the prefix anyway, because the two rules are one typo
apart. See [`MODDING.md`](MODDING.md) for the addon-facing contract.

Group and shard together identify a *slot*; the hash identifies the revision filling it. That
is what lets the gate tell "an older revision of a bundle this version knows" from "a file we
have never heard of" (`Manifest::FindBySlot`), and those two deserve different diagnostics.

## `groups.ltx` — the append-only shard table

`packaging/dead-air-x64/content/groups.ltx` is the single source of truth for how the source
tree is cut into bundles. Shipped shape:

```ini
[groups]
; group name = the gamedata subtree it draws from
textures        = textures
meshes          = meshes
sounds          = sounds
anims           = anims

[shard]
target_mb       = 250
max_mb          = 1536

[assign]
; <root>/<first path component> = <shard index>
textures/act            = 00
textures/ui             = 01
```

A line may name a deeper directory or a single file (`meshes/da/trees/bet_pen_st1.st9`): the longest
assigned prefix wins. The trees' models, tens of megabytes each, are assigned one by one, a species'
models in one bundle.

`target_mb` is an aim, not a limit: a directory without lines of its own below it is never split
across shards, so one oversized directory produces one oversized bundle. `max_mb` is a hard ceiling the builder throws on —
GitHub refuses a release asset above 2 GiB, and the builder additionally refuses anything at
or above 4 GiB because the mount gate compares against `_finddata_t::size`, which is 32 bits
wide on Windows and truncates silently.

**The `[assign]` table is append-only.** Editing or removing a line moves files between two
bundles, which changes both bundles' bytes, which changes both filenames, which makes every
installed player re-download both. New directories are appended by the builder into the
smallest existing shard of their group and **written back into `groups.ltx`**, so the change
is reviewed and committed like any other; existing lines are never touched.

**Sharding is an explicit table rather than `hash % shard_count`** for one fatal reason: the
shard count is guaranteed to grow as content grows, and under a modulo scheme that bump
re-shuffles every file at once — a single new bundle would cost a full re-download of
everything. A directory table also keeps thematic edits thematic: a coherent change to one
subtree republishes the bundles that subtree lives in, not a uniform smear across all of them.

The assignment key is the first path component under the group root, so `.dds`/`.thm`
companions always land in the same bundle for free.

## `content-manifest.txt` — schema `dead-air-refined.content/1`

```text
schema=dead-air-refined.content/1
version=1.4.0
content-id=<64 lowercase hex>
repo=MMadmer/Dead-Air-Refined_Assets
[bundles]
<sha256>\t<size>\t<bundle-file-name>\t<release-tag>
[deltas]
<sha256>\t<size>\t<delta-asset>\t<release-tag>\t<base-bundle>\t<base-sha256>\t<base-size>\t<target-sha256>
```

UTF-8 without BOM, `\n`, trailing newline. `ContentManifest::Parse` is deliberately
unforgiving — exact prefixes, no whitespace tolerance, fixed field counts, no partial success.
A manifest is machine-written by the packaging script and consumed by code that deletes files
on its authority, so a typo must fail at build time rather than be interpreted at runtime.

| Rule | Detail |
| --- | --- |
| Header | Lines 1-4 in exactly this order, exact-prefix match. |
| `version=` | Three numeric components, `MAJOR.MINOR.PATCH`. |
| Hashes | Exactly 64 hex, **lowercase enforced on parse**. Consumers compare with `==`, so tolerating uppercase would produce a value that matches nothing and reports itself as a corrupt bundle. |
| `[bundles]` row | Exactly 4 tab-separated fields. Name must satisfy the bundle-name shape; size non-zero; duplicate names rejected. |
| `[deltas]` | The section of the retired published deltas. Accepted once, written empty by the builder; whatever rows it carries are skipped. |
| Bounds | `MaximumBundles = 4096`, `MaximumManifestBytes = 4 MiB` (`ContentManifest.h`). Beyond these a manifest is corrupt or hostile, not ambitious. |
| `content-id` | SHA-256 over `<name>\n<sha256>\n` per bundle, sorted by name **ordinally**. The builder sorts with `StringComparer::Ordinal` for the same reason: a culture-aware sort disagrees with `std::string` comparison on underscores and digits, and the two only have to differ once for every installed player to be told their manifest was tampered with. |
| `repo=` | **Informational only.** The download host is pinned in shipped code (`AssetsRepository` in both `ContentService.cpp` and `DeadAirUpdater.cpp`); taking it from a file that was downloaded would let whoever wrote that file choose where the next gigabytes come from. Changing the mirror is a code change. |

`Manifest::ContentIdMatches()` recomputes the id from the bundle list and compares it with the
declared one. Both the game (`run_initial_pass`) and the updater (`open_content_session`) run
that check before acting on anything: a manifest whose own id does not match has been edited
by hand, and every claim in it is then worth nothing.

`[deltas]` is the section of the published binary deltas chunk maps replaced (*Retired: published
deltas* below). The schema is frozen, so the section stays: every parser accepts and validates
it, the builder writes it empty, and a client from 1.6.0 ignores whatever rows it might carry.

The manifest lives in three places for one version: inside the Setup payload, installed at
`{app}\.dead-air-x64\content-manifest.txt`, and published on the game release as
`Dead-Air-Refined-<version>-content-manifest.txt` (`PROJECT_RULES.md` §11), so a player or a
tool can see what a version pins without installing it. Only the installed copy is ever
trusted.

## `content-state.txt` — the advisory cache

```text
schema=dead-air-refined.content-state/1
content-id=<64 hex>
<sha256>\t<size>\t<mtime-decimal-FILETIME>\t<bundle-name>
```

An entry is trusted only on an exact match of size **and** mtime whose recorded hash is the
one the manifest wants, and a zero mtime never matches (`ContentResolver::Resolve`). A stale
entry therefore costs a rehash and never a wrong answer.

The `content-id` line is recorded for diagnostics and deliberately **not** used to invalidate
the cache: versions share bundles, so throwing it away on every content-id change would rehash
several gigabytes on every update for no gain. Deleting the file is always safe.

Only passes that actually read bytes may write entries. `ContentCommit::Run` records exactly
the bundles it hashed and merges them over what a previous pass wrote; inventing an entry from
the manifest would be worse than writing nothing, because the resolver would then vouch for a
file nobody has ever read.

## `content-incomplete.txt` — the latch

```text
schema=dead-air-refined.content-incomplete/1
version=<version>
reason=install-commit|update-commit|repair-commit|verify-failed|manifest-missing|manifest-invalid
time=<decimal FILETIME>
```

The latch is not advisory. `ContentService`, the play gate and the repair dialog all key off
it, and it is the single thing that stops a mid-commit crash from presenting as a healthy
installation on the next launch.

Discipline:

- **Written before the first mutation.** The installer writes it in `PrepareToInstall`, at the
  point of no return, before any backup or bookkeeping (`DeadAir-x64.iss`). The in-game repair
  writes it before the first byte moves (`repair_worker`). The startup pass writes it the
  moment it finds a problem.
- **A latch that will not write is itself a problem** and is logged as one: an installation
  that cannot record its own incompleteness will present as healthy after a crash. This is why
  `ContentState::WriteLatch` flushes before deciding its return value.
- **Cleared only on evidence.** `ContentCommit::Run` clears it only after a fresh resolve with
  hashing enabled reports zero outstanding jobs; a stat-only pass structurally cannot see the
  corruption a latch may have been set for, so clearing on that word would be clearing it on
  nothing. The background verifier clears it only when *every* recorded problem is gone, not
  merely the ones hashing can retract.
- **A leftover latch on an otherwise clean install is a question, not a verdict.** The cheap
  startup pass reports `Incomplete` and lets a full hash pass adjudicate; if that comes back
  clean the latch goes and the dialog closes itself.

`install-commit` is written by the installer, `repair-commit` by the in-game repair,
`update-commit` by the update prefetch the moment it decides to put bytes for a not-yet-installed
version into the cache, and `verify-failed` / `manifest-missing` / `manifest-invalid` by the
startup pass.

## The mount gate

`ContentPin::Load(Core.ApplicationPath)` runs at the top of `CLocatorAPI::_initialize`, before
a single archive is opened. `CLocatorAPI::ProcessArchive(path, size)` consults it before
`A.open()`, using the size the directory scan reported rather than the mapped size, so a
truncated file is refused before anything touches it.

Names that do not have the bundle shape always pass: the gate has no opinion about the stock
archives or a third-party mod's. For a bundle-shaped name it mounts only when the installed
manifest declares that exact name at that exact size.

| Skip reason (verbatim) | Meaning | Written by |
| --- | --- | --- |
| `no content manifest` | No readable manifest, so the installation cannot say what it should contain. A pre-content install has no bundle-shaped files at all, so this only fires on a broken or tampered one. | `ContentPin::ShouldMount` |
| `stale bundle` | The manifest declares this group/shard at a different hash — an older revision left behind by a failed commit. | `ContentPin::ShouldMount` |
| `unrecognised bundle-shaped archive` | The manifest knows no such slot: a file from another branch or a hand-renamed archive. | `ContentPin::ShouldMount` |
| `size does not match the manifest` | Correct name, wrong length: truncated or partially written. | `ContentPin::ShouldMount` |
| `invalid index` | The archive's index chunk signature does not read. | `CLocatorAPI::ProcessArchive` |
| `invalid header` | No header chunk, or a header without `auto_load`. Every bundle is written with one, so its absence means the file is not the bundle its name claims to be. | `CLocatorAPI::ProcessArchive` |

The last two exist because name and size cannot catch a flipped bit inside a 400 MB bundle —
that corruption is size-preserving. Every step past the gate answers malformed data with an
assert (`R_ASSERT3` on the chunk signature, `CInifile`'s own on the header), which for content
would turn the one realistic corruption into an unrecoverable boot crash. **For bundle-shaped
archives only**, those two failures close the archive, drop it from `m_archives` and report,
converting a crash into the repair path. Non-bundle archives keep the old assert behaviour.

`ContentPin::RecordSkipped` de-duplicates by file name, because the same archive reaches
`ProcessArchive` under several spellings of its path and a refused file never enters
`m_archives`, where the usual duplicate check lives.

The game asks the gate four things only: `ManifestLoaded`, `Skipped`, `SkipReasons` and
`MetaDirectory`. The rest of it stays internal to xrCore, and xrGame gets the manifest parser and
the hashing from `xrContentSync` and `xrNet` instead.

### Mount order

Archives are mounted in sorted order of their raw file names (`Recurse` sorts with `xr_strcmp`
before `ProcessOne`), and the last `Register` for a vpath wins. `.` (0x2E) sorts before `_`
(0x5F), so `xtra_dead_air_x64.xdb0` comes first and `xtra_dead_air_x64_content_*.xdb0`
immediately after it — content therefore overrides the compatibility archive and sorts last
among today's `xtra_*` archives.

It does **not** sort after every conceivable third-party name: a hypothetical `xtra_zzz.xdb0`
still beats it. That is the desired outcome — a mod overriding content is a mod working. Loose
`gamedata\`, JSGME and XMS also still override content, because `$game_data$` is listed after
`$arch_dir$` in `fsgame.ltx`.

Verification never looks at resolved vpaths. It looks at bundle **files** in `database\`, so
an override cannot make an installation look complete or incomplete.

## Resolve, fetch, commit

### Resolve

`ContentResolver::Resolve(manifest, paths, options, plan, error)` is the one comparison
everybody makes — the installer before it fetches, the game before it repairs, the updater
before it commits — so that they cannot disagree about what "complete" means. Per declared
bundle it produces one of: satisfied, or a `Job` with a `Fault` of `Missing`, `Size` or
`Corrupt`. It also lists `obsolete`: bundle-shaped files in `database\` this manifest does not
declare. Those are listed, never deleted here.

Three options decide what a pass costs:

- `verifyHashes` — false is a stat per bundle (the installer, the commit's own pre-pass);
  true hashes everything `content-state.txt` cannot vouch for.
- `probeCache` — whether to look for an already-downloaded copy in `content-cache\<sha256>`.
  That check is a full hash of a cache file, so the startup pass clears it and accepts the
  pessimistic answer: a job reported as a download that turns out to be a move costs nothing,
  a multi-gigabyte synchronous read before the window exists costs the launch.
- `trustCache` — cleared by a forced verify. The file itself is left alone, so a cancelled
  forced pass does not cost the next launch a full rehash.

**Cache before network.** A verified copy in the cache turns a job into a move (`Job::cached`,
`Plan::bytesToMove`), which is what makes "download, quit without restarting" cost nothing the
second time.

Free space, `ContentResolver::RequiredFreeBytes`:

```text
required = bytes to fetch + the largest single job + 512 MiB
```

The largest-job term is the headroom for an incoming file existing alongside the one it
replaces; the arithmetic saturates rather than wrapping, because a wrapped total would read as
a tiny requirement and wave an impossible install through. `FreeBytes` returning 0 means
"could not determine" and is never treated as "full". When space is genuinely short the
installation **stays incomplete**: the repair reports required versus free, the latch stays,
and play stays blocked. Repair never resolves into a playable state without the content.

`ContentResolver::SameVolume` guards the commit: `MoveFileExW` is atomic only within a volume,
and across volumes it silently degrades into copy-and-delete, doubling the peak disk
requirement the plan was sized against. A `database\` junctioned onto another volume is refused
loudly instead of half-succeeding at five gigabytes.

### Fetch

`ContentDownload::Fetch` downloads every job that is not already cached, verifies it, and
leaves it at `content-cache\<sha256>`. It installs nothing. Before the first byte it works out
what each job will actually move - a bundle comes packed, and with a local revision of its slot
only what differs of it (*Packs and chunk maps* below) - so the total it reports is the real one;
while it works that out it reports `planning` instead of a byte count.

- URL: `https://github.com/<pinned repo>/releases/download/<release-tag>/<asset>`. No
  `api.github.com` call at all, which sidesteps the API response cap, the request budget and
  asset enumeration.
- Part files are content-addressed, `content-cache\<expected sha256>.part`, so a resume can
  never continue the wrong revision.
- Resume rewinds the last 1 MiB and re-reads the kept prefix into the running digest before
  sending `Range: bytes=<n>-`. A `206` must answer with a `Content-Range` whose start offset
  and total length both match, or the part is discarded and the bundle restarts from zero. A
  `200` to a ranged request means the server ignored the range: the file is truncated, the
  digest reset, and the transfer starts over rather than appending a second copy of the head.
- 5 attempts per bundle with 1/2/4/8 s backoff, resuming each time; a 120 s **idle** timeout
  (silence, not total time — a large bundle on a slow line legitimately takes an hour); 1 MiB
  buffers; 3 concurrent assets by default.
- A complete transfer whose hash does not match is retried exactly **once** from zero. A
  truncated proxy response is plausible; the same wrong bytes twice is not, and looping on it
  would burn the player's bandwidth forever.
- The finished length on disk is checked against the manifest before the hash verdict is
  believed, because a write that went somewhere the digest did not follow would otherwise be
  vouched for.
- QA override: `DAR_QA_CONTENT_BASE`, accepted only for a loopback `http` host judged on the
  **parsed** host and rejected if it carries userinfo (`http://127.0.0.1:@evil.example/`
  starts with the right characters and points somewhere else). It redirects where bytes come
  from and nothing else; hashes still gate every commit, and there is deliberately no
  companion switch that skips the fetch.

### Commit

`ContentCommit::Run` is two phases and never one.

**Phase 1 — add only.** Each verified cache file is re-hashed (it may have sat there across a
reboot; this is the last point a wrong bundle can be stopped) and then moved into `database\`
with `MoveFileExW(MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)`, retried 5 times with
200 ms backoff because a freshly written 300 MB file is exactly what a real-time scanner still
has open. A job the plan reports as not cached is skipped and logged rather than failing the
commit, so the outcome does not depend on manifest row order.

**The rename is the only way in.** Nothing ever writes into `database\` directly, so a partial
or wrong-hash file cannot acquire a bundle name — not "is checked and rejected", but cannot.
Because names are content-addressed, every commit is create-only and can never target a name
the running engine has mapped.

**Phase 2 — demote.** Only after phase 1, obsolete bundles are **renamed into the cache under
their own hash**, never deleted. **Add before delete, always.** A commit interrupted halfway
then leaves an installation with too many bundles rather than one with too few, and only the
first of those is survivable. Demoting rather than deleting also makes downgrade-then-upgrade a
zero-byte operation.

There is no background tidying pass. `Plan::obsolete` is acted on by phase 2 and by nothing
else, so a leftover bundle waits for the **next** commit — the next update, the next install, or
a repair. Until then the mount gate refuses it (`stale bundle` when the manifest still declares
that slot at another hash, `unrecognised bundle-shaped archive` when it does not), and
`ContentService` files the refusal as a **notice** rather than a problem, so it neither latches
the installation nor blocks play: the manifest does not declare the file, nothing wants it, it
is not mounted, and refusing to start the game over a stray the installer left behind would
punish the player for someone else's mess.

A bundle that cannot be read is left where it is (renaming it to something the collector does
not recognise would strand it), and a demotion that fails is logged, not fatal.

One exception: the previous revision of a slot whose replacement did not arrive stays in
`database\`. It is what the next repair rebuilds that slot from, and in the cache, under a bare
hash, nothing would say which slot it was; the mount gate refuses it meanwhile, as a notice. A
commit by a client before 1.6.0 has no such exception, which is why a rebuild also looks for
retired revisions in the cache through the state file (*Packs and chunk maps*).

Afterwards the state cache is updated with what this pass actually read, and the latch is
cleared only if a fresh hashing resolve says there is nothing outstanding.

### The cache and its collector

`ContentResolver::CollectCache(paths, manifest, plan, capBytes)` runs after a successful
commit, in both the game and the updater, with a cap of 6 GiB — a full set plus its
predecessor, so a reverted update costs nothing to put back.

- Anything the manifest still declares by hash, or that the current plan is about to use, is
  off limits at any age: deleting it would turn a free move into a fresh download.
- `.part` files, and the `.data` and `.ranges` of a pack or a chunk map, older than 14 days are
  deleted; younger ones are kept (they are resume state) but their bytes still count towards the cap.
- Files whose name is not 64 hex are ignored — `README.txt` and the fetch progress/result
  files are not the collector's to reclaim.
- Over the cap, eviction is oldest-write-first. One unreadable entry is skipped rather than
  ending the sweep.

The cache directory carries a `README.txt` in both the installer's and the fetcher's wording,
so an abandoned install does not orphan gigabytes in a directory nobody can identify.

## Packs and chunk maps

A content release usually changes a handful of files inside one large bundle. Without some form
of delta every player re-downloads the whole bundle for a small edit, which at gigabytes of
content is the difference between an update people take and one they skip. From 1.6.0 the
client builds that delta itself, out of the published bundle, by HTTP range: nothing is published
per pair of releases, and a player who skipped five releases downloads what differs between the
revision they hold and the one they want - not five deltas, and not the whole bundle.

Every bundle is published with two companions under the same release tag, both read by range and
neither named by the manifest:

- `<bundle>.pack`, from 1.7.0 on: the bundle's chunks, each packed with Zstandard, and the table of
  them. This is what a client of 1.7.0 reads, for a bundle it has no revision of as well: the
  textures and models of a bundle lie in it unpacked, since the game maps them, and need not travel
  that way. The layout is the update pack's (`src/xrContentSync/UpdatePack.h`, `AUTO_UPDATE.md`
  *The update pack*) with one file, the bundle, and one way to it, `chunks`: a row of the table is
  `{ u32 length; u32 packed; u8[16] first half of the chunk's SHA-256 }`, the frames follow it in
  order, and a chunk that does not get smaller lies as it is.
- `<bundle>.chunks`, from 1.6.0 on: the chunk map, for the clients of 1.6 and for a bundle without a
  pack. What it says to fetch is fetched out of the bundle itself.

A bundle of an earlier release gets its pack with the next content publication, under its own tag:
a new asset beside the ones that are there. The client asks for the pack first, then for the map,
and with neither fetches the bundle whole. What a pack weighs, measured on five bundles of the
content of 24.12.2026:

| Bundle | Bytes | Its pack |
| --- | --- | --- |
| `textures_03` | 972 248 099 | 781 597 177 |
| `textures_23` | 328 695 852 | 236 111 480 |
| `meshes_03` | 114 941 313 | 83 433 305 |
| `sounds_00` | 4 796 198 | 4 414 455 |
| `anims_00` | 452 478 | 52 209 |

The chunk map (`src/xrContentSync/ContentChunks.{h,cpp}`):

```text
u8[8] "DARCHUNK" | u32 version = 1 | u32 minimum, average, maximum chunk
u8[32] target SHA-256 | u64 target size | u64 chunk count
count x { u32 length; u8[16] first half of the chunk's SHA-256 }
```

The bundle is cut with content-defined chunking (below), in one function,
`ContentChunks::NextBoundary`, that the builder and every client share. Chunks average about
40 KiB - the boundary search starts 8 KiB in - so the 930 MB `textures_03` of 1.6.0 maps to
460 KiB.

A job is rebuilt when its slot has a local revision: a bundle-shaped file in `database\` with the
same group and shard - the previous revision an update has not retired yet, or a damaged copy
under the wanted name, most of which is usually still right - or a retired one in the cache. The
cache names a retired revision by its hash alone; `content-state.txt` still says which bundle a
hash was, since it records every bundle a pass has read, and a revision is taken from there when
the file is present at the recorded size. That is the path after an update by a client before
1.6.0, whose commit retires the old revisions even when the new ones did not arrive.

The local revisions are cut the same way and every chunk of the table is looked up by its key and
length. The target is then laid down in order as runs: copied out of a local file, or fetched by
`Range` from the pack, or without one from the bundle. Fetched runs closer together than 64 KiB are
merged, gap and all, and that gap is widened until a bundle needs at most 256 requests. The storage
URL the first request was redirected to is reused for the rest. By a chunk map a rebuild is taken
only when it fetches less than 80 % of what is left of the bundle; past that one streaming request
is simpler and barely larger.

The rebuild writes the same `content-cache\<sha256>.part` in the same order the streaming path
does, and feeds the same running digest, so everything after it is unchanged: resume (a part is a
prefix of the target however it was produced), the length check, the hash check, the rename. A
local file that changed under the plan, a packed chunk that does not come out, or a server that
answers a ranged request with `200`, hands the rest of the bundle to the streaming path from where
the rebuild stopped. A rebuilt bundle whose hash does not match is retried once, streamed whole.

What is read of a pack before the rebuild - its index and the chunk table - and the chunk map lie
in the cache as `<sha256>.pack.*` and `<sha256>.chunks.*` (`RangeStore`, as in `AUTO_UPDATE.md`)
until the bundle is there, so an estimate, the fetch after it and a resume ask for them once.

Neither the pack nor the map is trusted. They only say where to look: a wrong or hostile one costs
a wasted download, never a file that gets installed, because what is installed is what matched the
manifest's hash. What a base yields is kept per process by path,
size and write time, so the update check's estimate (`ContentDownload::Estimate`) and the fetch
that follows it read each base once.

### Content-defined chunking

Fixed boundaries would work only until something changed length, after which every later
boundary shifts and nothing matches; a rolling hash puts the boundaries where the *data* says, so
an insertion perturbs the chunk it lands in and leaves the rest recognisable.

The rolling hash is gear-style - `hash = (hash << 1) + gear[byte]` - over a 256-entry table
generated at run time from a fixed linear congruential sequence seeded with
`0x9e3779b97f4a7c15`, rather than shipped as a literal block: the only properties that matter
are that the values are well distributed and identical on every machine, and a seeded generator
says that more clearly than 256 magic numbers would. A boundary is declared when the hash has
the low bits of `AverageChunk - 1` clear, which over random data happens once per 32 KiB of
searched bytes - about 40 KiB per chunk, since the search starts at the minimum - and the
search is clamped to a window:

| Parameter | Value |
| --- | --- |
| `MinimumChunk` | 8 KiB |
| `AverageChunk` | 32 KiB |
| `MaximumChunk` | 128 KiB |

The average sets the granularity. Smaller chunks match more precisely across an edit but cost
more map entries and more range requests; 32 KiB against bundles of hundreds of megabytes keeps a
map well under a megabyte while still catching a small edit inside a large archive. The three
values are written into every map, and a client refuses a map cut with others rather than half
matching it.

## Retired: published deltas

1.4.0 shipped `.darpatch` deltas between two revisions of a bundle, published per pair of
releases and walked as a chain by the client. Chunk maps replaced them in 1.6.0 and the code that
built and applied them is gone. None was ever published: the first content release had nothing
to diff against, and the clients that read deltas (1.4.x-1.5.0) never fetched content during an
update at all - their prefetch asked for the target manifest with a declared size of zero and
refused its first byte - so on those clients the new content has always arrived through the
download dialog of the new version, which rebuilds from chunk maps. What remains is the empty
`[deltas]` section of the frozen schema, and `rejected-deltas.txt`, which the uninstaller still
removes from an installation an older version left one in.

## The game side

`ContentService` (`src/xrServices/ContentService.{h,cpp}`) runs two passes split by cost.

`Initialize()` is synchronous and cheap: parse the manifest, verify its content-id, confirm
`$arch_dir$` really is `{app}\database`, then stat every declared bundle. Missing and
wrong-sized files are the realistic failure — a runtime-only patch, an interrupted install —
and this catches them for a few dozen stats, in time for the play gate. It is called lazily
from `PlayBlocked()` too, because a launch driven by `user.ltx` console commands never
activates the main menu.

`StartVerify()` hashes on a worker thread, at most once per session, started from
`CMainMenu::Activate` next to `UpdateService::StartCheck()` and also from `Initialize()` so a
`-start` launch is not left latched for the whole session. A warm installation costs one stat
per bundle; a cold one costs a full read of the content set, and the duration is logged.

States (`ContentService::State`): `Unknown`, `Complete`, `Verifying`, `Repairing`, `Repaired`,
`Incomplete`, `Recovery`. Two are worth explaining:

- `Verifying` is deliberately permissive — the cheap pass already confirmed every bundle is
  present at the right size and the gate already refused anything it did not recognise, so the
  remaining hash check is not a reason to make the player wait. It is reachable only from a
  picture that is already good; an installation the cheap pass condemned is never promoted
  into it.
- `Recovery` means there is no usable manifest, which is distinct from `Incomplete` because
  there is nothing to repair *against*. Repair refuses and says the installation has to be
  reinstalled, rather than starting a download that cannot know what to download.

`Repaired` still blocks play: the bundles are on disk but the filesystem indexed its archives
at startup without them.

The play gate is `CLevel::StartServer` (`src/xrGame/run/Level_start.cpp`), not a menu button. It is
the first step of the plan `CLevel::net_Start` makes of a load, and therefore the single point
every route into a level passes through: the command `start`, the key `-start`, a new game, a
load and a change of level. It is also the only placement that holds when `user.ltx`, which is
run as console commands, starts a level - which is exactly what the project's own smoke recipe
does. It is a crash guard, not a product decision: with content unmounted a level load is a
missing-asset crash. It refuses the way every other start failure does — `CLevel::FailStart`
gives the plan up, and its last step, `CLevel::FinishStart`, takes the level down and brings the
menu back — rather than refusing from `net_Start` itself before the plan is made, which would
leave the process with the menu already off, a level object created and nothing to destroy it.

The dialog (`CUIContentWnd`, layout `gamedata/configs/ui/ui_content.xml`, written by
`tools/ui/system_windows_layout.py` like the other system windows, shipped inside
`xtra_dead_air_x64.xdb0` and never inside a bundle) offers **Download** or **Exit**. There is no
"play anyway". It tells the player what to do and what it costs at most - the missing bundles
weighed whole - and never which bundle is missing or why: that is for the log and the diagnostic
report, which still get every problem line. While a repair runs it names the stage (checking,
preparing, the download in mebibytes over a bar, installing); a repair that stopped says what
the player can do about it - check the connection, free the disk space it names - next to
**Try again**; a finished one asks for the restart. `CMainMenu::CheckContentDialog` sits above `CheckCrashReportDialog` in the
`OnFrame` precedence chain, and the main menu holds a line about it (`ui_mm_content_incomplete`, given by
`MenuSource.cpp`) while play is blocked. Strings live in
`configs/text/rus/dead_air_x64.xml` as `st_content_*` - every word the window shows,
including the repair stages and the failure kinds. The service reports a stage and a failure
kind (`ContentService::Stage`, `ContentService::Failure`) rather than text, and the window looks
the words up on the main thread: the table is cp1251 and the UI draws cp1251, while a Cyrillic
literal in the UTF-8 source reached the screen as mojibake in the first 1.4.0 runtime. The window shows the
download the way the update window does - `st_update_progress` with the mebibyte
count over the same bar.

**Repair always ends in a mandatory relaunch.** This is not a UX preference: the filesystem
indexes archives once at startup, and `CLocatorAPI::unload_archive` is broken — it erases a
single `m_files` entry and breaks out of the loop — so a bundle that arrives mid-session is
not usable in that session. `ContentService::Relaunch` restarts with the same command line.

`ModOptOut` gates neither verification nor repair. It covers the update check and the bug
report only. A modded installation is the *most* likely one to be missing content, and a
silent no-op there would be a per-installation opt-out granted by a mod.

Console commands: `dar_content_verify` (forced full re-hash, ignoring the state cache),
`dar_content_repair` (fetch and install what is missing), `dar_content_state` (dump the current
picture to the log). Read-only or repair-only; nothing that can skip content.

Diagnostics: `tell_content` (`src/xrCore/Debug/Report/Manifest.cpp`) writes `content_id`,
`content_manifest`, `content_incomplete` and `skipped_bundles` into `report.json`. The id is read
by a line scan rather than the full parser, because what a crash leaves on the disk may be broken,
and every bundle name goes through the existing `Sanitizer`. See
[`DIAGNOSTIC_REPORTS.md`](DIAGNOSTIC_REPORTS.md).

## Install, update and uninstall

(On Linux the setup is another program with the same order of steps: [`LINUX.md`](LINUX.md).)

**Install** (`packaging/dead-air-x64/installer/DeadAir-x64.iss`). `DeadAirContent.exe` — the
updater binary under another name — and `content-manifest.txt` are carried as `dontcopy`
payload. Ordering is the whole point:

1. `NextButtonClick` at `wpSelectDir` checks the folder - a game, an earlier installation, or a
   free folder - and the free space against `ContentBytes`, with `GameBytes` where the game itself
   is to come, before the download. `ExtraDiskSpaceRequired` is a display value only; Inno evaluates it after the
   content page has already spent the bandwidth.
2. `PrepareToInstall` runs `RunContentFetch` **first**, before any backup, before
   `RemoveObsoleteManagedFiles`, before `install-mode.txt` / `managed-files.txt` /
   `port-version.txt`. A failure there aborts the install with the installation untouched.
   A silent Setup fetches exactly like an interactive one — there is no page to skip, so
   content cannot become optional by accident.
3. The manifest - and `game-files.txt`, where the game itself is to come - is staged to `content-cache\pending-manifest.txt`, a fixed path the fetcher
   knows. It is never named on a command line, so nothing external can nominate what
   "complete" means for this installation.
4. The fetcher holds the named mutex `ContentPaths::FetchMutexName` for its lifetime and
   writes `content-fetch-progress.txt` on every tick (through a temporary, so the installer
   never reads a torn line). The wizard polls the mutex to tell "still working" from "died
   without writing a result", and the progress file's timestamp to tell "slow" from "stalled".
   Cancel is a flag file the fetcher watches; whatever landed stays in the cache as resume
   state.

   The mutex name reaches the wizard from the header and nowhere else: the installer build
   reads `FetchMutexName` out of `ContentPaths.h` and passes it as `/DContentMutexName`, and
   the script refuses to compile without it. The Setup first published for 1.4.0 carried a hand-typed spelling
   (`DeadAirRefined-ContentFetch` against the fetcher's `Local\DeadAirRefined.ContentFetch`),
   so its probe never found the mutex, and every fetch that outlived the ten-second start
   grace was reported as "Загрузка контента прервалась" while the fetcher itself kept
   downloading as an orphan. A retry then found the orphan's handles on the part files and
   failed as "the content cache could not be written"; a retry after the orphan had finished
   found the whole set in the cache and installed in seconds. That is why the wizard now
   stops a fetcher left over from an earlier attempt - cancel flag, then up to sixty seconds
   for the mutex to go - before it deletes anything, tells a stalled fetcher to stop instead
   of abandoning it, and why the fetcher declines to start while another one holds the
   mutex (exit 26, "another content download is still running"). Write failures carry the
   Windows error code, so a part file held open by another process (32) and a full disk
   (112) stop looking alike.

   The fetcher links the static CRT, with the zlib and minizip pieces it uses compiled into
   it, and the installer build fails if it imports `vcruntime` or `msvcp`: it runs out of
   Setup's temporary directory, where the app-local runtime the game ships is not present,
   and a fetcher that dies loading a DLL looks exactly like an interrupted download.
5. Only then does the latch get written and the payload get installed. `CurStepChanged` at
   `ssPostInstall` runs `--content-commit`. An Inno install cannot be failed from there, so a
   failed commit is not a rolled-back install: the latch stays, the gate refuses what it
   cannot vouch for, and the first launch goes to repair.

Install and uninstall also refuse while the game is running: the engine holds a named mutex for
its whole lifetime (`src/xr_3da/Platform/Windows/Main.cpp`, `ContentPaths::GameMutexName`) and `[Setup]
AppMutex` names the same string, `Local\DeadAirRefined.Game`, which Inno records into the
uninstall data as well, so the guard covers both directions. It is not a single-instance guard —
an existing mutex is fine, the handle just has to outlive the process. `Local\` rather than
`Global\`: a global mutex needs a privilege a standard user does not reliably hold, and setup
stays in the same session even when it elevates.

Updater exit codes: `0` ok, `26` the work could not be completed, `27` the installation cannot
be worked on at all. `--content-plan` reports what would happen and whether there is room,
writing nothing. `--content-fetch` downloads and verifies into the cache. `--content-commit`
installs from the cache and is idempotent — arriving with the work already done is success.
`RestartAndApply` appends `--content-commit` as a belt to the game's braces; an updater built
before the content system silently ignores the unknown argument, which is what makes the first
content release work.

**Update** (`UpdateService.cpp`, `prefetch_content`). Content cannot travel in the update ZIP, so
the incoming version's content is put in place around the update rather than inside it. Once the
payload is downloaded and before the update is offered as ready, the service fetches
`Dead-Air-Refined-<version>-content-manifest.txt` and **verifies it against the `sha256:` digest
the release's own asset listing carries for it** before parsing a line — this file decides what
the next gigabytes are, so an unverified copy of it is worth nothing — then checks its
content-id and resolves it against the installed `database\`. Usually there is nothing to do and the pass
ends there. When there is, the latch is written **before the first byte lands** (reason
`update-commit`), because the cache is about to hold bytes for a version that is not installed
and a crash in between must not read as a healthy installation.

**Into the cache and no further.** Installing here would mean moving files the running game has
mapped and demoting the bundles it is currently reading, and it would survive neither. The
rename happens after this process exits — that is what the appended `--content-commit` is for —
so the player pays one restart rather than a restart and then a download. The whole prefetch is
best-effort: every failure is logged and the update proceeds anyway, because the worst outcome
is the installation the player would have had regardless — incomplete, offering to repair, with
whatever did arrive still in the cache as resume state.

**Bundles are never `ManagedFiles`** (`BuildManagedFiles`, `DeadAir-x64.iss`). Their names
change whenever their bytes do, so a bundle in that list would be deleted from `database\` the
moment a version renamed it — outside the content commit, destroying the very file the commit
wanted to demote — and copied into every backup at gigabytes a time. `content-manifest.txt` is
different and does belong: two kilobytes, and the record of what the installation should
contain.

**Uninstall** (`CurUninstallStepChanged` → `RemoveContentBundles`). Content goes **first**, and
the ordering is load-bearing: `content-manifest.txt` is a managed file, so the runtime removal,
the x86 restore and `RemoveControlMetadata` all delete it, and losing it before the sweep would
destroy the only record of what had to be removed. The function refuses outright if `database\`
is a reparse point (a junctioned `database\` shared between installations would lose both),
deletes every `[bundles]` entry, then sweeps `xtra_dead_air_x64_content_*.xdb0` for anything a
failed mid-update state left behind, then removes `content-cache\`. A file that will not delete
is handed to `MoveFileExW` to be deleted at the next start of Windows, and whether *that* succeeded decides the return
value — survivors are named to the user rather than assumed gone.

`[UninstallDelete]` deliberately has **no** `database\xtra_dead_air_x64_content_*.xdb0` entry:
Inno's wildcard deleter has no reparse-point check. `RemoveContentBundles` is the sole delete
authority for that directory. `RemoveControlMetadata` removes all four content files —
`content-manifest.txt`, `content-state.txt`, `content-incomplete.txt` and
`rejected-deltas.txt` — and sweeps `appdata\vfs-index-*.cache` in code rather than only through
`[UninstallDelete]`,
because those entries are baked into `unins000.dat` at install time and never run for an
installation made by an earlier Setup — which is exactly the one carrying the accumulated
index caches.

**The files of the game itself** go with an installation that downloaded them, and only with it:
`RemoveGameFiles` deletes what `{app}\.dead-air-x64\game-files.txt` names, before
`RemoveControlMetadata` deletes the list. Saves, modules and mods stay, and the folder is then free
for another whole installation.

## The game itself

An installation into an empty folder is a whole one: the archives of Dead Air 0.98b, its
`fsgame.ltx` and `credits.txt` come from the assets repository like the bundles, byte for byte and
under their own names, because every mod and every save of the game counts on them. An
installation laid over a game that was there - Dead Air 0.98b, Revolution II - never downloads one
of these files and knows nothing of them.

What they are says `packaging\dead-air-x64\content\game-files.txt`, schema
`dead-air-refined.game/1`:

```
schema=dead-air-refined.game/1
game=0.98b
release=game-0.98b
[files]
<sha256>	<size>	<place below the installation, with '/'>
```

- **The list makes the installation answer for them.** Setup stages it as
  `content-cache\pending-game.txt` for the fetch and lays it down as
  `.dead-air-x64\game-files.txt` once everything is there. Where that file is,
  `ContentManifest::AddGameFile` adds its rows to the manifest's bundles, and the one resolver, the
  one download with its packs, its resuming and its fallbacks, the one commit and the one repair
  serve both. Where it is not, there is nothing to add. The `content-id` is the bundles' alone.
- **A file of the game that is there is taken as it is.** A mod may have put its own in its place,
  as mods of Dead Air do; only a missing one is a fault, and the repair brings it back. The bytes
  are looked at when the player asks for the whole check (`dar_content_verify`), and a repair
  after it puts the original back.
- **The game does not change, so its release is published once**, under a tag of its own
  (`game-0.98b`): each file whole, its chunk map and its pack.
- **An asset of the original is changed in the assets repository**, never in these archives: the
  changed file goes into `source/gamedata` there under the path it has in the game and out with the
  next content release. The bundles are mounted after the game's archives and win ("Mount order"), so
  a whole installation and one laid over a game that was there both get it, as a delta, and a mod that
  counts on the original's archives finds them as they were.

```powershell
python tools\package\game_files.py list <a pristine Dead Air 0.98b>
python tools\package\game_files.py pack <a pristine Dead Air 0.98b> <bundle cache>
python tools\package\game_files.py publish <bundle cache>        # says what is missing there; --go uploads it
```

`build_dead_air_x64_installer.ps1` takes the committed list by itself (`-GameFiles` names another
one: the synthetic game of `Test-InstallerContentFetch.ps1`).

## Building and publishing

### The assets repository holds no content

`MMadmer/Dead-Air-Refined_Assets` exists to hang releases off, not to store bytes. Its
`.gitignore` excludes the authoring tree, the bundle cache and the generated manifest, so no
content object ever enters git there; the bytes live only as release assets, which are already
content-addressed and immutable without git's help. What is versioned is a README and
`index/content-<version>.txt`, the ledger `publish_dead_air_x64_content.ps1` writes after an
upload — a few kilobytes per release, and the only local record that makes the never-replace
rule auditable without asking GitHub.

One consequence is easy to trip over: a GitHub release hangs off a tag, and a tag needs a
commit. A repository with zero commits cannot take a release at all, so
`gh release create` — and therefore the publisher — fails against a genuinely empty one. The
README commit is what makes the repository publishable.

Neither the authoring tree nor the bundle cache can be regenerated from anything in git, and a
repack is not guaranteed to reproduce published bytes, so both need a backup that is not this
repository.

### The builder

`tools/package/dead_air_x64_content_bundles.ps1` turns an authored gamedata tree into bundles
plus the manifest:

```powershell
dead_air_x64_content_bundles.ps1 -SourceRoot <tree> -BundleCache <dir> `
    -OutputManifest <path> -PortVersion 1.4.0 -ReleaseTag content-1.4.0 `
    [-PreviousManifest <manifest of the last release>] [-GroupsFile <path>] `
    [-DisjointFrom <compat archive>] [-AllowRepack] [-DeltaTool <path>]
```

It hashes the source in parallel, assigns each first-level directory to a group and shard
(appending new ones to `groups.ltx`), computes the content digest per bundle, and reuses the
cached bundle when that digest already has one. Reuse is what keeps an unchanged bundle free
across releases; `-AllowRepack` forces packing and exists for diagnosis only. Every
bundle's chunk map is cut once, by `GrizzlyDelta.exe --chunk-map` (`-DeltaTool`, built by the
ordinary engine build into `bin\x64\Release\`), and its pack is made once, by
`update_pack.py bundle` (Python with the `zstandard` package), which has the client's code make the
bundle out of it before it is kept. Both stay in the cache beside the bundle as `<bundle>.chunks`
and `<bundle>.pack`.

`-PreviousManifest` takes the content manifest of the last published release. A bundle that manifest
names keeps the tag it was published under, so the manifest of a release points at several content
releases and only what is new goes up. A release is always built with it; without it every bundle is
named under `-ReleaseTag`, which is right for the first release and for a content nobody publishes.
The answer counts what is new (`New`, `NewMB`).

**Never delete the bundle cache.** It is what makes an unchanged bundle free, and a repack
reproduces the published bytes only from exactly the files they were packed from.

Each freshly packed bundle goes through `New-XdbArchive`
(`tools/package/dead_air_x64_archive.ps1`), which packs with `GrizzlyPack.exe` (`src/utils/GrizzlyPack`,
built by the ordinary engine build into `bin\x64\Release\`) and then has AXRToolset's
`converter.exe` unpack it and compares every member hash: the program that reads the archive back
is not the one that wrote it. `GrizzlyPack` writes the same bytes for the same files on every machine,
and for stored files they are the bytes `converter.exe -pack` wrote in the releases before it - a
repack of the whole content into an empty cache gives the published names. The generated header sets `auto_load = true`,
`entry_point = $fs_root$\gamedata\` and `level_ver = <content digest>`; the compatibility
archive keeps its hand-maintained `level_ver`, since it is version-coupled to the engine and
bundles are not. The builder also asserts that no vpath appears in two bundles, and (with
`-DisjointFrom`) that none appears in the compatibility archive as well.

#### Compressed kinds

`[compress] extensions` of `groups.ltx` names the kinds whose files are compressed inside their
bundle: every file on its own, LZO1X-999, the form `CLocatorAPI::file_from_archive` has always
read, with a file that would save less than a sixteenth stored. Everything else is stored and the
engine maps it without a copy.

Only `.st9`, the SpeedTree models, is on the list. Their twelve bundles, 89-115 MB each, are 1 168 MB for 3 357 MB of
models (35 %), a model unpacks in 5-10 ms, and Cordon's 46 models load in the time they took
stored. The textures are not: block-compressed pixels keep 77-97 % of their size, and every player
would download six gigabytes again for it. A kind is added when it shrinks by a lot and is read
whole; adding one repacks every bundle that holds a file of it. A bundle without such a file keeps
its content digest and with it its published name.

Files are compressed one by one, so a chunk map still finds what did not change: with one model of
ten replaced, a client fetches 12.9 MB of a 104 MB bundle. `[assign]` names every model by itself, so
a species lies in one bundle and a new model never moves another.

`tools/package/build_dead_air_x64_installer.ps1` takes `-ContentManifest`, copies `DeadAirUpdater.exe` to
`DeadAirContent.exe`, derives `ContentBytes` from the manifest's declared sizes plus 10 %, and
hard-throws when the manifest is missing or declares no bundles. `SHA256SUMS.txt` covers the
installer artefacts; it structurally cannot cover bundles, which are covered by the manifest
itself and by digest verification against the assets release.

### The local development loop

Content changes several times a day while a version is being built, and none of it is published
yet. That leaves the developer's own installation as the one machine that can never satisfy its
own manifest: the game would sit in `Incomplete`, and its repair button would ask GitHub for a
`content-<version>` release that does not exist. Publishing a release per edit is not an answer —
a published tag is permanent.

`tools/package/deploy_dead_air_x64_content.ps1` closes that loop. It does what
`ContentCommit::Run` does, against the bundle cache instead of a download cache: latch, install
everything the manifest names, demote what it no longer names into the content cache, write the
manifest, drop the state cache, re-verify by hash, clear the latch. It is a development tool and
ships to nobody.

```powershell
tools\package\dead_air_x64_content_bundles.ps1 -SourceRoot <tree> -BundleCache <cache> `
    -OutputManifest <manifest> -PortVersion 1.4.1 -ReleaseTag content-1.4.1
tools\package\deploy_dead_air_x64_content.ps1 -Manifest <manifest> -BundleCache <cache> `
    -GameDir (tools\place.ps1 game)
```

The one rule it does not relax is the one that matters: nothing enters `database\` that has not
matched the manifest's SHA-256 first, and the copy goes through a `.deploy-part` temporary so an
interrupted run cannot leave a short file under a name that promises a hash. A bundle cache that
does not match the manifest stops the run rather than installing something the game will reject.

Two consequences worth stating. A QA rig whose `database` is a junction to the real installation
only needs the real one in `-GameDir`; the junction carries the bundles across. And the game must
be restarted afterwards — archives are mounted once at startup, so a bundle that arrives during a
session is not picked up, which is the same reason an in-game repair ends in a mandatory relaunch.

### What nothing reads

`tools/package/content_audit.py` goes over the authored tree and the overlay and says what a player
would download for nothing. It only reads, takes a minute and a half and keeps nothing.

```powershell
python tools\package\content_audit.py --details <classes.md> --list <paths.txt>
```

A file is read when something names it: a config, a script, a layout, a model, a level, a spawn, a
shader, a list of materials or of particles, an effect, a module, a line of the engine; or when the
archives of the original game (`--game`, the ones of `game-files.txt`) hold a file under the same path,
which this one stands for. What is read names more that is read, a wildcard stands for all it takes in,
and the folders the engine and the scripts read whole (texts, weathers, descriptions of pictures,
scripts) are listed at the head of the tool. `--base <archive>` adds an archive of another game this
one may be laid over: a file only that game asks for is read too.

| Class | What to do with it |
| --- | --- |
| Nothing names them | May go. |
| Equal to the game's own | May go: the archives of the game hold the same bytes under the same name. |
| Named by a document alone | An interface for authors stays; a document that is behind is corrected. |
| Not certain | The name is put together by the code: look at how, by hand. |
| The same bytes under several names | Stays: every name is asked for by itself. |
| Pictures of the game's that the game itself shows nowhere | Stays: a level or a model of a mod may show them. |
| Pictures only plants of the levels wear | Stays: logs, windfalls, stumps, reeds, plants the data does not name, those of mods and `r__trees 0` are drawn by them ([`TREES.md`](TREES.md)). |
| Pictures without block compression, of more than 4096 pixels | For an eye: the engine loads every picture whole at `texture_lod 0`. |

`--list` writes the first two classes. **What is taken out of a published bundle costs its players a
new chunk map (20 bytes for every 40 KB of the bundle), a new archive index and a chunk or two at every
cut, and the bundle is written anew on their disk.** A few kilobytes wait for the first change the
bundle needs for another reason; megabytes go at once. A file whose bundle is not published yet costs
nobody anything.

### Authoring rule for `.ogg`

X-Ray reads its own sound block out of `user_comments[0]` as raw bytes — a u32 version, then
min/max distance, base volume, game type and AI distance
(`CSoundRender_Source::LoadWave`). Every ordinary encoder writes its own tag there instead
(`encoder=Lavc...`), which the engine reads as an unrecognised version and reports as
`! Invalid ogg-comment version` on every load. The file still plays: with nothing readable the
engine keeps `SoundSourceInfo`'s defaults (minDist 1, maxDist 300, maxAIDist 300, gameType 0).
What is lost is the file's ability to state its own distances, and the log fills with a warning
per sound per start.

So every `.ogg` authored outside the SDK is stamped before it is packed:

```powershell
python tools\audio\stamp_xray_ogg_comment.py <file.ogg> <minDist> <maxDist> <volume> <gameType> <maxAIDist>
```

It rebuilds only the page carrying the comment header, leaves the audio bytes untouched, keeps
the encoder's own tags after the block, and is idempotent — re-stamping the same values
reproduces the file byte for byte, which matters because a changed byte is a changed bundle and
a re-download for everyone.

Set `gameType` to 0 for anything ambient. A non-zero game type raises an AI sound event, and
wind rustle that NPCs can hear is a rustle that gets the player shot at.

### What the first content set actually is

The cutover measured, so the numbers in this document are not projections. 1.4.0 moved 40
binary files out of `packaging/dead-air-x64/compatibility/gamedata/` — 19,204,670 B, 94.4 % of
the compatibility tree by size: 29 in `textures/`, 5 in `sounds/`, 4 in `meshes/`, 2 in
`anims/`. The 130 files that stayed are scripts, shaders and configs, which are version-coupled
to the engine and belong in a payload that ships with it.

Two consequences worth keeping in view. The compatibility archive drops from about 20.3 MB to
roughly 1.15 MB, which is what makes an update archive small again. And the shard table is
pinned for the projected 5 GB rather than for today's 19 MB: at a 250 MB target the current set
is one shard per group, and letting it stay that way would mean re-sharding later, which
renames bundles and costs every installed player a full re-download.
`tools/qa/Test-ContentScale.ps1` exists to keep that projection honest — it runs the real
layout policy over a synthetic 5 GB tree.

QA: `tools/qa/release-mock` (Go) serves the assets on loopback, ranged and through a storage
redirect, with `-norange`, `-drop-after` and `-throttle` modes and a request log;
`tools/qa/Test-ContentFlow.ps1` drives the real updater binary against it (fetch, resume, a 200
answer to a ranged request, a tampered cache file, commit, latch, and the rebuilds from chunk
maps with their fallbacks);
`tools/qa/Test-ContentGate.ps1` boots the real engine on
the QA rig for the gate cases — missing, truncated, corrupt index, flipped byte, stale and
unrecognised leftovers, no manifest, leftover latch. `docs/dead-air/TEST_MATRIX.md` lists them
with their last passes.

## Invariants

These are the rules the rest of the system is allowed to assume. Each one is load-bearing for
something specific.

1. **Of ours `database\` contains only complete, hash-verified bundles the installed manifest
   declares.** Nothing partial, nothing intermediate, nothing from another version. This is
   what lets the engine mount a bundle without validating it first.
2. **A bundle's filename carries the SHA-256 of the packed file.** Name and bytes are 1:1
   forever, which is what makes an unchanged bundle free and a replaced asset unrecoverable.
3. **Bundles enter `database\` only by renaming a cache file whose hash already matched.**
   Nothing writes into `database\` directly, so a partial file or a half-rebuilt bundle cannot
   acquire a bundle name — structurally, not by a check somebody could remove.
4. **Add before delete, always.** Obsolete bundles are demoted to the cache after the
   replacements are in place, never deleted inside a commit. Too many bundles is a tidy-up;
   too few is a broken game.
5. **Bundles are never managed files.** Their whole lifecycle belongs to the content commit
   and the cache collector. Anything else that deletes by list would delete them at the wrong
   moment, and anything that backs up by list would copy gigabytes.
6. **Content has no opt-out, no skip switch and no build flag that omits it.** The maintenance
   installer is a separate compile that physically cannot contain the fetch block; the QA
   override redirects the source and never skips the fetch.
7. **The trust root is the installed `{app}\.dead-air-x64\content-manifest.txt`**, which
   arrived inside a hash-verified payload. No manifest path is ever accepted on a command
   line. The one manifest that has not been installed yet — a fresh install's — is staged at a
   fixed path under the cache and found there, never named by the caller.
