# XMS module metadata, the Mods menu and module updates

This document is the contract between Dead Air: Refined, the authoring tool and every
published XMS module. Sections marked **frozen** describe what an installed
module or a published release relies on; they change only by addition.

## 1. Manifest metadata

`mod.ltx` gains optional keys. An engine that does not know them ignores them.

```ini
[module]
id          = madmer.agroprom_story
name        = Agroprom Story
version     = 1.2.0
author      = Madmer
description = "A quest line on Agroprom.\nRequires a new game."
website     = https://ap-pro.ru/forums/topic/1234-agroprom-story/

[update]
github      = Madmer/agroprom-story
```

| Key | Meaning |
|---|---|
| `[module] author` | Display text. |
| `[module] description` | Display text, may span lines through `\n`. |
| `[module] website` | The module's page. AP-PRO or ModDB only, see 1.3. |
| `[links]` | Where the module's card leads, a key per service: see 1.5. |
| `[module] thumbnail` | A 256 x 256 DXT1/DXT5 DDS inside the module, shown next to it: [MOD_CATALOG.md](MOD_CATALOG.md) 6.1. |
| `[module] tags` | Words of a fixed list the Mod Browser filters by: [MOD_CATALOG.md](MOD_CATALOG.md) 6.2. |
| `[update] github` | `owner/repo` of the GitHub repository whose releases update the module. |

### 1.1 Text (**frozen**)

- `mod.ltx` is UTF-8 without BOM. A BOM is skipped; a file that is not valid
  UTF-8 is read as Windows-1251.
- `name`, `author` and `description` may be enclosed in double quotes. Inside
  quotes `\n` is a line break, `\"` a quote and `\\` a backslash, and `;` does
  not start a comment. Every other value is taken as written.
- `name`, `author` and `description` may be a string table id. The Mods menu
  resolves an id through the game's string table - the module ships the text in
  its own `gamedata\configs\text\<language>\*.xml` - and shows anything that is
  not an id as written. A disabled module is not mounted, so its ids stay
  unresolved until it is enabled.

### 1.2 Version (**frozen**)

One to four dot-separated decimal numbers: `1`, `1.2`, `1.2.0`, `1.2.0.4`.
Missing components count as zero, so `1.2` equals `1.2.0`. Anything after the
numeric part is ignored for ordering. A version that does not start with a
number is older than every valid one. A release version is at most 32
characters of `A-Z a-z 0-9 . _ + -`.

### 1.3 Website (**frozen**)

The game opens a website only when all of these hold; otherwise the key is
ignored and the button stays disabled:

- the scheme is `https://`, in lower case;
- the host - everything up to the first `/` - is exactly `ap-pro.ru`,
  `www.ap-pro.ru`, `moddb.com` or `www.moddb.com` in any case, with no user info
  and no port;
- the rest consists of `A-Z a-z 0-9 - . _ ~ / ? # & = % +` only;
- the whole URL is at most 512 bytes.

The allow-list is code, not
configuration: extending it is a game release.

### 1.4 Update source (**frozen**)

`owner/repo`: the owner is 1-39 characters of `A-Z a-z 0-9 -`, the repository is
1-100 characters of `A-Z a-z 0-9 - . _` and is neither `.` nor `..`. One key
names one provider; another provider would be another key.

### 1.5 Links

```ini
[links]
ap_pro   = https://ap-pro.ru/forums/topic/1234-agroprom-story/
moddb    = https://www.moddb.com/mods/agroprom-story
telegram = https://t.me/agroprom_story
discord  = https://discord.gg/abc123
boosty   = https://boosty.to/madmer
patreon  = https://www.patreon.com/madmer
```

A module's card shows a small round picture for every link it has, in this order:
AP-PRO, ModDB, GitHub, Telegram, Discord, Boosty, Patreon. Each key takes a page of its
own service and nothing else; one that is not is ignored with a line in the log, and the
others stay. The rule of 1.3 holds for every link - `https://` in lower case, the host
whole and in any case, no user info and no port, the same characters after it, 512 bytes
at most - with the hosts of the kind:

