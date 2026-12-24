# Serializer compatibility QA

`Run-SerializerCompatibilityQa.ps1` runs the exact x64 `xrEngine.exe` from the
game root with an isolated appdata directory below `ResultRoot`. It rejects an
x86 executable, a non-empty result directory, and any result path inside the
user appdata tree. Unless explicitly skipped, it also requires the deployed
serializer DLLs and compatibility Lua script to match the current Release
build/package bytes.

The runtime matrix covers the ten legacy `before_save` `.scoc` cases (existing
and absent inputs for no-op, append, delete, create, and zero-byte output), the
abort contract of a `capture_save` that answers `false`,
and an in-session malformed `.scov` rejection that must leave the active world
running. Each run verifies log proof, exact companion bytes, complete
`.scop`/`.scov` output where applicable, transaction residue, and unchanged user
saves.

```powershell
pwsh -NoProfile -File .\tools\qa\Run-SerializerCompatibilityQa.ps1 `
    -FixtureRoot <isolated-fixture-savedgames-directory> `
    -ResultRoot <new-or-empty-result-directory>
```

What a program that is cut off, a disk that refuses, or a released game leaves of a
save, and how it is ended or taken back, is the suite `save_files` of `GrizzlyTests`:
it runs the engine's own commit and stops it after every step. What a load says of
damaged and mixed files is the suite `saves`, and what each stage costs is
`saves_bench` and `saves_memory_bench`. All of it is one command; the saves of the
game are only read:

```powershell
GrizzlyTests --game <a game's folder> "save*"
```