| Key | Hosts | And |
|---|---|---|
| `ap_pro` | `ap-pro.ru`, `www.ap-pro.ru` | |
| `moddb` | `moddb.com`, `www.moddb.com` | |
| `telegram` | `t.me`, `telegram.me` | a page: something after the `/` |
| `discord` | `discord.gg`; `discord.com`, `www.discord.com` | a page; on `discord.com` the path starts with `/invite/` |
| `boosty` | `boosty.to` | a page |
| `patreon` | `patreon.com`, `www.patreon.com` | a page |

**GitHub is not written**: the card's GitHub link is `https://github.com/<[update]
github>`. `[module] website` (1.3) is the one link of a manifest written before this
section: the game reads it as the `ap_pro` or the `moddb` link, whichever host it has,
while `[links]` names none of that kind. The hosts are code, like the website's:
extending them is a game release.

## 2. Release contract (**frozen**)

A module release is an ordinary GitHub Release. The game looks only at the
release GitHub marks **Latest** - drafts and pre-releases are invisible - and
reads three kinds of assets from it:

| Asset | Name | Read |
|---|---|---|
| Release descriptor | `<module id>.update.ltx` | on every check |
| File index | named by the descriptor | when an update is on offer |
| Package, one or more | named by the descriptor | in byte ranges, while updating |

Every asset is fetched from

```text
https://github.com/<owner>/<repo>/releases/latest/download/<asset name>
```

The GitHub REST API is not used: it allows an anonymous address 60 requests an
hour, which a handful of installed modules would exhaust between them. A
repository may serve several modules as long as every release carries the
assets of each.

A release is always complete and self-contained: it carries every file of the
module and refers to no other release. What makes an update small is the client,
not the publisher. The index says which bytes of which package hold each file;
the client compares it with the files it already has and asks for the rest with
HTTP `Range` requests. The distance between the installed version and the
released one does not matter - one version behind or twenty, the download is
what actually differs, and nobody has to publish a patch for it. A publisher who
wants less than whole files to travel adds an update pack (2.6), which may be
missing and never replaces anything of the release.

### 2.1 Descriptor

UTF-8 ini, at most 64 KiB.

```ini
[release]
schema        = 1
id            = madmer.agroprom_story
version       = 1.2.0
requires_game = 1.4.2
files         = 412
unpacked      = 181403648
index         = madmer.agroprom_story-1.2.0.files, 61538, 2c26b46b68ffc68ff99b453c1d30413413422d706483bfa0f98a5e886266e7ae

[packages]
madmer.agroprom_story-1.2.0.zip = 48211044, 9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08
```

| Key | Required | Meaning |
|---|---|---|
| `schema` | yes | Descriptor schema, currently `1`. |
| `id` | yes | Must equal the installed module's id. |
| `version` | yes | Version of the release, grammar of 1.2. |
| `requires_game` | no | Lowest Dead Air: Refined version (`MAJOR.MINOR.PATCH`) the release runs on. |
| `files` | no | Number of files in the release. When present it equals the index. |
| `unpacked` | no | Total size of those files in bytes. When present it equals the index. |
| `index` | yes | The file index: `<asset name>, <size in bytes>, <SHA-256 hex>`. |
| `update_pack` | no | The update pack (2.6): `<asset name>, <size in bytes>, <SHA-256 hex>`. Read by Dead Air: Refined 1.7.0 and later; what is malformed counts as missing. |
| `[packages]` | yes | One line per package: `<asset name> = <size in bytes>, <SHA-256 hex>`. |

Two optional sections may follow: `[card]`,
what the Mod Browser shows about the module, and `[signature]`, last, the author
key's signature over every byte before it - the card, the index hash and the
package hashes alike ([MOD_CATALOG.md](MOD_CATALOG.md) 3.1 and 4). An updater
that does not know them ignores them (2.4); one that does refuses a catalog
module's release that is not signed by the key the catalog names. A signed
descriptor is never edited afterwards: any changed byte breaks the signature.

An asset name is 1-128 characters of `A-Z a-z 0-9 - . _` and does not start with
a dot; a package ends with `.zip`, the index with `.files`, the update pack with
`.pack`. At most 64 packages.
They are named `<id>-<version>.zip` - `<id>-<version>.partN.zip` when it
splits a module: a package holds at most 512 MiB of files, so it stays under the
650 MB VirusTotal takes (every package of a catalog module is scanned,
[MOD_CATALOG.md](MOD_CATALOG.md) 11) and under GitHub's 2 GiB asset limit; a
single larger file gets a package of its own - and `<id>-<version>.files`.

### 2.2 File index

UTF-8 text, at most 64 MiB, one record per line, fields separated by single
spaces:

```text
xms-files 1
pack madmer.agroprom_story-1.2.0.zip
file 9f86d0...0a08 1284 1 4096 517 8 spawn/l01_escape.xspawn
file 2c26b4...e7ae 394 1 66 214 8 mod.ltx
```

- The first line names the format and its version.
- `pack <asset name>` - a package of `[packages]`. Packages are numbered from 1 in
  the order of these lines.
- `file <sha256> <size> <pack> <offset> <packed> <method> <path>` - one file of
  the module: the SHA-256 of its content in lower-case hex, its size in bytes,
  the number of the package that holds it, the offset of the first byte of its
  stored data inside that package, the length of that data, how it is stored
  (`0` as is, `8` raw deflate - the ZIP method numbers), and its path: the rest of
  the line, relative to the module folder, with forward slashes.
- A line that starts with any other word is ignored.
- A path has no empty, `.` or `..` component, no `< > : " | ? * \`, no control
  character, no component ending in a dot or a space, and no reserved device
  name (`con`, `nul`, `com1`, ...). No path occurs twice.
- The index lists `mod.ltx`, whose `[module] id` and `version` equal the
  descriptor's.

### 2.3 Package

- A ZIP archive: stored or deflated entries, ZIP64 where needed, no encryption,
  no spanning. Every entry is `modules/<module id>/` followed by its index path,
  and a name outside ASCII carries the ZIP UTF-8 flag. The same archive is
  therefore the manual installation: extracted into the game folder it lands
  where the game reads modules from.
- The game never reads ZIP structures. It addresses a package through the index
  alone, so an archive must not be rewritten once its index exists - repacking
  moves the data and the offsets with it. Whatever the bytes at an offset turn
  out to be, a file is accepted only when it matches its size and SHA-256.

### 2.4 Evolution

- A client ignores keys, sections and index records it does not know. New
  capabilities arrive as new optional ones under `schema = 1` and `xms-files 1`.
- `schema` and the index version rise only for a release an older client must
  not install. Such a client reports that the game has to be updated first and
  installs nothing.
- The asset names, the download URL and every rule of 2.1-2.3 stay valid for as
  long as the game supports XMS modules. A release always carries its complete
  packages and index.

### 2.5 Publishing (informative)

Nothing here binds the game; it says what a publisher has to get right.

- Only the descriptor's name is fixed. The tag, the title and the notes of the
  GitHub release are the author's: the game reads none of them - with one exception, where
  nothing depends on it: to find the release of an older installed version when it holds a
  module installed by hand against the mod catalog ([MOD_CATALOG.md](MOD_CATALOG.md) 14.1), it
  asks for the tags the authoring tool writes, `v<version>` and `v<version>-r<N>`. A release under
  another tag is simply not found there. Which release is
  newer is decided by the descriptor's `version` against the installed
  `mod.ltx`, never by a tag or a date. The authoring tool's **Releases** window edits
  the title and the notes of a release that is out and leaves the rest alone -
  including the Latest mark, which GitHub's default for an edit would move.
- The game sees a release the moment GitHub marks it Latest, so a release must
  be complete by then. The authoring tool uploads the assets into a *draft*, compares
  what GitHub stored with what it packaged (name, size, SHA-256 digest), and only
  then publishes the draft as the latest release. At the end it fetches the
  descriptor from the URL of section 2 and reports whether it is served.
- A published release is never overwritten: the authoring tool refuses to publish a tag
  that already exists. Other files under the same version go out the long way
  round - delete the release, publish the version again - and the game notices
  (3.1): to a client that has version `X`, a release `X` with other content is an
  update like any other, told to the player as a fix. A higher version remains
  the plain way to ship a change. One thing GitHub does on its own: a release
  deleted and published again under the SAME tag keeps its download address, and
  that address goes on answering with the deleted files for several minutes -
  the game sees the old descriptor until then. Right after a deletion the authoring tool
  therefore publishes the version under a fresh tag (`v1.0.0-r2`), whose address
  is new.
- Deleting a release takes its git tag with it in the authoring tool, release first: a
  published release whose tag goes first falls back to a draft. Once the latest
  release is gone GitHub marks the newest remaining one Latest, and that is what
  the game is served from then on; a client that already has a higher version
  than the one served stays where it is.
- The repository has to be public: the game downloads anonymously.
- One repository per module is the simple arrangement. The authoring tool publishes one
  module per release, so it refuses when the current latest release carries the
  descriptor of another module - its own release would hide that module from
  its players.

### 2.6 Update pack

An optional asset, `<id>-<version>.pack`, named by `update_pack` of the
descriptor: smaller ways to files of the release for a client that holds other
versions of them. It is an addition in the terms of 2.4 - a client that does not
know the key takes whole files out of the packages, and so does one that finds the
pack missing, refused, of another size, damaged or of no use.

- The format is the game's own update pack ([AUTO_UPDATE.md](AUTO_UPDATE.md), *The
  update pack*): a file packed whole with Zstandard, a patch from an older version
  of it, or its content-defined chunks, each under the SHA-256 of what it makes.
- `source <tag> <asset> <size>` in it names the pack of an older release of the
  same repository, fetched from `/releases/download/<tag>/<asset>`. That is how a
  module several versions behind arrives by a chain of patches. When that release is
  gone, another way is taken; so nothing but the size of a download depends on it.
- **Nothing in a pack is trusted.** A file made with it is accepted when it has the
  size and the SHA-256 the file index names, and no other. The descriptor's
  signature covers the index and the packages, and VirusTotal has seen the
  packages; a pack can only lead to those same bytes.
- `python tools\package\update_pack.py module` makes one from the new index and the
  older ones, each with its packages beside it, proves it with the client's code
  and prints the `update_pack` line. The line belongs to the descriptor before it is
  signed.

## 3. Client behaviour

### 3.1 Check

Runs once per process when the main menu opens with no level loaded, and again
for every module whose check failed when the Mods window opens. Modules without
`[update] github` are skipped.
Per module the client fetches the descriptor and compares:

| Result | State |
|---|---|
| HTTP 404 | no release |
| descriptor invalid, id mismatch | check failed |
| `schema` above 1 | blocked |
| `requires_game` above the running game | blocked; available, said as made for that game, when the player takes other game versions |
| `version` above the installed one | available |
| `version` equal to the installed one, content differs | available, as a fix |
| otherwise | current |

**Other game versions** is the player's word, off unless they turn it on (the Mods window's header,
the console's `mods_any_game_version 1`, kept in the player's settings): a release whose
`requires_game` is above the running game is then installed and updated all the same - from the
Mod Browser too - and the Mods window says it is made for that game and may not work on this one.
A descriptor of a `schema` this game cannot read stays blocked whatever the player says: nothing of
it can be read. Turning it on or off judges again every module that waited for it.

For an available update the client also fetches the index and tells the player
how much there is to download: what it takes to get every file the installed
module does not hold under the same path and size, by the ways of the update pack
where there is one. It is an estimate - the update itself decides by content. It is
worked out after the check, one module at a time and only while no update,
installation or check waits; until then the offer quotes the packages whole.

**The same version, published again.** An author may delete a release and
publish its version a second time with other files. Numbers cannot tell the two
apart, so for a release of the installed version the client compares content:
it fetches the index and checks that the module holds every listed file under
its path with the listed size and SHA-256. Files the module holds beyond the
index do not count. When everything matches the module is current; when
anything differs the release is offered like any update - same staging, same
delta - and the Mods menu words it as a fix by the author rather than as
"version X is available" over an installed X.

A module installed by hand that the mod catalog lists under its own repository is first held
against the catalog ([MOD_CATALOG.md](MOD_CATALOG.md) 14.1): byte for byte a release, it is
taken for a browser installation before the rest of the check, which then holds its update to
the catalog's rules. Found to be no release - edited, with files of the player's - it is never
offered a release of its own version: what differs is the player's, not the author's fix, and
the release would overwrite it. It is "up to date" with a note that it differs, and a higher
version is offered as usual.

The comparison reads the whole module, and the estimate for another version much of
it, so the answer is kept in `modules\.update_state`, one line per module: the
SHA-256 of the index it was made against, the size and time of the installed
`mod.ltx`, whether the content is the same, and the bytes to download. While the
index and the manifest still hold the answer is reused and neither the index nor the
module is read; a staged update drops it, and the first check after the swap makes a
fresh one. Deleting the file costs one comparison.

### 3.2 Update

`Update` queues one module, `Update all` every available one; the queue runs one
module at a time and builds the complete new module in
`modules\.staged\<id>\payload\` (an id that ends with a dot names no folder and has no
updates):

1. The descriptor is fetched again, and the index with it unless the one from the
   check still matches the descriptor's SHA-256.
2. Installed files are matched by content. Every installed file whose size the
   index names is hashed - with an update pack every installed file, since any of
   them may be what a patch starts from - and a file whose SHA-256 the index names
   is reused, under whatever path the new version wants it, so a renamed or moved
   file costs nothing. Reuse is a hard link, or a copy on a volume without them.
3. For each file that is left the way that fetches the least is chosen: its record
   in a package, or a way of the update pack (2.6). A file the index names more than
   once is fetched once. Free disk space is checked against what is left to fetch
   and to write.
4. It is downloaded and made (`src/xrContentSync/ModuleUpdate.h`, the same code the
   update of the game runs on). Ranges less than 16 KiB apart are merged into one
   request, and three connections fetch at a time. Every file must match its size
   and SHA-256; one that does not is fetched once more, then taken out of its
   package, and then the update fails. A dropped connection resumes at the byte it
   stopped at and gives up after five attempts in a row that brought nothing. A
   server that answers a ranged request with `200` still works: the packages are
   then fetched whole.
5. The staged `mod.ltx` must carry the descriptor's id and version.
6. `modules\.staged\<id>\ready.ltx` is written last. It names the installed
   module folder the payload replaces.

Files the new version no longer names are simply not carried over. Nothing above
touches the installed module; a failure removes the staging folder and leaves the
module as it was. The Mods window then says what the player can do about it, by the
kind of the failure (`ModUpdateService::Failure`); the log says in words what
happened.

What was fetched lies in `modules\.fetched\<id>\` until the update is staged, so an
update that was cut off - by the network, by the player leaving the game - goes on
from there as long as the release is the same. The folder holds one release at a
time; one nobody came back to for two weeks is removed by a check.

### 3.3 Apply

A staged update is applied at the next start, inside `XMS::InitializeAndMount`
and before modules are discovered - the only moment no module file is open:

1. `modules\<folder>` is renamed into the staging folder;
2. `payload` is renamed to `modules\<folder>`;
3. the staging folder is deleted.

If step 2 fails the old folder is renamed back. If step 1 fails - another
process holds a file - the update stays staged and is retried at the next start.
The module is replaced as a whole: files the new version dropped are gone. A
module folder holds no player data, so nothing is migrated. A module installed
in the legacy `mods\` root is updated in place.

When the queue finishes with at least one module staged, the Mods window asks
whether to restart now. `Yes` relaunches the game with its own command line; the
new process waits for the old one to exit (`DAR_RELAUNCH_WAIT_PID`) before it
applies anything. `No` leaves the update for the next start.

### 3.4 Console

| Command | Effect |
|---|---|
| `xms_update <id>` / `xms_update all` | Checks, then stages whatever is available. Needs no finished check to act on. |
| `xms_update_status` | One log line per module: installed version, state, available version, failure reason; whether the Mod Browser installed it (or took it for its own, MOD_CATALOG 14.1) and whether it is a copy installed by hand that differs from every release. |
| `xms_mods` | Opens the Mods window once the main menu has the input. |

### 3.5 QA override

With `-qa_update` on the command line, `DAR_QA_MOD_UPDATE_BASE` replaces
`https://github.com` when it parses as a loopback `http` URL. It redirects where
bytes come from and nothing else; every hash still gates every install.

## 4. Mods menu

The main menu entry `ui_mm_mods` is injected by the engine ahead of the bug
report and quit entries of `menu_main`, `menu_main_last_save` and
`menu_main_logout`, so a mod that replaces `ui_mm_main.xml` or
`ui_main_menu.script` cannot lose it. It is absent while a level is loaded: an
update must not be staged under a running game.

The window lists every discovered XMS module, enabled or not, and selects the
first one with an update until the player picks a row. `Update` is enabled for
an available or failed update, `Update all` while anything is available.
The card shows the module's links as round pictures (1.5), each opening its page, and
the words "Network access" when the module's code works with the network
([MOD_CATALOG.md](MOD_CATALOG.md) 10.4). Keys: the UI move actions walk
the list, `ui_accept` is `Update`, `F5` is `Update all`, `quit` closes the
window; downloads go on without it, and the restart question brings it back.

Layout: `configs\ui\ui_mods.xml`, and `ui_mods_16.xml` for wide screens - the
same layout with every horizontal measure times 0.75, shifted clear of the menu
column. Strings: `configs\text\<language>\dead_air_x64_mods.xml`, Russian and
English.

### 4.1 Official modules

The game's own additions are XMS modules too, shipped and updated with the game. One of them is
marked official - the shield on its picture (when no other sign stands there) and the tag "Official",
first among its tags on the card, on the page and in the filter (MOD_CATALOG 6.2) - only when its files are, byte for byte, a release the official list
names:

- the list is the remote document `official` (`official.dar` on the branch `remote`, the one that
  carries the menu's community panel; `src/xrServices/RemoteConfig.cpp`), the copy the last start kept
  serving until a newer one comes. Its text is a signed text file (MOD_CATALOG 3.1) whose body is
  the content digests of every release of every official module, one a line, and nothing else - no
  module ids, no versions: a module is official when its digest is among them. The signing key's public half
  is compiled into the game (`kOfficialKey`, `ModUpdateService.cpp`); a list signed by any other key,
  or not signed, is not believed and marks nothing;
- the content digest is the one a module installed by hand is held against (MOD_CATALOG 14.1): SHA-256 over the sorted lines
  `<path>\t<size>\t<sha256>\n` of every file of the module folder, the path relative, `/`-separated,
  in ASCII lower case; dot-names, hidden and system entries are no content. One changed, added or
  removed file and the module is no longer official; a file that cannot be read makes it not
  official;
- the check runs with every update check (Mods window) over every installed module while the list
  holds any digest, hashing only what changed since the last one (the cache of MOD_CATALOG 14.1,
  `modules\.catalog\local.txt`); the log names each official module.

The official modules live in the repository's `addons\` folder, one Grizzly Editor project each
(`addons\<id>\mod.ltx` and the project's files), apart from the game's own sources. The release
build (`tools\package\build_dead_air_x64_installer.ps1`) builds every one of them with the editor's
command line (`tools\package\build_official_modules.ps1`: `mod.build target=folder`) into
`modules\<id>`, ships them in Setup and in the update archive as files of the game - managed files,
so a file a later version of a module drops is deleted by Setup and by the updater alike - and adds
each build's digest to the list. A player who does not want one turns it off in the Mods window
(`xms_disable`): the switch is the player's and outlives every update, while a module deleted by
hand is installed again by the next one.

| Module | Holds |
|---|---|
| `dead_air_refined` | the screens of the game: the seasonal main menu, a loading screen, the cursor |
| `dead_air_refined_stories` | "Living Zone": what people write to each other over their PDAs beyond the messages of the original ([`STORIES.md`](STORIES.md)) |

Every release of an official module adds its digest: `tools\remote\remote_config.py official-add
<built module folder>` appends it to `remote\official.txt` (a column of digests), and `publish` signs the list with
`remote\official.xkey` and publishes it with the other documents. The list is published before the
release that carries a new digest, or its modules stand unmarked until it is. The key is kept out of git beside
the documents' encryption key; a new key (`official-keygen --force`) is a new game release, because
released games believe only the key they carry.

## 5. QA

`tools\qa\test_update_pack.py` (`--only module`) takes made-up releases of a module
through the client's own code (`GrizzlyDelta --module`) and the release mock,
without the game: one and two versions behind, a module that is not installed or
that the player changed, a release without a pack, a damaged one, one that leads to
a deleted release, a lost connection, a server without ranges, a tampered package
and a download that is cut off and goes on.

`tools\qa\mods\Run-ModsQa.ps1` builds an isolated root under `<game>\_qa\mods`,
generates installed modules and their releases, serves them from
`Start-ContentAssetMock.ps1` - throttled and dropping every connection mid-body -
and drives the engine through the console commands of 3.4 on a hidden desktop.
It covers the check verdicts, the refused website and repository, an index that
names a path outside the module, a package whose bytes do not match the index,
a delta that downloads the changed files only and reuses a renamed one, resume,
staging, the apply and its wait for the relaunching process, a module folder
held open by another process, an interrupted swap and an update for a deleted
module. Every verdict comes from the engine log, the mock's byte count and the
disk; window captures are kept as evidence.
